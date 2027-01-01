using FreeInput.BehaviorMapping;
using System.Text.Json.Nodes;
using System.Runtime.InteropServices;

// Portable session contract. Desktop adapter encoding is checked by the
// host self-test. No device APIs, user workspace or driver assembly here.
static MappingSession Session(string rows,string settings="{}",string? members=null,bool confirm=false,string shape="axis",string? calibration=null){
    var doc=JsonNode.Parse("""{"names":["x","y","z"],"profile":0,"history":{},"profiles":[{}]}""")!.AsObject();
    var profile=doc["profiles"]![0]!;
    profile["bindings"]=JsonNode.Parse("{"+rows+"}");
    profile["params"]=JsonNode.Parse(settings);
    if(members!=null)profile["layout"]=JsonNode.Parse("""
        {"boards":{"DSE":{"bundles":[{"id":"group-1","shape":"axis","members":MEMBERS}]}}}
        """.Replace("MEMBERS",members).Replace("axis",shape));
    if(calibration!=null)profile["stickCalibration"]=new JsonObject{
        ["""["DSE","group-1"]"""]=JsonNode.Parse(calibration)
    };
    Workspace.Reconcile(doc);
    var compiled=DigitalCompiler.Compile(doc,"DSE");
    if(compiled.Reasons.Count!=0)throw new Exception(string.Join(", ",compiled.Reasons));
    return new(compiled.Plan!,["A","B","触摸板"],confirm);
}
const ulong ms=1_000_000;
static PhysicalFrame Sample(int a=0,int b=0,int x=0,int y=0)=>new(){Keys=[a,b,0],Values=[x,y,0,0,-32768,-32768]};
static void Check(bool ok,string message){
    if(!ok)throw new Exception(message);
}
int failures=0;
void Run(string name,Action test){
    try{test();Console.WriteLine("PASS "+name);}
    catch(Exception e){failures++;Console.Error.WriteLine($"FAIL {name} - {e.Message}");}
}
Run("region touch arbitration shares one signal, never the physical click",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["键盘 / Q"]},"1":{"in":["触摸板"],"out":["键盘 / E"]},"2":{"in":["触摸板"],"out":["键盘 / R"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"id":"pad"},"op":{"id":"a","type":"contact","trigger":"按下","exclusive":true}}]},
     "1|in|触摸板":{"touchInput":[{"area":{"id":"pad"},"op":{"id":"b","type":"contact","trigger":"长按","hold":100,"exclusive":true}}]},
     "2|in|触摸板":{"touchInput":[{"area":{"id":"press"},"op":{"id":"c","type":"click","trigger":"按下"}}]}}
    """);
    Check(s.Step(ms,new(){Keys=[0,0,1],Touch=[[.4,.5,2]]}).Single().Port=="键盘 / R","click not separate");
    Check(s.Step(111*ms,new(){Keys=[0,0,1],Touch=[[.4,.5,2]]}).Single().Port=="键盘 / E","long touch arbitration");
    var lifted=s.Step(200*ms,new(){Keys=[0,0,1]}).Single();
    Check(!lifted.Down&&lifted.Port=="键盘 / E","lifting must not release a full-pad click");
    Check(s.Step(210*ms,Sample()).Single().Port=="键盘 / R","click release");
    Check(s.Step(240*ms,new(){Keys=[0,0,1]}).Single().Down,"full pad click without a finger");
});
Run("overlapping regions arbitrate independently and clicks respect partial bounds",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["键盘 / Q"]},"1":{"in":["触摸板"],"out":["键盘 / E"]},"2":{"in":["触摸板"],"out":["键盘 / R"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"id":"first"},"op":{"type":"contact","exclusive":true}}]},
     "1|in|触摸板":{"touchInput":[{"area":{"id":"second"},"op":{"type":"contact","trigger":"长按","hold":100}}]},
     "2|in|触摸板":{"touchInput":[{"area":{"id":"third","w":50},"op":{"type":"click"}}]}}
    """);
    Check(s.Step(ms,new(){Keys=[0,0,1],Touch=[[.8,.2,3]]}).Single().Port=="键盘 / Q","different areas merged");
    Check(s.Step(111*ms,new(){Keys=[0,0,1],Touch=[[.8,.2,3]]}).Single().Port=="键盘 / E","hold lost");
    Check(s.Step(130*ms,new(){Keys=[0,0,1],Touch=[[.2,.2,3]]}).Single().Port=="键盘 / R","click inside");
});
Run("absolute position still carries coordinates from the selected area",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["DSE / 触摸板"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"x":50,"y":0,"w":50,"h":100},"op":{"type":"position"}}]},
     "0|out|DSE / 触摸板":{"touchOutput":{"mode":"move","move":"absolute"}}}
    """);
    var point=s.Step(ms,new(){Touch=[[.8,.4,3]]}).Single().Touch!.Single();
    Check(Math.Abs(point.X-.6)<1e-6&&Math.Abs(point.Y-.4)<1e-6,"position projection");
});
Run("only recognized subscriptions contribute",()=>{
    using var s=Session("""
    "0":{"in":["LS","B"],"out":["Xbox / LS"]}
    ""","""{"0|in|B":{"trigger":"长按","hold":700}}""");
    s.Step(1,Sample(y:16384));
    var v=s.Step(10*ms,Sample(b:1,y:16384)).Single();
    Check(v.X==0&&Math.Abs(v.Y-.5)<.001,"pending hold displaced stick");
    Check(s.Step(15*ms,Sample(y:16384)).Single().X==0,"release");
    s.Step(20*ms,Sample(b:1,y:16384));
    Check(s.Step(720*ms).Single().X==1,"hold must take effect on timer without an action edge");
});
const string poseRow="\"0\":" + """{"in":["陀螺仪"],"out":["键盘 / Q"]}""";
const string poseSettings="""{"0|in|陀螺仪":{"motion":{"mode":"姿态","gestures":{"0":{"threshold":10,"hold":false}}}}}""";
static void Pose(MappingSession s){
    s.Step(1,new(){TimeNs=9000*ms});
    Check(s.Step(50*ms,new(){TimeNs=9050*ms,Angular=[5,0,0]}).Single().Down,"no press");
}
Run("posture expires without a frame",()=>{
    using var s=Session(poseRow,poseSettings);
    Pose(s);
    Check(s.DeadlineNs==90*ms,"pulse has no host-time deadline");
    var e=s.Step(1000*ms).Single();
    Check(!e.Down&&e.AtUs==90000&&s.DeadlineNs==0,"incorrect expiry");
    Check(s.Step(2000*ms,new(){TimeNs=11000*ms}).Count==0,"duplicate release");
});
Run("velocity applies to the following interval",()=>{
    using var s=Session("\"0\":" + """{"in":["LS"],"out":["鼠标 / 移动"]}""");
    s.Step(1,Sample());
    Check(s.Step(3000*ms,Sample(x:32767)).Count==0,"idle time charged at new speed");
    Check(s.Step(3005*ms,Sample(x:-32768)).Single().X==6,"previous interval");
    Check(s.Step(3010*ms,Sample()).Single().X==-6&&s.DeadlineNs==0,"last interval");
});
Run("whole and ring gate travel without rescaling",()=>{
    foreach(string kind in new[]{"whole","ring"}){
    using var s=Session("\"0\":" + """{"in":["LS"],"out":["Xbox / LS"]}""",
        """{"0|in|LS":{"stickRanges":[{"kind":"whole","lo":20,"hi":80}]}}""".Replace("whole",kind));
    Check(s.Step(1,Sample(x:5000)).Count==0,"below minimum");
    // 26214/32767 exceeds .8. Both neighbours of the boundary matter.
    Check(s.Step(ms,Sample(x:26214)).Count==0,"above maximum");
    Check(Math.Abs(s.Step(2*ms,Sample(x:26213)).Single().X-26213.0/32767)<.00001,"inside upper edge");
    Check(Math.Abs(s.Step(3*ms,Sample(x:11468)).Single().X-11468.0/32767)<.00001,"inner travel");
    var release=s.Step(4*ms,Sample(x:32767)).Single();
    Check(!release.Down&&release.X==0,"outside range must release");
    Check(Math.Abs(s.Step(5*ms,Sample(x:-11468)).Single().X+11468.0/32768)<.00001,"negative reentry");
    }
});
const string touches="""
"0":{"in":["A"],"out":["DSE / 触摸板"]},"1":{"in":["B"],"out":["DSE / 触摸板"]}
""";
Run("auto slots remain stable through lift",()=>{
    using var s=Session(touches,"""
    {"0|out|DSE / 触摸板":{"touchOutput":{"mode":"fixed","x":20,"slot":"auto"}},
     "1|out|DSE / 触摸板":{"touchOutput":{"mode":"fixed","x":80,"slot":"auto"}}}
    """);
    var first=s.Step(1,Sample(b:1)).Single().Touch!.Single();
    var both=s.Step(2,Sample(1,1)).Single();
    Check(both.Touch?.Length==2,"lost second contact");
    Check(first.Slot==0&&both.Touch![0]==first&&first.X==.8,"first owner changed");
    var survivor=s.Step(3,Sample(1)).Single().Touch!.Single();
    Check(survivor==both.Touch![1]&&survivor.Slot==1&&survivor.X==.2,"survivor moved");
    Check(!s.Step(4,Sample()).Single().Down,"final lift");
});
Run("touch and physical click have independent lifetimes",()=>{
    using var s=Session(touches,"""
    {"0|out|DSE / 触摸板":{"touchOutput":{"mode":"click"}},
     "1|out|DSE / 触摸板":{"touchOutput":{"mode":"fixed","x":80,"slot":"two"}}}
    """);
    ulong t=0;
    foreach(var (a,b) in new[]{(1,0),(1,1),(1,0),(1,1),(0,1),(0,0)}){
        var state=s.Step(++t,Sample(a,b)).Single();
        Check(state.Down==(a+b!=0)&&state.Notches==0,"incorrect port state");
        Check(state.TouchClick==(a!=0),"click lost or repeated");
        Check(state.Touch!.Length==b&&(b==0||state.Touch[0].Slot==1),"lost touch");
    }
});
Run("chord arbitration protects direction keys",()=>{
    using var s=Session("""
    "0":{"in":["LS","↑"],"out":["键盘 / 方向组:W,D,S,A"]}
    ""","""{"0|in|↑":{"trigger":"组合键","members":["B"]}}""");
    var frame=Sample(x:32767);
    frame.Directions=[1];
    Check(s.Step(1,frame).Single().Port=="键盘 / D","unmatched chord leaked a direction");
    frame.Keys[1]=1;
    Check(s.Step(2,frame).Single().Port=="键盘 / W","matched chord missing");
    Check(s.Step(3,stop:true).Count(e=>!e.Down)==2,"stop must release both keys");
});
Run("overlapping pose pulses and reset",()=>{
    using var s=Session(poseRow,"""
    {"0|in|陀螺仪":{"motion":{"mode":"姿态","gestures":{
     "0":{"threshold":10,"hold":false},"2":{"threshold":5,"hold":false}}}}}
    """);
    Pose(s);
    s.Step(75*ms,new(){TimeNs=9075*ms,Angular=[0,5,0]});
    Check(s.Step(90*ms).Count==0&&s.DeadlineNs==115*ms,"second pulse released early");
    Check(!s.Step(115*ms).Single().Down&&s.DeadlineNs==0,"last pulse held");
    s.Step(150*ms,new(){TimeNs=9150*ms,Angular=[6,0,0]});
    Check(!s.Step(151*ms,stop:true).Single().Down&&s.DeadlineNs==0,"disconnect");
    Check(s.Step(200*ms,new(){TimeNs=1}).Count==0,"old session survived reset");
});
Run("new report after pulse expiry",()=>{
    using var s=Session(poseRow,poseSettings);
    Pose(s);
    var e=s.Step(150*ms,new(){TimeNs=9150*ms,Angular=[5,0,0]});
    Check(e.Count==2&&!e[0].Down&&e[0].AtUs==90000&&e[1].Down,"missed intervening release");
});
Run("simultaneous fixed and speed mouse routes",()=>{
    using var s=Session("""
    "0":{"in":["LS"],"out":["鼠标 / 移动"]},"1":{"in":["B"],"out":["鼠标 / 移动"]}
    ""","""{"1|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"fixed","x":25,"y":2}}}}}""");
    s.Step(1,Sample());
    var first=s.Step(2000*ms,Sample(b:1,x:32767)).Single();
    Check(first.X==25&&first.Y==2,"fixed command must fire immediately and only once");
    Check(s.Step(2005*ms).Single().X==6,"velocity lost");
    Check(s.Step(2006*ms,stop:true).Count==0&&s.DeadlineNs==0,"residual counts after stop");
    Check(s.Step(5000*ms,Sample(x:32767)).Count==0,"residual velocity after restart");
});
Run("whole range respects deadzone and reduction",()=>{
    using var s=Session("""
    "0":{"in":["LS"],"out":["Xbox / LS"]}
    ""","""
    {"0|in|LS":{"stickShape":{"on":true,"dead":[20,20],"end":[80,80]},
      "stickRanges":[{"kind":"whole","lo":20,"hi":80}]}}
    """);
    // 60% travel -> 50% after inner deadzone -> 50% region value,
    // times 2/3 reduction. Direction stays down.
    var v=s.Step(1,Sample(y:19660)).Single();
    Check(v.X==0&&Math.Abs(v.Y-1.0/3)<.001,"shape applied twice or bypassed");
});
Run("DS4 waiting contact and stable identity",()=>{
    using var s=Session(touches.Replace("DSE","DS4"),"""
    {"0|out|DS4 / 触摸板":{"touchOutput":{"mode":"fixed","slot":"two","x":20}},
     "1|out|DS4 / 触摸板":{"touchOutput":{"mode":"fixed","slot":"two","x":80}}}
    """);
    var first=s.Step(1,Sample(0,1)).Single().Touch!.Single();
    Check(first.Slot==1&&first.X==.8,"explicit slot ignored");
    Check(s.Step(2,Sample(1,1)).Single().Touch!.Single()==first,"stole occupied slot");
    var second=s.Step(3,Sample(1)).Single().Touch!.Single();
    Check(second.Slot==1&&second.Id!=first.Id&&second.X==.2,"new owner did not get fresh identity");
    Check(!s.Step(4,stop:true).Single().Down,"touch did not clear on stop");
});
Run("raw contacts keep tracking IDs across reordered samples",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["DSE / 触摸板"]}
    ""","""{"0|out|DSE / 触摸板":{"touchOutput":{"mode":"raw"}}}""");
    var both=s.Step(1,new(){Touch=[[.1,.2,53],[.5,.6,7]]}).Single().Touch!;
    Check(both[0].Id==53&&both[1].Id==7,"raw ID translation");
    var reordered=s.Step(2,new(){Touch=[[.8,.3,7],[.1,.2,53]]}).Single().Touch!;
    Check(reordered[0]==both[0]&&reordered[1].X==.8,"sample order changed ownership");
    Check(s.Step(3,new(){Touch=[[.8,.3,7]]}).Single().Touch!.Single()==reordered[1],"raw survivor moved");
});
Run("signed split axis retains polarity across plan boundary",()=>{
    using var s=Session("""
    "0":{"in":["LS X−"],"out":["键盘 / Q"]}
    ""","""{"0|in|LS X−":{"axisBand":[-100,-30]}}""");
    Check(s.Step(1,Sample(x:-16000)).Single().Down,"negative range");
    Check(!s.Step(2,Sample(x:16000)).Single().Down,"positive travel releases");
    Check(s.Step(3,Sample(x:0)).Count==0,"neutral");
});
Run("manual release is scheduled from the falling edge",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / Space"]}
    ""","""{"0|in|A":{"trigger":"松开","releaseMs":350}}""");
    s.Step(1,manual:[1]);
    Check(s.Step(70*ms,manual:[0]).Single().Down,"release starts");
    Check(s.Step(330*ms).Count==0,"early wake must not end the pulse");
    var up=s.Step(430*ms).Single();
    Check(!up.Down&&up.AtUs==420000,"delayed wake lost scheduled release");
});
Run("borrowed frame and managed replay share one timeline",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / Q"]}
    """);
    Check(Marshal.SizeOf<FrameView>()==96,"frame ABI");
    int[] buttons=[1,0,0];
    var keys=GCHandle.Alloc(buttons,GCHandleType.Pinned);
    var imu=GCHandle.Alloc(new double[6],GCHandleType.Pinned);
    try{
        Span<long> data=stackalloc long[12];
        data.Clear();
        data[5]=buttons.Length;
        data[7]=keys.AddrOfPinnedObject();
        data[10]=imu.AddrOfPinnedObject();
        var frame=MemoryMarshal.Cast<long,FrameView>(data)[0];
        Check(s.ProcessFrame(1,frame).Single().Down,"borrowed press");
        buttons[0]=0;
        Check(s.Step(2).Count==0,"borrowed buffer retained");
        Check(!s.Step(3,Sample()).Single().Down,"replayed release");
    }finally{keys.Free();imu.Free();}
});
Run("settings are captured once when a session opens",()=>{
    var doc=JsonNode.Parse("""
        {"names":["x"],"profile":0,"history":{},"profiles":[{
          "bindings":{"0":{"in":["LS"],"out":["Xbox / LS"]}},
          "params":{"0|out|Xbox / LS":{"analogOutput":{"paths":{"xy":{"limit":75}}}}}
        }]}
        """)!.AsObject();
    Workspace.Reconcile(doc);
    var plan=DigitalCompiler.Compile(doc,"DSE").Plan!;
    using var before=new MappingSession(plan,[]);
    plan.Targets.Single().Settings!["analogOutput"]!["paths"]!["xy"]!["limit"]=25;
    using var after=new MappingSession(plan,[]);
    var input=Sample(x:32767);
    Check(before.Step(1,input).Single().X==.75,"settings changed under an existing session");
    Check(after.Step(1,input).Single().X==.25,"new session did not pick up the edited settings");
});
Run("timers and non-motion reports never repeat a gyro measurement",()=>{
    using var s=Session("""
    "0":{"in":["陀螺仪"],"out":["DSE / 陀螺仪"]}
    ""","""{"0|in|陀螺仪":{"motion":{"mode":"穿透"}}}""");
    var sample=new PhysicalFrame{MeasurementNs=2*ms,Segment=7,Angular=[1,2,3]};
    var report=s.Step(3*ms,sample).Single();
    Check(report.MeasurementNs==2*ms&&report.Segment==7&&report.Angular![2]==3,"raw IMU metadata");
    Check(s.Step(4*ms).Count==0,"timer produced a sample");
    sample.MotionSample=false;
    Check(s.Step(6*ms,sample).Count==0,"button report repeated held gyro");
    sample.MotionSample=true;
    sample.MeasurementNs=7*ms;
    Check(s.Step(8*ms,sample).Single().MeasurementNs==7*ms,"equal adjacent readings coalesced");
});
Run("gate release cancels stick and speed without another IMU sample",()=>{
    using var s=Session("""
    "0":{"in":["陀螺仪"],"out":["Xbox / LS","鼠标 / 移动"]}
    ""","""{"0|in|陀螺仪":{"motion":{"mode":"简单","activation":{"mode":"hold","members":["A"]}}}}""");
    var f=Sample(1); f.TimeNs=1; f.Angular=[0,1,0];
    Check(s.Step(1,f).Any(e=>e.Down&&e.Port=="Xbox / LS"),"gate open");
    f.MotionSample=false;f.Keys[0]=0;
    Check(s.Step(5*ms,f).Any(e=>!e.Down&&e.Port=="Xbox / LS"),"stuck key");
    Check(s.DeadlineNs==0&&s.Step(1000*ms).Count==0,"velocity still active");
});
Run("toggle sees both edges between motion reports",()=>{
    using var s=Session(poseRow.Replace("键盘 / Q","Xbox / LS"),"""{"0|in|陀螺仪":{"motion":{"mode":"简单","activation":{"mode":"toggle","members":["A"]}}}}""");
    var f=Sample(1); f.MotionSample=false;
    s.Step(ms,f); f.Keys[0]=0;s.Step(2*ms,f);
    f.MotionSample=true;f.Angular=[0,1,0];
    Check(s.Step(3*ms,f).Single().Down,"missed toggle");
    f.MotionSample=false;f.Keys[0]=1;
    Check(!s.Step(4*ms,f).Single().Down,"toggle off");
});
Run("touch passthrough keeps contact and switch independent",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["DSE / 触摸板"]}
    ""","""{"0|in|触摸板":{"passTouch":true,"touchMode":"raw","touchInput":[]},"0|out|DSE / 触摸板":{"touchOutput":{"mode":"raw"}}}""");
    var f=Sample();f.Touch=[[.5,.5,2]];
    foreach(var (t,key) in new[]{(0,0),(5,1),(7,0),(10,1),(12,0)}){
        f.Keys[2]=key;if(t>=10)f.Touch=[];
        var e=s.Step((ulong)t*ms,f).Single();
        Check(e.TouchClick==(key!=0)&&e.Touch!.Length==f.Touch.Length&&e.Down==(t<12),"click/contact at "+t);
    }
});
Run("touch origin and neutral circle precede linear travel",()=>{
    foreach(var (origin,reach,y,start) in new[]{("any","edge",.61,.2),("any","radius",.42,.2),("circle","radius",.72,.2),("fixed","radius",.72,.2)}){
        using var s=Session("""
        "0":{"in":["触摸板"],"out":["Xbox / LS"]}
        ""","""
        {"0|in|触摸板":{"touchInput":[{"area":{},"op":{"type":"stick","origin":"ORIGIN","zone":40,
         "reach":"REACH","radius":40,"dead":10,"end":90,"shape":true}}]}}
        """.Replace("ORIGIN",origin).Replace("REACH",reach));
        s.Step(ms,new(){Touch=[[.5,start,1]]});
        var result=s.Step(2*ms,new(){Touch=[[.5,y,1]]}).Single();
        Check(Math.Abs(result.Y-.5)<1e-5,"wrong touch travel "+origin+" "+reach);
    }
});
Run("touch stick emits matching vector and directions",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["Xbox / LS","键盘 / 方向组:W,D,S,A"]}
    ""","""{"0|in|触摸板":{"touchInput":[{"area":{"x":0,"y":0,"w":100,"h":100},"op":{"type":"stick","origin":"fixed","radius":32}}]}}""");
    var f=Sample(); f.Touch=[[.5,.15,3]];
    var up=s.Step(ms,f);
    Check(up.Any(e=>e.Y==-1)&&up.Any(e=>e.Port=="键盘 / W"&&e.Down),"up");
    f.Touch=[[.8,.5,3]];
    var right=s.Step(2*ms,f);
    Check(right.Any(e=>e.X==1)&&right.Any(e=>e.Port=="键盘 / W"&&!e.Down)&&right.Any(e=>e.Port=="键盘 / D"&&e.Down),"right");
    f.Touch=[[.501,.5,3]];
    Check(s.Step(3*ms,f).Count(e=>!e.Down)==2,"dead zone");
});
Run("double click has delivery visibility on pad and keyboard",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["DSE / ×","键盘 / E"]}
    ""","""{"0|in|A":{"trigger":"双击","doubleMs":240}}""");
    s.Step(ms,Sample(1));s.Step(34*ms,Sample());
    var down=s.Step(120*ms,Sample(1));
    Check(down.Count==2&&down.All(e=>e.Down),"double");
    Check(s.Step(125*ms,Sample()).Count==0,"short pulse");
    Check(s.Step(220*ms).Count(e=>!e.Down)==2,"release both");
});
Run("late exclusive single delivered before its release",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / Space"]},"1":{"in":["A"],"out":["键盘 / E"]}
    ""","""{"0|in|A":{"trigger":"按下","exclusive":true},"1|in|A":{"trigger":"双击","doubleMs":200}}""");
    s.Step(ms,Sample(1));s.Step(41*ms,Sample());
    Check(s.Step(500*ms).Single().Down,"down only");
    Check(s.DeadlineNs==600*ms,"visibility starts at delivery");
    Check(!s.Step(510*ms,stop:true).Single().Down&&s.DeadlineNs==0,"stop bypasses hold");
});
Run("composite direction magnitude is independent of perpendicular jitter",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / Q"]}
    ""","""{"0|in|A":{"trigger":"组合键","members":["group-1"]}}""","""["LS Y","LS X","LS X","LS Y"]""");
    s.Step(1,Sample(x:50,y:28000));
    Check(s.Step(ms,Sample(1,x:50,y:28000)).Single().Down,"missed chord");
    Check(s.Step(2*ms,Sample(1,y:28000)).Count==0&&s.Step(3*ms,Sample(1,x:50,y:28000)).Count==0,"flicker");
});
Run("sector endpoint and shared boundary",()=>{
    using var s=Session("""
    "0":{"in":["group-1"],"out":["键盘 / 方向组:W,D,S,A"]}
    ""","""{"0|in|group-1":{"stickRanges":[{"kind":"sector","direction":0,"start":0,"width":45,"lo":30,"hi":100},{"kind":"sector","direction":2,"start":45,"width":45,"lo":30,"hi":100}]}}""","""["LS Y−",null,"LS X+",null]""");
    Check(s.Step(1,Sample(x:32767,y:-32768)).Single().Port=="键盘 / D","shared line");
    Check(s.Step(ms,Sample(x:20000)).Count==0,"lost right stop");
});
Run("matched motion from source reports without sensor data",()=>{
    using var s=Session("""
    "0":{"in":["LS"],"out":["DSE / 陀螺仪"]}
    ""","""{"0|out|DSE / 陀螺仪":{"analogOutput":{"imuMode":"match","space":"local_yaw"}}}""");
    for(int j=1;j<=5;j++){
        var f=Sample(x:j*5000);f.MotionSample=false;f.TimeNs=(ulong)j*5*ms;
        var e=s.Step(f.TimeNs,f).Single();
        Check(e.MeasurementNs==f.TimeNs&&Math.Abs(e.Gravity!.Select(x=>x*x).Sum()-9.80665*9.80665)<.01,"gravity");
        if(j>1)Check(e.Angular![1]>0&&Math.Abs(e.MatchedInterval-.005)<1e-8,"no rotation");
        Check(s.Step(f.TimeNs+1).Count==0,"timer invented sample");
    }
});
Run("3D filter includes the third axis",()=>{
    double Filter(int axis){
        using var s=Session("""
        "0":{"in":["陀螺仪"],"out":["Xbox / LS"]}
        ""","""{"0|in|陀螺仪":{"motion":{"mode":"简单","horizontalAxis18":"AX","verticalAxis18":"1","stages":{"space":{"on":true,"filter":true,"peak":true}}}}}""".Replace("AX",axis.ToString()));
        var f=Sample(); double last=0;
        foreach(double x in new[]{.01,1,-.1,2,.3,-.1,.8,-.4}){
            f.TimeNs+=5*ms; f.Angular[axis]=x;
            last=s.Step(f.TimeNs,f).Single().X;
        }
        return last;
    }
    Check(Math.Abs(Filter(0)-Filter(2))<1e-8,"Z bypassed filter");
});
Run("live pulse starts on acknowledgement and shares ownership",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / E"]},"1":{"in":["B"],"out":["键盘 / E"]}
    ""","""{"0|in|A":{"trigger":"双击","doubleMs":240}}""",confirm:true);
    s.Step(ms,Sample(1));s.Step(34*ms,Sample());
    Check(s.Step(120*ms,Sample(1)).Single().Down,"double");
    s.ConfirmDelivery(140*ms);
    Check(s.Step(130*ms,Sample()).Count==0&&s.DeadlineNs==240*ms,"report backlog consumed lease");
    Check(s.Step(200*ms,Sample(b:1)).Count==0,"repeated physical down");
    Check(s.Step(240*ms).Count==0,"held owner released");
    Check(!s.Step(241*ms,Sample()).Single().Down,"last owner");
});
Run("raw requires raw source even on a sensor-equipped controller",()=>{
    var doc=JsonNode.Parse("""
    {"names":["move"],"profile":0,"history":{},"profiles":[{"controller":{"kind":"DSE","ports":["陀螺仪","LS"]},
     "bindings":{"0":{"in":["LS"],"out":["DSE / 陀螺仪"]}},"params":{}}]}
    """)!.AsObject();
    Workspace.Reconcile(doc);
    Check(DigitalCompiler.Compile(doc).Plan==null,"stick must not open an unrelated raw sensor");
    using var s=Session(poseRow.Replace("键盘 / Q","DSE / 陀螺仪"),
        """{"0|in|陀螺仪":{"motion":{"mode":"穿透"}}}""");
    var f=Sample(x:32767);f.MotionSample=false;f.TimeNs=ms;
    Check(s.Step(ms,f).Count==0,"invented sensor sample");
});
Run("configured release keeps 350ms unless explicitly cancelled",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / Space"]}
    ""","""{"0|in|A":{"trigger":"松开","releaseMs":350}}""");
    s.Step(ms,Sample(1));
    Check(s.Step(10*ms,Sample()).Single().Down&&s.DeadlineNs==360*ms,"release start");
    Check(s.Step(359*ms).Count==0&&s.Step(500*ms).Single().AtUs==360000,"duration");
    s.Step(501*ms,Sample(1));s.Step(502*ms,Sample());
    Check(!s.Step(520*ms,stop:true).Single().Down&&s.DeadlineNs==0,"cancel on blur");
});
Run("half-circle stays closed after swapping and rotating axes",()=>{
    using var s=Session("""
    "0":{"in":["group-1"],"out":["键盘 / 方向组:W,D,S,A"]}
    ""","""{"0|in|group-1":{"stickRanges":[{"kind":"sector","direction":2,"start":45,"width":45}]}}""",
        """["LS Y−","LS X","LS X",null]""",calibration:"""{"swap":true,"angle":90}""");
    // The upper semicircle runs clockwise from left to right. Swapping
    // then rotating 90 degrees maps the physical left stop to screen right.
    Check(s.Step(ms,Sample(x:-30000)).Single().Port=="键盘 / D","transformed half circle");
});
Run("legacy paired one-sided axes share the same end stop rule",()=>{
    using var s=Session("""
    "0":{"in":["group-1"],"out":["键盘 / 方向组:W,D,S,A"]}
    ""","""{"0|in|group-1":{"stickRanges":[{"kind":"sector","direction":4,"start":135,"width":45}]}}""",
        """["LS X+","LS Y+"]""",shape:"pair");
    Check(s.Step(ms,Sample(y:30000)).Single().Port=="键盘 / S","quarter end");
});
Run("pause gate releases immediately and waits for a new measurement",()=>{
    using var s=Session(poseRow.Replace("键盘 / Q","Xbox / LS"),"""{"0|in|陀螺仪":{"motion":{"mode":"简单","activation":{"mode":"pause","members":["A"]}}}}""");
    var f=Sample();f.TimeNs=ms;f.Angular=[0,1,0];
    Check(s.Step(ms,f).Single().Down,"initially enabled");
    f.MotionSample=false;f.Keys[0]=1;
    Check(!s.Step(2*ms,f).Single().Down,"pause missed");
    f.Keys[0]=0;
    Check(s.Step(3*ms,f).Count==0,"replayed stale sample");
    f.MotionSample=true;f.TimeNs=4*ms;
    Check(s.Step(4*ms,f).Single().Down,"resume");
});
Run("stop clears latch, repeat, touch and virtual button without a later edge",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["键盘 / F","鼠标 / 左键","DS4 / 触摸板","DSE / ×"]}
    ""","""{"0|out|键盘 / F":{"latch":true},"0|out|鼠标 / 左键":{"repeat":true,"hz":10}}""");
    Check(s.Step(ms,Sample(1)).Count(e=>e.Down)==4,"activation");
    Check(s.Step(3*ms,stop:true).Count(e=>!e.Down)==4,"not neutral");
    Check(s.DeadlineNs==0&&s.Step(1000*ms).Count==0,"stale deadline");
});
Run("matched stick pitch rotates gravity at preview scale",()=>{
    using var s=Session("""
    "0":{"in":["LS"],"out":["DSE / 陀螺仪"]}
    ""","""{"0|out|DSE / 陀螺仪":{"analogOutput":{"imuMode":"match","space":"world"}}}""");
    var f=Sample(y:32767);f.MotionSample=false;f.TimeNs=ms;
    s.Step(ms,f); f.TimeNs=11*ms;
    var e=s.Step(11*ms,f).Single();
    Check(Math.Abs(e.Angular![0]-Math.PI)<1e-7&&Math.Abs(e.Gravity![2])>.25,"pitch and gravity");
    Check(!s.Step(12*ms,Sample()).Single().Down,"neutral");
});
Run("single rails preserve the signed seat on both axes",()=>{
    foreach(var members in new[]{
        """[null,"LS X−","LS X+",null]""","""["LS Y−",null,null,"LS Y+"]""",
        """[null,"LS X","LS X",null]""","""["LS Y",null,null,"LS Y"]"""})
    {
        using var s=Session("""
        "0":{"in":["group-1"],"out":["键盘 / W"]},"1":{"in":["group-1"],"out":["键盘 / S"]}
        ""","""{"0|in|group-1":{"axisBand":[-100,-20]},"1|in|group-1":{"axisBand":[20,100]}}""",members);
        var negative=s.Step(1,Sample(x:-25000,y:-25000)).Single();
        Check(negative.Down&&negative.Port=="键盘 / W","negative "+members);
        Check(!s.Step(2,Sample()).Single().Down,"neutral");
        Check(s.Step(3,Sample(x:25000,y:25000)).Single().Port=="键盘 / S","positive "+members);
    }
});
Run("single-axis curve is independent of orthogonal travel",()=>{
    using var s=Session("""
    "0":{"in":["LS"],"out":["DSE / R2"]}
    ""","""{"0|out|DSE / R2":{"analogOutput":{"type":"trigger","route":"x","paths":{"x":{"limit":100,"mode":"continuous","nodes":[{"x":0.5,"y":0.2}]}}}}}""");
    var straight=s.Step(1,Sample(x:16384)).Single();
    var diagonal=s.Step(2,Sample(x:16384,y:16384)).Single();
    Check(Math.Abs(straight.X-.2)<.001&&straight.X==diagonal.X&&diagonal.Y==0,"wrong projection before curve");
});
Run("relative contact keeps its id and position while stationary",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["DSE / 触摸板","鼠标 / 移动","键盘 / 方向组:W,D,S,A"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"x":0,"y":0,"w":100,"h":100},"op":{"type":"delta","guard":0,"span":"width"}}]},
     "0|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"relative","spanCounts":1000}}}},
     "0|out|DSE / 触摸板":{"touchOutput":{"mode":"move","move":"relative","x":50,"y":50}}}
    """);
    TouchContact Move(ulong t,double x,double target,bool moving){
        var events=s.Step(t*ms,new(){Touch=[[x,.5,7]]});
        var contact=events.Single(e=>e.Touch!=null).Touch!.Single();
        Check(Math.Abs(contact.X-target)<1e-7,"contact moved at "+t);
        Check(events.Any(e=>e.Port=="鼠标 / 移动"&&e.X>0)==moving,"mouse delta at "+t);
        Check(events.Any(e=>e.Port=="键盘 / D"&&e.Down)==moving,"contact alone triggered motion");
        return contact;
    }
    int id=Move(1,.2,.5,false).Id;
    Check(Move(11,.3,.6,true).Id==id&&Move(21,.3,.6,false).Id==id&&Move(31,.4,.7,true).Id==id,"unexpected lift");
    var lifted=s.Step(41*ms,new());
    Check(lifted.Count==2&&lifted.All(e=>!e.Down)&&lifted.Any(e=>e.Port=="键盘 / D"),"lift");
    Check(Move(51,.4,.5,false).Id!=id,"fresh contact");
});
Run("fixed touch ignores dormant click effects",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["DSE / 触摸板"]}
    ""","""{"0|out|DSE / 触摸板":{"touchOutput":{"mode":"fixed","x":50,"y":50,"latch":true,"repeat":true,"hz":20}}}""");
    Check(s.Step(ms,Sample(1)).Single().Touch!.Length==1&&s.DeadlineNs==0,"repeat leaked");
    Check(!s.Step(20*ms,Sample()).Single().Down,"latch leaked");
});
Run("late delivery retains click and fixed trigger before combining a shared contact",()=>{
    using var s=Session("""
    "0":{"in":["A"],"out":["DSE / 触摸板","DSE / R2"]},
    "1":{"in":["A"],"out":["键盘 / Q"]},"2":{"in":["B"],"out":["DSE / 触摸板"]}
    ""","""
    {"0|in|A":{"trigger":"按下","exclusive":true},"1|in|A":{"trigger":"双击","doubleMs":200},
     "0|out|DSE / 触摸板":{"touchOutput":{"mode":"click"}},
     "0|out|DSE / R2":{"analogOutput":{"route":"x","paths":{"x":{"mode":"fixed","x":100}}}},
     "2|out|DSE / 触摸板":{"touchOutput":{"mode":"fixed"}}}
    """,confirm:true);
    s.Step(ms,Sample(1));s.Step(41*ms,Sample());
    var batch=s.Step(260*ms);
    Check(batch.All(e=>e.Down)&&batch.Any(e=>e.TouchClick)&&batch.Any(e=>e.X==1),"pulse collapsed");
    s.ConfirmDelivery(300*ms);
    Check(s.DeadlineNs==400*ms,"deadline from acknowledgment");
    var both=s.Step(360*ms,Sample(b:1)).Single(e=>e.TouchClick);
    Check(both.Touch!.Length==1,"missing concurrent touch");
    var release=s.Step(400*ms);
    Check(release.Any(e=>!e.Down&&e.Port=="DSE / R2")&&
        release.Single(e=>e.Touch!=null) is {TouchClick:false,Down:true,Touch.Length:1},"release disturbed other contact");
    Check(!s.Step(410*ms,stop:true).Single().Down,"stop clears contact");
});
Run("one swipe region routes independently and consumes a stroke once",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["键盘 / Q"]},"1":{"in":["触摸板"],"out":["键盘 / E"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"id":"pad"},"op":{"type":"swipe","ways":"4","direction":0}}]},
     "1|in|触摸板":{"touchInput":[{"area":{"id":"pad"},"op":{"type":"swipe","ways":"4","direction":2}}]}}
    """);
    s.Step(ms,new(){Touch=[[.5,.5,1]]});
    Check(s.Step(10*ms,new(){Touch=[[.5,.1,1]]}).Single().Port=="键盘 / Q","up");
    Check(!s.Step(20*ms,new(){Touch=[[.9,.5,1]]}).Any(),"same stroke fired twice");
    s.Step(150*ms,new());
    s.Step(160*ms,new(){Touch=[[.5,.5,2]]});
    Check(s.Step(170*ms,new(){Touch=[[.9,.5,2]]}).Single().Port=="键盘 / E","right");
});
Run("stick and relative touch share range projection",()=>{
    foreach(var type in new[]{"stick","delta"}){
        using var s=Session("""
        "0":{"in":["触摸板"],"out":["Xbox / LS"]},"1":{"in":["触摸板"],"out":["Xbox / RS"]}
        ""","""
        {"0|in|触摸板":{"touchInput":[{"area":{"id":"pad"},"op":{"type":"TYPE","id":"u","range":{"kind":"sector","start":315,"width":90}}}]},
         "1|in|触摸板":{"touchInput":[{"area":{"id":"pad"},"op":{"type":"TYPE","id":"r","range":{"kind":"sector","start":45,"width":90}}}]}}
        """.Replace("TYPE",type));
        s.Step(ms,new(){Touch=[[.5,.5,1]]});
        Check(s.Step(2*ms,new(){Touch=[[.5,.2,1]]}).Single().Port=="Xbox / LS","up "+type);
        s.Step(3*ms,new());
        s.Step(4*ms,new(){Touch=[[.5,.5,2]]});
        Check(s.Step(5*ms,new(){Touch=[[.9,.5,2]]}).Single().Port=="Xbox / RS","right "+type);
    }
});
Run("swipe deadline counts from contact, including slow starts, with legacy conversion",()=>{
    bool Cross(string timing,ulong elapsed){
        using var s=Session("""
        "0":{"in":["触摸板"],"out":["键盘 / E"]}
        ""","""
        {"0|in|触摸板":{"touchInput":[{"area":{"id":"sw"},"op":{"type":"swipe","ways":"4","direction":0,"distance":15,TIMING}}]}}
        """.Replace("TIMING",timing));
        s.Step(ms,new(){TimeNs=ms,Touch=[[.5,.75,1]]});
        s.Step(elapsed,new(){TimeNs=elapsed,Touch=[[.5,.7,1]]});
        return s.Step(ms+elapsed,new(){TimeNs=ms+elapsed,Touch=[[.5,.5,1]]}).Any(e=>e.Down&&e.Port=="键盘 / E");
    }
    Check(Cross("\"swipeMs\":300",300*ms),"at deadline");
    Check(!Cross("\"swipeMs\":300",300*ms+1),"last fast sample must not override timeout");
    Check(Cross("\"swipeMs\":0,\"speed\":100",5000*ms),"zero means unlimited");
    Check(Cross("\"speed\":50",60*ms)&&!Cross("\"speed\":50",61*ms),"legacy crossing time");
});
Run("repeated swipes start a fresh clock per stroke and per contact",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["键盘 / E"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"id":"sw"},"op":{"type":"swipe","ways":"4","direction":0,"distance":15,"once":false,"swipeMs":200}}]}}
    """);
    s.Step(ms,new(){TimeNs=ms,Touch=[[.5,.9,1]]});
    Check(s.Step(151*ms,new(){TimeNs=151*ms,Touch=[[.5,.7,1]]}).Any(e=>e.Down),"first");
    s.Step(251*ms);
    Check(s.Step(301*ms,new(){TimeNs=301*ms,Touch=[[.5,.5,1]]}).Any(e=>e.Down),"second");
    s.Step(401*ms);
    Check(!s.Step(511*ms,new(){TimeNs=511*ms,Touch=[[.5,.3,1],[.5,.8,2]]}).Any(e=>e.Down),"expired first finger");
    Check(s.Step(530*ms,new(){TimeNs=530*ms,Touch=[[.5,.2,1],[.5,.5,2]]}).Any(e=>e.Down),"other finger lost its own clock");
});
Run("a wrong direction does not consume a one-shot swipe",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["键盘 / E"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{"id":"sw"},"op":{"type":"swipe","ways":"8","direction":0,"distance":15,"once":true}}]}}
    """);
    Check(!s.Step(ms,new(){Touch=[[.5,.5,1]]}).Any(),"landing triggered swipe");
    Check(!s.Step(11*ms,new(){Touch=[[.7,.5,1]]}).Any(),"right triggered up");
    Check(s.Step(21*ms,new(){Touch=[[.5,.3,1]]}).Any(e=>e.Down&&e.Port=="键盘 / E"),"corrected swipe was lost");
});
Run("swipe delivers one visible button pulse without an axis payload",()=>{
    using var s=Session("""
    "0":{"in":["触摸板"],"out":["键盘 / E","DSE / 触摸板"]}
    ""","""
    {"0|in|触摸板":{"touchInput":[{"area":{},"op":{"type":"swipe","ways":"free","distance":15,"once":true}}]},
     "0|out|DSE / 触摸板":{"touchOutput":{"mode":"click"}}}
    """);
    s.Step(ms,new(){Touch=[[.1,.5,1]]});
    var down=s.Step(9*ms,new(){Touch=[[.6,.5,1]]});
    Check(down.Any(e=>e.TouchClick)&&down.Any(e=>e.Port=="键盘 / E"&&e.Down),"missed swipe");
    Check(s.Step(18*ms,new()).All(e=>e.Down)&&s.DeadlineNs==109*ms,"swipe released too early");
    Check(s.Step(109*ms).Count(e=>!e.Down)==2,"swipe release");
});
Run("matched limits do not clip mouse turn or stop the session",()=>{
    foreach(string space in new[]{"local_yaw","local_roll","world","player"}){
        using var s=Session("""
        "0":{"in":["陀螺仪"],"out":["DSE / 陀螺仪","鼠标 / 移动"]},"1":{"in":["A"],"out":["键盘 / E"]}
        ""","""
        {"0|in|陀螺仪":{"motion":{"mode":"简单","stages":{"space":{"on":true,"accel":true,"gain":5},"flat":{"on":true,"accel":true,"gain":5}}}},
         "0|out|DSE / 陀螺仪":{"analogOutput":{"imuMode":"match","space":"SPACE"}},
         "0|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"angle","counts":3600,"scale":100}}}}}
        """.Replace("SPACE",space));
        s.Step(ms,new(){TimeNs=ms});
        var turn=s.Step(9*ms,new(){TimeNs=9*ms,Angular=[0,17.45,0]});
        var imu=turn.Single(e=>e.Angular!=null);
        var rate=imu.Angular![space=="local_roll"?2:1];
        Check(rate>35&&rate<=Math.PI/180*32767/16+1e-7,"wrong sign or saturation "+space);
        Check(Math.Abs(turn.Single(e=>e.Port=="鼠标 / 移动").X-2000)<2,"clipped mouse");
        var mixed=s.Step(59*ms,new(){TimeNs=59*ms,Angular=[30,30,0],Keys=[1,0,0]});
        Check(mixed.Any(e=>e.Port=="键盘 / E"&&e.Down),"sibling action stopped");
        var sample=mixed.Single(e=>e.Angular!=null);
        Check(sample.Angular!.All(x=>double.IsFinite(x)&&Math.Abs(x)<36)&&
            Math.Abs(sample.Gravity!.Sum(x=>x*x)-9.80665*9.80665)<.001,"unrepresentable mixed motion");
        Check(s.Step(67*ms,new(){TimeNs=67*ms}).All(e=>!e.Down),"residual rotation");
    }
});
Run("angle accumulates gyro and flick without rearming on unit crossings",()=>{
    foreach(var sources in new[]{"""["LS","陀螺仪"]""","""["陀螺仪","LS"]"""}){
        using var s=Session("\"0\":{\"in\":"+sources+",\"out\":[\"鼠标 / 移动\"]}",
            """{"0|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"angle","counts":3600}}}}}""");
        double Step(ulong t,int x,double yaw,bool sensor=true){
            var f=Sample(x:x);f.TimeNs=t*ms;f.Angular[1]=yaw;f.MotionSample=sensor;
            return s.Step(f.TimeNs,f).Sum(e=>e.X);
        }
        Step(1,0,0);
        // Default 100 ms ease-out. A non-sensor frame advances the turn
        // but must not replay the last gyro measurement.
        Check(Step(11,32767,.0176)==0,"initial flick must be timed");
        Check(Step(21,32767,.0176)==171&&Step(31,32767,.0172)==153,"unit crossing changed turn timing");
        Check(Step(41,32767,Math.PI)==135+18,"IMU did not integrate during turn");
        var tick=Step(42,32767,0,false);
        Check(tick==12,"button report repeated gyro");
        Check(171+153+135+tick+Step(111,32767,0)==900,"missing or repeated turn");
        Check(Step(121,32767,0)==0,"held direction rearmed");
        Step(131,0,0);
        Check(Step(141,32767,0)==0&&Step(241,32767,0)==900,"return to center did not rearm");
    }
});
Run("shared motion chooses a complete packet independently of binding order",()=>{
    const string ls="\"0\":"+"""{"in":["LS"],"out":["DSE / 陀螺仪"]}""";
    const string rs="\"1\":"+"""{"in":["RS"],"out":["DSE / 陀螺仪"]}""";
    foreach(var rows in new[]{ls+","+rs,rs+","+ls}){
        using var s=Session(rows,"""
        {"0|out|DSE / 陀螺仪":{"analogOutput":{"imuMode":"match"}},"1|out|DSE / 陀螺仪":{"analogOutput":{"imuMode":"match"}}}
        """);
        OutputChange Read(ulong t,int x,int other){
            var f=Sample(x:x);f.Values[2]=other;f.TimeNs=t*ms;
            return s.Step(f.TimeNs,f).Single();
        }
        Read(1,32767,-5000);
        Check(Math.Abs(Read(9,32767,-5000).Angular![1]-Math.PI)<1e-6,"magnitude");
        Check(Read(17,32767,-32768).Angular![1]>3,"tie break");
        Check(Read(25,0,-5000).Angular![1]<0,"owner release cancelled surviving route");
        Check(!Read(33,0,0).Down,"no final neutral");
    }
});
Run("raw IMU retains ownership across non-sensor frames",()=>{
    const string raw="\"0\":"+"""{"in":["陀螺仪"],"out":["DSE / 陀螺仪"]}""";
    const string stick="\"1\":"+"""{"in":["LS"],"out":["DSE / 陀螺仪"]}""";
    foreach(var rows in new[]{raw+","+stick,stick+","+raw}){
        using var s=Session(rows,"""
        {"0|in|陀螺仪":{"motion":{"mode":"穿透"}},"1|out|DSE / 陀螺仪":{"analogOutput":{"imuMode":"match"}}}
        """);
        var f=Sample(x:32767);
        f.TimeNs=ms;f.Angular[2]=.2;
        Check(s.Step(ms,f).Single().Angular![2]==.2,"raw Z lost");
        f.TimeNs=3*ms;f.MotionSample=false;
        Check(s.Step(3*ms,f).Count==0,"synthetic sample inserted");
        f.TimeNs=5*ms;f.MotionSample=true;
        Check(s.Step(5*ms,f).Single().Angular![2]==.2,"raw owner changed");
        Check(!s.Step(6*ms,stop:true).Single().Down,"release");
    }
});
Run("passthrough owns both slots and fixed point resumes on lift",()=>{
    const string a="\"0\":"+"""{"in":["触摸板"],"out":["DSE / 触摸板"]}""";
    const string b="\"1\":"+"""{"in":["B"],"out":["DSE / 触摸板"]}""";
    foreach(var rows in new[]{a+","+b,b+","+a}){
        using var s=Session(rows,"""
        {"0|in|触摸板":{"passTouch":true,"touchMode":"raw","touchInput":[]},"0|out|DSE / 触摸板":{"touchOutput":{"mode":"raw"}},
         "1|out|DSE / 触摸板":{"touchOutput":{"mode":"fixed","x":75,"y":75}}}
        """);
        Check(s.Step(ms,Sample(b:1)).Single().Touch!.Single().X==.75,"initial fixed point");
        var f=Sample(b:1);f.Touch=[[.2,.3,3],[.4,.1,4]];
        var both=s.Step(2*ms,f).Single().Touch!;
        Check(both.Length==2&&both[0].Id==3&&both[1].Id==4,"lost native finger");
        f.Touch=[[.4,.1,4]];
        Check(s.Step(3*ms,f).Single().Touch!.Single()==both[1],"fixed point occupied an exclusive raw slot");
        Check(s.Step(4*ms,Sample(b:1)).Single().Touch!.Single().X==.75,"fixed point did not resume");
    }
});
Run("relative mouse rejects angular gain atomically and keeps sibling live",()=>{
    var doc=JsonNode.Parse("""
    {"names":["bad","valid"],"profile":0,"history":{},"profiles":[{"bindings":{
        "0":{"in":["陀螺仪"],"out":["Xbox / LS","鼠标 / 移动"]},"1":{"in":["A"],"out":["键盘 / E"]}},
        "params":{"0|in|陀螺仪":{"motion":{"mode":"简单","stages":{"space":{"on":true,"accel":true,"gain":5},"flat":{"on":true,"accel":true,"gain":5}}}},
        "0|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"relative","spanUnit":"turns","turnShare":400,"counts":200000}}}}}}]}
    """)!.AsObject();
    Workspace.Reconcile(doc);
    var result=DigitalCompiler.Compile(doc);
    Check(result.Issues[0].Contains("相对位移")&&result.Plan!.Actions.Length==1,"must reject full invalid action");
    using var s=new MappingSession(result.Plan!,["A"]);
    var f=Sample(a:1);f.Angular[1]=17.45;
    Check(s.Step(ms,f).Single().Port=="键盘 / E","sibling");
    Check(!s.Step(2*ms,Sample()).Single().Down,"sibling release");
});
return failures==0?0:1;
