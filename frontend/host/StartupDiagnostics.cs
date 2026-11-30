using System.IO;
using System.Runtime.InteropServices;
using System.Security.Principal;
namespace Mapper.Frontend;
internal sealed class StartupDiagnostics
{
    internal string Stage { get; private set; } = "启动宿主";
    readonly string name=$"startup-{DateTime.Now:yyyyMMdd-HHmmss}-{Environment.ProcessId}.log";
    readonly List<string> history=new();
    string? path;
    readonly string[] roots;
    internal StartupDiagnostics(IEnumerable<string>? locations=null) => roots=(locations ?? HostStorage.FallbackRoots(AppContext.BaseDirectory)).ToArray();
    internal void Mark(string stage, string? detail = null)
    {
        Stage = stage;
        Append($"{DateTimeOffset.Now:O} [{stage}] {detail}");
    }
    void Append(string text)
    {
        history.Add(text);
        if(path!=null) try { File.AppendAllText(path,text+Environment.NewLine); return; } catch { path=null; }
        foreach(var folder in roots.Select(p=>Path.Combine(p,"Diagnostics")))
        {
            try {
                Directory.CreateDirectory(folder);
                var candidate=Path.Combine(folder,name);
                File.WriteAllLines(candidate,history);path=candidate;return;
            } catch(Exception e) { history.Add($"日志位置不可写：{folder}; 0x{e.HResult:X8} {e.Message}"); }
        }
    }
    internal string Failure(Exception error)
    {
        Append(error.ToString());
        return $"启动阶段：{Stage}\n错误：0x{error.HResult:X8}\n{error.Message}\n\n" +
            (path!=null ? $"诊断记录：{path}" : "所有备用日志位置均无法写入，请将此窗口截图反馈。");
    }
    internal void Begin(string root, string data)
    {
        using var identity=WindowsIdentity.GetCurrent();
        var admin=new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);
        Mark("检查运行环境",$"OS={RuntimeInformation.OSDescription}; arch={RuntimeInformation.ProcessArchitecture}; app={root}; userData={data}; account={identity.Name}; SID={identity.User}; elevated={admin}; LocalAppData={Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData)}; RoamingAppData={Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData)}; TEMP={Path.GetTempPath()}");
    }
}
