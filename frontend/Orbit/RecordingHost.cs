using System.Diagnostics;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows.Threading;
using Microsoft.Web.WebView2.Core;

// Recording adapter only. The UI can supply normalized samples; all recognition,
// arbitration, output timing and release events are calculated by portable Core.
internal sealed class RecordingHost
{
    const string Message="freeinput-trace";
    readonly CoreWebView2 web;
    readonly DispatcherTimer wake = new();
    readonly Stopwatch clock = new();
    readonly JsonSerializerOptions json = new(JsonSerializerDefaults.Web);
    IRecording? session;
    int count;
    bool running;
    long version;
    ulong lastTime;
    ulong Now => (ulong)clock.Elapsed.Ticks*100;

    readonly SessionDiagnostics diagnostics;
    long eventCount;
    string[] virtualPads=[];
    internal object Status=>new {running,installed=session!=null,channels=count,eventCount,version,virtualPads};
    internal RecordingHost(CoreWebView2 web,SessionDiagnostics diagnostics)
    {
        this.diagnostics=diagnostics;
        this.web=web;
        wake.Tick+=(_,_)=>{wake.Stop();if(running)Process(null,false);};
        web.WebMessageReceived+=(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)
                || !e.WebMessageAsJson.StartsWith("{\"type\":\""+Message+"\"",StringComparison.Ordinal))return;
            try {
                var request=JsonNode.Parse(e.WebMessageAsJson)!;
                if(session==null || request["version"]?.GetValue<long>()!=version)return;
                switch(request["cmd"]?.ToString()){
                    case "start":
                        Stop();running=true;
                        diagnostics.Log("开始试运行");
                        Process(new int[count],false);
                        break;
                    case "stop": Stop("关闭窗口");break;
                    case "focus-lost" when running: LostFocus("WebView 失焦");break;
                    case "device-lost" when running: Reset("设备断开");break;
                    case "reset" when running: Reset("释放全部");break;
                    case "sample" when running:
                        var values=request["values"]!.Deserialize<int[]>()!;
                        if(values.Length==count && values.All(n=>n is >=-10000 and <=10000))Process(values,false);
                        break;
                }
            }catch(Exception ex){diagnostics.Log("试运行数据无法读取 · "+ex.Message,true);Stop();}
        };
        var window=System.Windows.Application.Current.MainWindow;
        window.Deactivated+=(_,_)=>{if(running)LostFocus("窗口失焦");};
        window.Closed+=(_,_)=>{wake.Stop();running=false;session?.Dispose();session=null;};
        web.NavigationStarting+=(_,_)=>Stop("导航");
    }
    string? source;
    bool manual,deviceFrame;
    ulong? segment;
    void LostFocus(string reason){
        // A synthetic key already released has nothing left to cancel. This
        // exception is limited to the non-injecting recorder, never live I/O.
        if(!deviceFrame&&!manual&&session?.FinishingRelease==true){
            diagnostics.Log($"试运行 · {reason} · 模拟松开计时继续 · v{version} {Now}/{session.DeadlineNs} ns");
            return;
        }
        Reset(reason);
    }
    void Reset(string reason){
        diagnostics.Log($"试运行重置 · {reason} · v{version} 段 {segment} · {Now}/{session?.DeadlineNs} ns");
        Process(null,true);
        deviceFrame=false;
        segment=null;
    }
    internal void Observe(string key,string data){
        if(!running||source!=key)return;
        try{
            if(data==MonitorFrames.Gap){Reset("监看报告积压");return;}
            Process(null,false,JsonNode.Parse(data)!.AsObject());
        }
        catch(Exception e){diagnostics.Log("试运行停止 · "+e.Message,true);Stop();}
    }
    internal long Install(DesktopPlan plan,string? key)
    {
        Stop();
        session?.Dispose();
        session=plan.Recording;
        source=key;
        count=plan.Channels.Length;
        virtualPads=plan.VirtualPads;
        eventCount=0;
        diagnostics.Log(session==null?"已卸载映射计划":$"已载入 {count} 个输入通道，{plan.Targets} 个输出目标");
        if(virtualPads.Length>0)diagnostics.Log("试运行手柄目标 · "+string.Join("、",virtualPads));
        lastTime=0;
        clock.Restart();
        return ++version;
    }
    void Stop(string reason="重新加载")
    {
        wake.Stop();
        if(running){
            Reset(reason);
            diagnostics.Log($"结束试运行 · 本计划累计 {eventCount} 个事件");
        }
        running=false;
    }
    void Process(int[]? values,bool reset,JsonObject? frame=null)
    {
        wake.Stop();
        if(session==null)return;
        if(values!=null||reset)manual=!reset&&values!.Any(v=>v!=0);
        if(frame!=null){
            deviceFrame=true;
            var next=frame["segment"]?.GetValue<ulong>()??segment??0;
            if(segment!=null&&segment!=next)
                diagnostics.Log($"试运行换段 · v{version} 段 {segment} → {next} · {Now}/{session.DeadlineNs} ns");
            segment=next;
        }
        // Undo dispatcher batching delay without rewinding a fired timer.
        var time=Now;
        var age=frame?["ageNs"]?.GetValue<ulong>()??0;
        lastTime=Math.Max(lastTime,time>age?time-age:0);
        var events=session.Step(lastTime,frame,reset,values);
        eventCount+=events.Length;
        if(events.Length>0)
            web.PostWebMessageAsJson(JsonSerializer.Serialize(new {type=Message,version,events},json));
        ulong due=session.DeadlineNs;
        if(due==0)return;
        var now=Now;
        wake.Interval=TimeSpan.FromMilliseconds(due>now ? Math.Max(1,(due-now)/1e6) : 1);
        wake.Start();
    }
}
