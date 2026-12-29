using System.IO;
using System.Runtime.InteropServices;
using FreeInput.BehaviorMapping;
using System.Text.Json.Nodes;

// Runs only in the isolated self-test. Never calls SendInput or opens a pad.
internal static class OutputChecks
{
    static void Check(bool condition,string label){
        if(!condition)throw new InvalidDataException("映射回归失败 · "+label);
    }
    public static void Run(){
        Check(Marshal.SizeOf<DesktopOutputs.Input>()==40&&Marshal.SizeOf<PadField>()==16,"Windows ABI");
        var log=new List<DesktopOutputs.Input>();
        using(var output=new DesktopOutputs(log.Add)){
            output.Apply(new(0,"键盘 / RCtrl",true));
            output.Apply(new(1,"鼠标 / 侧键2",true));
            output.Apply(new(2,"鼠标 / 滚轮下",false,-3));
            output.Apply(new(3,"鼠标 / 移动",true,X:12,Y:-8));
        }
        Check(log.Count==6&&log[0].Key.Flags==9&&log[2].Pointer.Data==-360&&log[3].Pointer.Y==-8&&
            log.Any(i=>i.Key.Flags==11)&&log.Any(i=>i.Pointer.Flags==256&&i.Pointer.Data==2),"停止释放键鼠");
        log.Clear();
        using(var output=new DesktopOutputs(log.Add)){
            output.Apply(new(0,"键盘 / E",true));
            output.Apply(new(1,"鼠标 / 移动",true,X:19996227050,Y:1));
            output.Apply(new(2,"鼠标 / 移动",true,X:double.NaN));
            output.Apply(new(3,"鼠标 / 移动",true,X:21,Y:-8));
        }
        Check(log.Count==3&&log[1].Pointer.X==21&&log[2].Type==1,"bad mouse sample affected other outputs");
        Check(!PadReport.Supports("Xbox / 主页")&&!PadReport.Supports("Xbox / 分享")&&
            PadReport.Supports("DSE / 主页")&&PadReport.Supports("Switch 2 / 主页"),"protocol-specific buttons");
        foreach(string model in new[]{"Xbox","DS4","DSE","Switch 1","Switch 2"}){
            var pad=new PadReport(model);
            pad.Set(new(0,model+" / LS",true,X:-1,Y:.5));
            pad.Set(new(0,model+" / ↑",true));
            pad.Set(new(0,model+" / "+(model.StartsWith("DS")?"×":"A"),true));
            var result=pad.Encode();
            Check(result.Count(v=>v.Kind==2)>=4&&result.Any(v=>v.Kind==2&&v.Normalized==0)&&
                result.Any(v=>v.Kind==1)&&result.Any(v=>model=="Switch 2"?v.Kind==1:v.Kind==3),model);
        }
        Check(Marshal.SizeOf<PadSample>()==112,"sensor ABI");
        var samples=new PadMotion();
        var motion=new OutputChange(1,"Switch 1 / 陀螺仪",true,Angular:[.1,.2,.3],Gravity:[0,9.8,0],
            MeasurementNs:5000000,Segment:1,MatchedInterval:.005);
        samples.Stage(motion,100,8,1);
        var data=samples.Take();
        Check(data.Length==6&&data[1].MicroSi==9800000&&data[3].Usage==0x457&&
            data[3].MicroSi==100000&&data.All(v=>v.TimestampNs==5000000&&v.MatchedInterval==.005)&&
            samples.Take().Length==0,"motion history exactly once");
        samples.Stage(motion with {MeasurementNs=10000000},100,8,1);
        Check(samples.Take()[0].Ordinal==1,"batch ordinals");
        var sony=new PadReport("DSE");
        sony.Set(new(0,"DSE / 触摸板",true,Touch:[new(0,0,.2,.4),new(1,1,.8,.6)]));
        sony.Set(new(0,"DSE / Fn左",true));
        sony.Set(new(0,"DSE / 陀螺仪",true,Angular:[1,2,3],Gravity:[4,5,6]));
        var sonyFields=sony.Encode();
        Check(sonyFields.Count(x=>x.Kind is 6 or 7)==8&&sonyFields.Count(x=>x.Kind==4)==6&&
            sonyFields.Any(x=>x.Kind==5&&x.Usage==1),"DSE touch, Fn, IMU");

        foreach(string model in new[]{"DS4","DSE"}){
            var pad=new PadReport(model);
            string port=model+" / 触摸板";
            foreach(var (click,contact) in new[]{(true,false),(true,true),(false,true),(false,false)}){
                pad.Set(new(0,port,click||contact,Touch:contact?[new(1,53,.8,.2)]:[],TouchClick:click));
                var fields=pad.Encode();
                Check(fields.Any(f=>f.Kind==1)==click,model+" click independent of contact");
                Check(!fields.Any(f=>f.Kind==6)&&fields.Count(f=>f.Kind==7)==(contact?4:0),model+" slot assignment");
                if(contact)Check(fields.Any(f=>f.Kind==7&&f.Usage==0x51&&f.Normalized==53/127f)&&
                    fields.Any(f=>f.Kind==7&&f.Usage==48&&f.Normalized==.8f),model+" contact identity");
            }
        }

        static MappingSession Route(string source,string port,string input="{}",string output="{}"){
            var profile=new JsonObject{["params"]=new JsonObject{
                ["0|in|"+source]=JsonNode.Parse(input),["0|out|"+port]=JsonNode.Parse(output)},
                ["bindings"]=new JsonObject{["0"]=new JsonObject{["in"]=new JsonArray(source),["out"]=new JsonArray(port)}}};
            var doc=new JsonObject{["profile"]=0,["profiles"]=new JsonArray(profile),["names"]=new JsonArray("映射"),
                ["actionIds"]=new JsonArray(Guid.NewGuid().ToString())};
            var plan=DigitalCompiler.Compile(doc,"DSE",PadReport.Supports);
            return new(plan.Plan??throw new InvalidDataException(string.Join(",",plan.Reasons)),["A","B","R3"]);
        }
        using(var a=Route("A","DSE / 触摸板","""{"trigger":"双击","doubleMs":240}""",
            """{"touchOutput":{"mode":"click"}}""")){
            var pad=new PadReport("DSE");
            bool Clicked(ulong ms,int pressed){
                foreach(var e in a.Step(ms*1_000_000,new(){Keys=[pressed,0,0]}))pad.Set(e);
                return pad.Encode().Any(v=>v.Kind==1);
            }
            Check(!Clicked(1,1)&&!Clicked(11,0)&&Clicked(50,1)&&Clicked(60,0)&&!Clicked(150,0),
                "touch click survives report batching");
        }
        using(var a=Route("A","键盘 / Space")){
            Check(a.Step(1,new(){Keys=[1,0,0]}).Single().Down,"physical press");
            Check(a.Step(2,stop:true).Single().Down==false&&a.Step(3,stop:true).Count==0,"neutral on stop");
        }
        using(var a=Route("A","键盘 / Space","""{"trigger":"松开","releaseMs":350}""")){
            a.Step(1,new(){Keys=[1,0,0]});
            Check(a.Step(1_000_000,new(){Keys=[0,0,0]}).Single().Down,"release starts output");
            Check(a.Step(350_999_999).Count==0&&a.DeadlineNs==351_000_000,"release deadline");
            var end=a.Step(390_000_000).Single();
            Check(!end.Down&&end.AtUs==351000,"late wake preserves exact release timestamp");
            a.Step(400_000_000,new(){Keys=[1,0,0]});
            a.Step(401_000_000,new(){Keys=[0,0,0]});
            Check(!a.Step(500_000_000,stop:true).Single().Down&&a.Step(900_000_000).Count==0,
                "stop cancels remaining duration without another release");
        }
        using(var a=Route("LS X−","键盘 / Q","""{"axisBand":[-100,-30]}""")){
            Check(a.Step(1,new(){Values=[-16000]}).Single().Down,"negative axis");
            Check(!a.Step(2,new(){Values=[16500]}).Single().Down,"negative axis release");
        }
        using(var a=Route("LS","键盘 / 方向组:W,D,S,A")){
            var pair=a.Step(1,new(){Values=[23500,-23500]});
            Check(pair.Count==2&&pair.Any(e=>e.Port=="键盘 / W")&&pair.Any(e=>e.Port=="键盘 / D"),"up-right");
            Check(a.Step(2,new(){Values=[0,0]}).Count==2,"center");
        }
        using(var a=Route("↑","键盘 / 方向组:W,D,S,A")){
            Check(a.Step(1,new(){Directions=[1]}).Single().Port=="键盘 / W","hat up");
        }
        using(var a=Route("RT","DSE / R2","""{"axisBand":[0,100]}""")){
            Check(Math.Abs(a.Step(1,new(){Values=[0,0,0,0,-32768,0]}).Single().X-.5)<.001,"trigger half");
        }
        using(var a=Route("RS","鼠标 / 移动")){
            a.Step(1,new(){Values=[0,0,32767,0]});
            Check(a.DeadlineNs>1&&a.Step(10_000_001).Single().X==12,"continuous speed without new sample");
            a.Step(10_100_001,stop:true);
            Check(a.DeadlineNs==0,"timer cleared");
        }
        using(var a=Route("触摸板","键盘 / T","""{"touchInput":[{"area":{"x":0,"y":0,"w":50,"h":100},"op":{"type":"contact","trigger":"长按","hold":300}}]}""")){
            Check(a.Step(1,new(){TimeNs=1,Touch=[[.5,.2,1]]}).Count==0&&a.DeadlineNs==0,"shared touch edge");
            Check(a.Step(2,new(){TimeNs=2,Touch=[[.4,.2,1]]}).Count==0,"touch waits for hold");
            Check(a.Step(300000002).Single().Down,"touch hold");
            Check(!a.Step(300000003,new(){TimeNs=300000003}).Single().Down,"touch lift");
        }
        using(var a=Route("陀螺仪","鼠标 / 移动","""{"motion":{"mode":"简单"}}""",
            """{"analogOutput":{"route":"xy","paths":{"xy":{"mode":"angle","counts":36000}}}}""")){
            a.Step(1,new(){TimeNs=1});
            var e=a.Step(10_000_001,new(){TimeNs=10_000_001,Angular=[0,Math.PI,0]}).Single();
            Check(e.X==180&&e.Y==0,"°/s to counts");
        }
        using(var a=Route("陀螺仪","键盘 / E","""{"motion":{"mode":"姿态","gestures":{"2":{"threshold":15,"release":5,"hold":true}}}}""")){
            a.Step(1,new(){TimeNs=1});
            Check(a.Step(50_000_001,new(){TimeNs=50_000_001,Angular=[0,6,0]}).Single().Down,"pose press");
            Check(!a.Step(90_000_001,new(){TimeNs=90_000_001,Angular=[0,-3,0]}).Single().Down,"pose reverse");
        }
        using(var a=Route("陀螺仪","DSE / 陀螺仪","""{"motion":{"mode":"四元数","algorithm":"AxisRay","stages":{"flat":{"on":true,"filter":true,"peak":true}}}}""",
            """{"analogOutput":{"imuMode":"match","space":"world"}}""")){
            a.Step(1,new(){TimeNs=1});
            var e=a.Step(10_000_001,new(){TimeNs=10_000_001,Angular=[0,1,0],Gravity=[0,9.81,0]}).Single();
            // Screen right is negative world yaw in AxisRay.
            Check(e.Angular![1]<-.9&&e.Gravity![1]>9,"motion core projection and synthesis");
        }
    }
}
