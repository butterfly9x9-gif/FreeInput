using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

public enum Gesture { Press, Release, Hold, Double, Chord, Range, Pulse }
public enum ChordOrder { Held, Unordered, Ordered }
public enum ChannelType { Key, Trigger, Axis, Signal }
public enum Destination { Keyboard, MouseButton, Wheel, PadButton, Stream }

public sealed record Channel(string Id, ChannelType Type)
{
    [System.Text.Json.Serialization.JsonIgnore] public JsonNode? Settings {get;init;}
}
public sealed record Target(string Id, Destination Type, int Action=-1, JsonNode? Settings=null)
{
    public string Token=>Action<0?Id:$"@{Action}|{Id}";
}
public sealed record InputRule(int Action, int Channel, Gesture Gesture, bool Exclusive,
    int DurationMs, int Lower, int Upper, ChordOrder Order, bool Any, int[] Members);
public sealed record OutputRule(int Action, int Target, bool Latch, int Hz, int Notches);
public sealed record DigitalPlan(Guid[] Actions, Channel[] Channels, Target[] Targets,
    InputRule[] Inputs, OutputRule[] Outputs)
{
    // A pad is addressed by model. Browsing preferences and history are not routes.
    public JsonNode? Board {get;init;}
    public JsonNode? Calibration {get;init;}
    public JsonNode? Surface {get;init;}
    public string Device {get;init;}="";
    public string[] VirtualPads => Targets.Where(t=>t.Type==Destination.PadButton ||
        (t.Type==Destination.Stream && !t.Id.StartsWith("键盘 / ") && !t.Id.StartsWith("鼠标 / ")))
        .Select(t=>t.Id.Split(" / ",2)[0]).Distinct(StringComparer.Ordinal).ToArray();
}
public sealed record PlanResult(DigitalPlan? Plan, List<string> Reasons)
{
    // Per-action diagnostics for the editor. One-sided drafts stay quiet.
    public Dictionary<int,string> Issues {get;init;}=[];
}

// Resolve only current, confirmed bindings. This boundary owns the translation
// from editor port identifiers to runtime slots. Display labels never enter it.
public sealed class DigitalCompiler
{
    readonly List<Guid> actions = [];
    readonly List<Channel> channels = [];
    readonly List<Target> targets = [];
    readonly List<InputRule> inputs = [];
    readonly List<OutputRule> outputs = [];
    readonly InputLayout layout;
    readonly BindingCompatibility compatibility;
    readonly JsonNode settings;
    readonly JsonNode? surface;
    readonly TouchRegions touchRegions;
    readonly List<string> reasons = [];

    DigitalCompiler(JsonObject profile,string? inputBoard,Func<string,bool>? supports,JsonNode? connected)
    {
        settings=profile["params"]!;
        surface=profile["touchBoard"];
        touchRegions=new(profile);
        layout=new(profile,inputBoard,connected);
        compatibility=new(layout,supports);
    }

    static int Slot<T>(List<T> table,T value)
    {
        int slot=table.IndexOf(value);
        if (slot>=0) return slot;
        table.Add(value);
        return table.Count-1;
    }

    static int Read(JsonNode? p,string key,int fallback,int min,int max)
    {
        int value=p?[key]?.GetValue<int>() ?? fallback;
        if (value<min || value>max) throw new NotSupportedException(key+" 参数越界");
        return value;
    }

    int Source(string id,JsonNode? p=null,bool member=false)
    {
        var type=layout.TypeOf(id,p)??throw new NotSupportedException(id+" 输入尚未接入");
        if(!layout.Available(id))throw new NotSupportedException(id+" 在该手柄版本中不可用");
        if(member)type=ChannelType.Key;
        return Slot(channels,new Channel(id,type){Settings=type==ChannelType.Signal?p:null});
    }

