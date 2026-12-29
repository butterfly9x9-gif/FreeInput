using FreeInput.Contracts;
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using HIDMaestro;
using V = MatchedReportEncoder.V;
using Q = MatchedReportEncoder.Q;

// NativeAOT ABI for the Windows adapter. Catalog calls do not construct
// HMContext. Only Open, behind explicit App authorization, can create devices
// or invoke the official SDK's deployment/service maintenance path.
public static unsafe class Bridge
{
    [StructLayout(LayoutKind.Sequential)]
    public struct Field { public ushort Page, Usage; public int Kind, Value; public float Normalized; }
    [StructLayout(LayoutKind.Sequential)]
    public struct SensorSample {
        public ushort Page, Usage;
        public int MicroSi;
        public ulong TimestampNs, HostArrivalNs, MeasurementNs, Segment;
        public ulong SourceLo, SourceHi, SourceInstance, ReportSequence;
        public ushort Ordinal;
        public byte Basis;
        public double MatchedSi, MatchedInterval;
        public ulong MotionId, TrajectorySegment;
    }
    private struct MatchedState
    {
        public MatchedReportEncoder Matched;
        public (ulong,ulong,ulong,ulong,ulong,ulong,byte) MatchedStream;
        public ulong LastMatchedTime;
        public double MatchedTicks;
        public long ClockHost;
        public V MatchedForce,MatchedRate;
    }
    private sealed class Session(HMContext context, HMController controller, HMProfile profile)
    {
        public HMContext Context { get; } = context;
        public HMController Controller { get; } = controller;
        public HMProfile Profile { get; } = profile;
        public readonly SlotRelease Release = new();
        public byte Sequence;
        public MatchedState Motion;
        public bool SonyHasSourceTime;
        public ulong SonySourceTime;
        public (ulong,ulong,ulong,ulong,ulong,ulong,byte) SonyStream;
        public System.IO.StreamWriter? DseSubmissionTrace;
        private readonly long epoch = Stopwatch.GetTimestamp();
        public uint DseTicks => unchecked((uint)(long)(Stopwatch.GetElapsedTime(epoch).TotalSeconds * 3_000_000));
        public readonly List<SwitchMotion> SwitchHistory = new();
        public ulong SwitchSourceLo, SwitchSourceHi, SwitchSourceInstance;
        public ulong SwitchLastSubmittedMotionTime;
        public long SwitchLastFreshTicks;
        public ulong SwitchFull, SwitchReused, SwitchFullyReused, SwitchPartial, SwitchDegraded;
        public ulong SwitchHostTime, SwitchDeviceTime, SwitchEstimatedTime, SwitchMixedTime;
        public ulong Switch2Submits, Switch2NonzeroMotion;
        public ulong Switch2SourceTime;
        public bool Switch2HasSourceTime;
        public (ulong,ulong,ulong,ulong,ulong,ulong,byte) Switch2Stream;
        public double Switch2Micros;
        public long Switch2Host;
    }
    internal sealed class SwitchMotion {
        public ulong Time, SourceLo, SourceHi, Instance, Sequence;
        public ushort Ordinal;
        public byte Basis;
        public readonly float[] Si = new float[6];
        public byte Present;
        public bool Moving;
    }
    private static readonly object Gate = new();
    private static readonly Dictionary<int, Session> Sessions = new();
    private static List<HMProfile>? catalog;
    private static string? catalogDirectory;
    private static string lastError = "";
    private sealed class FeedbackRegistration(nint sink,nint context)
    {
        public readonly nint Sink=sink, Context=context;
        public int Closing,InFlight;
    }
    private static FeedbackRegistration? feedbackRegistration;
    private static readonly bool feedbackTrace = Environment.GetEnvironmentVariable("MAPPER_FEEDBACK_DIAG") == "1";
    private static int feedbackRawLogged, feedbackNonNeutralLogged, feedbackDecodedLogged, feedbackMotorsLogged, feedbackErrors;
    private static long feedbackRawTotal, feedbackDecodedTotal, feedbackConvertedTotal;

    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_feedback_snapshot")]
    public static int FeedbackSnapshot(long* raw, long* decoded, long* converted)
    {
        if(raw==null || decoded==null || converted==null)return -1;
        *raw=Interlocked.Read(ref feedbackRawTotal);
        *decoded=Interlocked.Read(ref feedbackDecodedTotal);
        *converted=Interlocked.Read(ref feedbackConvertedTotal);
        return 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_feedback_sink")]
    public static int FeedbackSink(delegate* unmanaged[Cdecl]<int, byte, byte, void*, void> sink, void* context)
    {
        var next=sink==null?null:new FeedbackRegistration((nint)sink,(nint)context);
        var previous=Interlocked.Exchange(ref feedbackRegistration,next);
        if(previous!=null) {
            Volatile.Write(ref previous.Closing,1);
            SpinWait.SpinUntil(()=>Volatile.Read(ref previous.InFlight)==0);
        }
        if(next==null && previous!=null && feedbackTrace)
            Console.Error.WriteLine($"feedback_sdk_summary qpc={Stopwatch.GetTimestamp()} raw={Interlocked.Read(ref feedbackRawTotal)} decoded={Interlocked.Read(ref feedbackDecodedTotal)} converted={Interlocked.Read(ref feedbackConvertedTotal)} errors={Volatile.Read(ref feedbackErrors)}");
        return 0;
    }

    private static void ForwardFeedback(int slot, byte left, byte right)
    {
        // This runs on the SDK output reader. The native sink only posts a
        // bounded latest-state update; physical writes occur on another thread.
        var registration=Volatile.Read(ref feedbackRegistration);
        if(registration==null)return;
        Interlocked.Increment(ref registration.InFlight);
        try {
            if(Volatile.Read(ref registration.Closing)==0) {
                var sink=(delegate* unmanaged[Cdecl]<int,byte,byte,void*,void>)registration.Sink;
                sink(slot,left,right,(void*)registration.Context);
            }
        } finally {Interlocked.Decrement(ref registration.InFlight);}
    }

    private static bool NeutralSwitchMotor(ReadOnlySpan<byte> motor) =>
        motor[0] == 0 && motor[1] == 0 && motor[2] == 0 && motor[3] == 0 ||
        motor[0] == 0 && motor[1] == 1 && motor[2] == 0x40 && motor[3] == 0x40;

    private static void ReceiveFeedback(int slot, HMController controller, HMProfile profile, HMOutputPacket packet)
    {
        try {
            Interlocked.Increment(ref feedbackRawTotal);
            if (feedbackTrace) {
                var payload=packet.Data.Span;
                bool switchOutput=(profile.Id == "switch-pro" || profile.Id == "switch-pro-source-follow") &&
                    packet.Source == HMOutputSource.HidOutput && payload.Length >= 10 &&
                    (packet.ReportId == 0x01 || packet.ReportId == 0x10);
                bool nonNeutral=switchOutput && (!NeutralSwitchMotor(payload.Slice(1,4)) ||
                    !NeutralSwitchMotor(payload.Slice(5,4)));
                bool log=Interlocked.Increment(ref feedbackRawLogged) <= 32 ||
                    nonNeutral && Interlocked.Increment(ref feedbackNonNeutralLogged) <= 16;
                if (log && switchOutput)
                    Console.Error.WriteLine($"feedback_sdk_raw qpc={Stopwatch.GetTimestamp()} slot={slot} transport_index={controller.TransportIndex} ring_seq={packet.SeqNo} profile={profile.Id} source={packet.Source} report_id={packet.ReportId} length={payload.Length} counter={payload[0]} left={Convert.ToHexString(payload.Slice(1,4))} right={Convert.ToHexString(payload.Slice(5,4))} subcommand={(packet.ReportId==0x01?payload[9].ToString("X2"):"none")} raw={Convert.ToHexString(payload)}");
                else if (log)
                    Console.Error.WriteLine($"feedback_sdk_raw qpc={Stopwatch.GetTimestamp()} slot={slot} transport_index={controller.TransportIndex} ring_seq={packet.SeqNo} profile={profile.Id} source={packet.Source} report_id={packet.ReportId} length={payload.Length} prefix={Convert.ToHexString(payload[..Math.Min(12,payload.Length)])}");
            }
            bool valid = TryDecodeRawMotors(profile.Id, packet.Source, packet.ReportId,
                                             packet.Data.Span, out byte loX, out byte hiX);
            if (valid) {
                Interlocked.Increment(ref feedbackConvertedTotal);
                if (feedbackTrace && Interlocked.Increment(ref feedbackMotorsLogged) <= 24)
                    Console.Error.WriteLine($"feedback_sdk_motors qpc={Stopwatch.GetTimestamp()} slot={slot} low={loX} high={hiX} source={packet.Source}");
                ForwardFeedback(slot, loX, hiX);
            }
        } catch (Exception e) { if (Interlocked.Increment(ref feedbackErrors) <= 4) Console.Error.WriteLine($"feedback_sdk_error raw {e.GetType().Name}: {e.Message}"); }
    }

    internal static bool TryDecodeRawMotors(string profile, HMOutputSource source, byte reportId,
                                             ReadOnlySpan<byte> data, out byte lo, out byte hi)
    {
        lo = hi = 0;
        if (source == HMOutputSource.XInput)
            return reportId == 0 && (profile is "xbox-one-original" or "xbox-360-wired") &&
                   TryDecodeXInputMotors(data, out lo, out hi);
        if (source != HMOutputSource.HidOutput) return false;
        if (profile == "dualsense-edge") {
            // USB report 02, report ID excluded from Data. Both compatible
            // vibration modes use the same left/right bytes. Light, audio and
            // trigger updates alone must leave the last motor state intact.
            if (reportId != 2 || data.Length != 63 ||
                ((data[0] & 1) == 0 && (data[38] & 4) == 0)) return false;
            lo = data[3]; hi = data[2]; return true;
        }
        return profile == "xbox-one-original" ? TryDecodeXboxHidMotors(reportId,data,out lo,out hi) :
               profile == "dualshock-4-v2" && TryDecodeDs4HidMotors(reportId,data,out lo,out hi);
    }

    internal static bool TryDecodeXInputMotors(ReadOnlySpan<byte> data, out byte lo, out byte hi)
    {
        lo = hi = 0;
        // The deployed XUSB companion emits [0,0,low,high,2] for motor
        // updates (including stop), and [0,6,0,0,1] for other commands.
        // Keep the command discriminator: a non-motor output must not clear
        // the physical motors or be counted as a vibration request.
        if (data.Length != 5 || data[0] != 0 || data[1] != 0 || data[4] != 2) return false;
        lo = data[2]; hi = data[3]; return true;
    }

    internal static bool TryDecodeXboxHidMotors(byte reportId, ReadOnlySpan<byte> data, out byte lo, out byte hi)
    {
        lo = hi = 0;
        // Captured xinputhid report 0x0F, without the report ID in Data:
        // The pinned xbox-one-original descriptor defines PID Magnitude
        // (page 0x0F, usage 0x70) as four bytes with logical range 0..100.
        // XUSB writes 32/64 produce 12/25 here, independently observed on
        // xinputhid. The common low/high interface takes 0..255.
        if (reportId != 0x0F || data.Length != 7 || data[4] != 0xFF ||
            data[5] != 0 || data[6] != 0xEB || data[2] > 100 || data[3] > 100) return false;
        lo = (byte)((data[2] * 255 + 50) / 100);
        hi = (byte)((data[3] * 255 + 50) / 100);
        return true;
    }

    internal static bool TryDecodeDs4HidMotors(byte reportId, ReadOnlySpan<byte> data, out byte lo, out byte hi)
    {
        lo = hi = 0;
        // Pinned USB dualshock-4-v2 extendedOutputReport is ID 0x05,
        // 32 bytes total. HMOutputPacket.Data omits the ID: report bytes
        // 4 (right/small motor) and 5 (left/large motor) become [3] and [4].
        // Keep Mapper's low/high convention as left/right physical motors.
        // DS4 valid_flag0 bit 0 gates motor updates independently of LED/blink.
        if (reportId != 0x05 || data.Length != 31 || (data[0] & 1) == 0) return false;
        lo = data[4]; hi = data[3]; return true;
    }

    private static void ReceiveDecodedFeedback(int slot, HMProfile profile, HMOutputDecodedEventArgs report)
    {
        try {
            Interlocked.Increment(ref feedbackDecodedTotal);
            if (feedbackTrace && Interlocked.Increment(ref feedbackDecodedLogged) <= 16)
                Console.Error.WriteLine($"feedback_sdk_decoded qpc={Stopwatch.GetTimestamp()} slot={slot} profile={profile.Id} report_id={report.ReportId} crc={report.CrcValid} fields={string.Join(",",report.Fields.Select(f => f.Key + ":" + f.Value))}");
            if (profile.Id != "switch-pro-source-follow" &&
                profile.Id != "switch-pro" && !Switch2Composite(profile)) return;
            if (TryDecodeProfileMotors(report, out byte lo, out byte hi)) {
                Interlocked.Increment(ref feedbackConvertedTotal);
                if (feedbackTrace && Interlocked.Increment(ref feedbackMotorsLogged) <= 24)
                    Console.Error.WriteLine($"feedback_sdk_motors qpc={Stopwatch.GetTimestamp()} slot={slot} low={lo} high={hi} source=decoded");
                ForwardFeedback(slot, lo, hi);
            }
        } catch (Exception e) { if (Interlocked.Increment(ref feedbackErrors) <= 4) Console.Error.WriteLine($"feedback_sdk_error decoded {e.GetType().Name}: {e.Message}"); }
    }

    internal static bool TryDecodeProfileMotors(HMOutputDecodedEventArgs report, out byte lo, out byte hi)
    {
        lo = hi = 0;
        if (!report.CrcValid || !report.Fields.TryGetValue("leftMotor", out var left) ||
            !report.Fields.TryGetValue("rightMotor", out var right) ||
            left is not byte l || right is not byte r) return false;
        lo = l; hi = r; return true;
    }

    // The pinned official USB Edge profile declares touch bytes in its
    // extended layout, but SubmitState takes the legacy HidReportBuilder
    // path and leaves both lift flags clear. Raw submission is the SDK's
    // public way to send the whole report, including both touch contacts.
    private static bool DseRawCompatible(HMProfile p)
    {
        var spec = p.ExtendedReport;
        return p.Id == "dualsense-edge" && p.Connection == "usb" &&
            spec is { Size: 64 } && spec.ReportIdByte == 0x01 &&
            spec.Fields.Any(f => f.Semantic == "leftStickX" && f.Byte == 1 && f.Type == "uint8-axis") &&
            spec.Fields.Any(f => f.Semantic == "leftStickY" && f.Byte == 2 && f.Type == "uint8-axis") &&
            spec.Fields.Any(f => f.Semantic == "rightStickX" && f.Byte == 3 && f.Type == "uint8-axis") &&
            spec.Fields.Any(f => f.Semantic == "rightStickY" && f.Byte == 4 && f.Type == "uint8-axis") &&
            spec.Fields.Any(f => f.Semantic == "leftTrigger" && f.Byte == 5 && f.Type == "uint8-trigger") &&
            spec.Fields.Any(f => f.Semantic == "rightTrigger" && f.Byte == 6 && f.Type == "uint8-trigger") &&
            spec.Fields.Any(f => f.Semantic == "sequenceNum" && f.Byte == 7 && f.Type == "uint8-rolling") &&
            spec.Fields.Any(f => f.Semantic == "hat" && f.Byte == 8 && f.Type == "hat-octant") &&
            spec.Fields.Count(f => f.Type == "button-mask" && f.Byte is 8 or 9 or 10) == 3 &&
            spec.Fields.Any(f => f.Semantic == "gyroPitch" && f.Byte == 16 && f.Type == "int16-le") &&
            spec.Fields.Any(f => f.Semantic == "gyroYaw" && f.Byte == 18 && f.Type == "int16-le") &&
            spec.Fields.Any(f => f.Semantic == "gyroRoll" && f.Byte == 20 && f.Type == "int16-le") &&
            spec.Fields.Any(f => f.Semantic == "accelX" && f.Byte == 22 && f.Type == "int16-le") &&
            spec.Fields.Any(f => f.Semantic == "accelY" && f.Byte == 24 && f.Type == "int16-le") &&
            spec.Fields.Any(f => f.Semantic == "accelZ" && f.Byte == 26 && f.Type == "int16-le") &&
            spec.Fields.Any(f => f.Semantic == "sensorTimestamp" && f.Byte == 28 && f.Type == "uint32-le") &&
            spec.Fields.Any(f => f.Semantic == "touchpadFinger0" && f.Byte == 33 && f.Type == "touchpad-finger") &&
            spec.Fields.Any(f => f.Semantic == "touchpadFinger1" && f.Byte == 37 && f.Type == "touchpad-finger");
    }

    // The pinned USB DS4 v2 has a different 0x01 report layout from Edge.
    // Require its complete field map before enabling raw output.
    private static bool Ds4RawCompatible(HMProfile p)
    {
        var spec = p.ExtendedReport;
        return p.Id == "dualshock-4-v2" && p.Connection == "usb" &&
            spec is { Size: 64 } && spec.ReportIdByte == 0x01 &&
            spec.Fields.Any(f => f.Semantic == "leftStickX" && f.Byte == 1) &&
            spec.Fields.Any(f => f.Semantic == "leftStickY" && f.Byte == 2) &&
            spec.Fields.Any(f => f.Semantic == "rightStickX" && f.Byte == 3) &&
            spec.Fields.Any(f => f.Semantic == "rightStickY" && f.Byte == 4) &&
            spec.Fields.Any(f => f.Semantic == "hat" && f.Byte == 5) &&
            spec.Fields.Any(f => f.Semantic == "leftTrigger" && f.Byte == 8) &&
            spec.Fields.Any(f => f.Semantic == "rightTrigger" && f.Byte == 9) &&
            spec.Fields.Any(f => f.Semantic == "sensorTimestamp" && f.Byte == 10 && f.Type == "uint16-le") &&
            spec.Fields.Any(f => f.Semantic == "gyroPitch" && f.Byte == 13) &&
            spec.Fields.Any(f => f.Semantic == "gyroYaw" && f.Byte == 15) &&
            spec.Fields.Any(f => f.Semantic == "gyroRoll" && f.Byte == 17) &&
            spec.Fields.Any(f => f.Semantic == "accelX" && f.Byte == 19) &&
            spec.Fields.Any(f => f.Semantic == "accelY" && f.Byte == 21) &&
            spec.Fields.Any(f => f.Semantic == "accelZ" && f.Byte == 23) &&
            spec.Fields.Any(f => f.Semantic == "touchReportCount" && f.Byte == 33) &&
            spec.Fields.Any(f => f.Semantic == "touchpadPacketCounter" && f.Byte == 34) &&
            spec.Fields.Any(f => f.Semantic == "touchpadFinger0" && f.Byte == 35) &&
            spec.Fields.Any(f => f.Semantic == "touchpadFinger1" && f.Byte == 39);
    }
    private static bool SonyRawCompatible(HMProfile p) => DseRawCompatible(p) || Ds4RawCompatible(p);
    // The normalized Core contract is device-independent. Touch surface wire
    // geometry belongs here, alongside each verified Sony report encoder.
    internal static ushort SonyTouchCoordinate(float normalized, bool vertical, bool ds4)
    {
        if (!float.IsFinite(normalized)) throw new ArgumentOutOfRangeException(nameof(normalized));
        int maximum = vertical ? (ds4 ? 941 : 1079) : 1919;
        return (ushort)Math.Clamp((int)MathF.Round(Math.Clamp(normalized, 0, 1) * maximum), 0, maximum);
    }

    // The pinned 2.0.3 Switch state block is 48 bytes. Its protocol host
    // supplies 0x30 and its counter on either the official clock or the
    // source-follow variant's submit. Keep this target-only encoding behind
    // exact Profile identities; SubmitState repeats one six-axis value.
    private static bool SwitchRawCompatible(HMProfile p) =>
        ((p.Id == "switch-pro" || p.Id == "switch-pro-source-follow") && p.Connection == "bluetooth" ||
         (p.Id == "switch-pro-usb" || p.Id == "switch-pro-usb-source-follow") && p.Connection == "usb") &&
        p.BuildsItsOwnReports && p.VendorId == 0x057e && p.ProductId == 0x2009;

    // The Composite state block is role ordered, not descriptor button ordered.
    // Keep this translation in the Windows target adapter, never in Mapping.
    internal static bool Switch2Composite(HMProfile p) =>
        (p.Id is "switch2-pro-controller-composite" or "switch2-pro-controller-composite-source-follow") &&
        p.Backend == "usbip" && p.BuildsItsOwnReports && p.ButtonCount == 21 &&
        p.VendorId == 0x057e && p.ProductId == 0x2069;

    internal static HMButton Switch2Button(int usage) => usage switch {
        1 => HMButton.B, 2 => HMButton.A, 3 => HMButton.Y, 4 => HMButton.X,
        5 => HMButton.RightBumper,
        7 => HMButton.Start, 8 => HMButton.RightStick,
        13 => HMButton.LeftBumper,
        15 => HMButton.Back, 16 => HMButton.LeftStick,
        17 => HMButton.Guide, 18 => HMButton.Share,
        19 => HMButton.RightPaddle, 20 => HMButton.LeftPaddle,
        21 => HMButton.Misc1,
        _ => HMButton.None
    };

    internal static HMHat DirectionButtons(int mask) => mask switch {
        1 => HMHat.North, 3 => HMHat.NorthEast, 2 => HMHat.East,
        6 => HMHat.SouthEast, 4 => HMHat.South, 12 => HMHat.SouthWest,
        8 => HMHat.West, 9 => HMHat.NorthWest, _ => HMHat.None
    };

    internal static void ApplySwitch2Field(ref HMGamepadState state, ref int directions, Field f)
    {
        if (f.Usage is >= 9 and <= 12) {
            if (f.Value != 0) directions |= f.Usage switch {
                9 => 4, 10 => 2, 11 => 8, 12 => 1, _ => 0
            };
        } else if (f.Usage is 6 or 14) {
            // LT/RT_DIGITAL is derived by the official codec from travel.
            state.Axes[f.Usage == 14 ? HMAxis.Z : HMAxis.Ry] = f.Value != 0 ? 1f : 0f;
        } else if (f.Value != 0) state.Buttons |= Switch2Button(f.Usage);
    }

    internal static void ApplyHat(HMProfile p, ref HMGamepadState state, int raw)
    {
        int min = p.HatLogicalMin ?? 0, max = p.HatLogicalMax ?? 7;
        if (raw < min || raw > max) {
            state.Hat = HMHat.None;
            state.HatRaw = null;
        } else {
            state.Hat = (HMHat)(raw - min + 1);
            state.HatRaw = checked((ushort)raw);
        }
    }

    private static (ulong,ulong,ulong,ulong,ulong,ulong,byte) Stream(SensorSample s) =>
        (s.SourceLo,s.SourceHi,s.SourceInstance,s.MotionId,s.Segment,s.TrajectorySegment,s.Basis);

    // Resume host pacing from the last accepted sensor clock, including the
    // neutral release packet. Jumping back to the original wall-clock epoch
    // looks like a full unsigned rollover to a client integrating the report.
    private static uint NeutralTicks(Session session,ref MatchedState m)
    {
        if(m.ClockHost==0)return session.DseTicks;
        long now=Stopwatch.GetTimestamp();
        m.MatchedTicks+=Stopwatch.GetElapsedTime(m.ClockHost,now).TotalSeconds*3_000_000;
        m.ClockHost=now;
        return unchecked((uint)(long)m.MatchedTicks);
    }

    private static void ResetMatched(ref MatchedState m)
    {
        m.Matched=default;
        m.LastMatchedTime=0;
    }

    // Core emits six consecutive values for each matched trajectory increment.
    // Accumulate the increments that the asynchronous output worker combined.
    private static uint PrepareMatchedMotion(Session session,ref MatchedState m,
        SensorSample* samples,int count,int divisor,double countsPerDps,out bool fresh,out bool stopped)
    {
        Q rotation=Q.Identity;
        V force=default;
        double seconds=0;
        stopped=true;fresh=false;
        for(int i=0;i<count;i++) {
            var first=samples[i];
            if(first.MatchedInterval==0) continue;
            if(i+6>count) throw new InvalidOperationException("incomplete aim-matched sample");
            for(int j=0;j<6;j++) {
                var field=samples[i+j];
                if(field.Page!=0x20 || field.Usage!=(j<3 ? 0x453+j : 0x457+j-3) ||
                   Stream(field)!=Stream(first) || field.TimestampNs!=first.TimestampNs ||
                   field.ReportSequence!=first.ReportSequence || field.Ordinal!=first.Ordinal)
                    throw new InvalidOperationException("inconsistent aim-matched sample");
            }
            if(m.LastMatchedTime==0 || m.MatchedStream!=Stream(first)) {
                if(m.ClockHost==0)m.MatchedTicks=session.DseTicks;
                else {
                    double prior=m.MatchedTicks;
                    NeutralTicks(session,ref m);
                    m.MatchedTicks=Math.Max(prior,m.MatchedTicks-first.MatchedInterval*3_000_000);
                }
                ResetMatched(ref m);
                m.MatchedStream=Stream(first);
                rotation=Q.Identity;seconds=0;stopped=true;
            }
            if(first.TimestampNs>m.LastMatchedTime) {
                double dt=first.MatchedInterval;
                force=new(first.MatchedSi,samples[i+1].MatchedSi,samples[i+2].MatchedSi);
                var rate=new V(samples[i+3].MatchedSi,samples[i+4].MatchedSi,samples[i+5].MatchedSi);
                rotation=rotation*Q.Exp(rate*dt);
                stopped&=rate==default;
                seconds+=dt;
                m.LastMatchedTime=first.TimestampNs;
            }
            i+=5;
        }
        if(m.LastMatchedTime==0) return NeutralTicks(session,ref m);
        m.ClockHost=Stopwatch.GetTimestamp();
        // Quantize against the actual time represented by this packet. Held
        // button-only submissions reuse the sensor timestamp without reintegration.
        double tickUnit=Math.Max(1,divisor);
        double oldTick=Math.Floor(m.MatchedTicks/tickUnit);
        m.MatchedTicks+=seconds*3_000_000;
        double tick=Math.Floor(m.MatchedTicks/tickUnit);
        double encodedInterval=divisor==0 ? seconds : (tick-oldTick)*tickUnit/3_000_000;
        m.MatchedRate=default;
        if(encodedInterval>0) {
            var sample=m.Matched.Encode(rotation.Unit(),force,encodedInterval,countsPerDps,stopped);
            m.MatchedRate=sample.Rate;
            m.MatchedForce=sample.Force;
            fresh=true;
        }
        return unchecked((uint)(long)(tick*tickUnit));
    }

    // Raw passthrough also represents every measurement consumed in this tick.
    // Keep the latest force and compose measured rotation increments; sending
    // only the last rate with the whole batch duration loses turns/reversals.
    internal static float[] RawTickMotion(SensorSample* samples,int count,bool hasPrevious,
        ulong previousTime,(ulong,ulong,ulong,ulong,ulong,ulong,byte) previousStream)
    {
        if(count==0 || count%6!=0)throw new InvalidOperationException("incomplete physical IMU history");
        var values=new float[6];Q rotation=Q.Identity;double seconds=0;
        for(int start=0;start<count;start+=6){
            var first=samples[start];byte present=0;
            for(int j=0;j<6;j++){
                var a=samples[start+j];
                int axis=a.Usage is >=0x453 and <=0x455?a.Usage-0x453:a.Usage is >=0x457 and <=0x459?a.Usage-0x457+3:-1;
                if(a.Page!=0x20 || axis<0 || Stream(a)!=Stream(first) || a.TimestampNs!=first.TimestampNs ||
                   a.ReportSequence!=first.ReportSequence || a.Ordinal!=first.Ordinal || (present&(1<<axis))!=0)
                    throw new InvalidOperationException("inconsistent physical IMU history");
                present|=(byte)(1<<axis);values[axis]=a.MicroSi/1_000_000f;
            }
            if(present!=63 || first.Basis>2 || (first.Basis==1 && first.Segment==0))
                throw new InvalidOperationException("incomplete physical IMU sample");
            if(!hasPrevious || previousStream!=Stream(first) || first.TimestampNs<previousTime){rotation=Q.Identity;seconds=0;}
            else if(first.TimestampNs>previousTime){
                double dt=(first.TimestampNs-previousTime)/1e9;
                rotation=rotation*Q.Exp(new V(values[3],values[4],values[5])*dt);seconds+=dt;
            }
            hasPrevious=true;previousTime=first.TimestampNs;previousStream=Stream(first);
        }
        if(seconds>0){var rate=rotation.Unit().Log()*(1/seconds);values[3]=(float)rate.X;values[4]=(float)rate.Y;values[5]=(float)rate.Z;}
        return values;
    }

    private static uint PrepareSonyMotion(Session session,ref MatchedState m,ref HMGamepadState state,
        SensorSample* samples,int count,bool ds4)
    {
        // A batch's independent submits arrive close together on the host.
        // Raw motion must advance the Sony clock by source sample time, not
        // by the microseconds spent making these three SDK calls.
        bool matched=m.LastMatchedTime!=0 || (count>0 && samples[0].MatchedInterval>0);
        if(!matched && count>=6) {
            var last=samples[count-1];
            var aggregate=RawTickMotion(samples,count,session.SonyHasSourceTime,session.SonySourceTime,session.SonyStream);
            for(int axis=0;axis<6;axis++)state=SetDseSensor(state,(ushort)(axis<3?0x453+axis:0x457+axis-3),aggregate[axis]);
            if(session.SonyHasSourceTime && session.SonyStream==Stream(last) && last.TimestampNs>=session.SonySourceTime)
                m.MatchedTicks+=(last.TimestampNs-session.SonySourceTime)*.003;
            else if(m.ClockHost==0)m.MatchedTicks=session.DseTicks;
            else NeutralTicks(session,ref m);
            session.SonyHasSourceTime=true;session.SonyStream=Stream(last);session.SonySourceTime=last.TimestampNs;
            m.ClockHost=Stopwatch.GetTimestamp();
            return unchecked((uint)(long)(Math.Floor(m.MatchedTicks/(ds4?16:1))*(ds4?16:1)));
        }
        if(!matched && session.SonyHasSourceTime) {
            m.ClockHost=Stopwatch.GetTimestamp();
            return unchecked((uint)(long)(Math.Floor(m.MatchedTicks/(ds4?16:1))*(ds4?16:1)));
        }
        if(matched)session.SonyHasSourceTime=false;
        uint ticks=PrepareMatchedMotion(session,ref m,samples,count,ds4 ? 16 : 1,VirtualGyro.Sony,out _,out _);
        if(m.LastMatchedTime!=0) {
            state=SetDseSensor(state,0x457,(float)m.MatchedRate.X);
            state=SetDseSensor(state,0x458,(float)m.MatchedRate.Y);
            state=SetDseSensor(state,0x459,(float)m.MatchedRate.Z);
            state=SetDseSensor(state,0x453,(float)m.MatchedForce.X);
            state=SetDseSensor(state,0x454,(float)m.MatchedForce.Y);
            state=SetDseSensor(state,0x455,(float)m.MatchedForce.Z);
        }
        return ticks;
    }

    private static bool AddMatchedSwitchMotion(Session session,ref MatchedState m,SensorSample* samples,int count)
    {
        var previous=m.MatchedStream;
        PrepareMatchedMotion(session,ref m,samples,count,0,VirtualGyro.Switch,out bool fresh,out bool stopped);
        if(!fresh)return false;
        if(previous!=m.MatchedStream ||
           (stopped && session.SwitchHistory.Count>0 && session.SwitchHistory[^1].Moving)) {
            session.SwitchHistory.Clear();
            session.SwitchLastSubmittedMotionTime=0;
        }
        var newest=samples[count-1];
        var motion=new SwitchMotion {Time=m.LastMatchedTime,Sequence=newest.ReportSequence,
            Ordinal=newest.Ordinal,Basis=newest.Basis,SourceLo=newest.SourceLo,SourceHi=newest.SourceHi,
            Instance=newest.SourceInstance,Present=63,Moving=!stopped};
        motion.Si[0]=(float)m.MatchedForce.X;motion.Si[1]=(float)m.MatchedForce.Y;motion.Si[2]=(float)m.MatchedForce.Z;
        motion.Si[3]=(float)m.MatchedRate.X;motion.Si[4]=(float)m.MatchedRate.Y;motion.Si[5]=(float)m.MatchedRate.Z;
        session.SwitchHistory.Add(motion);
        // Keep the time span required by the three report positions even at
        // 8 kHz. A fixed count of 32 would cover less than a single 5 ms slot.
        int expired=0;
        while(expired<session.SwitchHistory.Count && motion.Time-session.SwitchHistory[expired].Time>15_000_000)
            expired++;
        if(expired!=0) session.SwitchHistory.RemoveRange(0,expired);
        session.SwitchLastFreshTicks=Stopwatch.GetTimestamp();
        return true;
    }

    private static bool AddSwitchSamples(Session session, SensorSample* samples, int count)
    {
        if (count == 0) return false;
        bool added=false;
        var groups = new Dictionary<(ulong,ulong,ulong,ulong,ushort), SwitchMotion>();
        for (int i=0;i<count;i++) {
            var s=samples[i];
            if (s.Page!=0x20 || s.Usage is not (>=0x453 and <=0x455 or >=0x457 and <=0x459) ||
                s.TimestampNs==0 || s.Basis>2) continue;
            var axis=s.Usage<=0x455 ? s.Usage-0x453 : s.Usage-0x457+3;
            var key=(s.SourceLo,s.SourceHi,s.SourceInstance,s.ReportSequence,s.Ordinal);
            if (!groups.TryGetValue(key,out var motion)) {
                motion=new SwitchMotion { Time=s.TimestampNs,SourceLo=s.SourceLo,SourceHi=s.SourceHi,
                    Instance=s.SourceInstance,Sequence=s.ReportSequence,Ordinal=s.Ordinal,Basis=s.Basis };
                groups.Add(key,motion);
            }
            if (motion.Time!=s.TimestampNs || (motion.Present&(1<<axis))!=0) continue;
            motion.Si[axis]=s.MicroSi/1_000_000f;
            motion.Present|=(byte)(1<<axis);
        }
        foreach(var motion in groups.Values.OrderBy(m=>m.Time).ThenBy(m=>m.Sequence).ThenBy(m=>m.Ordinal)) {
            if(motion.Present!=0x3f) continue;
            if(session.SwitchHistory.Count>0 &&
               (session.SwitchSourceLo!=motion.SourceLo || session.SwitchSourceHi!=motion.SourceHi ||
                session.SwitchSourceInstance!=motion.Instance)) {
                session.SwitchHistory.Clear();
                session.SwitchLastSubmittedMotionTime=0;
                session.SwitchLastFreshTicks=0;
            }
            session.SwitchSourceLo=motion.SourceLo;session.SwitchSourceHi=motion.SourceHi;
            session.SwitchSourceInstance=motion.Instance;
            if(session.SwitchHistory.Count>0) {
                var previous=session.SwitchHistory[^1];
                if(motion.Time<previous.Time || (motion.Time==previous.Time &&
                   (motion.Sequence<previous.Sequence || (motion.Sequence==previous.Sequence && motion.Ordinal<=previous.Ordinal))))continue;
            }
            session.SwitchHistory.Add(motion);
            added=true;
            session.SwitchLastFreshTicks=Stopwatch.GetTimestamp();
            // Retain the protocol's 15 ms window even with 8 kHz input.
            int expired=0;
            while(expired<session.SwitchHistory.Count && motion.Time-session.SwitchHistory[expired].Time>15_000_000)expired++;
            if(expired!=0)session.SwitchHistory.RemoveRange(0,expired);
            if(session.SwitchHistory.Count>4096)throw new InvalidOperationException("unbounded Switch sensor history");
        }
        return added;
    }

    // The three positions are 10, 5 and 0 ms before the newest mapped
    // measurement, consistent with this pinned Profile's 15 ms clock.
    // A group with fewer than three distinct, appropriately timed physical
    // measurements is *not* reported as three independently sampled frames.
    internal static SwitchMotion[]? SelectSwitchSamples(List<SwitchMotion> history, bool historyValid)
    {
        if (!historyValid || history.Count == 0) return null;
        var slots = new SwitchMotion[3];
        int index = history.Count - 1;
        ulong newest = history[index].Time;
        slots[2] = history[index--];
        // Anchor on the actual newest measurement. Leave a missing older
        // position neutral without discarding the available measurements.
        for (int slot = 1; slot >= 0; --slot) {
            ulong offset = (ulong)(2 - slot) * 5_000_000;
            if (newest < offset) break;
            ulong target = newest - offset;
            ulong distance = 2_500_001;
            int best = -1;
            for (int i = index; i >= 0; --i) {
                ulong time = history[i].Time;
                ulong delta = time > target ? time - target : target - time;
                if (delta < distance) { best = i; distance = delta; }
                if (time <= target) break;
            }
            if (best >= 0) {
                slots[slot] = history[best];
                index = best - 1;
            }
        }
        // Each wire position represents a 5 ms interval. When higher-rate
        // input has several measurements inside it, integrate all of them;
        // nearest-point selection alone would discard the intervening turn.
        for(int slot=0;slot<3;slot++){
            ulong offset=(ulong)(2-slot)*5_000_000;
            if(newest<offset+5_000_000 || slots[slot]==null)continue;
            ulong end=newest-offset,start=end-5_000_000;
            if(history[0].Time>start)continue; // insufficient history: existing partial-report policy
            Q rotation=Q.Identity;ulong covered=0;
            for(int i=1;i<history.Count;i++){
                var a=history[i-1];var b=history[i];
                // An exact one-report interval already carries its mean rate.
                // Preserve the original sample and avoid an exp/log round trip.
                if(a.Time==start && b.Time==end && b==slots[slot])break;
                ulong lo=Math.Max(start,a.Time),hi=Math.Min(end,b.Time);
                if(hi<=lo)continue;
                rotation=rotation*Q.Exp(new V(b.Si[3],b.Si[4],b.Si[5])*((hi-lo)/1e9));covered+=hi-lo;
            }
            if(covered!=5_000_000)continue;
            var original=slots[slot];var averaged=new SwitchMotion{Time=end,SourceLo=original.SourceLo,SourceHi=original.SourceHi,
                Instance=original.Instance,Sequence=original.Sequence,Ordinal=original.Ordinal,Basis=original.Basis,Present=original.Present,Moving=original.Moving};
            Array.Copy(original.Si,averaged.Si,6);
            var rate=rotation.Unit().Log()*200;
            averaged.Si[3]=(float)rate.X;averaged.Si[4]=(float)rate.Y;averaged.Si[5]=(float)rate.Z;slots[slot]=averaged;
        }
        return slots;
    }

    internal static byte[] BuildSwitchData(HMGamepadState state, SwitchMotion[]? history, bool resetHistory = false)
    {
        var d=new byte[48];
        bool bit(int n)=>((uint)state.Buttons&(1u<<n))!=0;
        int[] b2={2,3,0,1,-1,-1,5,7};
        int[] b3={8,9,11,10,12,13};
        for(int i=0;i<b2.Length;i++) if(b2[i]>=0 && bit(b2[i]))d[2]|=(byte)(1<<i);
        for(int i=0;i<b3.Length;i++) if(bit(b3[i]))d[3]|=(byte)(1<<i);
        ushort hat=state.HatRaw ?? (state.Hat==HMHat.None?(ushort)8:(ushort)((int)state.Hat-1));
        if(hat<8) {
            if(hat is 3 or 4 or 5)d[4]|=1;
            if(hat is 7 or 0 or 1)d[4]|=2;
            if(hat is 1 or 2 or 3)d[4]|=4;
            if(hat is 5 or 6 or 7)d[4]|=8;
        }
        if(bit(4))d[4]|=0x40;
        if(bit(6))d[4]|=0x80;
        float axis(HMAxis name)=>state.Axes!=null && state.Axes.TryGetValue(name,out var v)?v:.5f;
        static int word(float v,bool invert) => 512+(int)Math.Round((invert?1.0-Math.Clamp((double)v,0,1):Math.Clamp((double)v,0,1))*3072);
        static void stick(byte[] data,int at,int x,int y) {
            data[at]=(byte)x;data[at+1]=(byte)((x>>8)|((y&15)<<4));data[at+2]=(byte)(y>>4);
        }
        stick(d,5,word(axis(HMAxis.X),false),word(axis(HMAxis.Y),true));
        // Bluetooth Profile uses Rx/Ry; USB Profile uses Z/Rz. Bridge
        // passes its Profile's layout-specific right axes as state fields.
        var rx=state.Axes!=null && state.Axes.ContainsKey(HMAxis.Rx)?HMAxis.Rx:HMAxis.Z;
        var ry=state.Axes!=null && state.Axes.ContainsKey(HMAxis.Ry)?HMAxis.Ry:HMAxis.Rz;
        stick(d,8,word(axis(rx),false),word(axis(ry),true));
        // An expired synthesized stream carries an absolute held acceleration,
        // without representing it as three fresh sensor measurements.
        if(history==null && !resetHistory)return d;
        static short counts(float v,double scale) => (short)Math.Clamp((int)Math.Round((double)v*scale),short.MinValue,short.MaxValue);
        static void i16(byte[] data,int at,short value){data[at]=(byte)value;data[at+1]=(byte)(value>>8);}
        for(int k=0;k<3;k++) {
            if (history == null) {
                if (k == 2) {
                    i16(d,36,counts(state.AccelGZ,-4096));
                    i16(d,38,counts(state.AccelGX,-4096));
                    i16(d,40,counts(state.AccelGY,4096));
                }
                continue;
            }
            if (history[k] == null) continue;
            var si=history[k].Si;int at=12+k*12;
            i16(d,at+0,counts(si[2]/9.80665f,-4096));
            i16(d,at+2,counts(si[0]/9.80665f,-4096));
            i16(d,at+4,counts(si[1]/9.80665f, 4096));
            i16(d,at+6,counts(si[5]*180f/MathF.PI,-VirtualGyro.Switch));
            i16(d,at+8,counts(si[3]*180f/MathF.PI,-VirtualGyro.Switch));
            i16(d,at+10,counts(si[4]*180f/MathF.PI,VirtualGyro.Switch));
        }
        return d;
    }

    // The custom Switch 2 profile consumes the official 24-byte state block
    // plus a source-clock timestamp. The SDK still owns USB handshake/report selection.
    internal static byte[] BuildSwitch2Data(HMGamepadState state, uint micros)
    {
        var d=new byte[28];
        bool pressed(HMButton b)=>(state.Buttons&b)!=0;
        float axis(HMAxis a,float neutral)=>state.Axes!=null&&state.Axes.TryGetValue(a,out var v)?v:neutral;
        HMButton[] first={HMButton.B,HMButton.A,HMButton.Y,HMButton.X,HMButton.RightBumper,HMButton.RightTriggerClick,HMButton.Start,HMButton.RightStick};
        for(int i=0;i<8;i++)if(pressed(first[i]))d[0]|=(byte)(1<<i);
        if(axis(HMAxis.Ry,0)>=.5f)d[0]|=32;
        ushort hat=state.HatRaw ?? (state.Hat==HMHat.None?(ushort)8:(ushort)((int)state.Hat-1));
        if(hat<8){
            if(hat is 3 or 4 or 5)d[1]|=1;
            if(hat is 1 or 2 or 3)d[1]|=2;
            if(hat is 5 or 6 or 7)d[1]|=4;
            if(hat is 7 or 0 or 1)d[1]|=8;
        }
        if(pressed(HMButton.LeftBumper))d[1]|=16;
        if(pressed(HMButton.LeftTriggerClick)||axis(HMAxis.Z,0)>=.5f)d[1]|=32;
        if(pressed(HMButton.Back))d[1]|=64;
        if(pressed(HMButton.LeftStick))d[1]|=128;
        HMButton[] extra={HMButton.Guide,HMButton.Share,HMButton.RightPaddle,HMButton.LeftPaddle,HMButton.Misc1};
        for(int i=0;i<extra.Length;i++)if(pressed(extra[i]))d[2]|=(byte)(1<<i);
        static void word(byte[] b,int at,int v){b[at]=(byte)v;b[at+1]=(byte)(v>>8);}
        static int stick(float v,bool invert)=>(int)Math.Round((invert?1-Math.Clamp((double)v,0,1):Math.Clamp((double)v,0,1))*4095);
        word(d,4,stick(axis(HMAxis.X,.5f),false));word(d,6,stick(axis(HMAxis.Y,.5f),true));
        word(d,8,stick(axis(HMAxis.Rx,.5f),false));word(d,10,stick(axis(HMAxis.Rz,.5f),true));
        static int sensor(float v,double scale){if(!float.IsFinite(v))throw new ArgumentOutOfRangeException(nameof(v));return (int)Math.Clamp(Math.Round(v*scale),short.MinValue,short.MaxValue);}
        word(d,12,sensor(state.AccelGX,32767.0/8));word(d,14,sensor(state.AccelGZ,-32767.0/8));word(d,16,sensor(state.AccelGY,32767.0/8));
        word(d,18,sensor(state.GyroDpsX,VirtualGyro.Switch2));word(d,20,sensor(state.GyroDpsZ,-VirtualGyro.Switch2));word(d,22,sensor(state.GyroDpsY,VirtualGyro.Switch2));
        for(int i=0;i<4;i++)d[24+i]=(byte)(micros>>(8*i));
        return d;
    }

    private static uint PrepareSwitch2Motion(Session s,ref MatchedState m,ref HMGamepadState state,SensorSample* samples,int count,bool reset)
    {
        long now=Stopwatch.GetTimestamp();
        if(reset)s.Switch2HasSourceTime=false;
        bool matched=m.LastMatchedTime!=0 || (count>0 && samples[0].MatchedInterval>0);
        if(matched){
            // Match the actual represented interval, not a nominal 250 Hz clock.
            PrepareMatchedMotion(s,ref m,samples,count,3,VirtualGyro.Switch2,out _,out _);
            s.Switch2Micros=m.MatchedTicks/3;
            s.Switch2HasSourceTime=false;
            state.AccelGX=(float)(m.MatchedForce.X/9.80665);state.AccelGY=(float)(m.MatchedForce.Y/9.80665);state.AccelGZ=(float)(m.MatchedForce.Z/9.80665);
            state.GyroDpsX=(float)(m.MatchedRate.X*180/Math.PI);state.GyroDpsY=(float)(m.MatchedRate.Y*180/Math.PI);state.GyroDpsZ=(float)(m.MatchedRate.Z*180/Math.PI);
        }else if(count>=6){
            var last=samples[count-1];
            var aggregate=RawTickMotion(samples,count,s.Switch2HasSourceTime,s.Switch2SourceTime,s.Switch2Stream);
            if(s.Switch2HasSourceTime && s.Switch2Stream==Stream(last) && last.TimestampNs>=s.Switch2SourceTime)
                s.Switch2Micros+=(last.TimestampNs-s.Switch2SourceTime)/1000.0;
            else if(s.Switch2Host!=0)s.Switch2Micros+=Stopwatch.GetElapsedTime(s.Switch2Host,now).TotalSeconds*1_000_000;
            s.Switch2Stream=Stream(last);s.Switch2SourceTime=last.TimestampNs;s.Switch2HasSourceTime=true;
            state.AccelGX=aggregate[0]/9.80665f;state.AccelGY=aggregate[1]/9.80665f;state.AccelGZ=aggregate[2]/9.80665f;
            state.GyroDpsX=aggregate[3]*180/MathF.PI;state.GyroDpsY=aggregate[4]*180/MathF.PI;state.GyroDpsZ=aggregate[5]*180/MathF.PI;
        }else if(!s.Switch2HasSourceTime){
            if(s.Switch2Host!=0)s.Switch2Micros+=Stopwatch.GetElapsedTime(s.Switch2Host,now).TotalSeconds*1_000_000;
        }
        s.Switch2Host=now;
        // Keep the shared clock coherent when switching raw / matched / neutral.
        m.MatchedTicks=s.Switch2Micros*3;m.ClockHost=now;
        return unchecked((uint)(ulong)s.Switch2Micros);
    }

    // Report ID is supplied by the driver. Offsets below are on-wire minus
    // one, taken from the official dualsense-edge extendedReport definition.
    private static byte[] BuildDseData(HMGamepadState state, byte sequence, uint sensorTicks)
    {
        var data = new byte[63];
        float axis(HMAxis name, float neutral) =>
            state.Axes != null && state.Axes.TryGetValue(name, out var v) ? v : neutral;
        byte scale(float v) => (byte)Math.Clamp((int)MathF.Round(v * 255), 0, 255);
        data[0] = scale(axis(HMAxis.X, .5f));
        data[1] = scale(axis(HMAxis.Y, .5f));
        data[2] = scale(axis(HMAxis.Z, .5f));
        data[3] = scale(axis(HMAxis.Rz, .5f));
        data[4] = scale(axis(HMAxis.Rx, 0));
        data[5] = scale(axis(HMAxis.Ry, 0));
        data[6] = sequence;
        bool pressed(HMButton button) => (state.Buttons & button) != 0;
        data[7] = (byte)((state.HatRaw ?? 8) & 0x0f);
        if (pressed(HMButton.X)) data[7] |= 0x10;
        if (pressed(HMButton.A)) data[7] |= 0x20;
        if (pressed(HMButton.B)) data[7] |= 0x40;
        if (pressed(HMButton.Y)) data[7] |= 0x80;
        if (pressed(HMButton.LeftBumper)) data[8] |= 0x01;
        if (pressed(HMButton.RightBumper)) data[8] |= 0x02;
        // Match the official profile's TriggerButtons contract, bypassed by
        // SubmitRawReport: Sony triggers expose both an axis and a digital bit.
        // OR with explicit digital contributions so an idle axis cannot release
        // another binding. This is wire representation, not a Core gesture.
        if (pressed(HMButton.LeftTriggerClick) || axis(HMAxis.Rx, 0) > 0) data[8] |= 0x04;
        if (pressed(HMButton.RightTriggerClick) || axis(HMAxis.Ry, 0) > 0) data[8] |= 0x08;
        if (pressed(HMButton.Back)) data[8] |= 0x10;
        if (pressed(HMButton.Start)) data[8] |= 0x20;
        if (pressed(HMButton.LeftStick)) data[8] |= 0x40;
        if (pressed(HMButton.RightStick)) data[8] |= 0x80;
        if (pressed(HMButton.Guide)) data[9] |= 0x01;
        if (pressed(HMButton.Touchpad)) data[9] |= 0x02;
        if (pressed(HMButton.Misc1)) data[9] |= 0x04;
        if (pressed(HMButton.LeftPaddle2)) data[9] |= 0x10;
        if (pressed(HMButton.RightPaddle2)) data[9] |= 0x20;
        if (pressed(HMButton.LeftPaddle)) data[9] |= 0x40;
        if (pressed(HMButton.RightPaddle)) data[9] |= 0x80;
        static void i16(byte[] d, int at, short value) {
            d[at] = (byte)value;
            d[at + 1] = (byte)(value >> 8);
        }
        i16(data, 15, state.GyroPitch);
        i16(data, 17, state.GyroYaw);
        i16(data, 19, state.GyroRoll);
        i16(data, 21, state.AccelX);
        i16(data, 23, state.AccelY);
        i16(data, 25, state.AccelZ);
        for (var n = 0; n < 4; ++n) data[27 + n] = (byte)(sensorTicks >> (n * 8));
        static void finger(byte[] d, int start, bool active, byte id, ushort x, ushort y)
        {
            if (!active) { x = 0; y = 0; }
            d[start] = (byte)((id & 0x7f) | (active ? 0 : 0x80));
            d[start + 1] = (byte)x;
            d[start + 2] = (byte)(((x >> 8) & 0x0f) | ((y & 0x0f) << 4));
            d[start + 3] = (byte)(y >> 4);
        }
        finger(data, 32, state.TouchpadFinger0Active, state.TouchpadFinger0Id,
            state.TouchpadFinger0X, state.TouchpadFinger0Y);
        finger(data, 36, state.TouchpadFinger1Active, state.TouchpadFinger1Id,
            state.TouchpadFinger1X, state.TouchpadFinger1Y);
        return data;
    }

    // Data-only USB DS4 0x01 report. The official profile supplies the
    // descriptor; this target compatibility layer supplies the Sony packet
    // bytes missing from the SDK's legacy SubmitState path.
    private static byte[] BuildDs4Data(HMGamepadState state, byte packet, uint sensorTicks)
    {
        var data = new byte[63];
        float axis(HMAxis name, float neutral) =>
            state.Axes != null && state.Axes.TryGetValue(name, out var v) ? v : neutral;
        byte scale(float v) => (byte)Math.Clamp((int)MathF.Round(v * 255), 0, 255);
        data[0] = scale(axis(HMAxis.X, .5f));
        data[1] = scale(axis(HMAxis.Y, .5f));
        data[2] = scale(axis(HMAxis.Z, .5f));
        data[3] = scale(axis(HMAxis.Rz, .5f));
        data[4] = (byte)((state.HatRaw ?? 8) & 0x0f);
        bool pressed(HMButton button) => (state.Buttons & button) != 0;
        if (pressed(HMButton.X)) data[4] |= 0x10;
        if (pressed(HMButton.A)) data[4] |= 0x20;
        if (pressed(HMButton.B)) data[4] |= 0x40;
        if (pressed(HMButton.Y)) data[4] |= 0x80;
        if (pressed(HMButton.LeftBumper)) data[5] |= 0x01;
        if (pressed(HMButton.RightBumper)) data[5] |= 0x02;
        if (pressed(HMButton.LeftTriggerClick) || axis(HMAxis.Rx, 0) >= .5f) data[5] |= 0x04;
        if (pressed(HMButton.RightTriggerClick) || axis(HMAxis.Ry, 0) >= .5f) data[5] |= 0x08;
        if (pressed(HMButton.Back)) data[5] |= 0x10;
        if (pressed(HMButton.Start)) data[5] |= 0x20;
        if (pressed(HMButton.LeftStick)) data[5] |= 0x40;
        if (pressed(HMButton.RightStick)) data[5] |= 0x80;
        if (pressed(HMButton.Guide)) data[6] |= 0x01;
        if (pressed(HMButton.Touchpad)) data[6] |= 0x02;
        data[7] = scale(axis(HMAxis.Rx, 0));
        data[8] = scale(axis(HMAxis.Ry, 0));
        var stamp = (ushort)(sensorTicks / 16); // SDK 3 MHz ticks / profile divisor 16
        data[9] = (byte)stamp; data[10] = (byte)(stamp >> 8);
        static void i16(byte[] d, int at, short value) {
            d[at] = (byte)value; d[at + 1] = (byte)(value >> 8);
        }
        i16(data, 12, state.GyroPitch); i16(data, 14, state.GyroYaw); i16(data, 16, state.GyroRoll);
        i16(data, 18, state.AccelX); i16(data, 20, state.AccelY); i16(data, 22, state.AccelZ);
        data[32] = 1; // one two-contact packet; neither inactive contact is active
        data[33] = packet;
        static void finger(byte[] d, int at, bool active, byte id, ushort x, ushort y) {
            if (!active) { x = 0; y = 0; }
            d[at] = (byte)((id & 0x7f) | (active ? 0 : 0x80));
            d[at + 1] = (byte)x;
            d[at + 2] = (byte)(((x >> 8) & 15) | ((y & 15) << 4));
            d[at + 3] = (byte)(y >> 4);
        }
        finger(data, 34, state.TouchpadFinger0Active, state.TouchpadFinger0Id,
            state.TouchpadFinger0X, state.TouchpadFinger0Y);
        finger(data, 38, state.TouchpadFinger1Active, state.TouchpadFinger1Id,
            state.TouchpadFinger1X, state.TouchpadFinger1Y);
        return data;
    }

    private static HMGamepadState SetDseSensor(HMGamepadState state, ushort usage, float si)
    {
        if (!float.IsFinite(si)) throw new ArgumentOutOfRangeException(nameof(si));
        // Official Sony calibration is nominally 16 counts/(deg/s), 8192 counts/g.
        static short counts(float value, float scale) => (short)Math.Clamp(
            (int)MathF.Round(value * scale), short.MinValue, short.MaxValue);
        switch (usage) {
            case 0x457: state.GyroPitch = counts(si, 16f * 180f / MathF.PI); break;
            case 0x458: state.GyroYaw = counts(si, 16f * 180f / MathF.PI); break;
            case 0x459: state.GyroRoll = counts(si, 16f * 180f / MathF.PI); break;
            case 0x453: state.AccelX = counts(si, 8192f / 9.80665f); break;
            case 0x454: state.AccelY = counts(si, 8192f / 9.80665f); break;
            case 0x455: state.AccelZ = counts(si, 8192f / 9.80665f); break;
            default: throw new ArgumentOutOfRangeException(nameof(usage));
        }
        return state;
    }

    [DynamicDependency(DynamicallyAccessedMemberTypes.PublicMethods | DynamicallyAccessedMemberTypes.PublicProperties,
        "HIDMaestro.Internal.ProfileDatabase", "HIDMaestro.Core")]
    [DynamicDependency(DynamicallyAccessedMemberTypes.NonPublicConstructors, typeof(HMProfile))]
    private static List<HMProfile> Catalog()
    {
        if (catalog != null) return catalog;
        var t = typeof(HMProfile).Assembly.GetType("HIDMaestro.Internal.ProfileDatabase", true)!;
        var db = t.GetMethod("LoadEmbedded", BindingFlags.Public | BindingFlags.Static)!.Invoke(null, null)!;
        var ctor = typeof(HMProfile).GetConstructors(BindingFlags.NonPublic | BindingFlags.Instance).Single();
        var profiles = ((IEnumerable)t.GetProperty("All")!.GetValue(db)!).Cast<object>()
            .Select(p => (HMProfile)ctor.Invoke(new[] { p })).ToList();
        if (!string.IsNullOrEmpty(catalogDirectory)) {
            var custom = t.GetMethod("Load", BindingFlags.Public | BindingFlags.Static, null, new[] { typeof(string) }, null)!
                .Invoke(null, new object[] { catalogDirectory })!;
            profiles.AddRange(((IEnumerable)t.GetProperty("All")!.GetValue(custom)!).Cast<object>()
                .Select(p => (HMProfile)ctor.Invoke(new[] { p })));
        }
        if (profiles.Select(p => p.Id).Distinct(StringComparer.Ordinal).Count() != profiles.Count)
            throw new InvalidOperationException("duplicate official/custom Profile ID");
        catalog = profiles.OrderBy(p => p.Id, StringComparer.Ordinal).ToList();
        return catalog;
    }
    private static string? Text(byte* p) => p == null ? null : Marshal.PtrToStringUTF8((nint)p);
    private static int Copy(string value, byte* buffer, int capacity)
    {
        var bytes = Encoding.UTF8.GetBytes(value);
        if (buffer == null || capacity <= bytes.Length) return bytes.Length + 1;
        for (int i = 0; i < bytes.Length; i++) buffer[i] = bytes[i];
        buffer[bytes.Length] = 0;
        return bytes.Length;
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_version")]
    public static int Version() => 20009;
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_last_error")]
    public static int LastError(byte* buffer, int capacity)
    {
        lock (Gate) return Copy(lastError, buffer, capacity);
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_motion_status")]
    public static int MotionStatus(int slot,byte* buffer,int capacity)
    {
        lock(Gate) {
            if(!Sessions.TryGetValue(slot,out var session))return -3;
            if(Switch2Composite(session.Profile)) {
                var protocol=session.Controller.DeviceProtocol;
                return Copy($"slot={slot} target=switch2-composite sdk_submits={session.Switch2Submits} nonzero_motion_submits={session.Switch2NonzeroMotion} " +
                    (protocol is null ? "protocol_unavailable=1" :
                    $"reports_on={protocol.GetRegister("reportsOn")} selected_report=0x{protocol.GetRegister("selectedReport"):X2} feature_enabled=0x{protocol.GetRegister("featureEnabled"):X2} sdk_reports_sent={protocol.GetCounter("reportsSent")}"),
                    buffer,capacity);
            }
            if(!SwitchRawCompatible(session.Profile))return Copy("",buffer,capacity);
            bool sourceFollow=session.Profile.Id.EndsWith("-source-follow",StringComparison.Ordinal);
            return Copy($"slot={slot} trios_with_newest_input={session.SwitchFull} trios_with_history_overlap={session.SwitchReused} fully_reused_trios={session.SwitchFullyReused} interpolated_trios=0 partial_motion_reports={session.SwitchPartial} neutral_motion_fallbacks={session.SwitchDegraded} time_basis_host={session.SwitchHostTime} time_basis_device={session.SwitchDeviceTime} time_basis_estimated={session.SwitchEstimatedTime} time_basis_mixed={session.SwitchMixedTime} delivery={(sourceFollow ? "submit" : "clock")}",
                buffer,capacity);
        }
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_catalog_directory")]
    public static int CatalogDirectory(byte* directory)
    {
        lock (Gate) {
            if (Sessions.Count != 0) return -3;
            catalogDirectory = Text(directory);
            catalog = null;
            try { _ = Catalog(); return 0; }
            catch { catalog = null; return -4; }
        }
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_count")]
    public static int Count() { try { lock (Gate) return Catalog().Count; } catch { return -1; } }
    // id|type|deployable|backend|button_count|axis_count|hat|display_name
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_entry")]
    public static int Entry(int index, byte* buffer, int capacity)
    {
        try { lock (Gate) {
            var p = Catalog()[index];
            return Copy($"{p.Id}|{p.Type}|{(p.IsDeployable ? 1 : 0)}|{p.Backend}|{p.ButtonCount}|{p.AxisCount}|{(p.HasHat ? 1 : 0)}|{p.Name.Replace('|', ' ')}", buffer, capacity);
        }} catch { return -1; }
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_descriptor")]
    public static int Descriptor(int index, byte* buffer, int capacity)
    {
        try { lock (Gate) {
            var bytes = Catalog()[index].GetDescriptorBytes();
            if (bytes == null) return -1;
            if (buffer == null || capacity < bytes.Length) return bytes.Length;
            for (int i = 0; i < bytes.Length; ++i) buffer[i] = bytes[i];
            return bytes.Length;
        }} catch { return -1; }
    }
    // Pure SDK Profile capability check, safe before context/device creation.
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_can_control")]
    public static int CanControl(int index, ushort page, ushort usage, int kind)
    {
        try { lock (Gate) {
            var p = Catalog()[index];
            if (!p.IsDeployable) return 0;
            if (p.Type == "mouse") return
                (kind == 1 && page == 9 && usage is >= 1 and <= 32) ||
                (kind == 2 && page == 1 && usage is 0x30 or 0x31 or 0x38) ? 1 : 0;
            if (p.Type == "keyboard") return
                kind == 1 && ((page == 7 && usage is >= 4 and <= 231) || page == 0x0c) ? 1 : 0;
            if (kind is 6 or 7) return SonyRawCompatible(p) &&
                ((page == 0x0d && usage is 0x42 or 0x51) ||
                 (page == 0x01 && usage is 0x30 or 0x31)) ? 1 : 0;
            if (kind == 4 && page == 0x20 &&
                (p.BuildsItsOwnReports || SonyRawCompatible(p)) && p.AsGamepad()?.Imu is { } imu)
                return (usage is >= 0x453 and <= 0x455 ? imu.Accelerometer :
                        usage is >= 0x457 and <= 0x459 ? imu.Gyroscope : false) ? 1 : 0;
            // Kind 5 addresses one descriptor-declared vendor button bit by
            // occurrence. ButtonMap is the SDK's own semantic-to-wire map.
            if (kind == 5 && page == 0xff00 && p.ButtonMap is { } vendorMap) {
                for (int bit = 0; bit < vendorMap.Length && bit < 32; ++bit)
                    if (vendorMap[bit] == p.ButtonCount + usage) return 1;
                return 0;
            }
            if (kind == 1 && page == 9 && usage is >= 1 and <= 32 && usage <= p.ButtonCount) {
                var map = p.ButtonMap;
                if (map == null) return 1;
                for (int bit = 0; bit < 32; bit++)
                    if ((bit < map.Length ? map[bit] : bit) == usage - 1) return 1;
                return 0;
            }
            if (kind == 2) return p.AvailableAxes.Contains((HMAxis)((page << 8) | usage)) ? 1 : 0;
            if (kind == 3 && page == 1 && usage == 0x39) return p.HasHat ? 1 : 0;
            return 0;
        }} catch { return -1; }
    }
    // Explicit authorization is required even for an already installed driver:
    // the official HMContext and CreateController can perform system maintenance.
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_open")]
    public static int Open(int slot, byte* id, byte* customDirectory, int authorizeMaintenance)
    {
        if (authorizeMaintenance != 1 || slot < 0 || slot > 255) return -2;
        lock (Gate) {
            if (Sessions.ContainsKey(slot)) return -3;
            HMContext? context = null;
            try {
                context = new HMContext();
                context.LoadDefaultProfiles();
                var path = Text(customDirectory);
                if (!string.IsNullOrEmpty(path)) context.LoadProfilesFromDirectory(path);
                var profile = context.GetProfile(Text(id) ?? "");
                if (profile == null || !profile.IsDeployable) { context.Dispose(); lastError = "Profile missing or not deployable"; return -4; }
                var controller = context.CreateControllerAt(slot, profile, null,
                    (owner, packet) => ReceiveFeedback(slot, owner, profile, packet),
                    (_, report) => ReceiveDecodedFeedback(slot, profile, report));
                var session = new Session(context, controller, profile);
                var directory = Environment.GetEnvironmentVariable("MAPPER_DSE_SUBMISSION_TRACE_DIRECTORY");
                if (!string.IsNullOrEmpty(directory) && DseRawCompatible(profile)) {
                    var filename = System.IO.Path.Combine(directory, $"virtual-imu-submissions-slot-{slot}.csv");
                    session.DseSubmissionTrace = new(new System.IO.FileStream(filename,
                        System.IO.FileMode.CreateNew, System.IO.FileAccess.Write, System.IO.FileShare.Read));
                    session.DseSubmissionTrace.WriteLine("source_instance,source_sequence,sample_ordinal,packet_sequence,sensor_ticks");
                }
                Sessions.Add(slot, session);
                lastError = ""; return 0;
            } catch (Exception e) { lastError = e.GetType().Name + ": " + e.Message;
                try { context?.Dispose(); } catch {} return -5; }
        }
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_submit")]
    public static int Submit(int slot, Field* fields, int count, SensorSample* samples, int sampleCount, int resetHistory)
    {
        if (count < 0 || count > 4096 || (count != 0 && fields == null) ||
            sampleCount < 0 || sampleCount > 4096 || (sampleCount != 0 && samples == null)) return -2;
        lock (Gate) {
            if (!Sessions.TryGetValue(slot, out var session) || session.Release.Closing) return -3;
            try {
                var p = session.Profile;
                if (p.Type == "mouse") {
                    HMMouseState mouse = default;
                    for (int i = 0; i < count; i++) {
                        var f = fields[i];
                        if (f.Page == 9 && f.Kind == 1 && f.Usage is >= 1 and <= 32) {
                            if (f.Value != 0) mouse.Buttons |= (HMMouseButtons)(1u << (f.Usage - 1));
                        } else if (f.Page == 1 && f.Kind == 2) {
                            if (f.Usage == 0x30) mouse.X = f.Value;
                            else if (f.Usage == 0x31) mouse.Y = f.Value;
                            else if (f.Usage == 0x38) mouse.Wheel = f.Value;
                            else return -6;
                        } else return -6;
                    }
                    session.Controller.SubmitMouse(in mouse); return 0;
                }
                if (p.Type == "keyboard") {
                    var keys = new List<HMKey>();
                    HMKeyModifiers modifiers = 0;
                    var consumer = new List<ushort>();
                    for (int i = 0; i < count; i++) {
                        var f = fields[i]; if (f.Value == 0) continue;
                        if (f.Page == 7 && f.Usage is >= 0xE0 and <= 0xE7) modifiers |= (HMKeyModifiers)(1 << (f.Usage - 0xE0));
                        else if (f.Page == 7 && f.Usage is >= 4 and <= 231) keys.Add((HMKey)(byte)f.Usage);
                        else if (f.Page == 0x0C) consumer.Add(f.Usage);
                        else return -6;
                    }
                    session.Controller.SubmitKeyboard(modifiers, keys.ToArray());
                    session.Controller.SubmitConsumer(consumer.ToArray());
                    return 0;
                }
                HMGamepadState state = default;
                state.Axes = new Dictionary<HMAxis, float>();
                var map = p.ButtonMap;
                int switch2Directions = 0;
                for (int i = 0; i < count; i++) {
                    var f = fields[i];
                    if (f.Kind == 5 && f.Page == 0xff00 && map is { } vendorMap) {
                        int bit = -1;
                        for (int b = 0; b < vendorMap.Length && b < 32; ++b)
                            if (vendorMap[b] == p.ButtonCount + f.Usage) { bit = b; break; }
                        if (bit < 0) return -6;
                        if (f.Value != 0) state.Buttons |= (HMButton)(1u << bit);
                        continue;
                    }
                    if (f.Kind is 6 or 7 && SonyRawCompatible(p)) {
                        var first = f.Kind == 6;
                        if (f.Page == 0x0d && f.Usage == 0x42) {
                            if (first) state.TouchpadFinger0Active = f.Value != 0;
                            else state.TouchpadFinger1Active = f.Value != 0;
                        } else if (f.Page == 0x0d && f.Usage == 0x51) {
                            var id = (byte)Math.Clamp((int)MathF.Round(f.Normalized * 127), 0, 127);
                            if (first) state.TouchpadFinger0Id = id;
                            else state.TouchpadFinger1Id = id;
                        } else if (f.Page == 0x01 && f.Usage == 0x30) {
                            var x = SonyTouchCoordinate(f.Normalized, false, Ds4RawCompatible(p));
                            if (first) state.TouchpadFinger0X = x;
                            else state.TouchpadFinger1X = x;
                        } else if (f.Page == 0x01 && f.Usage == 0x31) {
                            var y = SonyTouchCoordinate(f.Normalized, true, Ds4RawCompatible(p));
                            if (first) state.TouchpadFinger0Y = y;
                            else state.TouchpadFinger1Y = y;
                        } else return -6;
                        continue;
                    }
                    if (f.Kind == 4 && f.Page == 0x20 &&
                        (p.BuildsItsOwnReports || SonyRawCompatible(p)) &&
                        p.AsGamepad()?.Imu is { } imu && float.IsFinite(f.Normalized)) {
                        if (SonyRawCompatible(p)) {
                            state = SetDseSensor(state, f.Usage, f.Normalized);
                            continue;
                        }
                        if (f.Usage is >= 0x453 and <= 0x455 && imu.Accelerometer) {
                            float g = f.Normalized / 9.80665f;
                            if (f.Usage == 0x453) state.AccelGX = g;
                            else if (f.Usage == 0x454) state.AccelGY = g;
                            else state.AccelGZ = g;
                            continue;
                        }
                        if (f.Usage is >= 0x457 and <= 0x459 && imu.Gyroscope) {
                            float dps = f.Normalized * (180f / MathF.PI);
                            if (f.Usage == 0x457) state.GyroDpsX = dps;
                            else if (f.Usage == 0x458) state.GyroDpsY = dps;
                            else state.GyroDpsZ = dps;
                            continue;
                        }
                    }
                    if (f.Kind == 1 && f.Page == 9 && f.Usage is >= 1 and <= 32) {
                        var descriptorIndex = f.Usage - 1;
                        if (Switch2Composite(p)) {
                            if (f.Usage > 21) return -6;
                            ApplySwitch2Field(ref state,ref switch2Directions,f);
                            continue;
                        }
                        int bit = descriptorIndex;
                        if (map != null) {
                            bit = -1;
                            for (int b = 0; b < 32; b++) if ((b < map.Length ? map[b] : b) == descriptorIndex) { bit = b; break; }
                        }
                        if (bit < 0 || descriptorIndex >= p.ButtonCount) return -6;
                        if (f.Value != 0) state.Buttons |= (HMButton)(1u << bit);
                    } else if (f.Kind == 2) {
                        var axis = (HMAxis)((f.Page << 8) | f.Usage);
                        if (!p.AvailableAxes.Contains(axis) || !float.IsFinite(f.Normalized) || f.Normalized < 0 || f.Normalized > 1) return -6;
                        state.Axes[axis] = f.Normalized;
                    } else if (f.Kind == 3 && f.Page == 1 && f.Usage == 0x39 && p.HasHat) {
                        ApplyHat(p, ref state, f.Value);
                    } else return -6;
                }
                if (Switch2Composite(p)) state.Hat = DirectionButtons(switch2Directions);
                var m=session.Motion;
                if(resetHistory!=0)session.SonyHasSourceTime=false;
                if(resetHistory!=0 || (sampleCount>0 && samples[0].MatchedInterval==0 && m.LastMatchedTime!=0))
                    ResetMatched(ref m);
                if (DseRawCompatible(p)) {
                    byte sequence = session.Sequence++;
                    uint ticks = PrepareSonyMotion(session,ref m,ref state,samples,sampleCount,false);
                    session.Controller.SubmitRawReport(BuildDseData(state, sequence, ticks));
                    if (session.DseSubmissionTrace != null && sampleCount >= 6) {
                        // A coalesced delivery includes older transient samples. Only the final
                        // complete six-axis sample can own the submitted absolute sensor state.
                        var last = samples[sampleCount - 1];
                        int axes = 0;
                        for (int i = sampleCount - 6; i < sampleCount; i++) {
                            var item = samples[i];
                            if (item.SourceInstance != last.SourceInstance || item.ReportSequence != last.ReportSequence ||
                                item.Ordinal != last.Ordinal || item.SourceLo != last.SourceLo || item.SourceHi != last.SourceHi ||
                                item.Page != 0x20) break;
                            int axis = item.Usage switch {
                                >= 0x453 and <= 0x455 => item.Usage - 0x453,
                                >= 0x457 and <= 0x459 => 3 + item.Usage - 0x457,
                                _ => -1
                            };
                            if (axis < 0) break;
                            axes |= 1 << axis;
                        }
                        if (axes == 63)
                            session.DseSubmissionTrace.WriteLine($"{last.SourceInstance},{last.ReportSequence},{last.Ordinal},{sequence},{ticks}");
                    }
                }
                else if (Ds4RawCompatible(p)) {
                    uint ticks=PrepareSonyMotion(session,ref m,ref state,samples,sampleCount,true);
                    session.Controller.SubmitRawReport(BuildDs4Data(state,session.Sequence++,ticks));
                }
                else if (SwitchRawCompatible(p)) {
                    if (resetHistory != 0) {
                        session.SwitchHistory.Clear();
                        session.SwitchLastFreshTicks = 0;
                        session.SwitchLastSubmittedMotionTime = 0;
                    }
                    bool matched=m.LastMatchedTime!=0 || (sampleCount>0 && samples[0].MatchedInterval>0);
                    bool fresh=matched ? AddMatchedSwitchMotion(session,ref m,samples,sampleCount)
                                       : AddSwitchSamples(session,samples,sampleCount);
                    // The source-driven controller may submit every ~1 ms while
                    // sensor spacing is ~5 ms. Reuse a recent, genuine trio
                    // across reports; expire it after 20 ms without new input.
                    bool recent=session.SwitchLastFreshTicks!=0 &&
                        Stopwatch.GetElapsedTime(session.SwitchLastFreshTicks).TotalMilliseconds<=20;
                    var selected=SelectSwitchSamples(session.SwitchHistory,recent && (!matched || fresh));
                    if(matched && !fresh && m.LastMatchedTime!=0) {
                        state.AccelGX=(float)(m.MatchedForce.X/9.80665);
                        state.AccelGY=(float)(m.MatchedForce.Y/9.80665);
                        state.AccelGZ=(float)(m.MatchedForce.Z/9.80665);
                    }
                    session.Controller.SubmitRawReport(BuildSwitchData(state,selected,resetHistory != 0 || (matched && !fresh)));
                    if(selected==null)session.SwitchDegraded++;
                    else if(selected[0]==null || selected[1]==null) {
                        session.SwitchPartial++;
                        session.SwitchLastSubmittedMotionTime=selected[2].Time;
                    } else {
                        if(selected[0].Time<=session.SwitchLastSubmittedMotionTime)session.SwitchReused++;
                        if(selected[2].Time<=session.SwitchLastSubmittedMotionTime)session.SwitchFullyReused++;
                        else session.SwitchFull++;
                        session.SwitchLastSubmittedMotionTime=selected[2].Time;
                        if(selected[0].Basis!=selected[1].Basis || selected[1].Basis!=selected[2].Basis)session.SwitchMixedTime++;
                        else if(selected[2].Basis==0)session.SwitchHostTime++;
                        else if(selected[2].Basis==1)session.SwitchDeviceTime++;
                        else session.SwitchEstimatedTime++;
                    }
                } else if(p.Id=="switch2-pro-controller-composite-source-follow") {
                    uint ticks=PrepareSwitch2Motion(session,ref m,ref state,samples,sampleCount,resetHistory!=0);
                    session.Controller.SubmitRawReport(BuildSwitch2Data(state,ticks));
                    session.Switch2Submits++;
                    if(state.GyroDpsX!=0 || state.GyroDpsY!=0 || state.GyroDpsZ!=0)session.Switch2NonzeroMotion++;
                } else {
                    session.Controller.SubmitState(in state);
                    if(Switch2Composite(p)) {
                        session.Switch2Submits++;
                        if(state.AccelGX!=0 || state.AccelGY!=0 || state.AccelGZ!=0 ||
                           state.GyroDpsX!=0 || state.GyroDpsY!=0 || state.GyroDpsZ!=0)
                            session.Switch2NonzeroMotion++;
                    }
                }
                session.Motion=m;
                return 0;
            } catch (Exception e) {
                // A failed SDK write cannot become the basis of another report.
                // Drop assembled Nintendo history; Runtime terminates this delivery.
                session.SwitchHistory.Clear();
                session.SwitchLastFreshTicks=0;
                session.SwitchLastSubmittedMotionTime=0;
                lastError=e.GetType().Name + ": " + e.Message; return -5;
            }
        }
    }
    private static void Neutralize(Session s)
    {
        if (s.Profile.Type == "mouse") { HMMouseState neutral = default; s.Controller.SubmitMouse(in neutral); }
        else if (s.Profile.Type == "keyboard") { s.Controller.SubmitKeyboard(0, Array.Empty<HMKey>()); s.Controller.SubmitConsumer(Array.Empty<ushort>()); }
        else {
            HMGamepadState neutral = default;
            if (DseRawCompatible(s.Profile)) s.Controller.SubmitRawReport(BuildDseData(neutral, s.Sequence++, NeutralTicks(s,ref s.Motion)));
            else if (Ds4RawCompatible(s.Profile)) s.Controller.SubmitRawReport(BuildDs4Data(neutral, s.Sequence++, NeutralTicks(s,ref s.Motion)));
            else if(SwitchRawCompatible(s.Profile)) s.Controller.SubmitRawReport(BuildSwitchData(neutral,null));
            else if(s.Profile.Id=="switch2-pro-controller-composite-source-follow") s.Controller.SubmitRawReport(BuildSwitch2Data(neutral,PrepareSwitch2Motion(s,ref s.Motion,ref neutral,null,0,true)));
            else s.Controller.SubmitState(in neutral);
        }
    }
    [UnmanagedCallersOnly(EntryPoint = "mapper_hm203_close")]
    public static int Close(int slot)
    {
        lock (Gate) {
            if (!Sessions.TryGetValue(slot, out var s)) return -3;
            try {
                s.Release.Close(() => Neutralize(s), () => s.Controller.Dispose(),
                    () => s.Context.Dispose(), () => s.DseSubmissionTrace?.Dispose());
                Sessions.Remove(slot);
                return 0;
            } catch (Exception e) {
                lastError = e.GetType().Name + ": " + e.Message;
                return -5;
            }
        }
    }
}
