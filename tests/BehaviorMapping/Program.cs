using System.Text.Json.Nodes;
using FreeInput.BehaviorMapping;

void Check(bool condition, string label)
{
    if (!condition) throw new Exception(label);
}

if(args is ["--compare-orbit",var library]){
    CompareOrbit.Run(library);
    return;
}
if(args is ["--compare-workspace",var editor]){
    CompareWorkspace.Run(editor);
    return;
}
CompatibilityTests.Run();
Request[] cascade = [
    new(0, ["Left"]), new(1, ["Left","E"]), new(2, ["Left","E","Q"]), new(3, ["E","Q","R"])
];
var recovery=new SourceRecovery();
recovery.Failed(0,false);
Check(!recovery.Ready(999)&&recovery.Ready(1000),"first retry");
recovery.Observe(30000,false);
Check(recovery.Failures==1,"waiting is not healthy");
recovery.Failed(30000,false);
Check(!recovery.Ready(31999)&&recovery.Ready(32000),"second retry");
recovery.Failed(32000,false);
Check(!recovery.Ready(35999)&&recovery.Ready(36000),"third retry");
recovery.Failed(36000,false);
Check(!recovery.Ready(999999),"stop after three retries");
recovery=new SourceRecovery();
recovery.Failed(0,false);
recovery.Observe(5000,true);
recovery.Observe(15000,false);
Check(recovery.Failures==0,"stable session clears retry budget");
recovery.Lost(true);
Check(!recovery.Ready(20000),"slot reuse needs explicit selection");
IEnumerable<Request[]> Orders(Request[] list)
{
    if (list.Length == 0) yield return [];
    foreach (var first in list)
        foreach (var tail in Orders(list.Where(x => x != first).ToArray())) yield return [first, ..tail];
}
foreach (var order in Orders(cascade))
{
    var assignments = Resolver.Solve(order, []).OrderBy(x => x.Index).Select(x => x.Selected);
    Check(assignments.SequenceEqual(["Left","E","Q","R"]), "cascade");
}
Check(Resolver.Solve([new(0,["X"]),new(1,["X"])],[]).All(d => d.Selected==null),"singleton tie");
Check(Resolver.Solve([new(0,["X"]),new(1,["X","Y"]),new(2,["X","Y"])],[])
    .Count(d => d.Selected!=null)==1, "scarcity never picks a winner");
Check(Resolver.Solve([new(0,["X","Y"]),new(1,["X","Y"]),new(2,["Y","Z"])],[])
    .Single(d => d.Index==2).Selected=="Z", "forced edge without singleton");

// Compare the resolver against independent exhaustive enumeration for every
// four-row graph with 2..4 choices per row, with and without a reservation.
string[] keys = ["A","B","C","D"];
var choices = Enumerable.Range(0,16).Select(mask => keys.Where((_,i) => (mask & (1<<i))!=0).ToArray())
    .Where(a => a.Length>=2).ToArray();
int cases = 0;
foreach (var a in choices)
foreach (var b in choices)
foreach (var c in choices)
foreach (var d in choices)
foreach (bool reserve in new[]{false,true})
{
    Request[] rows=[new(0,a),new(1,b),new(2,c),new(3,d)];
    int best = -1;
    string?[] forced = new string?[4], pick = new string?[4];
    void Enumerate(int i,int count)
    {
        if (i==4)
        {
            if(count>best){best=count;pick.CopyTo(forced,0);}
            else if(count==best)for(int j=0;j<4;j++)if(pick[j]!=forced[j])forced[j]=null;
            return;
        }
        pick[i]=null;
        Enumerate(i+1,count);
        foreach(var key in rows[i].Options)
        {
            if ((reserve && key=="A") || Array.IndexOf(pick,key,0,i)>=0) continue;
            pick[i]=key;
            Enumerate(i+1,count+1);
        }
    }
    Enumerate(0,0);
    var actual=Resolver.Solve(rows,reserve?["A"]:[]).OrderBy(x=>x.Index).Select(x=>x.Selected);
    Check(actual.SequenceEqual(forced),"non-unique edge selected");
    cases++;
}
Console.WriteLine($"PASS: {cases} exhaustive graphs, 24 orderings, ties and fallback");

