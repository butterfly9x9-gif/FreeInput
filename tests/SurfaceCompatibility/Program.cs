using System.Text.Json.Nodes;
using FreeInput.Client;

static void Check(bool condition,string label)
{
    if(!condition)throw new InvalidDataException(label);
}

static DesktopPlan Load(bool touch,bool timed=false)
{
    var doc=JsonNode.Parse("""
        {"names":["jump"],"actionIds":["c790e350-d536-4813-8b41-2225abf75966"],
         "profile":0,"history":{},"profiles":[{"profileId":"p1","controller":{"kind":"DSE","ports":["A","触摸板"]},
         "bindings":{"0":{"in":["A"],"out":["键盘 / Space"]}},"params":{}}]}
        """)!;
    if(timed)
        doc["profiles"]![0]!["params"]!["0|in|A"]=JsonNode.Parse("""{"trigger":"松开","releaseMs":350}""");
    if(touch){
        doc["names"]!.AsArray().Add("hold");
        doc["actionIds"]!.AsArray().Add("d73fb230-d54a-417d-8e1c-45acaef02c54");
        var p=doc["profiles"]![0]!;
        p["touchBoard"]=JsonNode.Parse("""{"version":6,"raw":false,"zones":[{"id":"left","x":0,"y":0,"w":50,"h":100}]}""");
        p["bindings"]!["1"]=JsonNode.Parse("""{"in":["触摸板"],"out":["键盘 / T"]}""");
        p["params"]!["1|in|触摸板"]=JsonNode.Parse("""
            {"touchInput":[{"area":{"id":"left","x":0,"y":0,"w":50,"h":100},
             "op":{"id":"hold","type":"contact","trigger":"长按","hold":300}}]}
            """);
        p["touchBoard"]!["zones"]![0]!["input"]=new JsonObject{
            ["type"]="contact",["gestures"]=new JsonObject{
                ["长按"]=p["params"]!["1|in|触摸板"]!["touchInput"]![0]!["op"]!.DeepClone()}};
    }
    var current=MappingClient.Edit(new(){["view"]="editor",["inspect"]=false,
        ["id"]="test",["expected"]=0,["document"]=doc});
    var plan=DesktopPlan.Read(current,new(){["finish"]=true,["inputBoard"]="DSE",["order"]=new JsonArray("A","触摸板")});
    Check(plan.Recording!=null,string.Join(",",plan.Checks));
    Check(plan.Recording is NativeRecording && plan.Inspection!=null,"inconsistent execution owner");
    return plan;
}

static void Ordinary()
{
    var plan=Load(false);
    using var recording=plan.Recording!;
    Check(recording is NativeRecording && plan.Actions==1,"ordinary session");
    var press=JsonNode.Parse("""{"keys":[1],"values":[],"directions":[],"touch":[]}""")!.AsObject();
    Check(recording.Step(1,press,false,null).Single().Down,"primary press");
    Check(!recording.Step(2,null,true,null).Single().Down,"primary release");
}
Ordinary();
foreach(bool interrupted in new[]{false,true}){
    using var recorder=Load(false,true).Recording!;
    Check(recorder.Step(1,null,false,[1]).Length==0,"release should wait for up");
    var first=recorder.Step(70000001,null,false,[0]).Single();
    Check(first.Down && first.AtUs==70000,"release trigger");
    Check(recorder.FinishingRelease,"lost pending release metadata");
    var early=recorder.Step(268100001,null,interrupted,null);
    if(interrupted)Check(early.Length==1&&!early[0].Down,"focus loss must release immediately");
    else Check(early.Length==0,"unexpected early release");
    var end=recorder.Step(420000001,null,false,null);
    if(interrupted)Check(end.Length==0,"timer emitted a duplicate release after reset");
    else Check(end.Length==1&&!end[0].Down&&end[0].AtUs-first.AtUs==350000,"350 ms release");
}
Check(!AppDomain.CurrentDomain.GetAssemblies().Any(a=>a.GetName().Name=="FreeInput.SurfaceCompatibility"),
    "ordinary session loaded the surface executor");
