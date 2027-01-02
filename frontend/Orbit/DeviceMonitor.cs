using FreeInput.Client;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Interop;
using Microsoft.Web.WebView2.Core;

internal sealed class DeviceMonitor(CoreWebView2 web,SessionDiagnostics diagnostics)
{
    readonly Window window=Application.Current.MainWindow;
    internal LiveOutput Live {get;}=new(web,diagnostics);
    internal Action<string,string>? Frame;
    bool closed,started,refresh=true,paused;
    string? requested;
    long generation;
    Task? worker;
    public async Task Stop(){
        closed=true;
        if(worker!=null)await worker;
    }
    public static async Task<DeviceMonitor> Attach(CoreWebView2 web,SessionDiagnostics diagnostics)
    {
        var host=new DeviceMonitor(web,diagnostics);
        await web.AddScriptToExecuteOnDocumentCreatedAsync(
            "if(self===top && location.href.startsWith('https://appassets.local/index.html?'))window.orbitSources=true;");
        host.Listen();
        return host;
    }
    void Listen()
    {
        window.Closed+=(_,_)=>closed=true;
        window.Deactivated+=(_,_)=>{paused=true;Send(new {type="orbit-pad",paused=true});};
        window.Activated+=(_,_)=>paused=false;
        HwndSource.FromHwnd(new WindowInteropHelper(window).Handle)?.AddHook(
            (nint hwnd,int msg,nint w,nint l,ref bool handled)=>{if(msg==0x219)refresh=true;return 0;});
        web.WebMessageReceived+=(_,e)=>{
            if(closed||!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)||
                !e.WebMessageAsJson.Contains("orbit-sources",StringComparison.Ordinal))return;
            using var doc=JsonDocument.Parse(e.WebMessageAsJson);
            var r=doc.RootElement;
            if(r.ValueKind!=JsonValueKind.Object||!r.TryGetProperty("type",out var t)||t.ToString()!="orbit-sources")return;
            requested=r.TryGetProperty("key",out var k)?k.ToString():null;
            refresh=true;
            generation++;
            if(!started&&!closed){started=true;worker=Run();}
        };
    }
    void Send(object data)
    {
        if(!closed&&web.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal))
            web.PostWebMessageAsJson(JsonSerializer.Serialize(data));
    }
    async Task Run()
    {
        SourceScan? scan=null;
        Task<SourceScan>? scanning=null;
        nint stream=0;
        string? key=null,status=null,last=null;
        long epoch=-1,nextScan=0;
        var retry=new SourceRecovery();
        bool temporary=false;
        void Publish(string state,bool changed=false){
            if(!changed&&state==status)return;
            if(status!=state)diagnostics.Log("输入 · "+state);
            status=state;
            Send(new {type="orbit-list",items=scan?.Items,key,state});
        }
        async Task Close(){
            await Live.Detach();
            var old=stream;
            stream=0;last=null;
            if(old!=0)await Task.Run(()=>SourceScan.Close(old));
        }
        Live.YieldReader=async handle=>{
            if(stream==0||stream!=handle)throw new InvalidOperationException("输入设备已变化");
            stream=0;last=null;
            await Task.Run(()=>SourceScan.Close(handle));
            refresh=true;
        };
        // The runtime has the sole reader during a mapping, so it must also
        // invalidate the monitor. Only new reports can restore connectivity.
        Live.Disconnected=id=>{
            if(closed||epoch!=generation||key!=id)return;
            last=null;
            Publish("连接中断 · 等待重连");
        };
        Live.Frame=(id,data)=>{
            if(closed||epoch!=generation||key!=id||paused)return;
            if(data.Any(sample=>sample!=MonitorFrames.Gap))Publish("已连接");
            PublishFrames(id,data);
        };
        void PublishFrames(string device,List<string> batch){
            if(batch.Count==0)return;
            foreach(var data in batch)Frame?.Invoke(device,data);
            if(web.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal))
                web.PostWebMessageAsJson("{\"type\":\"orbit-batch\",\"key\":"+JsonSerializer.Serialize(device)+
                    ",\"frames\":["+string.Join(",",batch)+"]}");
        }
        void Failed(){
            retry.Failed(Environment.TickCount64,temporary);
            refresh=true;
            Publish(temporary?"请重新选择手柄":retry.Failures>3?"重连失败 · 请手动重连":"连接中断 · 等待重连");
        }
        try {
            while(!closed){
                long now=Environment.TickCount64;
                if(epoch!=generation){
                    epoch=generation;
                    await Close();
                    if(closed||epoch!=generation)continue;
                    key=requested;retry=new SourceRecovery();
                    Publish("正在查找手柄",true);
                }
                if(Live.OwnsSource){await Task.Delay(32);continue;}
                if(scanning==null&&(refresh||now>=nextScan)){
                    refresh=false;
                    scanning=Task.Run(()=>new SourceScan());
                }
                if(scanning?.IsCompleted==true){
                    var done=scanning;
                    scanning=null;
                    nextScan=now+(stream==0?1600:15000);
                    if(done.IsFaulted){
                        diagnostics.Log("设备枚举失败 · "+done.Exception!.GetBaseException().Message,true);
                        if(stream==0)Publish("手柄查找失败 · 请重试");
                    }else{
                        var fresh=done.Result;
                        bool changed=scan==null||!JsonNode.DeepEquals(scan.Items,fresh.Items);
                        scan?.Dispose();scan=fresh;
                        if(key==null&&scan.Ids.Length==1&&scan.Items[0]!["temporary"]!.GetValue<bool>()==false)key=scan.Ids[0];
                        if(key==null||!scan.Ids.Contains(key)){
                            if(stream!=0){await Close();retry.Lost(temporary);}
                            if(epoch!=generation)continue;
                            Publish(key!=null?"手柄已断开 · 等待原设备":scan.Ids.Length==0?"未连接手柄":"请选择手柄",changed);
                        }else if(changed)Publish(status??"正在连接",true);
                    }
                }
                if(stream==0&&scanning==null&&!refresh&&key!=null&&retry.Ready(now)&&
                   scan!=null&&Array.IndexOf(scan.Ids,key) is int index&&index>=0){
                    temporary=scan.Items[index]!["temporary"]!.GetValue<bool>();
                    Publish(retry.Failures==0?"正在连接":$"正在重连 {retry.Failures} / 3");
                    stream=await Task.Run(()=>scan.Open(key));
                    if(closed||epoch!=generation)continue;
                    if(stream==0)Failed();
                    else if(!Live.AttachMonitor(stream)){
                        await Close();
                        Failed();
                    }else Publish("等待首帧");
                }
                if(closed||epoch!=generation)continue;
                if(stream!=0){
                    try{
                        var batch=MonitorFrames.Read(()=>SourceScan.Preview(stream));
                        if(batch.Count!=0){
                            Publish("已连接");
                            Live.Connect(stream,key!);
                        }
                        retry.Observe(now,batch.Count!=0);
                        if(!paused&&window.IsActive){
                            if(batch.Count==0&&last!=null)batch.Add(last);
                            PublishFrames(key!,batch);
                            last=null;
                        }else if(batch.Count!=0)last=batch[^1];
                    }catch(System.IO.EndOfStreamException){
                        await Close();
                        if(epoch==generation)Failed();
                    }
                }
                await Task.Delay(stream==0?80:8);
            }
        }catch(Exception ex){
            if(!closed){diagnostics.Log("设备监看失败 · "+ex.Message,true);Publish("监看失败 · 请重连");}
        }finally{
            await Close();scan?.Dispose();
            if(scanning!=null)try{(await scanning).Dispose();}catch(Exception){}
            started=false;
        }
    }
}