    // The recognizer arbitrates gestures by physical channel. Contact and
    // click are separate signals, even when their region geometry is identical.
    int TouchSource(JsonNode item)
    {
        var resolved=touchRegions.ForChannel(item);
        var area=item["area"].Text("id");
        var type=item["op"].Text("type");
        if(area.Length!=0 && type is "contact" or "click"){
            for(int i=0;i<channels.Count;i++){
                if(channels[i].Id!="触摸板")continue;
                var peer=TouchRegions.ChannelItem(channels[i]);
                if(peer?["area"].Text("id")==area && peer["op"].Text("type")==type)return i;
            }
        }
        return Source("触摸板",new JsonObject{["touchInput"]=new JsonArray(resolved)});
    }

    void Input(int action,string id,JsonNode? p)
    {
        if(layout.Issue(id,p) is string issue)throw new NotSupportedException(issue);
        if(id=="触摸板"){
            bool raw=BindingCompatibility.RawTouch(p);
            if(surface?["raw"] is JsonValue flag&&flag.GetValue<bool>()!=raw)
                throw new NotSupportedException("当前触摸板模式已暂停该绑定");
            if(raw)touchRegions.CheckRaw();
            if(!raw&&p?["touchInput"] is JsonArray {Count:>0} items){
                foreach(var item in items){
                    if(item==null)throw new NotSupportedException("缺少触摸区域");
                    int source=TouchSource(item);
                    if(item["op"].Text("type")=="swipe")
                        inputs.Add(new(action,source,Gesture.Pulse,false,0,0,0,0,false,[]));
                    else Subscribe(action,id,source,item["op"]);
                }
                return;
            }
        }
        int channel=Source(id,p);
        if (channels[channel].Type is ChannelType.Axis or ChannelType.Trigger)
        {
            var (lo,hi)=InputLayout.Band(id,p,channels[channel].Type);
            inputs.Add(new(action,channel,Gesture.Range,false,0,lo*100,hi*100,0,false,[]));
            return;
        }
        Subscribe(action,id,channel,p);
    }

    void Subscribe(int action,string id,int channel,JsonNode? p){
        var gesture=(p?["trigger"]?.ToString() ?? "按下") switch {
            "按下"=>Gesture.Press, "松开"=>Gesture.Release, "长按"=>Gesture.Hold,
            "双击"=>Gesture.Double, "组合键"=>Gesture.Chord,
            _=>throw new NotSupportedException(id+" 触发条件无效")
        };
        int duration=gesture switch {
            Gesture.Release=>Read(p,"releaseMs",100,10,2000),
            Gesture.Hold=>Read(p,"hold",400,100,1500),
            Gesture.Double=>Read(p,"doubleMs",300,100,1500),
            Gesture.Chord=>Read(p,"chordMs",80,1,2000),
            _=>0
        };
        var order=ChordOrder.Held;
        int[] members=[];
        if (gesture==Gesture.Chord)
        {
            order=(p?["order"]?.ToString() ?? "held") switch {
                "held"=>ChordOrder.Held,"ordered"=>ChordOrder.Ordered,"unordered"=>ChordOrder.Unordered,
                _=>throw new NotSupportedException("组合顺序无效")
            };
            members=p?["members"]?.AsArray().Select(m=>Source(m!.ToString(),member:true)).ToArray() ?? [];
            if(members.Length==0 || members.Any(k=>channels[k].Id==id) || members.Distinct().Count()!=members.Length)
                throw new NotSupportedException("请检查组合成员");
        }
        inputs.Add(new(action,channel,gesture,p?["exclusive"]?.GetValue<bool>()==true,
            duration,0,0,order,p?["any"]?.GetValue<bool>()==true,members));
    }

