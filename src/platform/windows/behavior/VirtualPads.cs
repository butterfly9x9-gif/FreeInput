using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using FreeInput.BehaviorMapping;

[StructLayout(LayoutKind.Sequential)]
internal readonly record struct PadField(ushort Page,ushort Usage,int Kind,int Value,float Normalized);

// This encoder is deliberately usable without loading the driver SDK.
internal sealed class PadReport(string model)
{
    static readonly Dictionary<string,(string name,string profile)> Models=new(){
        ["Xbox"]=("Xbox One","xbox-one-original"), ["DS4"]=("DualShock 4","dualshock-4-v2"),
        ["DSE"]=("DualSense Edge","dualsense-edge"), ["Switch 1"]=("Switch Pro","switch-pro-source-follow"),
        ["Switch 2"]=("Switch 2","switch2-pro-controller-composite-source-follow")
    };
    static readonly Dictionary<string,Dictionary<string,int[]>> Descriptors=
        JsonSerializer.Deserialize<Dictionary<string,Dictionary<string,int[]>>>(typeof(PadReport).Assembly.GetManifestResourceStream("FreeInput.outputDescriptors.json")!)!;
    readonly Dictionary<string,int[]> map=Descriptors[Models[model].name];
    internal string Profile=>Models[model].profile;
    readonly Dictionary<string,OutputChange> state=[];
    internal void Set(OutputChange e){
        string name=e.Address.Control;
        if(e.Down)state[name]=e;else state.Remove(name);
    }
    static string Role(string m,string key)=>key switch{
        "A" or "×"=>"face_a","B" or "○"=>"face_b","X" or "□"=>"face_x","Y" or "△"=>"face_y",
        "LB" or "L1" or "L"=>"left_bumper","RB" or "R1" or "R"=>"right_bumper",
        "ZL"=>"left_trigger_click","ZR"=>"right_trigger_click","L3"=>"left_stick_click","R3"=>"right_stick_click",
        "View"=>"view","Menu"=>"menu","Share"=>"share","Options"=>"options","静音"=>"mute","截图"=>"capture",
        "主页"=>m switch{"Switch 1"=>"guide","Switch 2"=>"home",_=>"ps"},
        "−"=>"back","+"=>"start","GL"=>"paddle_p2","GR"=>"paddle_p1","C"=>"misc1",
        "Fn左"=>"vendor_button_occurrence_1","Fn右"=>"vendor_button_occurrence_2",
        "背左"=>"vendor_button_occurrence_3","背右"=>"vendor_button_occurrence_4",
        "↑"=>"dpad_up","→"=>"dpad_right","↓"=>"dpad_down","←"=>"dpad_left",
        "触摸板"=>"touchpad_click",_=>""
    };
    internal static bool Supports(string port){
        var p=port.Split(" / ",2);
        if(p.Length!=2)return false;
        var (m,key)=(p[0],p[1]);
        if(m=="鼠标")return true; // Known mouse commands are checked by the compiler.
        if(m=="键盘")return key.StartsWith("方向组:")?
            key.Substring(4).Split(',').Select(Uri.UnescapeDataString).Where(DesktopOutputs.Supports).Distinct().Count()==4:DesktopOutputs.Supports(key);
        if(!Models.TryGetValue(m,out var model))return false;
        return key switch{
            "陀螺仪"=>m!="Xbox","LS" or "RS" or "↑" or "→" or "↓" or "←"=>true,
            "LT" or "RT" or "L2" or "R2"=>!m.StartsWith("Switch"),
            _=>Descriptors[model.name].ContainsKey(Role(m,key))
        };
    }
    readonly List<PadField> fields=[];
    internal List<PadField> Encode(){
        fields.Clear();
        void Add(string role,int kind,int raw=1,double value=1){
            var d=map[role];
            fields.Add(new((ushort)d[0],(ushort)(kind==5?d[3]:d[1]),kind,raw,(float)value));
        }
        foreach(string side in new[]{"left","right"}){
            bool left=side=="left";
            var stick=state.GetValueOrDefault(left?"LS":"RS");
            Add(side+"_stick_x",2,0,((stick?.X??0)+1)/2);
            Add(side+"_stick_y",2,0,((stick?.Y??0)+1)/2);
            if(map.ContainsKey(side+"_trigger")){
                var t=state.GetValueOrDefault(left?"LT":"RT")??state.GetValueOrDefault(left?"L2":"R2");
                Add(side+"_trigger",2,0,Math.Abs(t?.X??0));
            }
        }
        if(map.ContainsKey("dpad_hat")){
            int Axis(string a,string b)=>(state.ContainsKey(a)?1:0)-(state.ContainsKey(b)?1:0);
            int x=Axis("→","←"),y=Axis("↑","↓");
            if(x!=0||y!=0)Add("dpad_hat",3,((int)Math.Round(Math.Atan2(x,y)*4/Math.PI)+8)%8+(model=="Xbox"?1:0));
        }
        foreach(var (key,e) in state){
            if(key is "LS" or "RS" or "LT" or "RT" or "L2" or "R2")continue;
            if(map.ContainsKey("dpad_hat")&&"↑→↓←".Contains(key))continue;
            if(key=="陀螺仪"){
                for(int i=0;i<3;i++){
                    fields.Add(new(32,(ushort)(0x453+i),4,0,(float)(e.Gravity?[i]??0)));
                    fields.Add(new(32,(ushort)(0x457+i),4,0,(float)(e.Angular?[i]??0)));
                }
                continue;
            }
            if(key=="触摸板"){
                foreach(var t in e.Touch??[]){
                    int k=6+t.Slot;
                    fields.Add(new(13,0x42,k,1,1));
                    fields.Add(new(13,0x51,k,0,t.Id/127f));
                    fields.Add(new(1,48,k,0,(float)t.X));
                    fields.Add(new(1,49,k,0,(float)t.Y));
                }
                if(!e.TouchClick)continue;
            }
            var role=Role(model,key);
            Add(role,map[role][0]==0xff00?5:1);
        }
        return fields;
    }
}

