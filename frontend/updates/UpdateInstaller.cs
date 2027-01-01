using System.Diagnostics;
using System.IO;

namespace FreeInput.Updates;

internal sealed record PreparedUpdate(Update Release,string FilePath)
{
    public FileStream OpenVerified()
    {
        var stream=new FileStream(FilePath,FileMode.Open,FileAccess.Read,FileShare.Read);
        try{
            if(stream.Length!=Release.File.Size||PackageLayout.Digest(stream)!=Release.File.Sha256)
                throw new InvalidDataException("下载文件校验失败");
            stream.Position=0;
            return stream;
        }catch{stream.Dispose();throw;}
    }
    public void Discard()
    {
        try{
            File.Delete(FilePath);
            var parent=Path.GetDirectoryName(FilePath);
            if(parent!=null&&Guid.TryParseExact(Path.GetFileName(parent),"N",out _))Directory.Delete(parent);
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }
}

// Runs only after the host has drained saves, released outputs and closed
// its running mutex. The WebView never supplies a path or command.
internal static class UpdateInstaller
{
    public static void Probe(string folder)
    {
        var info=new ProcessStartInfo(PackageLayout.Host(folder)){WorkingDirectory=folder,UseShellExecute=false};
        info.ArgumentList.Add("--update-check");
        using var p=Process.Start(info)??throw new IOException("无法验证新版本");
        if(!p.WaitForExit(30000)||p.ExitCode!=0)throw new IOException("新版启动检查未通过");
    }
    public static void InstallWindows(string path,string root)
    {
        var start=new ProcessStartInfo(path){UseShellExecute=true,WorkingDirectory=Path.GetDirectoryName(path)!};
        foreach(string arg in new[]{"/SILENT","/SUPPRESSMSGBOXES","/NORESTART","/SP-","/FIUPDATE=1","/DIR="+root})
            start.ArgumentList.Add(arg);
        using var setup=Process.Start(start)??throw new IOException("安装程序无法启动");
        setup.WaitForExit();
        if(setup.ExitCode!=0)throw new IOException("安装已取消或未完成");
    }
    public static string Apply(PackageLayout layout,PreparedUpdate prepared,Action<string,string> install,Action<string> probe)
    {
        layout.CheckActive();
        var update=prepared.Release;
        if(update.Id.CompareTo(layout.Current)<=0)throw new InvalidDataException("版本过低");
        using var package=prepared.OpenVerified();
        if(layout.Installed)install(prepared.FilePath,layout.Root);
        else PortableInstall.Apply(layout,update,package,probe);
        var folder=layout.ActiveFolder();
        using var manifest=File.OpenRead(PackageLayout.Manifest(folder));
        if(PackageLayout.Digest(manifest)!=update.ReleaseHash)throw new IOException("版本切换失败");
        return folder;
    }
}
