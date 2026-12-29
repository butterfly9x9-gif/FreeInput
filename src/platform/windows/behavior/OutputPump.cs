using System.Diagnostics;
using FreeInput.BehaviorMapping;
using FreeInput.Shared;

// Own the lease until the last device has been neutralized and closed.
// No dispatcher, web messages or user preferences on this worker.
internal static class OutputPump
{
    internal static void Run(nint source,DigitalPlan plan,string[] order,bool consent,
        CancellationToken token,Func<bool> paused,Action started){
        token.ThrowIfCancellationRequested();
        using var lease=new OutputLease();
        using var session=new MappingSession(plan,order,confirmDelivery:true);
        using var pads=new VirtualPads();
        using var desktop=new DesktopOutputs(DesktopOutputs.Inject);
        token.ThrowIfCancellationRequested();
        pads.Open(plan.VirtualPads,consent);
        token.ThrowIfCancellationRequested();
        bool ordered=plan.Channels.Any(c=>c.Id=="陀螺仪")||
            plan.Targets.Any(t=>t.Id.EndsWith(" / 陀螺仪"));
        if(NativeSources.fi_sources_arm_v1(source,ordered?2:1)==0)throw new IOException("设备无法启动报告流");
        var clock=Stopwatch.StartNew();
        ulong Now()=>(ulong)clock.Elapsed.Ticks*100+1;
        bool sending=false;
        ulong anchor=0,origin=0,previous=0;
        void Send(IReadOnlyList<OutputChange> events){
            foreach(var e in events){
                if(e.Address.Device!=OutputDevice.Pad)desktop.Apply(e);
                else pads.Apply(e);
            }
            pads.Flush();
            session.ConfirmDelivery(Now());
        }
        try{
            started();
            while(!token.IsCancellationRequested){
                var due=session.DeadlineNs;
                var now=Now();
                int wait=due==0?16:due<=now?0:(int)Math.Min(16,(due-now+999999)/1000000);
                int status=NativeSources.fi_sources_poll_v1(source,wait,out var frame);
                if(status<0)throw new IOException("手柄已断开或输入队列溢出，映射已停止");
                if(token.IsCancellationRequested)break;
                now=Now();
                if(paused()){
                    if(sending)Send(session.Step(now,stop:true));
                    previous=now;anchor=origin=0;
                    sending=false;
                    continue;
                }
                if(status==0&&(due==0||now<due))continue;
                if(status>0&&frame.Keys!=order.Length)
                    throw new InvalidDataException("手柄布局发生变化，请重新完成映射");
                // Preserve report intervals during short bursts. A timer wake
                // must never be followed by a step earlier than that wake.
                if(!ordered&&status>0&&frame.Arrival>0){
                    if(origin==0||frame.Arrival<origin){origin=frame.Arrival;anchor=now;}
                    now=Math.Clamp(anchor+(frame.Arrival-origin),previous,now);
                }
                previous=now;
                sending=true;
                if(status>0)pads.Observe(frame);
                Send(status>0?session.ProcessFrame(now,frame):session.Step(now));
            }
        }finally{
            NativeSources.fi_sources_arm_v1(source,0);
            if(sending)Send(session.Step(Now(),stop:true));
        }
    }
}
