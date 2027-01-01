using FreeInput.DesktopPreview;

internal static class OrbitMonitor
{
    [STAThread]
    public static int Main(string[] args)
    {
        if(args is ["--update-check"])return UpdateRestart.CheckPackage();
        bool test=args.Contains("--self-test");
        if(!test&&UpdateRestart.Applying())return 1;
        using var updates=test?null:DesktopUpdates.Create();
        if(args.Length==0&&updates?.RedirectPortable()==true)return 0;
        // Same lifetime signal as the installed launcher and the V1 host.
        // The offline diagnostics process has its own isolated profile.
        int result;
        using(var running=test?null:new Mutex(false,@"Global\FreeInput.Desktop.Running")){
            Program.Configure=(web,options)=>BehaviorBridge.ConnectAsync(web,options,updates);
            result=Program.Run(args,minimumClientWidth:1280);
        }
        return updates?.Finish(result)??result;
    }
}
