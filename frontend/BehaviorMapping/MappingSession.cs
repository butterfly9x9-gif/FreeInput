using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace FreeInput.BehaviorMapping;

// Borrowed from a single native producer until its next poll.
[StructLayout(LayoutKind.Sequential)]
public readonly struct FrameView {
    public readonly ulong Arrival,Measurement,Segment,Sequence;
    public readonly int Fresh,Basis,Keys,Axes,Hats,Fingers;
    public readonly nint Buttons,Values,Directions,Motion,Points;
}

// Only this boundary knows the wire representation. All rule state and time
// belong to the native session. Neither a caller's document nor a frame is retained.
public sealed class MappingSession : SafeHandleZeroOrMinusOneIsInvalid
{
    const string Lib="freeinput_behavior";
    [StructLayout(LayoutKind.Sequential)]
    struct Event {
        public ulong At,Measurement,Segment;
        public int Port,Flags,Notches,Id0,Id1,Reserved;
        public double X,Y,Gx,Gy,Gz,Ax,Ay,Az,X0,Y0,X1,Y1,MatchedInterval;
    }
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    delegate void Emit(in Event e);
    [DllImport(Lib,CallingConvention=CallingConvention.Cdecl)]
    static extern nint fi_session_create_v1([MarshalAs(UnmanagedType.LPUTF8Str)]string plan,[Out]byte[] error,int size);
    [DllImport(Lib,CallingConvention=CallingConvention.Cdecl)]
    static extern void fi_session_close_v1(nint session);
    [DllImport(Lib,CallingConvention=CallingConvention.Cdecl)]
    static extern ulong fi_session_deadline_v1(MappingSession session);
    [DllImport(Lib,CallingConvention=CallingConvention.Cdecl)]
    static extern int fi_session_delivered_v1(MappingSession session,ulong at);
    public void ConfirmDelivery(ulong at){
        if(fi_session_delivered_v1(this,at)==0)throw new InvalidOperationException("无法确认映射输出");
    }
    [DllImport(Lib,CallingConvention=CallingConvention.Cdecl)]
    static extern int fi_session_step_v1(MappingSession session,ulong now,int flags,ulong measurement,ulong segment,
        int[]? keys,int nk,int[]? axes,int na,int[]? hats,int nh,double[] motion,double[] points,int np,
        int[]? manual,int nm,Emit report,[Out]byte[] error,int size);

    [DllImport(Lib,EntryPoint="fi_session_step_v1",CallingConvention=CallingConvention.Cdecl)]
    static extern int StepBorrowed(MappingSession session,ulong now,int flags,ulong measurement,ulong segment,
        nint keys,int nk,nint axes,int na,nint hats,int nh,nint motion,nint points,int np,
        nint manual,int nm,Emit report,[Out]byte[] error,int size);

    public IReadOnlyList<OutputChange> ProcessFrame(ulong now,in FrameView f){
        events.Clear();
        if(StepBorrowed(this,now,deliveryFlag|1|(f.Fresh!=0?4:0),f.Measurement!=0?f.Measurement:f.Arrival,f.Segment,
            f.Buttons,f.Keys,f.Values,f.Axes,f.Directions,f.Hats,f.Motion,f.Points,f.Fingers,
            0,0,sink,error,error.Length)==0)throw Failure();
        return events;
    }

    readonly OutputAddress[] ports;
    readonly Emit sink;
    readonly List<OutputChange> events=[];
    readonly double[] motion=new double[6];
    double[] points=new double[6];
    readonly byte[] error=new byte[512];
    readonly int channels;

    readonly int deliveryFlag;
    public MappingSession(DigitalPlan plan,string[] order,bool confirmDelivery=false):base(true){
        deliveryFlag=confirmDelivery?8:0;
        if(Marshal.SizeOf<Event>()!=152||Marshal.SizeOf<FrameView>()!=96)throw new PlatformNotSupportedException("映射接口布局不匹配");
        var compiled=SessionPlan.Encode(plan,order);
        ports=compiled.ports;
        channels=plan.Channels.Length;
        sink=Receive;
        SetHandle(fi_session_create_v1(compiled.json,error,error.Length));
        if(IsInvalid)throw Failure();
    }

    InvalidDataException Failure()=>new("映射核心 · "+Encoding.UTF8.GetString(error).TrimEnd('\0'));
    protected override bool ReleaseHandle(){fi_session_close_v1(handle);return true;}
    public ulong DeadlineNs=>fi_session_deadline_v1(this);

    void Receive(in Event e){
        TouchContact[]? touch=null;
        if((e.Flags&4)!=0){
            var a=new TouchContact(0,e.Id0,e.X0,e.Y0);
            var b=new TouchContact(1,e.Id1,e.X1,e.Y1);
            touch=e.Id0>=0?(e.Id1>=0?[a,b]:[a]):e.Id1>=0?[b]:[];
        }
        events.Add(new((long)(e.At/1000),ports[e.Port],(e.Flags&1)!=0,e.Notches,e.X,e.Y,
            (e.Flags&2)!=0?[e.Gx,e.Gy,e.Gz]:null,(e.Flags&2)!=0?[e.Ax,e.Ay,e.Az]:null,
            touch,(e.Flags&8)!=0,e.Measurement,e.Segment,e.MatchedInterval));
    }

    public IReadOnlyList<OutputChange> Step(ulong now,PhysicalFrame? report=null,bool stop=false,int[]? manual=null){
        events.Clear();
        if(manual!=null&&manual.Length!=channels)throw new InvalidDataException("试运行通道数不匹配");
        int count=report?.Touch.Length??0;
        if(report!=null){
            if(report.Angular.Length!=3||report.Gravity.Length!=3||count>256)throw new InvalidDataException("输入帧不完整");
            report.Angular.CopyTo(motion,0);report.Gravity.CopyTo(motion,3);
            if(count*3>points.Length)points=new double[count*3];
            for(int i=0;i<count;i++){
                if(report.Touch[i].Length<3)throw new InvalidDataException("触点数据不完整");
                Array.Copy(report.Touch[i],0,points,i*3,3);
            }
        }
        int flags=deliveryFlag|(report!=null?1:0)|(stop?2:0)|(report?.MotionSample==true?4:0);
        if(fi_session_step_v1(this,now,flags,report?.MeasurementNs is >0?report.MeasurementNs:report?.TimeNs??0,report?.Segment??0,
            report?.Keys,report?.Keys.Length??0,report?.Values,report?.Values.Length??0,report?.Directions,report?.Directions.Length??0,
            motion,points,count,manual,manual?.Length??0,sink,error,error.Length)==0)throw Failure();
        return events;
    }
}
