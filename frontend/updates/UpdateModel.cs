using System.Security.Cryptography;
using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace FreeInput.Updates;

internal sealed record ReleaseId(Version Version,int Preview=0) : IComparable<ReleaseId>
{
    public string Tag => $"v{Version}" + (Preview==0 ? "" : $"-beta.{Preview}");
    public int CompareTo(ReleaseId? other)
    {
        if(other is null)return 1;
        int order=Version.CompareTo(other.Version);
        if(order!=0||Preview==other.Preview)return order;
        return Preview==0 ? 1 : other.Preview==0 ? -1 : Preview.CompareTo(other.Preview);
    }

    public static ReleaseId? Parse(string? tag)
    {
        if(tag is null || tag.Length>64)return null;
        var m=Regex.Match(tag,@"^v(\d+\.\d+\.\d+)(?:-beta\.([1-9]\d{0,8}))?\z",RegexOptions.CultureInvariant);
        if(!m.Success||!Version.TryParse(m.Groups[1].Value,out var version))return null;
        var id=new ReleaseId(version,m.Groups[2].Success?int.Parse(m.Groups[2].Value):0);
        return id.Tag==tag?id:null;
    }
}

internal sealed record Asset(string Name,long Size,string Sha256);
internal sealed record Update(ReleaseId Id,string Notes,string ReleaseHash,Asset File);

internal sealed class UpdateTrust(byte[] publisher)
{
    public static UpdateTrust Embedded()
    {
        using var stream=typeof(UpdateTrust).Assembly.GetManifestResourceStream("FreeInput.Publisher")!;
        using var reader=new System.IO.StreamReader(stream);
        return new(Convert.FromBase64String(reader.ReadToEnd()));
    }

    internal static string Hash(string? text) =>
        text is { Length:64 } && text.All(char.IsAsciiHexDigit) ? text.ToLowerInvariant() : throw new InvalidDataException("更新摘要无效");

    // The network and WebView cannot supply a key, download URL, destination or executable arguments.
    public Update Verify(byte[] envelope,ReleaseId expected,bool installed)
    {
        using var outer=JsonDocument.Parse(envelope);
        byte[] bytes=outer.RootElement.GetProperty("payload").GetBytesFromBase64();
        using var key=ECDsa.Create();
        key.ImportSubjectPublicKeyInfo(publisher,out _);
        if(!key.VerifyData(bytes,outer.RootElement.GetProperty("signature").GetBytesFromBase64(),HashAlgorithmName.SHA256))
            throw new InvalidDataException("更新签名无效");
        using var document=JsonDocument.Parse(bytes);
        var data=document.RootElement;
        if(data.GetProperty("schema").GetInt32()!=1 || data.GetProperty("product").GetString()!="FreeInput.Orbit.win-x64"
          || data.GetProperty("tag").GetString()!=expected.Tag)throw new InvalidDataException("更新版本不匹配");
        var hash=Hash(data.GetProperty("release").GetString());
        var part=data.GetProperty(installed?"setup":"portable");
        var build=expected.Preview==0?expected.Version.ToString():$"{expected.Version}-preview-{hash[..12]}";
        var name=installed?$"FreeInput-{build}-Setup-x64.exe":$"FreeInput-{expected.Tag}-win-x64.zip";
        var notes=data.GetProperty("notes").GetString()??"";
        var size=part.GetProperty("size").GetInt64();
        if(part.GetProperty("name").GetString()!=name || size is <=0 or >1_073_741_824 || notes.Length>8192)
            throw new InvalidDataException("更新文件信息无效");
        return new(expected,notes,hash,new(name,size,Hash(part.GetProperty("sha256").GetString())));
    }
}
