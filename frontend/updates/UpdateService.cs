using System.IO;
using System.Text.Json;

namespace FreeInput.Updates;

internal sealed record Preferences(bool Automatic=true,bool Preview=false,string? Skipped=null);

// All state belongs to the desktop updater. No workspace revisions, actions,
// device state, UI code or network configuration enter the update protocol.
internal sealed class UpdateService(PackageLayout layout,string cache,IUpdateFeed feed) : IDisposable
{
    readonly CancellationTokenSource lifetime=new();
    readonly string settings=Path.Combine(cache,"preferences.json");
    Preferences prefs=new(Preview:layout.Current.Preview>0);
    Update? offer;
    PreparedUpdate? ready;
    string phase="idle",message="";
    int percent;
    bool disposed;
    CancellationTokenSource? transfer;
    public Action? Changed {get;set;}
    public bool Installing=>phase=="installing";
    public bool Busy=>phase is "checking" or "downloading" or "installing";
    public bool Automatic=>prefs.Automatic;
    public PreparedUpdate? Pending=>Installing?ready:null;
    public object State=>new{
        current=layout.Current.Tag,installed=layout.Installed,automatic=prefs.Automatic,preview=prefs.Preview,
        phase,message,percent,version=offer?.Id.Tag,notes=offer?.Notes,size=offer?.File.Size,
        notify=offer!=null&&offer.Id.Tag!=prefs.Skipped
    };

    public void Load()
    {
        try{
            if(File.Exists(settings))prefs=JsonSerializer.Deserialize<Preferences>(File.ReadAllBytes(settings))??prefs;
            layout.CheckActive();
        }catch(InvalidOperationException e){Set("inactive",e.Message);}
        catch{Set("error","无法读取更新设置，请检查文件权限");}
    }
    void Set(string value,string text="")
    {
        phase=value;
        message=text;
        if(!disposed)Changed?.Invoke();
    }
    void Save(Preferences value)
    {
        Directory.CreateDirectory(cache);
        PackageLayout.AtomicWrite(settings,JsonSerializer.SerializeToUtf8Bytes(value));
        prefs=value;
    }
    void Forget()
    {
        ready?.Discard();
        ready=null;
        offer=null;
        percent=0;
    }
    public async Task Command(string command,bool background=false)
    {
        if(disposed||phase=="inactive")return;
        if(command=="cancel"){transfer?.Cancel();return;}
        if(Busy)return;
        try{
            switch(command){
                case "enable":case "disable":
                    Save(prefs with{Automatic=command=="enable"});
                    Set(phase,message);
                    break;
                case "stable":case "preview":
                    Save(prefs with{Preview=command=="preview",Skipped=null});
                    Forget();
                    Set("idle");
                    if(Automatic)await Check(true);
                    break;
                case "skip" when offer!=null:
                    Save(prefs with{Skipped=offer.Id.Tag});
                    Forget();
                    Set("skipped","已跳过此版本，手动检查可重新获取");
                    break;
                case "check" when ready==null:
                    if(!background||Automatic)await Check(background);
                    break;
                case "download" when offer!=null&&ready==null:
                    await Download(offer);
                    break;
            }
        }catch(Exception e){
            if(disposed)return;
            Set("error",e switch{
                OperationCanceledException=>"连接超时，请稍后重试",
                InvalidDataException=>"更新校验失败，已保留当前版本",
                IOException or UnauthorizedAccessException=>"写入失败，请检查磁盘空间和权限",
                _=>"无法获取更新，请稍后重试"
            });
        }
    }
    async Task Check(bool background)
    {
        layout.CheckActive();
        Set("checking");
        var found=await feed.Check(layout.Current,prefs.Preview,layout.Installed,lifetime.Token);
        if(disposed)return;
        if(found==null||found.Id.CompareTo(layout.Current)<=0||!prefs.Preview&&found.Id.Preview>0){
            Forget();Set("current");return;
        }
        if(background&&found.Id.Tag==prefs.Skipped){Forget();Set("skipped","已跳过此版本");return;}
        if(!background&&prefs.Skipped!=null)Save(prefs with{Skipped=null});
        offer=found;
        Set("available");
    }
    async Task Download(Update update)
    {
        percent=0;
        using var token=CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        transfer=token;
        Set("downloading");
        var item=new PreparedUpdate(update,Path.Combine(cache,Guid.NewGuid().ToString("N"),update.File.Name));
        var progress=new Progress<int>(n=>{
            if(transfer!=token||disposed)return;
            percent=n;Changed?.Invoke();
        });
        try{
            Directory.CreateDirectory(Path.GetDirectoryName(item.FilePath)!);
            await using(var output=new FileStream(item.FilePath,FileMode.CreateNew,FileAccess.Write,FileShare.None,81920,true))
                await feed.Download(update,output,progress,token.Token);
            await Task.Run(()=>{using var verified=item.OpenVerified();},token.Token);
            token.Token.ThrowIfCancellationRequested();
            ready=item;
            percent=100;
            Set("ready");
        }catch(OperationCanceledException) when(token.IsCancellationRequested){Set("available");}
        finally{
            if(ready!=item)item.Discard();
            transfer=null;
        }
    }
    public bool RequestInstall(bool blocked)
    {
        if(Busy||ready==null||disposed)return false;
        if(blocked){AbortInstall("请先停止映射，并等待驱动操作结束");return false;}
        Set("installing");
        return true;
    }
    public void AbortInstall(string reason)=>Set("ready",reason);
    public void Dispose()
    {
        disposed=true;
        lifetime.Cancel();
        if(!Installing)Forget();
        lifetime.Dispose();
    }
}