    void Output(int action,string id,JsonNode? p)
    {
        var kind=OutputPorts.Kind(id,p)??throw new NotSupportedException(id+" 输出尚未接入");
        // Settings for inactive touch modes are retained by the editor only.
        var effect=kind!=Destination.Stream?p:OutputPorts.IsClick(id,p)?p?["touchOutput"]:null;
        int hz=effect.Flag("repeat") ? Read(effect,"hz",8,1,20) : 0;
        int wheel=kind==Destination.Wheel ? Read(p,"notches",1,1,12)*(id=="鼠标 / 滚轮上"?1:-1) : 0;
        var target=kind==Destination.Stream?new Target(id,kind,action,p):new Target(id,kind);
        outputs.Add(new(action,Slot(targets,target),wheel==0 && effect.Flag("latch"),hz,wheel));
    }

    public static PlanResult Compile(JsonObject doc,string? inputBoard=null,Func<string,bool>? supports=null,JsonNode? connected=null)
    {
        if(doc["profiles"] is not JsonArray profiles || doc["profile"] is not JsonValue active ||
            !active.TryGetValue<int>(out int selected) || selected<0 || selected>=profiles.Count ||
            profiles[selected] is not JsonObject profile)throw new InvalidDataException("当前配置索引无效");
        var compiler=new DigitalCompiler(profile,inputBoard,supports,connected);
        var invalid=new Dictionary<int,string>();
        foreach(var (index,row) in profile["bindings"]!.AsObject())
        {
            var sources=row!["in"]!.AsArray();
            var targets=row["out"]!.AsArray();
            if(sources.Count+targets.Count==0)continue;
            int i=int.Parse(index);
            string name=doc["names"]![i]!.ToString();
            if(sources.Count==0 || targets.Count==0)
            {
                compiler.reasons.Add(name+" · 缺少"+(sources.Count==0?"输入":"输出"));
                continue;
            }
            int action=compiler.actions.Count;
            int nc=compiler.channels.Count,nt=compiler.targets.Count,ni=compiler.inputs.Count,no=compiler.outputs.Count,issues=compiler.reasons.Count;
            compiler.actions.Add(Guid.Parse(doc["actionIds"]![i]!.ToString()));
            void Collect(JsonArray items,string side,Action<int,string,JsonNode?> add)
            {
                foreach(var port in items)
                {
                    try { add(action,port!.ToString(),compiler.settings[$"{index}|{side}|{port}"]); }
                    catch(Exception ex) when (ex is NotSupportedException or InvalidOperationException or ArgumentException or FormatException)
                    {compiler.reasons.Add(name+" · "+ex.Message);}
                }
            }
            Collect(sources,"in",compiler.Input);
            Collect(targets,"out",(a,id,p)=>{
                foreach(var input in sources){
                    var key=input!.ToString();
                    var issue=compiler.compatibility.Issue(key,compiler.settings[$"{index}|in|{key}"],id,p);
                    if(issue!=null)throw new NotSupportedException(issue);
                }
                compiler.Output(a,id,p);
            });
            // Exclude an invalid action as a unit. Never drop a chord member
            // or silently deliver just one of a player's multiple outputs.
            if(compiler.reasons.Count!=issues){
                invalid[i]=compiler.reasons[issues];
                compiler.actions.RemoveAt(action);
                compiler.channels.RemoveRange(nc,compiler.channels.Count-nc);
                compiler.targets.RemoveRange(nt,compiler.targets.Count-nt);
                compiler.inputs.RemoveRange(ni,compiler.inputs.Count-ni);
                compiler.outputs.RemoveRange(no,compiler.outputs.Count-no);
            }
        }
        TouchRegions.LinkSwipes(compiler.channels);
        if(compiler.actions.Count==0)return new(null,compiler.reasons){Issues=invalid};
        return new(new([..compiler.actions],[..compiler.channels],[..compiler.targets],
            [..compiler.inputs],[..compiler.outputs]){Board=compiler.layout.Board,Device=compiler.layout.Device,Calibration=profile["stickCalibration"],Surface=profile["touchBoard"]},compiler.reasons){Issues=invalid};
    }
}
