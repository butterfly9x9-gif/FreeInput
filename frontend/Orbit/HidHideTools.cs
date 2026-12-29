using System.Diagnostics;
using System.IO;
using Mapper.Frontend;

internal static class HidHideTools
{
    internal static async Task<string> Install(EnvironmentSetup setup){
        var current=setup.SelectedCli();
        if(current!=null&&File.Exists(current)&&Version.TryParse(FileVersionInfo.GetVersionInfo(current).FileVersion,out var version)
            &&version>Version.Parse(HidHideInstaller.Version))throw new InvalidOperationException("检测到较新版本，请使用对应的官方安装器修复。");
        await HidHideInstaller.Download(default);
        await Task.Run(()=>HidHideInstaller.Verify(HidHideInstaller.InstallerPath,default));
        using var lease=new FreeInput.Shared.OutputLease();
        using var installer=Process.Start(new ProcessStartInfo(HidHideInstaller.InstallerPath){UseShellExecute=true})
            ??throw new IOException("无法打开官方安装窗口。");
        await installer.WaitForExitAsync();
        return installer.ExitCode switch{
            0=>"安装器已退出，请核对检测结果。",
            3010=>"请重启 Windows 后重新检测。",
            _=>"安装器退出码 "+installer.ExitCode+"，请检查安装结果。"
        };
    }
    internal static async Task<string> OpenClient(EnvironmentSetup setup){
        var cli=setup.SelectedCli()??throw new IOException("请先选择 HidHide 命令行工具。");
        var client=Path.Combine(Path.GetDirectoryName(cli)!,"HidHideClient.exe");
        await Task.Run(()=>{
            EnvironmentSetup.ValidatePublisher(client,default);
            if(!string.Equals(FileVersionInfo.GetVersionInfo(client).OriginalFilename,"HidHideClient.exe",StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("无法验证 HidHide 配置工具。");
        });
        Process.Start(new ProcessStartInfo(client){UseShellExecute=true})?.Dispose();
        return "按恢复提示核对设置，关闭配置工具后重新检测。";
    }
}