var switchLayout=JsonNode.Parse("""{"names":["a","b","c"],"profile":0,"history":{"1":{"in":["LT"],"out":["键盘 / W"],"settings":{"1|in|LT":{"trigger":"长按","hold":400}}}},"profiles":[{"controller":{"kind":"Switch","ports":["LT"]},"bindings":{"0":{"out":["键盘 / Q"],"in":["LT"]},"1":{"out":["键盘 / W"],"in":[]}},"params":{"0|in|LT":{"trigger":"按下"}}}]}""")!.AsObject();
Check(Workspace.Reconcile(switchLayout).Count==0&&
    DigitalCompiler.Compile(switchLayout).Plan!.Inputs.Any(i=>i.Gesture==Gesture.Hold),
    "digital triggers keep separate gestures");
var boardChoice=switchLayout.DeepClone().AsObject();
Workspace.Active(boardChoice)["controller"]!.AsObject().Remove("kind");
Check(Workspace.Reconcile(boardChoice,"Switch2").Count==0,"active device controls pairing");
var sensorless=JsonNode.Parse("""
    {"names":["视角"],"profile":0,"history":{},"profiles":[{"controller":{"kind":"Xbox","ports":["LS"]},
    "bindings":{"0":{"in":["LS"],"out":["DSE / 陀螺仪"]}},"params":{}}]}
    """)!.AsObject();
