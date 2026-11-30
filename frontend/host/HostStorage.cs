using System.IO;
using System.Security.Principal;
using System.Security.AccessControl;
namespace Mapper.Frontend;
// Host-only storage policy. Never relocate persistent Profiles or change directory ACLs.
internal static class HostStorage
{
    internal static string AccountKey => WindowsIdentity.GetCurrent().User?.Value ?? Environment.UserName;
    internal static IEnumerable<string> FallbackRoots(string root)
    {
        yield return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "freeinput");
        yield return Path.Combine(Path.GetTempPath(), "freeinput", AccountKey);
        yield return Path.Combine(root, "freeinput-data", AccountKey);
    }
    internal static void VerifyWritable(string path)
    {
        Directory.CreateDirectory(path);
        var probe = Path.Combine(path, ".write-probe-" + Guid.NewGuid().ToString("N"));
        // Create only our own temporary file; verify read/write and remove on close.
        using var file = new FileStream(probe, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
        file.WriteByte(0x5a); file.Flush(true); file.Position=0;
        if (file.ReadByte()!=0x5a) throw new IOException("目录读写验证失败。");
    }
    internal static string SelectWritable(IEnumerable<string> candidates, Action<string,string> report)
    {
        var failures = new List<string>();
        foreach (var path in candidates.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            try { VerifyWritable(path); report(path,"可读写"); return path; }
            catch(Exception e) when(e is IOException or UnauthorizedAccessException or System.Security.SecurityException)
            { var reason=$"0x{e.HResult:X8} {e.Message}; "+DescribeAccess(path); failures.Add(path+": "+reason); report(path,reason); }
        }
        throw new IOException("没有可读写的本地运行目录。请将程序解压到当前账户可写的本机文件夹。\n"+string.Join("\n",failures));
    }
    internal static string BrowserData(string preferred, string root, bool isolated, Action<string,string> report)
    {
        var name=isolated ? "diagnostic-"+Guid.NewGuid().ToString("N") : "WebView2";
        return SelectWritable(new[]{preferred}.Concat(FallbackRoots(root).Select(p=>Path.Combine(p,"Browser",name))),report);
    }
    static string DescribeAccess(string path)
    {
        try {
            var directory=new DirectoryInfo(path);
            while(!directory.Exists && directory.Parent!=null) directory=directory.Parent;
            return $"ACL path={directory.FullName}; "+directory.GetAccessControl().GetSecurityDescriptorSddlForm(AccessControlSections.Access|AccessControlSections.Owner);
        } catch(Exception e) { return "ACL unreadable: "+e.Message; }
    }
    internal static void VerifyProfiles(string path)
    {
        try { VerifyWritable(path); }
        catch(Exception e) when(e is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        { throw new IOException("配置目录不可读写，无法安全保存或启动映射。原 Profile 未移动或删除。\n目录："+path+"\n原因："+e.Message,e); }
    }
}
