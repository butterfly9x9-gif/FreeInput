using FreeInput.DesktopPreview;

internal static class OrbitMonitor
{
    [STAThread]
    public static int Main(string[] args)
    {
        // Same lifetime signal as the installed launcher and the V1 host.
        // The offline diagnostics process has its own isolated profile.
        using var running=args.Contains("--self-test")?null:new Mutex(false,@"Global\FreeInput.Desktop.Running");
        Program.Configure=BehaviorBridge.ConnectAsync;
        return Program.Run(args,minimumClientWidth:1280);
    }
}