Workspace.Reconcile(sensorless);
Check(DigitalCompiler.Compile(sensorless).Reasons.Single().Contains("穿透"),"missing raw sensor");
Workspace.Active(sensorless)["params"]!["0|out|DSE / 陀螺仪"]=JsonNode.Parse("""{"analogOutput":{"imuMode":"match"}}""");
Check(DigitalCompiler.Compile(sensorless).Plan!=null,"matched output needs no physical IMU");
foreach(var (id,settings) in new[]{
    ("触摸板","""{"touchInput":[{"area":{},"op":{"type":"swipe","ways":"free"}}]}"""),
    ("陀螺仪","""{"motion":{"mode":"姿态","gestures":{"0":{"threshold":10}}}}""")})
{
    var check=JsonNode.Parse("""
    {"names":["手势","保留"],"profile":0,"history":{},"profiles":[{"bindings":{
        "0":{"in":[],"out":[]},"1":{"in":["A"],"out":["键盘 / E"]}},"params":{}}]}
    """)!.AsObject();
    var profile=Workspace.Active(check);
    var row=profile["bindings"]!["0"]!;
    row["in"]=new JsonArray(id);
    profile["params"]!["0|in|"+id]=JsonNode.Parse(settings);
    Workspace.Reconcile(check);
    foreach(string target in new[]{"DSE / 陀螺仪","DSE / LS","鼠标 / 移动","键盘 / 方向组:W,D,S,A","DS4 / 触摸板"}){
        if(target=="DS4 / 触摸板")profile["params"]!["0|out|DS4 / 触摸板"]=JsonNode.Parse("""{"touchOutput":{"mode":"raw"}}""");
        row["out"]=new JsonArray("键盘 / F",target);
        var result=DigitalCompiler.Compile(check,"DSE");
        Check(result.Reasons.Single().Contains("按键")&&result.Plan!.Targets.Single().Id=="键盘 / E",
            "atomic rejection "+id+target);
    }
    profile["params"]!["0|out|DS4 / 触摸板"]=JsonNode.Parse("""{"touchOutput":{"mode":"click"}}""");
    row["out"]=new JsonArray("键盘 / Q","鼠标 / 左键","Xbox / A","DS4 / 触摸板");
    Check(DigitalCompiler.Compile(check,"DSE").Reasons.Count==0,"button destinations "+id);
    check["history"]!["0"]=JsonNode.Parse("""{"in":[],"out":["DSE / LS","键盘 / F"],"settings":{}}""");
    row["out"]=new JsonArray();
    Workspace.Reconcile(check);
    Check(row["out"]![0]!.ToString()=="键盘 / F","filtered output history "+id);
    row["in"]=new JsonArray();
    row["out"]=new JsonArray("DSE / LS");
    check["history"]!["0"]!["in"]=new JsonArray(id,"B");
    check["history"]!["0"]!["settings"]!["0|in|"+id]=JsonNode.Parse(settings);
    Workspace.Reconcile(check);
    Check(row["in"]![0]!.ToString()=="B","filtered input history "+id);
}
Console.WriteLine("PASS: gesture compatibility, atomic rejection and two-way candidate filtering");
var sameBand=JsonNode.Parse("""{"names":["a","b","c"],"profile":0,"history":{"1":{"in":["LS X"],"out":["键盘 / W"],"settings":{"1|in|LS X":{"axisBand":[20,100]}}}},"profiles":[{"controller":{"kind":"DSE","ports":["LS X"]},"bindings":{"0":{"out":["键盘 / Q"],"in":["LS X"]},"1":{"out":["键盘 / W"],"in":[]}},"params":{"0|in|LS X":{"threshold":20}}}]}""")!.AsObject();
Check(Workspace.Reconcile(sameBand).Single().Kind=="conflict","threshold and explicit band share a resource");
var directionGroup=JsonNode.Parse("""{"names":["a","b","c"],"profile":0,"history":{"1":{"in":["A"],"out":["键盘 / W"]}},"profiles":[{"bindings":{"0":{"in":["LS"],"out":["键盘 / 方向组:W,D,S,A"]},"1":{"in":["A"],"out":[]}},"params":{}}]}""")!.AsObject();
Check(Workspace.Reconcile(directionGroup).Count==1,"do not silently claim a grouped key");
var competition=JsonNode.Parse("""
    {"names":["移动","交互"],"profile":0,"history":{"0":{"in":[],"out":["键盘 / 方向组:W,D,S,A"]},"1":{"in":[],"out":["键盘 / W"]}},
    "profiles":[{"bindings":{"0":{"in":["LS"],"out":[]},"1":{"in":["A"],"out":[]}},"params":{}}]}
    """)!.AsObject();
Check(Workspace.Reconcile(competition).Count==2,"group and single key wait for confirmation");
Workspace.Active(competition)["bindings"]!["1"]!["out"]=new JsonArray("键盘 / W");
Check(Workspace.Reconcile(competition).Single().Kind=="conflict","reserved member blocks auto group");
Workspace.Active(competition)["bindings"]!["0"]!["out"]=new JsonArray("键盘 / 方向组:W,D,S,A");
Check(Workspace.Reconcile(competition).Count==0,"never erase manual reuse");
var unique=JsonNode.Parse("""{"names":["a","b","c"],"profile":0,"history":{"0":{"in":[],"out":["鼠标 / 左键"]},"1":{"in":[],"out":["鼠标 / 左键","键盘 / E"]}},"profiles":[{"bindings":{"0":{"in":["LT"],"out":[]},"1":{"in":["RT"],"out":[]}},"params":{}}]}""")!.AsObject();
Check(Workspace.Reconcile(unique).Count==0&&Workspace.Active(unique)["bindings"]!["1"]!["out"]![0]!.ToString()=="键盘 / E","unique aim leaves E");
var contested=JsonNode.Parse("""{"names":["a","b","c"],"profile":0,"history":{"0":{"in":[],"out":["鼠标 / 左键"]},"1":{"in":[],"out":["鼠标 / 左键","键盘 / E"]},"2":{"in":[],"out":["鼠标 / 左键","键盘 / E"]}},"profiles":[{"bindings":{"0":{"in":["LT"],"out":[]},"1":{"in":["RT"],"out":[]},"2":{"in":["A"],"out":[]}},"params":{}}]}""")!.AsObject();
Check(Workspace.Reconcile(contested).Count==2,"no arbitrary tie breaker");

