using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

// Both auto-pairing and compilation resolve the same physical layout.
// Availability is separate: history may describe a currently absent device.
internal sealed class InputLayout
{
    readonly HashSet<string> digital;
    readonly HashSet<string>? available;
    readonly bool hasGravity,hasSurface;
    public string Device {get;}
    public JsonNode? Board {get;}

    public InputLayout(JsonObject profile,string? inputBoard=null,JsonNode? connected=null)
    {
        var controller=connected??profile["controller"];
        // Firmware descriptors use numeric capability flags, saved editor
        // snapshots can also contain booleans. Missing means offline/unknown.
        static bool Present(JsonNode? value)=>value is not JsonValue flag ||
            (flag.TryGetValue<bool>(out var yes)?yes:!flag.TryGetValue<int>(out var count)||count>0);
        hasGravity=Present(controller?["accel"]);
        hasSurface=Present(controller?["contacts"]);
        available=controller?["ports"]?.AsArray().Select(v=>v!.ToString()).ToHashSet(StringComparer.Ordinal);
        Device=inputBoard ?? controller?["kind"]?.ToString() ?? profile["layout"]?["device"]?.ToString() ?? "扩展 9 键";
        Board=profile["layout"]?["boards"]?[Device];
        digital=Board?["digital"]?.AsArray().Select(n=>n!.ToString()).ToHashSet() ?? [];
        digital.ExceptWith(Board?["raw"]?.AsArray().Select(n=>n!.ToString()) ?? []);
        if(Device.StartsWith("Switch",StringComparison.Ordinal))digital.UnionWith(["LT","RT"]);
    }

    bool Physical(string id)=>available==null || available.Contains(id) || available.Contains(id.TrimEnd('+','−'));

    public bool Available(string id)
    {
        var group=Board?["bundles"]?.AsArray().FirstOrDefault(g=>g.Text("id")==id);
        if(group==null)return Physical(id);
        // Unfilled seats are legal. Occupied seats must be physical inputs
        // because Layout::source reads fields, never other assemblies.
        if(group["members"] is not JsonArray seats)return false;
        var members=seats.Select(s=>s?.ToString()??"").Where(s=>s.Length>0).ToArray();
        return members.Length>0 && members.All(s=>!s.StartsWith("group-")&&!s.StartsWith("part-")&&
            TypeOf(s,null)!=null && Physical(s));
    }

    public string? Issue(string id,JsonNode? p)
    {
        if(id=="触摸板"){
            if(!hasSurface)return "当前设备没有可读取的触摸点";
            if(!BindingCompatibility.RawTouch(p)&&p?["touchInput"] is not JsonArray {Count:>0})
                return "请先选择触摸区域";
        }
        if(id=="陀螺仪"&&!hasGravity&&p?["motion"].Text("mode") is "姿态" or "穿透")
            return "姿态或六轴穿透需要加速度计";
        if(!Available(id))return id+" 在该手柄版本中不可用";
        var type=TypeOf(id,p);
        if(type is ChannelType.Axis or ChannelType.Trigger && p.Text("trigger","按下")!="按下")
            return id+" 已是模拟轴，无法直接复用"+p.Text("trigger")+"，请重新选择范围";
        if(type==ChannelType.Key && p?["axisBand"]!=null)
            return id+" 已是数字按键，无法复用轴范围，请确认触发方式";
        if(id=="陀螺仪" && p?["motion"]?["activation"] is JsonNode gate){
            var members=gate["members"] as JsonArray;
            IEnumerable<string> keys=members is {Count:>0}?members.Select(v=>v?.ToString()??""):
                gate.Text("key") is {Length:>0} key?[key]:[];
            foreach(string member in keys)
                if(member==id||!Available(member)||TypeOf(member,null)==null)
                    return "陀螺仪启停键不可用 · "+member;
        }
        if(p.Text("trigger")=="组合键" && p?["members"] is JsonArray chord)
            foreach(var m in chord)
                if(m==null||!Available(m.ToString())||TypeOf(m.ToString(),null)==null)
                    return "组合成员不可用 · "+m;
        return null;
    }

