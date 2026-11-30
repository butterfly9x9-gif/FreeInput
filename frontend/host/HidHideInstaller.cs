using System.IO;
using System.Net.Http;
using System.Security.Cryptography;
namespace Mapper.Frontend;

// Audited release, not an unverified "latest" executable. Updates require a
// reviewed hash change. Downloads never install or restart Windows automatically.
internal static class HidHideInstaller {
    internal const string Version="1.5.230.0";
    internal const string Url="https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe";
    internal const string Sha256="F4BBBCB82E6258641B887C74BC81C4C5F66E4AA811808DFC304347687B7605F6";
    internal static string InstallerPath=>Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"freeinput","Installers","HidHide_1.5.230_x64.exe");
    internal static void Verify(string path,CancellationToken token) {
        using(var stream=File.OpenRead(path))
            if(stream.Length!=8078016||Convert.ToHexString(SHA256.HashData(stream))!=Sha256)throw new InvalidDataException("HidHide 安装器校验失败，请重新下载。");
        EnvironmentSetup.ValidatePublisher(path,token);
    }
    internal static async Task<object> Download(CancellationToken token) {
        var destination=InstallerPath;
        if(File.Exists(destination)) {
            try{await Task.Run(()=>Verify(destination,token),token);return new{path=destination,version=Version,sha256=Sha256};}
            catch(InvalidDataException){} // replace an invalid cache only after validation
        }
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        var temporary=destination+"."+Guid.NewGuid().ToString("N")+".partial";
        try{
            using var client=new HttpClient{Timeout=TimeSpan.FromSeconds(45)};
            client.DefaultRequestHeaders.UserAgent.ParseAdd("FreeInput/0.3");
            using var response=await client.GetAsync(Url,HttpCompletionOption.ResponseHeadersRead,token);response.EnsureSuccessStatusCode();
            if(response.Content.Headers.ContentLength is long length && length!=8078016)throw new InvalidDataException("安装器下载大小与已审核版本不符。");
            await using(var source=await response.Content.ReadAsStreamAsync(token))
            await using(var output=new FileStream(temporary,FileMode.CreateNew,FileAccess.Write,FileShare.None,65536,true)) {
                var buffer=new byte[65536];long total=0;int read;
                while((read=await source.ReadAsync(buffer,token))>0) {
                    total+=read;if(total>8078016)throw new InvalidDataException("安装器下载内容超出预期大小。");
                    await output.WriteAsync(buffer.AsMemory(0,read),token);
                }
            }
            await Task.Run(()=>Verify(temporary,token),token);
            File.Move(temporary,destination,true);
            return new{path=destination,version=Version,sha256=Sha256};
        }finally{if(File.Exists(temporary))File.Delete(temporary);}
    }
}