var doc = JsonNode.Parse("""
{"names":["跳跃","换弹","交互"],"profile":0,"history":{
 "0":{"in":["A"],"out":["键盘 / Space"],"settings":{"0|in|A":{"trigger":"长按","hold":715}}},
 "1":{"in":["A"],"out":["键盘 / R"]},
 "2":{"in":["A","B"],"out":["键盘 / E"]}},
 "profiles":[{"name":"测试","bindings":{"0":{"in":[],"out":["键盘 / Space"]},"1":{"in":[],"out":["键盘 / R"]},"2":{"in":[],"out":["键盘 / E"]}},"params":{}},
 {"name":"空白","bindings":{},"params":{}}]}
""")!.AsObject();
string temp=Path.Combine(Path.GetTempPath(),"FreeInput-"+Guid.NewGuid().ToString("N"));
var store=new WorkspaceStore(temp);
var modes=JsonNode.Parse("""{"names":["瞄准","偏头"],"profile":0,"history":{"0":{"in":["陀螺仪"],"out":["鼠标 / 移动"],"settings":{"0|in|陀螺仪":{"motion":{"mode":"简单"}}}},"1":{"in":["陀螺仪"],"out":["键盘 / Q"],"settings":{"1|in|陀螺仪":{"motion":{"mode":"姿态","gestures":{"0":{"threshold":30}}}}}}},"profiles":[{"bindings":{"0":{"in":[],"out":["鼠标 / 移动"]},"1":{"in":[],"out":["键盘 / Q"]}},"params":{}}]}""")!.AsObject();
for(int round=0;round<2;round++){
    var review=Workspace.Reconcile(modes);
    Check(review.Count==2&&review.All(p=>p.Kind=="review")&&
        Workspace.Active(modes)["bindings"]!.AsObject().All(b=>b.Value!["in"]!.AsArray().Count==0),
        "incompatible gyro auto-fills wait for selection across saves");
}
var limited=doc.DeepClone().AsObject();
var selected=Workspace.Active(limited);
selected["controller"]=JsonNode.Parse("""{"ports":["B"]}""");
limited["history"]!["0"]!["in"]=new JsonArray("B");
limited["history"]!["0"]!["settings"]=JsonNode.Parse("""{"0|in|B":{"trigger":"组合键","members":["BackL"]}}""");
Workspace.Reconcile(limited);
Check(selected["bindings"]!["0"]!["in"]!.AsArray().Count==0,"missing chord member");
Check(selected["bindings"]!["1"]!["in"]!.AsArray().Count==0,"unsupported auto-binding");
Check(selected["bindings"]!["2"]!["in"]![0]!.ToString()=="B","supported candidate");
Check(limited["history"]!["2"]!["in"]!.AsArray().Count==2,"history preserved");
var variants=doc.DeepClone().AsObject();
var action=variants["history"]!["0"]!.AsObject();
action["variants"]=JsonNode.Parse("""{"in|A":[{"trigger":"长按","hold":300},{"trigger":"按下"},{"trigger":"按下","hold":900}]}""");
Workspace.Active(variants)["bindings"]=JsonNode.Parse("""{"0":{"in":[],"out":["键盘 / Space"]}}""");
Check(Workspace.Reconcile(variants).Single().Options?.Length==3,"effective candidates, ignore inactive hold");
action["variants"]!["in|A"]=JsonNode.Parse("""[{"trigger":"长按","hold":300}]""");
Check(Workspace.Reconcile(variants).Single().Options?.Length==2,"same key with two durations requires a choice");
Check(Workspace.Active(variants)["bindings"]!["0"]!["in"]!.AsArray().Count==0,"no arbitrary duration");
action.Remove("variants");
Check(Workspace.Reconcile(variants).Count==0,"one effective variant");
Check(Workspace.Active(variants)["params"]!["0|in|A"]!["hold"]!.ToString()=="715","duration survives matching");
var changedTiming=variants.DeepClone().AsObject();
changedTiming["history"]!["0"]!["settings"]!["0|in|A"]!["hold"]=500;
Check(Workspace.Reconcile(changedTiming).Count==0&&Workspace.Active(changedTiming)["params"]!["0|in|A"]!["hold"]!.ToString()=="715",
    "a different profile editing the same port cannot rewrite saved timing");
