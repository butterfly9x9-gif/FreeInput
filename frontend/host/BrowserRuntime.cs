using System.IO;
using System.Security.AccessControl;
using System.Security.Principal;
using Microsoft.Web.WebView2.Core;
namespace Mapper.Frontend;
// Windows deployment belongs to the desktop host, never the mapping Core.
internal static class BrowserRuntime
{
    internal static string? Resolve(string root)
    {
        var bundled = Path.GetFullPath(Path.Combine(root, "runtime", "WebView2"));
        if (!Directory.Exists(bundled)) return null;
        if (new Uri(bundled).IsUnc || new DriveInfo(Path.GetPathRoot(bundled)!).DriveType == DriveType.Network)
            throw new IOException("内置 WebView2 不能从网络目录运行，请完整解压到本机磁盘后启动。");
        if (!File.Exists(Path.Combine(bundled, "msedgewebview2.exe")))
            throw new InvalidDataException("FreeInput 内置 WebView2 不完整，请重新完整解压程序包。");
        // Refuse links before changing ACLs: only the shipped public runtime is in scope.
        foreach (var parent in new[] { root, Path.Combine(root, "runtime"), bundled })
            if ((File.GetAttributes(parent) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("运行环境目录不能是链接，请完整解压到普通本地文件夹。");
        // Inspect directories without descending through reparse points.
        CheckDirectories(new DirectoryInfo(bundled));
        var directory = new DirectoryInfo(bundled);
        var acl = directory.GetAccessControl();
        bool changed = false;
        foreach (var value in new[] { "S-1-15-2-1", "S-1-15-2-2" })
        {
            var sid = new SecurityIdentifier(value);
            var required = FileSystemRights.ReadAndExecute;
            var inherit = InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit;
            bool present = acl.GetAccessRules(true, true, typeof(SecurityIdentifier)).Cast<FileSystemAccessRule>()
                .Any(r => r.IdentityReference.Equals(sid) && r.AccessControlType == AccessControlType.Allow
                    && (r.FileSystemRights & required) == required && (r.InheritanceFlags & inherit) == inherit
                    && r.PropagationFlags == PropagationFlags.None);
            if (present) continue;
            acl.AddAccessRule(new FileSystemAccessRule(sid, required, inherit, PropagationFlags.None, AccessControlType.Allow));
            changed = true;
        }
        if (changed) directory.SetAccessControl(acl);
        CoreWebView2Environment.GetAvailableBrowserVersionString(bundled);
        return bundled;
    }
    static void CheckDirectories(DirectoryInfo directory)
    {
        foreach (var item in directory.EnumerateFileSystemInfos())
        {
            if ((item.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("内置运行环境包含链接，请重新完整解压官方程序包。");
            if (item is DirectoryInfo child) CheckDirectories(child);
        }
    }
}
