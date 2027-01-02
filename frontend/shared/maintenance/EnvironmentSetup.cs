using System.Diagnostics;
using System.IO;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using Microsoft.Win32;

namespace Mapper.Frontend;

// Windows-only environment preparation. Queries never deploy a driver or create
// virtual devices. Persisted paths are validated again before every session.
internal sealed class EnvironmentSetup(string settingsPath,Func<string?,EnvironmentSetup.CliState>? inspectDriver=null) {
    internal const string DownloadUrl="https://github.com/nefarius/HidHide/releases";
    internal const string HelpUrl="https://docs.nefarius.at/projects/HidHide/Simple-Setup-Guide/";
    internal static string JournalPath=>Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Mapper","hidhide-active.txt");
    internal sealed record Item(string state,string detail,string? path=null,string? version=null);
    internal sealed record Report(bool canStartMapping,bool administrator,Item hidHide,OutputEnvironment.Report virtualOutput,Item recovery,bool restartPending,string checkedAt,string[]? inactiveHiddenDevices=null);
    internal sealed record CliState(HashSet<string> Apps,HashSet<string> Hidden,bool Cloak,bool Inverse);
    internal sealed class BusyException():InvalidOperationException("映射会话正在使用 HidHide，请停止会话后检查环境。");
    string? ReadOverride() {
        if(File.Exists(settingsPath)) {
            if(new FileInfo(settingsPath).Length>8192)throw new InvalidDataException("环境设置文件过大，请检查设置文件。");
            using var doc=JsonDocument.Parse(File.ReadAllText(settingsPath));
            if(doc.RootElement.GetProperty("version").GetInt32()!=1)throw new InvalidDataException("不支持的环境设置版本。");
            return doc.RootElement.GetProperty("hidHideCli").GetString();
        }
        return Environment.GetEnvironmentVariable("FREEINPUT_HIDHIDE_CLI");
    }
    internal string? SelectedCli() {
        var explicitPath=ReadOverride();
        if(!string.IsNullOrWhiteSpace(explicitPath))return explicitPath; // no silent fallback
        var roots=new List<string>();
        foreach(var view in new[]{RegistryView.Registry64,RegistryView.Registry32}) {
            using var machine=RegistryKey.OpenBaseKey(RegistryHive.LocalMachine,view);
            using var uninstall=machine.OpenSubKey(@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall");
            if(uninstall==null)continue;
            foreach(var name in uninstall.GetSubKeyNames()) {
                using var product=uninstall.OpenSubKey(name);
                var display=product?.GetValue("DisplayName") as string;
                if(display?.Equals("HidHide",StringComparison.OrdinalIgnoreCase)==true||display?.StartsWith("HidHide ",StringComparison.OrdinalIgnoreCase)==true)
                    if(product?.GetValue("InstallLocation") is string location)roots.Add(location);
            }
        }
        foreach(var variable in new[]{"ProgramW6432","ProgramFiles","ProgramFiles(x86)"})
            if(Environment.GetEnvironmentVariable(variable) is string root)roots.Add(Path.Combine(root,"Nefarius Software Solutions","HidHide"));
        return roots.Where(Path.IsPathFullyQualified).SelectMany(r=>new[]{Path.Combine(r,"x64","HidHideCLI.exe"),Path.Combine(r,"HidHideCLI.exe")}).FirstOrDefault(File.Exists);
    }
    internal static bool IsAdministrator(){using var identity=WindowsIdentity.GetCurrent();return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);}
    static bool DriverRegistered(string path){using var key=Registry.LocalMachine.OpenSubKey(path);return key!=null;}
    static bool RestartPending() {
        using var manager=Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Session Manager");
        using var service=Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\HidHide");
        return service?.GetValue("DeleteFlag") is int flag && flag!=0 ||
            manager?.GetValue("PendingFileRenameOperations") is string[] pending && pending.Any(p=>p.Contains("HidHide",StringComparison.OrdinalIgnoreCase));
    }
    internal static string Run(string exe,IEnumerable<string> args,CancellationToken token,Action<ProcessStartInfo>? configure=null) {
        var info=new ProcessStartInfo(exe){UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true,StandardOutputEncoding=Encoding.UTF8,StandardErrorEncoding=Encoding.UTF8};
        foreach(var arg in args)info.ArgumentList.Add(arg);configure?.Invoke(info);
        using var process=new Process{StartInfo=info};process.Start();
        process.StandardInput.Close(); // HidHide script mode must see immediate EOF.
        using var timeout=CancellationTokenSource.CreateLinkedTokenSource(token);timeout.CancelAfter(TimeSpan.FromSeconds(10));
        var output=process.StandardOutput.ReadToEndAsync(timeout.Token);var error=process.StandardError.ReadToEndAsync(timeout.Token);
        try{process.WaitForExitAsync(timeout.Token).GetAwaiter().GetResult();}
        catch(OperationCanceledException){try{process.Kill(true);}catch(InvalidOperationException){}throw new IOException("环境检测超时。请关闭 HidHide 配置工具后重新检测。");}
        var text=output.GetAwaiter().GetResult();var detail=error.GetAwaiter().GetResult();
        if(text.Length>1024*1024||detail.Length>65536)throw new IOException("环境检测返回内容过大。");
        if(process.ExitCode!=0)throw new IOException("HidHide 查询失败（退出码 "+process.ExitCode+"）。请关闭其配置工具，确认权限并重新检测。");
        return text;
    }
    internal static void ValidateCli(string path,CancellationToken token) {
        if(!Path.IsPathFullyQualified(path)||!Path.GetFileName(path).Equals("HidHideCLI.exe",StringComparison.OrdinalIgnoreCase)||!File.Exists(path))throw new InvalidDataException("请选择已安装的 HidHideCLI.exe；文件名和完整路径必须正确。");
        if(new FileInfo(path).Attributes.HasFlag(FileAttributes.ReparsePoint))throw new InvalidDataException("请选择实际的 HidHideCLI.exe 文件，不接受文件链接。");
        ValidatePublisher(path,token);
        if(!string.Equals(FileVersionInfo.GetVersionInfo(path).OriginalFilename,"HidHideCLI.exe",StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("所选文件不是 HidHide 命令工具。请勿选择改名的安装器或配置界面。");
    }
    internal static void ValidatePublisher(string path,CancellationToken token) {
        // Fixed script + environment parameter: a picked path is never shell code.
        const string script="$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Console]::OutputEncoding=[Text.UTF8Encoding]::new($false); $s=Get-AuthenticodeSignature -LiteralPath $env:FREEINPUT_SIGNATURE_FILE; @{valid=($s.Status -eq 'Valid');publisher=if($s.SignerCertificate){$s.SignerCertificate.GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName,$false)}else{''}}|ConvertTo-Json -Compress";
        var powershell=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System),@"WindowsPowerShell\v1.0\powershell.exe");
        var result=Run(powershell,new[]{"-NoProfile","-NonInteractive","-EncodedCommand",Convert.ToBase64String(Encoding.Unicode.GetBytes(script))},token,p=>{
            p.Environment["FREEINPUT_SIGNATURE_FILE"]=path;
            p.Environment["PSModulePath"]=Path.Combine(Path.GetDirectoryName(powershell)!,"Modules");
        });
        using var signature=JsonDocument.Parse(result);
        if(!signature.RootElement.GetProperty("valid").GetBoolean()||signature.RootElement.GetProperty("publisher").GetString()!="Nefarius Software Solutions e.U.")
            throw new InvalidDataException("HidHide 文件未通过官方发布者签名验证，请从官方发布页重新下载安装。不会运行这个文件。");
    }
    internal CliState Inspect(string path,CancellationToken token,string? application=null) {
        token.ThrowIfCancellationRequested();
        if(inspectDriver!=null)return inspectDriver(application);
        // The legacy desktop client has no runtime DLL. Only it reads CLI text.
        return new(EnvironmentChecks.ReadPaths(Run(path,new[]{"--app-list"},token),"app-reg"),
            EnvironmentChecks.ReadPaths(Run(path,new[]{"--dev-list"},token),"dev-hide"),
            EnvironmentChecks.ReadFlag(Run(path,new[]{"--cloak-state"},token),"cloak"),
            EnvironmentChecks.ReadFlag(Run(path,new[]{"--inv-state"},token),"inv"));
    }
    // Hold the same native-session mutex on a single worker thread throughout
    // inspection/archive. Never release a thread-affine mutex across await.
    internal static T Exclusive<T>(Func<T> action,string mutexName=@"Local\MapperSelectedHidHideSession") {
        using var mutex=new Mutex(false,mutexName);bool owns=false;
        try{try{owns=mutex.WaitOne(0);}catch(AbandonedMutexException){owns=true;}
            if(!owns)throw new BusyException();
            return action();
        }finally{if(owns)mutex.ReleaseMutex();}
    }
    internal Task<Report> Check(CancellationToken token) => Task.Run(()=> {
        var admin=IsAdministrator();var pending=RestartPending();
        var output=OutputEnvironment.Check();
        var recovery=File.Exists(JournalPath)?new Item("pending","上次会话留下恢复记录。先检查设备隐藏状态，恢复到原状态后再核对。",JournalPath):new Item("clear","没有待处理的会话恢复记录。");
        Item hid;string[] inactiveHiddenDevices=[];
        try{hid=Exclusive(()=>{
            var cli=SelectedCli();
            if(cli==null)return new Item("missing","没有找到 HidHide。可打开官方发布页安装，完成后重启 Windows 并重新检测。");
            ValidateCli(cli,token);var state=Inspect(cli,token);
            if(state.Inverse)return new Item("inverse","HidHide 使用了反向应用列表。当前映射流程不支持该模式；请先检查已有软件的配置。",cli);
            if(!state.Cloak)inactiveHiddenDevices=state.Hidden.Order(StringComparer.OrdinalIgnoreCase).ToArray();
            return new Item("ready",inactiveHiddenDevices.Length>0?"HidHide 全局隐藏已关闭，但列表中有原有设备。启动映射时会说明影响并请你确认，再开启隐藏。":"官方签名和驱动查询已通过。设备隐藏只会在你确认启动会话后执行。",cli,FileVersionInfo.GetVersionInfo(cli).FileVersion);
        });}catch(BusyException e){hid=new("busy",e.Message);recovery=new("active","当前会话正在使用设备隐藏；其恢复记录不是异常遗留。请正常停止会话后再检测。");}catch(Exception e) when(e is IOException or InvalidDataException or InvalidOperationException or UnauthorizedAccessException or System.Security.SecurityException or JsonException or System.ComponentModel.Win32Exception or ArgumentException or KeyNotFoundException){hid=new("error",e.Message);}
        return new Report(admin&&hid.state=="ready"&&!pending&&recovery.state=="clear",admin,hid,output,recovery,pending,DateTimeOffset.UtcNow.ToString("O"),inactiveHiddenDevices);
    },token);
    internal Task SetCli(string path,CancellationToken token)=>Task.Run(()=>Exclusive(()=>{
        ValidateCli(path,token);Inspect(path,token); // validate before replacing saved setting
        var json=JsonSerializer.Serialize(new{version=1,hidHideCli=Path.GetFullPath(path)});
        Directory.CreateDirectory(Path.GetDirectoryName(settingsPath)!);
        File.WriteAllText(settingsPath+".tmp",json);File.Move(settingsPath+".tmp",settingsPath,true);return true;
    }),token);
    internal void ResetCli(){if(File.Exists(settingsPath))File.Delete(settingsPath);}
    internal void Configure(ProcessStartInfo info){var path=SelectedCli();if(path!=null)info.Environment["FREEINPUT_HIDHIDE_CLI"]=path;}
    internal Task<string[]> RecoverySteps(CancellationToken token)=>Task.Run(()=>Exclusive(()=>{
        if(!File.Exists(JournalPath))return Array.Empty<string>();
        var record=ReadJournal();
        var cli=SelectedCli()??throw new IOException("请先安装或选择 HidHide。");
        ValidateCli(cli,token);
        var current=Inspect(cli,token,record.App);
        return EnvironmentChecks.Differences(record,current.Apps,current.Hidden,current.Cloak,current.Inverse).Distinct().ToArray();
    }),token);
    static EnvironmentChecks.Recovery ReadJournal(){
        if(new FileInfo(JournalPath).Length>65536)throw new InvalidDataException("恢复记录过大，请人工检查。");
        return EnvironmentChecks.ReadRecovery(File.ReadAllText(JournalPath));
    }
    internal Task<object> ArchiveRestored(CancellationToken token)=>Task.Run<object>(()=>Exclusive(()=>{
        if(!File.Exists(JournalPath))return new{archived=false};
        var record=ReadJournal();
        var cli=SelectedCli()??throw new IOException("未找到 HidHide，无法核对恢复状态。");
        ValidateCli(cli,token);var state=Inspect(cli,token,record.App);
        if(!EnvironmentChecks.IsRestored(record,state.Apps,state.Hidden,state.Cloak,state.Inverse))throw new InvalidOperationException("尚未恢复到记录中的原状态。请在 HidHide 配置工具中核对；FreeInput 不会清空其他软件的设置。恢复记录已保留。");
        var folder=Path.Combine(Path.GetDirectoryName(JournalPath)!,"recovered");Directory.CreateDirectory(folder);
        File.Move(JournalPath,Path.Combine(folder,"hidhide-"+DateTime.UtcNow.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N")+".txt"));
        return new{archived=true};
    }),token);
}
