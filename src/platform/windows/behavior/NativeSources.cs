using System.Runtime.InteropServices;

internal static class NativeSources
{
    const string Library="freeinput_runtime";
    [DllImport(Library)] internal static extern int fi_sources_arm_v1(nint stream,int enabled);
    [DllImport(Library)] internal static extern int fi_sources_poll_v1(nint stream,int waitMs,out FreeInput.BehaviorMapping.FrameView frame);
}
