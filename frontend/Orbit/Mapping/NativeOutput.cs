using System.Text.Json.Nodes;
using FreeInput.Client;
using Access=FreeInput.Client.RuntimeClient.Permissions;

internal sealed class NativeOutput
{
    readonly RuntimeRelease release=new();
    // The polling thread is the sole caller of RuntimeClient. A pending
    // change must be acknowledged or declined before a save can learn it.
    sealed record Revision(DesktopPlan Plan,TaskCompletionSource<SensorReport?> Reply);
    Revision? revision;
    readonly object gate=new();
    bool ready;
    internal Task<SensorReport?> Retune(DesktopPlan next){
        lock(gate){
            if(!ready||revision!=null)return Task.FromResult<SensorReport?>(null);
            revision=new(next,new(TaskCreationOptions.RunContinuationsAsynchronously));
            return revision.Reply.Task;
        }
    }
    void Complete(SensorReport? status,bool closing=false){
        lock(gate){
            ready=!closing;
            revision?.Reply.TrySetResult(status);
            revision=null;
        }
    }
    int calibrationRequest;
    internal void RequestCalibration()=>Interlocked.Exchange(ref calibrationRequest,1);
    internal bool Pending=>release.Pending;
    internal bool Close()=>release.TryClose(Thread.Sleep);
    static string Problem(JsonObject status){
        string message=status["detail"]?.ToString()??"";
        if(message.Contains("ACCEL_UNVERIFIED"))return "加速度计尚未通过检查，请重新启动映射并缓慢倾斜手柄，或改用简单模式。";
        if(message.Contains("ACCEL_UNUSABLE"))return "加速度计异常，四元数已停用。推荐使用简单模式，或重新启动映射并确认风险。";
        if(message.Contains("HidHide",StringComparison.OrdinalIgnoreCase)){
            if(message.Contains("EXISTING_DEVICES"))return "HidHide 隐藏列表已变化，请核查后重试";
            if(message.Contains("journal"))return "HidHide 恢复记录未清理或无法写入，请检查诊断";
            if(message.Contains("interface"))return "HidHide 无法核实所选手柄，请重新连接后再试";
            return "HidHide 操作失败，请检查权限和隐藏设置 · "+message;
        }
        return status["reason"]+" · "+message;
    }
    internal void Run(DesktopPlan plan,string key,Access flags,CalibrationSession calibration,CancellationToken token,
        Func<bool> editing,Action<string,string,bool,bool> notify,Action<List<string>> frame,Action<SensorReport> sensors,
        Func<string,bool> reviewGravity)
    {
        token.ThrowIfCancellationRequested();
        if(Pending)throw new InvalidOperationException("请先重试释放输出");
        var session=new RuntimeClient(plan.Document!,key);
        release.Own(session.Close);
        try{
            if(!session.AttachCalibration(calibration))
                throw new InvalidOperationException("输入设备仍在使用校准会话");
            var prepared=session.Status();
            // Re-enumeration must not silently add a different target after consent.
            if(!JsonNode.DeepEquals(prepared["plan"],plan.Inspection))
                throw new InvalidOperationException("输入设备或计划已变化，请重新启动映射");
            token.ThrowIfCancellationRequested();
            Interlocked.Exchange(ref calibrationRequest,0);
            if(prepared["gravity"]?.ToString()=="checking")
                notify("starting","正在检查加速度计，请缓慢倾斜手柄",false,false);
            if(!session.Start(flags|Access.ReviewGravity))throw new InvalidOperationException(Problem(session.Status()));
            var initial=session.Status();
            if(initial["state"]?.ToString()=="review"){
                token.ThrowIfCancellationRequested();
                bool allow=reviewGravity(initial["gravity"]!.ToString());
                token.ThrowIfCancellationRequested();
                if(!session.ResolveGravity(allow))throw new InvalidOperationException(Problem(session.Status()));
            }
            bool paused=true;
            SensorReport? previous=null;
            string state="";
            long next=0;
            while(!token.IsCancellationRequested){
                Revision? change;
                lock(gate)change=revision;
                bool calibrate=Interlocked.Exchange(ref calibrationRequest,0)!=0;
                bool value=change!=null||calibrate||editing();
                if(value!=paused){
                    if(!session.Pause(value))throw new InvalidOperationException(Problem(session.Status()));
                    paused=value;
                    next=0;
                }
                if(change!=null){
                    if(!session.Retune(change.Plan.Document!)){
                        Complete(null,true);
                        return;
                    }
                    var current=session.Status();
                    if(current["state"]?.ToString()!="paused"||
                       !JsonNode.DeepEquals(current["plan"],change.Plan.Inspection)||
                       flags.HasFlag(Access.Hide)&&current["visibilityHeld"]?.GetValue<bool>()!=true)
                        throw new InvalidOperationException("调参期间设备或运行方案发生变化，请重新启动映射");
                    Complete(SensorReport.Read(current));
                    next=0;
                }
                if(calibrate){
                    session.Recalibrate();
                    previous=null;
                    next=0;
                }
                if(Environment.TickCount64>=next){
                    var status=session.Status();
                    var current=status["state"]!.ToString();
                    if(current is not ("paused" or "active" or "waiting"))
                        throw new InvalidOperationException(Problem(status));
                    var report=SensorReport.Read(status);
                    bool gravityChanged=report.GravityNotice!=previous?.GravityNotice;
                    if(report!=previous){sensors(report);previous=report;}
                    bool held=status["visibilityHeld"]?.GetValue<bool>()==true;
                    if(current!="waiting"&&flags.HasFlag(Access.Hide)&&!held)
                        throw new InvalidOperationException("HidHide 未确认隐藏，映射已停止");
                    if(state!=current||gravityChanged){
                        state=current;
                        var visibility=MappingStart.VisibilityLabel(status);
                        var text=state switch{
                            "waiting"=>"输入断开 · 等待原设备",
                            "paused"=>visibility+" · 切出 FreeInput 后生效",
                            _=>"映射运行中 · "+visibility
                        };
                        if(report.GravityNotice.Length!=0&&state!="waiting")text=report.GravityNotice+" · "+text;
                        notify(state,text,held,report.GravityBlocked);
                        lock(gate)ready=state!="waiting";
                    }
                    next=Environment.TickCount64+250;
                }
                var data=MonitorFrames.Read(session.Frame);
                if(paused&&data.Count!=0)frame(data);
                token.WaitHandle.WaitOne(8);
            }
        }finally{
            Complete(null,true);
            if(!Close())throw new InvalidOperationException("输出释放未完成 · "+Problem(session.Status()));
        }
    }
}
