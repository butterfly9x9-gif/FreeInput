using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace Mapper.HidMaestro.SdkSubmission;

// A submission-only SDK closure, NOT a controller/session factory. The caller
// must own a 362-byte writable input section and matching event for its instance.
// No index lookup, global mapping cache, mapping creation or device discovery.
public sealed partial class InputFrameWriter
{
    public const int SectionSize = 362;
    private readonly IntPtr view;
    private readonly IntPtr doorbell;
    private readonly Func<IntPtr, bool> signal;
    private uint sequence;
    private bool faulted;

    public InputFrameWriter(IntPtr ownedView, int capacity, IntPtr ownedDoorbell)
        : this(ownedView, capacity, ownedDoorbell, NativeSetEvent) { }

    // Same production writer with an injected OS event edge. Tests never call
    // NativeSetEvent, never open a named section and never create a controller.
    public InputFrameWriter(IntPtr ownedView, int capacity, IntPtr ownedDoorbell,
                            Func<IntPtr, bool> eventSignal)
    {
        if (ownedView == IntPtr.Zero || capacity < SectionSize || ownedDoorbell == IntPtr.Zero)
            throw new ArgumentException("A session-owned input section and doorbell are required.");
        view = ownedView;
        doorbell = ownedDoorbell;
        signal = eventSignal ?? throw new ArgumentNullException(nameof(eventSignal));
        sequence = unchecked((uint)Marshal.ReadInt32(view));
        if ((sequence & 1) != 0)
            throw new ArgumentException("Input section contains an unfinished writer transaction.");
    }

    public void SubmitData(ReadOnlySpan<byte> data)
    {
        if (faulted) throw new InvalidOperationException("SDK submission is fail-stop after a write/signal error.");
        if (data.Length == 0 || data.Length > 256) throw new ArgumentOutOfRangeException(nameof(data));
        // The pinned SDK API consumes byte[]. Conversion belongs here, NOT in
        // portable Output. This partial closure makes no hot-path size claim.
        try { WriteInputFrame(view, doorbell, ref sequence, data.ToArray(), data.Length, null); }
        catch { faulted = true; throw; }
    }

    private bool SetEvent(IntPtr handle)
    {
        if (!signal(handle))
            // Payload may already be committed. Never retry/replay implicitly.
            throw new Win32Exception("HIDMaestro input event signal failed after shared-memory commit.");
        return true;
    }

    [DllImport("kernel32.dll", EntryPoint="SetEvent", SetLastError=true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool NativeSetEvent(IntPtr handle);
}