    public ChannelType? TypeOf(string id,JsonNode? p)
    {
        var group=Board?["bundles"]?.AsArray().FirstOrDefault(g=>g?["id"]?.ToString()==id);
        return id switch {
            "LS" or "RS" or "陀螺仪" or "触摸板"=>ChannelType.Signal,
            _ when group!=null=>group["shape"]?.ToString() switch {
                "trigger" when IsSwitch(group)=>ChannelType.Key,
                "trigger"=>ChannelType.Trigger,"bipolar"=>ChannelType.Axis,
                _ when p?["axisBand"]!=null=>ChannelType.Axis,
                _=>ChannelType.Signal
            },
            _ when id.Length>1&&(id.EndsWith('+')||id.EndsWith('−'))=>ChannelType.Axis,
            _ when id.StartsWith('帽')=>ChannelType.Key,
            "LT" or "RT" when !digital.Contains(id) => ChannelType.Trigger,
            "LS X" or "LS Y" or "RS X" or "RS Y" => ChannelType.Axis,
            "Share" or "Capture" or "C" or "SL1" or "SL2" or "SR1" or "SR2" => ChannelType.Key,
            "A" or "B" or "X" or "Y" or "LB" or "RB" or "View" or "Menu" or "L3" or "R3" or
            "↑" or "→" or "↓" or "←" or "M1" or "LT" or "RT" or "Mute" or "FnL" or "FnR" or "BackL" or "BackR" => ChannelType.Key,
            _ when id.Length==2 && id[0]=='P' && id[1] is >= '1' and <= '8' => ChannelType.Key,
            _ when id.StartsWith("HidButton",StringComparison.Ordinal) &&
                int.TryParse(id.AsSpan(9),out int n) && n is >=1 and <=1024 => ChannelType.Key,
            _ when id.StartsWith("HidAxis",StringComparison.Ordinal) &&
                int.TryParse(id.AsSpan(7),out int a) && a is >=1 and <=1024 => ChannelType.Axis,
            _ => null
        };
    }

    bool IsSwitch(JsonNode group){
        string root=group["members"]?[0]?.ToString()??"";
        if(root.Length==0)throw new NotSupportedException("扳机缺少输入源");
        if(root is not ("LT" or "RT" or "LS X" or "LS Y" or "RS X" or "RS Y") &&
            !root.StartsWith("HidAxis")&&!root.EndsWith('+')&&!root.EndsWith('−'))return true;
        return group["asButton"]?.GetValue<bool>()??digital.Contains(root);
    }

    public static (int Lower,int Upper) Band(string id,JsonNode? p,ChannelType type)
    {
        if(p?["axisBand"] is JsonArray band){
            if(band.Count!=2||band[0]==null||band[1]==null)throw new NotSupportedException(id+" 范围无效");
            int lo=band[0]!.GetValue<int>(),hi=band[1]!.GetValue<int>();
            if(lo>=hi||hi>100||lo<(type==ChannelType.Trigger?0:-100))
                throw new NotSupportedException(id+" 范围无效");
            return (lo,hi);
        }
        int threshold=p?["threshold"]?.GetValue<int>()??20;
        if(threshold is <0 or >99)throw new NotSupportedException(id+" 阈值越界");
        return id.EndsWith('−')?(-100,-threshold):(threshold,100);
    }

    // One physical input may expose multiple independently mapped gestures.
    public string Resource(string id, JsonNode? settings)
    {
        if(id=="触摸板"&&!BindingCompatibility.RawTouch(settings)&&settings?["touchInput"] is JsonArray {Count:1} rows)
            return TouchRegions.Resource(rows[0]);
        string slot = settings?["trigger"]?.ToString() ?? "按下";
        if (settings?["stickRanges"] is JsonArray ranges)
            slot = string.Join(";", ranges.Select(r => $"{r?["lo"]},{r?["hi"]},{r?["start"]},{r?["width"]}").Order(StringComparer.Ordinal));
        if (settings?["motion"]?["mode"]?.ToString()=="姿态" && settings["motion"]?["gestures"] is JsonObject poses)
            slot = "姿态:" + string.Join(",", poses.Select(p=>p.Key).Order(StringComparer.Ordinal));
        if (slot=="组合键" && settings?["members"] is JsonArray members)
            slot += string.Join(",", members.Select(m=>m!.ToString()).Order(StringComparer.Ordinal));
        if(TypeOf(id,settings) is ChannelType type && type is ChannelType.Axis or ChannelType.Trigger){
            var (lo,hi)=Band(id,settings,type);
            slot=$"[{lo},{hi}]";
        }
        return id.Length + ":" + id + slot;
    }
}
