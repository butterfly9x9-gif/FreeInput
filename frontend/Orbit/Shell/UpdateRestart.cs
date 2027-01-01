using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using FreeInput.Updates;

internal static class UpdateRestart
{
    const string Signal="FREEINPUT_UPDATE_READY";
    const string LockName=@"Global\FreeInput.Orbit.ApplyingUpdate";

    // Never open a workspace, enumerate controllers or start mapping during a probe.
    public static int CheckPackage()
    {
        try{
            var home=AppContext.BaseDirectory;
            if(PackageLayout.Inspect(home)==null||!File.Exists(Path.Combine(home,"Web","index.html")))return 1;
            foreach(string file in new[]{"freeinput_mapping.dll","freeinput_runtime.dll"}){
                var module=NativeLibrary.Load(Path.Combine(home,file));
                NativeLibrary.Free(module);
            }
            _=UpdateTrust.Embedded();
            return 0;
        }catch{return 1;}
    }
    static Process Start(string folder,string? signal=null)
    {
        var info=new ProcessStartInfo(PackageLayout.Host(folder)){WorkingDirectory=folder,UseShellExecute=false};
        if(signal!=null)info.Environment[Signal]=signal;
        return Process.Start(info)??throw new IOException("无法重新打开程序");
    }
    public static bool RedirectPortable(PackageLayout layout)
    {
        if(layout.Root!=layout.Running||!File.Exists(layout.Pointer))return false;
        try{
            var active=layout.ActiveFolder();
            using var next=Start(active);
            return true;
        }catch{return false;}
    }
    public static void NotifyReady()
    {
        var name=Environment.GetEnvironmentVariable(Signal);
        Environment.SetEnvironmentVariable(Signal,null);
        if(!Guid.TryParseExact(name,"N",out _))return;
        try{using var ready=EventWaitHandle.OpenExisting(name);ready.Set();}catch(WaitHandleCannotBeOpenedException){}
    }
    public static bool Applying()
    {
        if(!Mutex.TryOpenExisting(LockName,out var gate))return false;
        gate.Dispose();
        return true;
    }
    public static int Run(PackageLayout layout,PreparedUpdate update)
    {
        string? activated=null;
        VersionSwitch? change=null;
        try{
            using(var gate=new Mutex(false,LockName,out bool created)){
                if(!created)throw new IOException("另一份程序正在更新");
                if(Mutex.TryOpenExisting(@"Global\FreeInput.Desktop.Running",out var running)){
                    running.Dispose();
                    throw new IOException("请先关闭其他 FreeInput 窗口");
                }
                layout.CheckActive();
                change=new(layout,update.Release);
                activated=UpdateInstaller.Apply(layout,update,UpdateInstaller.InstallWindows,UpdateInstaller.Probe);
            }
            var signal=Guid.NewGuid().ToString("N");
            using var ready=new EventWaitHandle(false,EventResetMode.ManualReset,signal);
            using var next=Start(activated,signal);
            for(int i=0;i<300;i++){
                if(ready.WaitOne(150))return 0;
                if(next.HasExited&&!ready.WaitOne(0))throw new IOException("新版启动失败");
            }
            // A slow interactive startup may be waiting on Windows. Never kill it.
            return 0;
        }catch(Exception ex){
            bool restored=change?.Restore()??true;
            MessageBox.Show(ex.Message+"\n"+(restored?"已保留原版本。":"请从上一版本入口启动，或运行安装包修复。"),
                "FreeInput · 更新未完成",MessageBoxButton.OK,MessageBoxImage.Warning);
            try{if(restored||layout.Installed){using var previous=Start(layout.Running);}}catch{}
            return 1;
        }finally{update.Discard();}
    }
}
