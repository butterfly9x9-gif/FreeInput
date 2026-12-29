using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

// A projection, never the authoritative workspace. The V1 desktop schema
// can only represent a subset of the editor. Never emit a partial profile.
public sealed record Projection(JsonObject? Profile, List<string> Reasons);
public static class DesktopProfile
{
    static readonly string[] Buttons = ["A","B","X","Y","LB","RB","View","Menu","L3","R3"];
    static readonly string[] Mouse = ["左键","右键","中键","侧键1","侧键2"];
    static readonly Dictionary<string,int> Keys = new() {
        ["Esc"]=27, ["Space"]=32, ["Enter"]=13, ["Tab"]=9, ["Backspace"]=8, ["Delete"]=46,
        ["↑"]=38, ["←"]=37, ["↓"]=40, ["→"]=39, ["Home"]=36, ["End"]=35, ["Insert"]=45,
        ["Ctrl"]=162, ["RCtrl"]=163, ["Shift"]=160, ["RShift"]=161, ["Alt"]=164, ["RAlt"]=165,
        ["Win"]=91, ["RWin"]=92, ["Menu"]=93, ["Ins"]=45, ["Del"]=46, ["Back"]=8, ["Caps"]=20,
        ["PrtSc"]=44, ["ScrLk"]=145, ["Pause"]=19, ["PgUp"]=33, ["PgDn"]=34,
        [";"]=186, ["="]=187, [","]=188, ["-"]=189, ["."]=190, ["/"]=191, ["`"]=192,
        ["["]=219, ["\\"]=220, ["]"]=221, ["'"]=222
    };

    static JsonObject Target(string id, JsonNode? options)
    {
        if (options?["repeat"]?.GetValue<bool>() == true || options?["latch"]?.GetValue<bool>() == true)
            throw new NotSupportedException("连发或切换保持");
        var fields = id.Split(" / ", 2);
        if (fields.Length == 2)
        {
            string key = fields[1];
            int m = Array.IndexOf(Mouse,key);
            if (fields[0] == "鼠标" && m >= 0)
                return new() { ["kind"]="mouse_button", ["code"]=m+1 };
            if (fields[0] == "键盘")
            {
                int code = Keys.GetValueOrDefault(key);
                if (key.Length == 1 && char.IsAsciiLetterOrDigit(key[0])) code = char.ToUpperInvariant(key[0]);
                if (key.StartsWith('F') && int.TryParse(key.AsSpan(1),out int n) && n is >= 1 and <= 12) code = 111+n;
                if (code > 0) return new() { ["kind"]="keyboard", ["code"]=code };
            }
        }
        throw new NotSupportedException(id);
    }

    static JsonObject Digital(string id)
    {
        int channel = Array.IndexOf(Buttons,id);
        if (channel >= 0) return new() { ["kind"]="button", ["channel"]=channel };
        int direction = "↑→↓←".IndexOf(id, StringComparison.Ordinal);
        if (id.Length == 1 && direction >= 0)
            return new() { ["kind"]="hat", ["channel"]=0, ["hat_mask"]=1 << direction };
        throw new NotSupportedException(id);
    }

    static void Source(JsonObject entry, string id, JsonNode? p)
    {
        if (id is "LT" or "RT")
        {
            var band = p?["axisBand"]?.AsArray();
            double threshold = band?[0]?.GetValue<double>() ?? p?["threshold"]?.GetValue<double>() ?? 20;
            if (threshold <= 0 || threshold >= 100 || (band?[1]?.GetValue<double>() ?? 100) != 100)
                throw new NotSupportedException(id + " 自定义区间");
            entry["source"] = new JsonObject { ["kind"]="axis", ["channel"]=id=="LT"?4:5 };
            entry["axis_digital"] = new JsonObject { ["domain"]="unipolar", ["direction"]=1, ["threshold"]=threshold/100 };
            return;
        }
        entry["source"] = Digital(id);
        string trigger = p?["trigger"]?.ToString() ?? "按下";
        long Ns(string name,int fallback) => (p?[name]?.GetValue<int>() ?? fallback)*1_000_000L;
        var behavior = new JsonObject {
            ["action"]= trigger switch {
                "按下"=>"press", "长按"=>"hold", "双击"=>"double", "组合键"=>"chord",
                _ => throw new NotSupportedException(trigger)
            },
            ["arbitration"]=p?["exclusive"]?.GetValue<bool>() == true ? "exclusive" : "independent",
            ["hold_ns"]=Ns("hold",400), ["double_ns"]=Ns("doubleMs",300),
            ["chord_ns"]=Ns("chordMs",80), ["chord"]=new JsonArray()
        };
        if (trigger=="组合键")
        {
            if (p?["members"] is not JsonArray members || members.Count == 0)
                throw new NotSupportedException("组合成员尚未选定");
            foreach (var member in members) behavior["chord"]!.AsArray().Add(Digital(member!.ToString()));
            behavior["chord_mode"]=p["order"]?.ToString() ?? "held";
            behavior["chord_match"]=p["any"]?.GetValue<bool>() == true ? "any" : "all";
            behavior["chord_window_ns"]=behavior["chord_mode"]!.ToString()=="held" ? 0L : Ns("chordMs",80);
        }
        entry["button_behavior"]=behavior;
    }

