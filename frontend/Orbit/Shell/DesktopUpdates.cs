using System.IO;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using FreeInput.Updates;
using Microsoft.Web.WebView2.Core;

internal sealed class DesktopUpdates(PackageLayout layout):IDisposable
{
    const string Topic="freeinput-updates";
    static readonly HttpClient Http=new();
    readonly CancellationTokenSource lifetime=new();
    readonly UpdateService service=new(layout,Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"FreeInput","Updates"),
        new GitHubFeed(Http,UpdateTrust.Embedded()));
    public bool Installing=>service.Installing;
    public void Abort(string text)=>service.AbortInstall(text);
    public bool Committed {get;set;}

    public static DesktopUpdates? Create()
    {
        try{
            var package=PackageLayout.Inspect(AppContext.BaseDirectory);
            return package==null?null:new(package);
        }catch{return null;} // Never install from an unsealed tree.
    }
    public async Task Attach(CoreWebView2 web,Func<bool> blocked)
    {
        var window=Application.Current.MainWindow;
        service.Load();
        await web.AddScriptToExecuteOnDocumentCreatedAsync(
            "if(self===top && location.href.startsWith('https://appassets.local/index.html?'))window.orbitUpdates=true;");
        void Send(){
            try{web.PostWebMessageAsJson(JsonSerializer.Serialize(new{type=Topic,state=service.State}));}
            catch(Exception e) when(e is InvalidOperationException or COMException){}
        }
        service.Changed=Send;
        web.WebMessageReceived+=async(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)||
                e.WebMessageAsJson.Length>160||!e.WebMessageAsJson.Contains(Topic,StringComparison.Ordinal))return;
            try{
                using var request=JsonDocument.Parse(e.WebMessageAsJson);
                var data=request.RootElement;
                if(data.GetProperty("type").GetString()!=Topic)return;
                var action=data.GetProperty("command").GetString();
                if(action=="state")Send();
                else if(action=="install"){
                    if(service.RequestInstall(blocked()||!window.IsEnabled))window.Close();
                }else if(action!=null)await service.Command(action);
            }catch(Exception ex) when(ex is InvalidOperationException or JsonException or KeyNotFoundException){}
        };
        _=Schedule(lifetime.Token);
    }
    async Task Schedule(CancellationToken token)
    {
        try{
            await Task.Delay(TimeSpan.FromSeconds(12),token);
            while(!token.IsCancellationRequested){
                await service.Command("check",true);
                await Task.Delay(TimeSpan.FromHours(8),token);
            }
        }catch(OperationCanceledException){}
    }
    public bool RedirectPortable()=>UpdateRestart.RedirectPortable(layout);
    public int Finish(int result)=>Committed&&result==0&&service.Pending is { } update?
        UpdateRestart.Run(layout,update):result;
    public void Dispose(){lifetime.Cancel();service.Dispose();lifetime.Dispose();}
}
