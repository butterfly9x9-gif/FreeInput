using System.IO;
using System.Text.Json;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

namespace FreeInput.Updates;

internal sealed record PackageLayout(string Root,string Running,ReleaseId Current,bool Installed)
{
    public string Pointer=>Path.Combine(Root,"versions.ini");
    public string Versions=>Path.Combine(Root,"versions");
    public static string Host(string folder)=>Path.Combine(folder,"FreeInput.Orbit.exe");
    public static string Manifest(string folder)=>Path.Combine(folder,"RELEASE.json");
    public static string Digest(Stream stream)=>Convert.ToHexStringLower(SHA256.HashData(stream));
    public static ReleaseId Identity(JsonElement data)
    {
        if(data.GetProperty("schema").GetInt32()!=1||data.GetProperty("product").GetString()!="FreeInput.Orbit"
            ||data.GetProperty("entry").GetString()!="FreeInput.Orbit.exe")throw new InvalidDataException("未知程序包");
        var version=Version.Parse(data.GetProperty("version").GetString()!);
        int beta=data.TryGetProperty("preview",out var value)?value.GetInt32():0;
        return new(version.Build<0?new Version(version.Major,version.Minor,0):version,beta);
    }
    public static PackageLayout? Inspect(string folder)
    {
        var dir=new DirectoryInfo(Path.TrimEndingDirectorySeparator(folder));
        if(!File.Exists(Manifest(dir.FullName)))return null;
        using var doc=JsonDocument.Parse(File.ReadAllBytes(Manifest(dir.FullName)));
        var id=Identity(doc.RootElement);
        var root=dir.Parent?.Name.Equals("versions",StringComparison.OrdinalIgnoreCase)==true &&
                 dir.Parent.Parent is { } home && File.Exists(Path.Combine(home.FullName,"versions.ini")) ? home : dir;
        bool installed=root!=dir&&!File.Exists(Manifest(root.FullName));
        return new(root.FullName,dir.FullName,id,installed);
    }
    public string ActiveFolder()
    {
        if(!File.Exists(Pointer))return Root;
        var lines=File.ReadAllLines(Pointer);
        string? current=lines.Select(s=>s.Trim()).SingleOrDefault(s=>s.StartsWith("Current=",StringComparison.OrdinalIgnoreCase))?[8..];
        if(current==null||!Regex.IsMatch(current,@"^[A-Za-z0-9][A-Za-z0-9.-]{0,95}\z")||current.Contains("..")||current.EndsWith('.'))
            throw new InvalidDataException("启动版本信息无效");
        var folder=Path.Combine(Versions,current);
        RequireDirectory(Versions);
        RequireDirectory(folder);
        return folder;
    }
    public static void RequireDirectory(string dir)
    {
        if((File.GetAttributes(dir)&(FileAttributes.ReparsePoint|FileAttributes.Directory))!=FileAttributes.Directory)
            throw new IOException("程序目录不能是链接");
    }
    public void CheckActive()
    {
        if(!string.Equals(Running,ActiveFolder(),StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("请从当前版本启动后再更新");
    }
    public static void AtomicWrite(string file,byte[] data)
    {
        var temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            using(var f=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                f.Write(data);
                f.Flush(true);
            }
            File.Move(temp,file,true);
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
}