    public static Projection Compile(JsonObject doc)
    {
        var profile = Workspace.Active(doc);
        var settings = profile["params"]!;
        string device = profile["layout"]?["device"]?.ToString() ?? "扩展 9 键";
        var board = profile["layout"]?["boards"]?[device];
        var bindings = new JsonArray();
        var reasons = new HashSet<string>();
        var gestures = new Dictionary<string,List<JsonObject>>();
        foreach (var (index,row) in profile["bindings"]!.AsObject())
        {
            var inputs = row!["in"]!.AsArray();
            var outputs = row["out"]!.AsArray();
            string name = doc["names"]![int.Parse(index)]!.ToString();
            if ((inputs.Count == 0) != (outputs.Count == 0)) reasons.Add(name + " · 缺少" + (inputs.Count == 0 ? "输入" : "输出"));
            foreach (var input in inputs)
            foreach (var output in outputs)
            {
                try
                {
                    var entry = new JsonObject {
                        ["id"]=bindings.Count+1, ["enabled"]=true, ["priority"]=0,
                        ["condition"]=new JsonObject { ["mode"]="direct", ["threshold_ns"]=250000000,
                            ["layer"]=null, ["chord_buttons"]=new JsonArray() },
                        ["processing"]=null, ["axis_digital"]=null, ["axis_motion"]=null
                    };
                    var source = input!.ToString();
                    if (source is "LT" or "RT" && board?["digital"]?.AsArray().Any(x => x?.ToString()==source)==true
                        && board["raw"]?.AsArray().Any(x => x?.ToString()==source)!=true)
                        throw new NotSupportedException(source+" 按键扳机");
                    Source(entry, source, settings[$"{index}|in|{input}"]);
                    entry["target"]=Target(output!.ToString(), settings[$"{index}|out|{output}"]);
                    if (entry["button_behavior"] is JsonObject gesture && gesture["action"]!.ToString()!="chord")
                    {
                        if (!gestures.TryGetValue(source,out var group)) gestures[source]=group=[];
                        group.Add(gesture);
                    }
                    bindings.Add(entry);
                }
                catch (NotSupportedException e) { reasons.Add(name + " · 尚未转换 " + e.Message); }
            }
        }
        // The legacy core runs one timer set per physical button. Read each
        // timer from its owning gesture, never from an unrelated row's defaults.
        foreach (var (source,group) in gestures)
        {
            void Share(string action,string field,string label)
            {
                var owners = group.Where(g => g["action"]!.ToString()==action).ToArray();
                var value = (owners.FirstOrDefault() ?? group[0])[field]!;
                if (owners.Any(g => !JsonNode.DeepEquals(value,g[field])))
                    reasons.Add(source + " · 核心不支持同键的多种" + label);
                foreach (var g in group) g[field]=value.DeepClone();
            }
            Share("press","arbitration","触发时机");
            Share("hold","hold_ns","长按时长");
            Share("double","double_ns","双击间隔");
            foreach (var g in group) g["chord_ns"]=80000000L;
        }
        if (reasons.Count > 0 || bindings.Count == 0) return new(null, reasons.ToList());
        return new(new() {
            ["schema_version"]=1, ["id"]="freeinput-orbit", ["name"]=profile["name"]!.ToString(),
            ["basic_controls"]=new JsonObject { ["layers"]=new JsonArray(), ["bindings"]=bindings }
        }, []);
    }
}