// Matches OfficialBridge ABI 20009. Report fields describe held state. These
// six values describe one new measurement and are consumed exactly once.
[StructLayout(LayoutKind.Sequential)]
internal struct PadSample {
    public ushort Page,Usage;
    public int MicroSi;
    public ulong TimestampNs,HostArrivalNs,MeasurementNs,Segment;
    public ulong SourceLo,SourceHi,SourceInstance,ReportSequence;
    public ushort Ordinal;
    public byte Basis;
    public double MatchedSi,MatchedInterval;
    public ulong MotionId,TrajectorySegment;
}

internal sealed class PadMotion
{
    readonly PadSample[] fields=new PadSample[6];
    ulong lastSequence;
    ushort ordinal;
    bool pending;
    internal void Stage(OutputChange e,ulong arrival,ulong sequence,byte basis){
        if(e.Angular==null||e.Gravity==null||e.MeasurementNs==0)return;
        ordinal=lastSequence==sequence?(ushort)(ordinal+1):(ushort)0;
        lastSequence=sequence;
        for(int i=0;i<6;i++){
            double si=i<3?e.Gravity[i]:e.Angular[i-3];
            fields[i]=new PadSample {
                Page=32,Usage=(ushort)(i<3?0x453+i:0x457+i-3),
                MicroSi=checked((int)Math.Round(si*1_000_000)),
                TimestampNs=e.MeasurementNs,HostArrivalNs=arrival,MeasurementNs=e.MeasurementNs,
                Segment=e.Segment,SourceInstance=1,ReportSequence=sequence,Ordinal=ordinal,Basis=basis,
                MatchedSi=si,MatchedInterval=e.MatchedInterval
            };
        }
        pending=true;
    }
    internal PadSample[] Take(){
        if(!pending)return [];
        pending=false;
        return fields;
    }
}

internal sealed class VirtualPads : IDisposable
{
    const string Lib="OfficialBridge.dll";
    [DllImport(Lib)] static extern int mapper_hm203_version();
    [DllImport(Lib)] static extern int mapper_hm203_open(int slot,[MarshalAs(UnmanagedType.LPUTF8Str)]string id,
        [MarshalAs(UnmanagedType.LPUTF8Str)]string directory,int authorizeMaintenance);
    [DllImport(Lib)] static extern int mapper_hm203_submit(int slot,[In]PadField[] fields,int count,[In]PadSample[] samples,int sampleCount,int reset);
    [DllImport(Lib)] static extern int mapper_hm203_last_error([Out]byte[] data,int length);
    [DllImport(Lib)] static extern int mapper_hm203_close(int slot);
    readonly Dictionary<string,(int slot,PadReport report)> devices=[];
    static void Check(int result,string model){
        if(result==0)return;
        var bytes=new byte[2048];
        mapper_hm203_last_error(bytes,bytes.Length);
        throw new IOException($"{model} 虚拟输出失败 ({result}) "+Encoding.UTF8.GetString(bytes).TrimEnd('\0'));
    }
    internal void Open(string[] models,bool consent){
        if(models.Length==0)return;
        if(!consent||mapper_hm203_version()!=20009)throw new InvalidOperationException("未授权或虚拟手柄组件版本不匹配");
        foreach(var model in models){
            int slot=devices.Count;
            var pad=new PadReport(model);
            Check(mapper_hm203_open(slot,pad.Profile,Path.Combine(AppContext.BaseDirectory,"profiles"),1),model);
            devices[model]=(slot,pad);
            Submit(model,true);
        }
    }
    readonly Dictionary<string,PadMotion> sensors=[];
    ulong arrival,sequence;
    byte basis;
    internal void Observe(in FrameView frame){
        arrival=frame.Arrival;sequence=frame.Sequence;basis=checked((byte)frame.Basis);
    }
    void Submit(string model,bool reset=false){
        var (slot,pad)=devices[model];
        var fields=pad.Encode().ToArray();
        var samples=sensors.TryGetValue(model,out var sensor)?sensor.Take():[];
        Check(mapper_hm203_submit(slot,fields,fields.Length,samples,samples.Length,reset?1:0),model);
    }
    readonly HashSet<string> dirty=[];
    public void Apply(OutputChange change){
        var model=change.Address.Model;
        devices[model].report.Set(change);
        if(change.Angular!=null){
            if(!sensors.TryGetValue(model,out var motion))sensors[model]=motion=new();
            motion.Stage(change,arrival,sequence,basis);
        }else if(!change.Down&&change.Address.Control=="陀螺仪"){
            sensors.Remove(model);
            Submit(model,true);dirty.Remove(model);
            return;
        }
        // Preserve both edges of short taps, coalesce axes of the same sample.
        if(!change.Down||change.Angular==null&&change.Touch==null&&change.X==0&&change.Y==0){
            Submit(model);dirty.Remove(model);
        }else dirty.Add(model);
    }
    public void Flush(){foreach(var m in dirty)Submit(m);dirty.Clear();}
    public void Dispose(){
        Exception? error=null;
        foreach(var (model,(slot,_)) in devices){
            try{Check(mapper_hm203_submit(slot,[],0,[],0,1),model);}catch(Exception ex){error=ex;}
            try{Check(mapper_hm203_close(slot),model);}catch(Exception ex){error=ex;}
        }
        devices.Clear();
        if(error!=null)throw error;
    }
}