using(var session=Load(false,true).Recording!){
    var frame=JsonNode.Parse("""{"timeNs":900000000000,"segment":6,"keys":[0]}""")!.AsObject();
    session.Step(20000000,frame,false,null);
    session.Step(50000000,null,false,[1]);
    var start=session.Step(70000000,null,false,[0]).Single();
    frame["timeNs"]=900100000000UL;
    Check(session.Step(120000000,frame,false,null).Length==0,"manual key reset physical segment");
    Check(session.Step(450000000,null,false,null).Single().AtUs-start.AtUs==350000,"mixed clock pulse");
}
var mixed=Load(true);
using(var recording=mixed.Recording!){
    Check(mixed.Actions==2,"mixed plan lost an action");
    var frame=JsonNode.Parse("""{"keys":[1,0],"touch":[[0.4,0.2,1]],"timeNs":1}""")!.AsObject();
    Check(recording.Step(1,frame,false,null).Single().Target=="键盘 / Space","mixed button");
    Check(recording.Step(300000001,null,false,null).Single().Target=="键盘 / T","mixed touch");
    var release=recording.Step(300000002,null,true,null);
    Check(release.Length==2 && release.All(e=>!e.Down),"mixed release");
}
Ordinary();
var desktop=JsonNode.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory,"mixed-orbit.json")))!;
var desktopPlan=DesktopPlan.Read(new(){["document"]=desktop},new(){["finish"]=true});
Check(desktopPlan.Actions==7 && desktopPlan.Recording is NativeRecording,"saved mixed profile");
using(var run=desktopPlan.Recording!){
    var input=JsonNode.Parse("""{"keys":[1,0],"values":[18000,0],"timeNs":900000000000,"measurementNs":2000000,"segment":3,"angular":[0,0,0],"touch":[[0.15,0.4,4]]}""")!.AsObject();
    Check(run.Step(0,input,false,null).Any(e=>e.Target=="Xbox / LS"&&e.Down),"physical travel");
    input["keys"]![0]=0;
    input["timeNs"]=900070000000UL;
    input["measurementNs"]=72000000UL;
    input["angular"]=new JsonArray(0,1,11);
    input["touch"]!.AsArray().Add(new JsonArray(.6,.3,7));
    var start=run.Step(70000000,input,false,null);
    Check(start.Any(e=>e.Target=="键盘 / Q"&&e.Down)&&start.Any(e=>e.Target=="鼠标 / 移动"),"independent IMU operations");
    var down=start.Single(e=>e.Target=="键盘 / Space"&&e.Down);
    input["motionSample"]=false;
    input["timeNs"]=900110000000UL;
    input["touch"]![1]![0]=.9;
    var swipe=run.Step(110000000,input,false,null);
    Check(swipe.Any(e=>e.Target=="键盘 / R"&&e.Down)&&!swipe.Any(e=>e.Target=="鼠标 / 移动"),"touch-only sample");
    var hold=run.Step(300000000,null,false,null);
    Check(hold.Any(e=>e.Target=="键盘 / T"&&e.Down),"touch deadline");
    Check(!hold.Any(e=>e.Target=="键盘 / Space"),"unrelated hold interrupted release");
    var up=run.Step(420000000,null,false,null).Single(e=>e.Target=="键盘 / Space"&&!e.Down);
    Check(up.AtUs-down.AtUs==350000,"mixed release clock");
    var stopped=run.Step(450000000,null,true,null);
    Check(stopped.All(e=>!e.Down)&&stopped.Select(e=>e.Target).ToHashSet().SetEquals(
        new[]{"键盘 / T","键盘 / Q","Xbox / LS"}),"mixed release set");
    Check(run.Step(900000000,null,true,null).Length==0,"stop twice");
}
Check(!AppDomain.CurrentDomain.GetAssemblies().Any(a=>a.GetName().Name=="FreeInput.SurfaceCompatibility"),
    "mixed workspace loaded the legacy runtime");
// The monitor uses device-clock segments. A first sample at zero and a
// later clock restart must not terminate an unrelated synthetic key release.
using(var run=DesktopPlan.Read(new(){["document"]=desktop.DeepClone()},new(){["finish"]=true}).Recording!){
    run.Step(0,null,false,new[]{1,0,0,0});
    Check(run.Step(70000000,null,false,new int[4]).Any(e=>e.Target=="键盘 / Space"&&e.Down),"overlay release");
    var f=JsonNode.Parse("""{"timeNs":999000000000,"measurementNs":0,"segment":1,"motionSample":true,"keys":[0],"angular":[0,0,0]}""")!.AsObject();
    foreach(var (time,segment,measurement) in new[]{(90,1,0),(94,1,4),(110,2,0),(114,2,4)}){
        f["segment"]=(ulong)segment;
        f["timeNs"]=999000000000UL+(ulong)time*1000000;
        f["measurementNs"]=(ulong)measurement*1000000;
        Check(!run.Step((ulong)time*1000000,f,false,null).Any(e=>e.Target=="键盘 / Space"),"sensor interrupted release");
    }
    Check(run.Step(420000000,null,false,null).Single(e=>e.Target=="键盘 / Space"&&!e.Down).AtUs==420000,"release complete");
}
for(int fault=0;fault<4;fault++){
    var pending=new SlotRelease();
    var calls=new List<int>();
    bool fail=true;
    void Step(int i){
        calls.Add(i);
        if(i==fault&&fail){fail=false;throw new IOException("expected fault");}
    }
    void Close()=>pending.Close(()=>Step(0),()=>Step(1),()=>Step(2),()=>Step(3));
    try{Close();throw new InvalidDataException("failed close was acknowledged");}
    catch(IOException){Check(pending.Closing,"release ownership");}
    Close();Close();
    Check(calls.SequenceEqual(Enumerable.Range(0,fault+1).Concat(Enumerable.Range(fault,4-fault))),"retry phase");
}
var releaseOwner=new RuntimeRelease();
int attempts=0;
releaseOwner.Own(()=>++attempts==6);
Check(!releaseOwner.TryClose(_=>{})&&attempts==4&&releaseOwner.Pending,"bounded failure retains handle");
try{releaseOwner.Own(()=>true);throw new InvalidDataException("lost release handle");}
catch(InvalidOperationException){}
Check(releaseOwner.TryClose(_=>{})&&!releaseOwner.Pending&&attempts==6,"retry retained handle");
Check(releaseOwner.TryClose(_=>{})&&attempts==6,"duplicate close");
int samples=0;
string Next()=>samples==260?"":(++samples).ToString();
var batch=MonitorFrames.Read(Next);
Check(batch.Count==128&&batch.Concat(MonitorFrames.Read(Next)).Concat(MonitorFrames.Read(Next))
    .SequenceEqual(Enumerable.Range(1,260).Select(n=>n.ToString())),"ordered monitor drain");
OutputChecks.Run();
Console.WriteLine("Native / mixed / native and P6 surface regression passed.");
