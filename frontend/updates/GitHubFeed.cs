using System.Net.Http;
using System.IO;
using System.Text.Json;

namespace FreeInput.Updates;

internal interface IUpdateFeed
{
    Task<Update?> Check(ReleaseId current,bool preview,bool installed,CancellationToken stop);
    Task Download(Update update,Stream destination,IProgress<int> progress,CancellationToken stop);
}

internal sealed class GitHubFeed(HttpClient http,UpdateTrust trust) : IUpdateFeed
{
    const string Repository="SHUxBUTTERFLY/FreeInput";
    const string Manifest="FreeInput-update.json";
    static string Url(ReleaseId release,string name)=>$"https://github.com/{Repository}/releases/download/{release.Tag}/{name}";
    async Task Copy(string url,Stream output,long limit,IProgress<int>? progress,CancellationToken token)
    {
        using var req=new HttpRequestMessage(HttpMethod.Get,url);
        req.Headers.UserAgent.ParseAdd("FreeInput-Desktop/1.0");
        using var response=await http.SendAsync(req,HttpCompletionOption.ResponseHeadersRead,token).ConfigureAwait(false);
        response.EnsureSuccessStatusCode();
        if(response.RequestMessage?.RequestUri?.Scheme!="https"||response.Content.Headers.ContentLength>limit)
            throw new InvalidDataException("更新文件超出限制");
        await using var source=await response.Content.ReadAsStreamAsync(token).ConfigureAwait(false);
        var buffer=new byte[81920];
        long total=0;
        int count,last=-1;
        while((count=await source.ReadAsync(buffer,token).ConfigureAwait(false))>0){
            total+=count;
            if(total>limit)throw new InvalidDataException("更新文件过大");
            await output.WriteAsync(buffer.AsMemory(0,count),token).ConfigureAwait(false);
            int value=(int)(total*100/limit);
            if(last!=value){progress?.Report(value);last=value;}
        }
    }
    async Task<byte[]> Read(string url,int limit,CancellationToken stop)
    {
        using var bytes=new MemoryStream();
        await Copy(url,bytes,limit,null,stop).ConfigureAwait(false);
        return bytes.ToArray();
    }
    public async Task<Update?> Check(ReleaseId current,bool preview,bool installed,CancellationToken stop)
    {
        using var timeout=CancellationTokenSource.CreateLinkedTokenSource(stop);
        timeout.CancelAfter(TimeSpan.FromSeconds(25));
        var token=timeout.Token;
        var url=$"https://api.github.com/repos/{Repository}/releases";
        using var result=JsonDocument.Parse(await Read(url+"?per_page=30",4_194_304,token).ConfigureAwait(false));
        var items=result.RootElement.EnumerateArray();
        ReleaseId? best=null;
        foreach(var item in items){
            if(item.GetProperty("draft").GetBoolean())continue;
            var id=ReleaseId.Parse(item.GetProperty("tag_name").GetString());
            if(id==null||(!preview&&id.Preview>0)||item.GetProperty("prerelease").GetBoolean()!=(id.Preview>0)
                ||id.CompareTo(current)<=0||id.CompareTo(best)<=0)continue;
            if(item.GetProperty("assets").EnumerateArray().Any(a=>a.GetProperty("name").GetString()==Manifest))best=id;
        }
        if(best==null)return null;
        var envelope=await Read(Url(best,Manifest),65536,token).ConfigureAwait(false);
        return trust.Verify(envelope,best,installed);
    }
    public async Task Download(Update update,Stream destination,IProgress<int> progress,CancellationToken stop)
    {
        using var timeout=CancellationTokenSource.CreateLinkedTokenSource(stop);
        timeout.CancelAfter(TimeSpan.FromMinutes(30));
        await Copy(Url(update.Id,update.File.Name),destination,update.File.Size,progress,timeout.Token).ConfigureAwait(false);
    }
}
