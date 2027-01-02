using System.Runtime.InteropServices;
using FreeInput.Client;
using System.Text.Json;
using System.Windows;
using Microsoft.Web.WebView2.Core;

// DeviceMonitor yields its reader before the native runtime opens the source.
internal sealed class LiveOutput(CoreWebView2 web,SessionDiagnostics diagnostics)
{
    const string Message="freeinput-live";
    sealed record Snapshot(long Version,DesktopPlan Plan,string Key,string Session,Action<bool> ConfirmStart);
    public Func<nint,Task>? YieldReader;
    public Action<string,List<string>>? Frame;
    public Action<string>? Disconnected;
    readonly NativeOutput output=new();
    CalibrationSession? calibration;
    public bool AttachMonitor(nint handle)=>SourceScan.AttachCalibration(handle,calibration??=new());
    Task<bool>? retry;
    const string RetryMessage="输出或手柄可见性尚未恢复，请点击重试释放";
    public bool OwnsSource {get;private set;}
    static readonly JsonSerializerOptions Json=new(JsonSerializerDefaults.Web);
    readonly Window window=Application.Current.MainWindow;
    Snapshot? prepared;
    nint stream;
    string? device;
    CancellationTokenSource? cancel;
    Task? worker;
    bool prompting;
    StartDecision? decision;
    public Func<bool>? Maintaining;
    public bool InUse=>OwnsSource||prompting||cancel!=null;
    volatile bool editing=true;
    public void Attach(){
        window.Activated+=(_,_)=>editing=true;
        window.Deactivated+=(_,_)=>editing=false;
        // Release the editor's start barrier before GuardClose drains saves.
        window.Closing+=(_,_)=>{if(prompting||decision!=null)Invalidate();};
        web.NavigationStarting+=(_,_)=>Invalidate();
        web.ProcessFailed+=(_,_)=>Invalidate();
        web.WebMessageReceived+=async(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)
                ||!e.WebMessageAsJson.Contains(Message,StringComparison.Ordinal))return;
            try{
                using var d=JsonDocument.Parse(e.WebMessageAsJson);
                var r=d.RootElement;
                if(r.ValueKind!=JsonValueKind.Object||!r.TryGetProperty("type",out var type)||type.GetString()!=Message)return;
                if(r.GetProperty("cmd").GetString()=="answer"){
                    if(r.TryGetProperty("version",out var v)&&v.ValueKind==JsonValueKind.Number&&v.TryGetInt64(out var revision)
                        &&r.TryGetProperty("requestId",out var id)&&id.ValueKind==JsonValueKind.String)
                        decision?.Resolve(revision,id.GetString(),window.IsActive&&r.TryGetProperty("accepted",out var ok)&&ok.ValueKind==JsonValueKind.True);
                    return;
                }
                if(r.GetProperty("cmd").GetString()=="calibrate"){
                    if(OwnsSource&&cancel!=null&&editing&&diagnostics.Sensors?.CanCalibrate==true)
                        output.RequestCalibration();
                    else if(!OwnsSource&&stream!=0&&editing&&SourceScan.Recalibrate(stream))return;
                    else SendSensors(diagnostics.Sensors);
                    return;
                }
                if(r.GetProperty("cmd").GetString()=="stop"){
                    await Stop();
                    return;
                }
                if(r.GetProperty("cmd").GetString()=="start"&&cancel==null&&!prompting)await Start(r.GetProperty("version").GetInt64());
            }catch(Exception ex){Status("error",ex.Message);}
        };
    }
    public void Connect(nint handle,string key){stream=handle;device=key;}
    // A plan is only an offer to start this exact version. Preparing, reloading
    // or saving a workspace must never grant output access on its own.
    public bool Prepare(long version,DesktopPlan plan,string key,string session,Action<bool> confirmStart){
        if(OwnsSource||prompting||stream==0||device!=key||plan.Actions==0)return false;
        prepared=new(version,plan,key,session,confirmStart);
        return true;
    }
    internal async Task<(string Session,bool GravityBlocked)?> Retune(DesktopPlan next,string? key){
        var s=prepared;
        if(s==null||s.Key!=key||cancel==null||cancel.IsCancellationRequested||
           next.Document==null||next.Actions==0||s.Plan.HideController!=next.HideController)return null;
        var applied=await output.Retune(next);
        if(applied==null)return null;
        return (s.Session,applied.GravityBlocked);
    }
    void SendSensors(SensorReport? report){
        diagnostics.Sensors=report;
        try{
            if(web.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal))
                web.PostWebMessageAsJson(JsonSerializer.Serialize(new{type="freeinput-sensors",version=prepared?.Version??0,report},Json));
        }catch(Exception e)when(e is InvalidOperationException or COMException){}
    }
    void Status(string state,string text,bool warning=false){
        if(state is "idle" or "error" or "release" or "stopping")SendSensors(null);
        if(OwnsSource&&cancel==null){state="release";text=RetryMessage;}
        if(state is "idle" or "error" or "waiting")diagnostics.VisibilityHeld=false;
        diagnostics.Live=state=="error"?"已停止 · "+text:state=="idle"?"未启动":text;
        try{
            diagnostics.Log("映射 · "+text,state=="error");
            if(web.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal))
                web.PostWebMessageAsJson(JsonSerializer.Serialize(new{type=Message,state,text,warning,version=prepared?.Version??0}));
        }catch(Exception e)when(e is InvalidOperationException or COMException){}
    }
    public void Invalidate(){
        decision?.Cancel();
        if(prepared==null&&cancel==null)return;
        prepared=null;
        if(cancel!=null){
            Status("stopping","正在停止映射");
            cancel.Cancel();
        }else Status("idle","计划已失效，请重新启动映射");
    }
    public async Task Detach(){
        stream=0;device=null;
        Invalidate();
        await Stop();
        calibration?.Dispose();calibration=null;
    }
    internal async Task<bool> Stop(){
        if(prompting)Invalidate();
        cancel?.Cancel();
        if(worker!=null)await worker;
        if(!OwnsSource)return true;
        return await (retry??=RetryRelease());
    }
    async Task<bool> RetryRelease(){
        try{
            if(!await Task.Run(output.Close))return false;
            OwnsSource=false;
            return true;
        }catch(Exception ex){diagnostics.Log(ex.Message,true);return false;}
        finally{
            retry=null;
            Status(OwnsSource?"release":"idle",OwnsSource?RetryMessage:"输出已释放");
        }
    }
    async Task Start(long version){
        if(Maintaining?.Invoke()==true)throw new InvalidOperationException("请等待驱动管理操作完成。");
        if(OwnsSource)throw new InvalidOperationException(RetryMessage);
        var s=prepared;
        if(s==null||s.Key!=device||stream==0||s.Version!=version||!window.IsActive)
            throw new InvalidOperationException("请连接手柄后重新启动映射");
        prompting=true;
        MappingStart start;
        try{
            // Keep the monitor until the owner accepts this exact plan.
            var visibility=s.Plan.HideController?await Task.Run(()=>RuntimeClient.Visibility(s.Key)):null;
            if(prepared!=s||stream==0||device!=s.Key)return;
            if(!window.IsActive)throw new InvalidOperationException("请返回 FreeInput 重新启动映射");
            start=MappingStart.Prepare(s.Plan,visibility);
            if(start.Prompt!=null){
                decision=new(version);
                web.PostWebMessageAsJson(JsonSerializer.Serialize(new {
                    type=Message,state="starting",version,requestId=decision.Id,review=start.Prompt
                },Json));
                bool accepted=await decision.Answer;
                if(prepared!=s||stream==0||device!=s.Key)return;
                if(!accepted||!window.IsActive){prepared=null;Status("idle","已取消启动");return;}
            }
        }finally{decision=null;prompting=false;}
        editing=window.IsActive;
        cancel=new();
        Status("starting","正在启动");
        worker=Run(stream,s,start,cancel.Token);
    }
    // The sensor check runs on the runtime owner. Only this launch may
    // receive its answer, even if a later launch has the same plan revision.
    async Task<bool> ReviewGravity(Snapshot s,string reason,CancellationToken token){
        token.ThrowIfCancellationRequested();
        if(prepared!=s)throw new OperationCanceledException(token);
        decision=new(s.Version);
        try{
            web.PostWebMessageAsJson(JsonSerializer.Serialize(new{
                type=Message,state="starting",version=s.Version,requestId=decision.Id,gravityReview=reason
            },Json));
            return await decision.Answer.WaitAsync(token)&&window.IsActive&&prepared==s;
        }finally{decision=null;}
    }
    async Task Run(nint source,Snapshot s,MappingStart start,CancellationToken token){
        string? error=null;
        try{
            // NativeOutput reports ready only after opening the runtime,
            // checking the plan and verifying the requested visibility.
            // Initial foreground pause is a successful start. Reconnects
            // and subsequent pause/resume transitions are the same session.
            var confirm=s.ConfirmStart;
            void Notify(string state,string text,bool held,bool gravityBlocked){
                string? warning=null;
                if(confirm!=null && state is ("paused" or "active") && !token.IsCancellationRequested){
                    try{confirm(gravityBlocked);}
                    catch(Exception ex){warning=ex.Message;}
                    confirm=null;
                }
                window.Dispatcher.InvokeAsync(()=>{
                    if(token.IsCancellationRequested)return;
                    diagnostics.VisibilityHeld=held;
                    if(state=="waiting")Disconnected?.Invoke(s.Key);
                    if(warning!=null){
                        diagnostics.Log("保存行为记忆失败 · "+warning,true);
                        text+=" · 行为记忆未保存";
                    }
                    Status(state,text,warning!=null||diagnostics.Sensors?.GravityNotice.Length>0);
                });
            }
            void Sensors(SensorReport report)=>window.Dispatcher.InvokeAsync(()=>{
                if(!token.IsCancellationRequested)SendSensors(report);
            });
            void Preview(List<string> data)=>window.Dispatcher.InvokeAsync(()=>{
                if(!token.IsCancellationRequested&&window.IsActive)Frame?.Invoke(s.Key,data);
            });
            OwnsSource=true;
            stream=0;
            var handoff=calibration??throw new InvalidOperationException("手柄校准会话不可用");
            await YieldReader!(source);
            await Task.Factory.StartNew(()=>{
                bool Review(string reason)=>window.Dispatcher.InvokeAsync(()=>ReviewGravity(s,reason,token))
                    .Task.Unwrap().GetAwaiter().GetResult();
                output.Run(s.Plan,s.Key,start.Permissions,handoff,token,()=>editing,Notify,Preview,Sensors,Review);
            },token,TaskCreationOptions.LongRunning,TaskScheduler.Default);
        }catch(OperationCanceledException)when(token.IsCancellationRequested){}
        catch(Exception e){error=e.Message;}
        finally{
            if(error!=null)Disconnected?.Invoke(s.Key);
            OwnsSource=output.Pending;
            bool invalidated=prepared==null;
            prepared=null;
            cancel!.Dispose();cancel=null;
            if(OwnsSource){
                diagnostics.Log(error??RetryMessage,true);
                Status("release",RetryMessage);
            }else if(error!=null)Status("error",error);
            else Status("idle",invalidated?"映射已停止 · 请重新启动映射":"已停止映射");
        }
    }
}
