using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.Json;

namespace FreeInput.Updates;

internal static class PortableInstall
{
    // Only materialise files in the signed inventory. Never copy user files
    // or recursively replace the flat directory from which we are running.
    static string Child(string folder,string relative)
    {
        if(relative.Contains('\\')||relative.Contains(':')||relative.Split('/').Any(x=>
            x.Length==0||x.EndsWith('.')||x.EndsWith(' ')||x.IndexOfAny(Path.GetInvalidFileNameChars())>=0))
            throw new InvalidDataException("非法文件路径");
        return Path.Combine(folder,relative.Replace('/',Path.DirectorySeparatorChar));
    }
    static Dictionary<string,string> Inventory(byte[] bytes,ReleaseId id)
    {
        using var manifest=JsonDocument.Parse(bytes);
        if(PackageLayout.Identity(manifest.RootElement)!=id)throw new InvalidDataException("版本不一致");
        var files=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        foreach(var entry in manifest.RootElement.GetProperty("files").EnumerateArray())
            files.Add(entry.GetProperty("path").GetString()!,UpdateTrust.Hash(entry.GetProperty("sha256").GetString()));
        foreach(var required in new[]{"FreeInput.exe","FreeInput.Orbit.exe","FreeInput.Orbit.dll","Web/index.html","freeinput_mapping.dll","freeinput_runtime.dll"})
            if(!files.ContainsKey(required))throw new InvalidDataException("程序包不完整");
        return files;
    }
    static void Stage(string parent,string folder,byte[] manifest,ReleaseId id,Func<string,Stream> open,Action<string>? probe=null)
    {
        var files=Inventory(manifest,id);
        var staging=Path.Combine(parent,".staging-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(staging);
        try{
            foreach(var (name,hash) in files){
                var dest=Child(staging,name);
                Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
                using var input=open(name);
                using var output=new FileStream(dest,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None);
                input.CopyTo(output);
                output.Position=0;
                if(PackageLayout.Digest(output)!=hash)throw new InvalidDataException("程序文件校验失败");
            }
            File.WriteAllBytes(PackageLayout.Manifest(staging),manifest);
            probe?.Invoke(staging);
            Directory.Move(staging,folder);
        }finally{
            if(Directory.Exists(staging))Directory.Delete(staging,true);
        }
    }
    internal static void Apply(PackageLayout layout,Update update,Stream package,Action<string> probe)
    {
        if(layout.Installed)throw new InvalidOperationException();
        layout.CheckActive();
        using var zip=new ZipArchive(package,ZipArchiveMode.Read,true);
        if(zip.Entries.Count>30000||zip.Entries.Sum(e=>e.Length)>4L*1024*1024*1024)
            throw new InvalidDataException("更新包超出限制");
        var release=zip.GetEntry("RELEASE.json");
        if(release==null||release.Length>8_388_608)throw new InvalidDataException("缺少更新清单");
        byte[] data=new byte[release.Length];
        using(var input=release.Open())input.ReadExactly(data);
        if(PackageLayout.Digest(new MemoryStream(data))!=update.ReleaseHash||zip.Entries.Count!=Inventory(data,update.Id).Count+1)
            throw new InvalidDataException("更新清单与签名不一致");

        Directory.CreateDirectory(layout.Versions);
        PackageLayout.RequireDirectory(layout.Versions);
        string unique=Guid.NewGuid().ToString("N")[..10];
        var name=update.Id.Tag+"-"+unique;
        var next=Path.Combine(layout.Versions,name);
        Stage(layout.Versions,next,data,update.Id,path=>
            (zip.GetEntry(path)??throw new InvalidDataException("缺少程序文件")).Open(),probe);
        var previous=Path.GetFileName(layout.Running);
        if(layout.Root==layout.Running){
            // Make --previous work on the first portable update too.
            previous=layout.Current.Tag+"-"+unique;
            Stage(layout.Versions,Path.Combine(layout.Versions,previous),
                File.ReadAllBytes(PackageLayout.Manifest(layout.Running)),layout.Current,
                path=>File.OpenRead(Child(layout.Running,path)));
        }
        layout.CheckActive();
        PackageLayout.AtomicWrite(layout.Pointer,Encoding.ASCII.GetBytes($"[Versions]\r\nPrevious={previous}\r\nCurrent={name}\r\nPortable=1\r\n"));
    }
}