action["variants"]=JsonNode.Parse("""{"in|A":[{"trigger":"长按","hold":300}]}""");
Check(Workspace.Reconcile(variants).Count==0&&Workspace.Active(variants)["bindings"]!["0"]!["in"]![0]!.ToString()=="A",
    "a newly remembered duration cannot unbind an existing profile");
try
{
    var result=store.Save(0,doc);
    Check(result.Pending.Count==0 && result.Profile["bindings"]!["2"]!["in"]![0]!.ToString()=="B","output first");
    var reload=new WorkspaceStore(temp).Load();
    Check(reload.Revision==1 && JsonNode.DeepEquals(doc,reload.Document),"roundtrip");
    var compiled=DigitalCompiler.Compile(doc).Plan!;
    var multi=doc.DeepClone().AsObject();
    multi["lastViewedPad"]="Switch 2";
    multi["history"]!["0"]!["out"]!.AsArray().Add("DS4 / ×");
    var routes=Workspace.Active(multi)["bindings"]!["0"]!["out"]!.AsArray();
    routes.Add("Xbox / A");
    routes.Add("Xbox / B");
    routes.Add("DSE / ×");
    Check(DigitalCompiler.Compile(multi).Plan!.VirtualPads.SequenceEqual(["Xbox","DSE"]),"one pad per bound model");
    routes.RemoveAt(1);
    Check(DigitalCompiler.Compile(multi).Plan!.VirtualPads.SequenceEqual(["Xbox","DSE"]),"keep pad until last binding removed");
    routes.RemoveAt(1);
    Check(DigitalCompiler.Compile(multi).Plan!.VirtualPads.SequenceEqual(["DSE"]),"ignore unbound, historical and viewed pads");
    Check(compiled.Actions.Distinct().Count()==3 && compiled.Inputs.Length==3 && compiled.Outputs.Length==3,"separate sides");
    Check(compiled.Inputs[0].Gesture==Gesture.Hold && compiled.Inputs[0].DurationMs==715,"native hold duration");
    doc["names"]![0]="改名";
    Check(compiled.Actions.SequenceEqual(DigitalCompiler.Compile(doc).Plan!.Actions),"rename preserves action ids");
    var mixed=doc.DeepClone().AsObject();
    mixed["profiles"]![0]!["bindings"]!["0"]!["out"]!.AsArray().Add("鼠标 / 移动");
    Check(DigitalCompiler.Compile(mixed).Plan!.Targets.Any(t=>t.Type==Destination.Stream),"mixed stream route");
    mixed["profiles"]![0]!["bindings"]!["0"]!["out"]!.AsArray().Add("未知 / 不支持");
    var rejected=DigitalCompiler.Compile(mixed);
    Check(rejected.Plan!.Actions.Length==2 && rejected.Reasons.Single().Contains("未知") &&
        rejected.Plan.Targets.All(t=>t.Type!=Destination.Stream),"reject entire invalid action only");
    var fan=doc.DeepClone().AsObject();
    fan["profiles"]![0]!["bindings"]!["0"]!["in"]!.AsArray().Add("LB");
    fan["profiles"]![0]!["bindings"]!["0"]!["out"]!.AsArray().Add("鼠标 / 滚轮下");
    fan["profiles"]![0]!["params"]!["0|out|鼠标 / 滚轮下"]=JsonNode.Parse("""{"repeat":true,"hz":5,"notches":3}""");
    var expanded=DigitalCompiler.Compile(fan).Plan!;
    Check(expanded.Inputs.Length==4 && expanded.Outputs.Length==4 && expanded.Outputs[1].Notches==-3
        && expanded.Outputs[1].Hz==5,"one output per action and destination");
    Check(DesktopProfile.Compile(doc).Profile!["basic_controls"]!["bindings"]![0]!["button_behavior"]!["hold_ns"]!.ToString()=="715000000","timing units");
    doc["history"]!["0"]!["settings"]!["0|in|A"]!["hold"]=800;
    Check(result.Profile["params"]!["0|in|A"]!["hold"]!.ToString()=="715","no shared settings");
    doc["history"]!["1"]!["in"]!.AsArray().Add("Y");
    doc["history"]!["1"]!["settings"]=JsonNode.Parse("""{"1|in|A":{"trigger":"双击"}}""");
    Workspace.Reconcile(doc);
    Check(result.Profile["bindings"]!["1"]!["in"]![0]!.ToString()=="A"
        && result.Profile["params"]!["1|in|A"]!["trigger"]==null,"new history cannot change another profile");
    var row=result.Profile["bindings"]!["0"]!;
    row["in"]=new JsonArray();
    row["clearedin"]=true;
    store.Save(1,doc);
    Check(row["in"]!.AsArray().Count==0,"explicit removal");
    Check(DesktopProfile.Compile(doc).Profile==null,"no partial projection");
    Check(DigitalCompiler.Compile(doc).Plan!.Actions.Length==2,"incomplete action excluded, complete actions kept");
    try { store.Save(1,reload.Document!); throw new Exception("stale write"); }
    catch(InvalidOperationException) {}
    Check(store.Load().Revision==2,"previous writer retained");
    doc["profile"]=1;
    Check(store.Save(2,doc).Profile["bindings"]!.AsObject().Count==0,"idle history");
    doc["profile"]=0;
    doc["names"]=new JsonArray();
    try {store.Save(3,doc);throw new Exception("invalid write");} catch(InvalidDataException){}
    Check(store.Load().Revision==3,"invalid document retained");
    string path=Path.Combine(temp,"workspace.json");
    string backup=path+".bak";
    string valid=File.ReadAllText(backup);
    File.WriteAllText(path,"""{"revision":3,"schema":1,"document":{"names":["a"],"profiles":[],"history":{}}}""");
    Check(store.Load().Recovered,"invalid document falls back");
    File.WriteAllText(path,"{");
    var restored=store.Load();
    Check(restored.Revision==2&&restored.Document!=null,"corrupt primary");
    restored.Document!["names"]![0]="恢复后";
    var firstRecovery=store.Save(2,restored.Document);
    Check(firstRecovery.Revision>3,"recovery reused lost primary revision");
    try{store.Save(3,restored.Document);throw new Exception("stale writer after recovery");}
    catch(InvalidOperationException){}
    File.WriteAllText(path,"{");
    var secondRecovery=new WorkspaceStore(temp).Save(2,restored.Document);
    Check(secondRecovery.Revision>firstRecovery.Revision,"repeated recovery reused revision");
    try{store.Save(firstRecovery.Revision,restored.Document);throw new Exception("old recovery writer");}
    catch(InvalidOperationException){}
    Check(store.Load().Document!["names"]![0]!.ToString()=="恢复后"&&File.ReadAllText(backup)==valid,"bad primary never rotated over backup");
    File.WriteAllText(path,"""{"schema":2}""");
    try{store.Load();throw new Exception("downgraded future schema");}catch(NotSupportedException){}
    File.Delete(path);
    Check(store.Load().Revision==2,"missing primary");
    File.WriteAllText(backup,"{}");
    try{store.Load();throw new Exception("invalid backup accepted");}catch(InvalidDataException){}
    Console.WriteLine("PASS: revisions, recovery, isolation, gestures, settings, validation");
}
finally { if(Directory.Exists(temp)) Directory.Delete(temp,true); }
