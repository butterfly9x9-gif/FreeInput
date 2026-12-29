using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

public sealed record Pending(int Index, string Side, string Kind, string[] Available, int[] Rivals,
    BindingOption[]? Options=null);

/// Keep the editor's full document (layouts, gestures, ranges and parameters).
/// Only the active profile participates. History is never consumed by solving.
public static class Workspace
{
    static readonly string[] Sides = ["in", "out"];
    static JsonObject Object(JsonNode? node) => node as JsonObject ?? throw new InvalidDataException("配置对象格式错误");
    static string[] Ports(JsonObject binding, string side)
    {
        if(binding[side] is not JsonArray ports)throw new InvalidDataException("缺少输入或输出列表");
        var ids=ports.Select(n=>n?.GetValue<string>()??"").ToArray();
        if (ids.Any(string.IsNullOrWhiteSpace) || ids.Distinct().Count() != ids.Length)
            throw new InvalidDataException("存在空白或重复的控件");
        return ids;
    }

    public static JsonObject Active(JsonObject doc)
    {
        if(doc["profiles"] is not JsonArray profiles || doc["profile"] is not JsonValue active ||
           !active.TryGetValue<int>(out int index) || index<0 || index>=profiles.Count)
            throw new InvalidDataException("当前配置索引无效");
        return Object(profiles[index]);
    }

    public static void Validate(JsonObject doc)
    {
        if (doc["names"] is not JsonArray { Count: >0 } names ||
            names.Any(n=>string.IsNullOrWhiteSpace(n?.GetValue<string>())))
            throw new InvalidDataException("行为名称无效");
        int length=names.Count;
        if (doc["actionIds"]!=null && (doc["actionIds"] is not JsonArray ids ||
            ids.Count!=length || ids.Select(v=>Guid.Parse(v?.ToString()??"")).Distinct().Count()!=length))
            throw new InvalidDataException("行为标识缺失或重复");
        void Check(JsonObject rows)
        {
            foreach (var (key, value) in rows)
            {
                if (!int.TryParse(key, out int i) || i < 0 || i >= length || key != i.ToString())
                    throw new InvalidDataException("绑定引用了不存在的行为");
                foreach (var side in Sides) Ports(Object(value), side);
            }
        }
        Check(Object(doc["history"]));
        Active(doc);
        foreach (var p in doc["profiles"]!.AsArray())
        {
            var profile=Object(p);
            Check(Object(profile["bindings"]));
            Object(profile["params"]);
        }
    }

    public static List<Pending> Reconcile(JsonObject doc,string? inputBoard=null,Func<string,bool>? supports=null,JsonNode? connected=null)
    {
        Validate(doc);
        doc["actionIds"] ??= new JsonArray(doc["names"]!.AsArray()
            .Select(_ => (JsonNode?)Guid.NewGuid().ToString()).ToArray());
        var profile = Active(doc);
        var bindings = Object(profile["bindings"]);
        var parameters = Object(profile["params"]);
        var layout = new InputLayout(profile,inputBoard,connected);
        var compatibility=new BindingCompatibility(layout,supports);
        var history = Object(doc["history"]);
        var pending = new List<Pending>();
        var rows = bindings.ToDictionary(x => int.Parse(x.Key), x => Object(x.Value));
        foreach (var (i,row) in rows)
        {
            foreach (var side in Sides)
            {
                // Snapshot defaults as well as customized bindings. A later
                // edit in another profile must not change a saved action.
                foreach (string port in Ports(row,side))
                {
                    string key = $"{i}|{side}|{port}";
                    parameters[key] ??= history[i.ToString()]?["settings"]?[key]?.DeepClone() ?? new JsonObject();
                }
                if (row["auto"]?[side] is JsonValue id && Ports(row, side).SequenceEqual([id.GetValue<string>()])
                    && history[i.ToString()] is JsonObject source
                    && JsonNode.DeepEquals(row["auto"]?["choices"],source[side])
                    && BindingHistory.StillUnique(source,i,side,id.ToString(),Object(parameters[$"{i}|{side}|{id}"])))
                    row[side] = new JsonArray();
            }
            row.Remove("auto");
        }

        foreach (var side in Sides)
        {
            string Resource(string id,JsonNode? settings) =>
                side=="out"?id:layout.Resource(id,settings);
            var requests = new List<Request>();
            var reserved = new HashSet<string>();
            var choices = new Dictionary<int,BindingOption[]>();
            string Key(int i, string id) => $"{i}|{side}|{id}";
            JsonNode? Settings(int i, string id) => parameters[Key(i,id)] ?? history[i.ToString()]?["settings"]?[Key(i,id)];
            foreach (var (i,row) in rows)
            {
                var ports = Ports(row, side);
                foreach (string id in ports){
                    var settings=Settings(i,id);
                    if(side=="in"&&id=="触摸板"&&!BindingCompatibility.RawTouch(settings)&&settings?["touchInput"] is JsonArray items)
                        reserved.UnionWith(items.Select(TouchRegions.Resource));
                    else reserved.Add(Resource(id,settings));
                    if(side=="out"&&OutputPorts.IsGroup(id))
                        reserved.UnionWith(OutputPorts.Expand(id,settings));
                }
                if (ports.Length != 0 || Ports(row, side == "in" ? "out" : "in").Length == 0) continue;
                if (side=="out" && row["deferOut"]?.GetValue<bool>()==true) continue;
                if (row["cleared" + side]?.GetValue<bool>() == true || history[i.ToString()] is not JsonObject h) continue;
                bool Compatible(BindingOption option){
                    var other=side=="in"?"out":"in";
                    return Ports(row,other).All(id=>{
                        var bound=parameters[$"{i}|{other}|{id}"];
                        string source=side=="in"?option.Id:id;
                        var input=side=="in"?option.Settings:bound;
                        // A missing custom layout may still be restored by the editor.
                        bool restore=side=="in" && (source.StartsWith("group-")||source.StartsWith("part-"))
                            && layout.TypeOf(source,input)==null;
                        if(!restore&&layout.Issue(source,input)!=null)return false;
                        return compatibility.Issue(source,input,side=="in"?id:option.Id,
                            side=="in"?bound:option.Settings)==null;
                    });
                }
                var options = Ports(h, side).SelectMany(id=>BindingHistory.Options(h,i,side,id))
                    .Where(Compatible).ToArray();
                if (options.Length == 0) continue;
                // These ports need the editor's layout / overlap and mode checks.
                if (options.Any(x => NeedsEditor(x.Id, side, x.Settings, rows, Settings, profile["touchBoard"])))
                {
                    pending.Add(new(i, side, "review", options.Select(o=>o.Id).Distinct().ToArray(), [],options));
                    continue;
                }
                choices[i]=options;
                var keys = options.Select(o=>Resource(o.Id,o.Settings)).Distinct().ToArray();
                requests.Add(new(i, keys));
            }
            // Resolve a batch against one consistent snapshot. Two simultaneous
            // auto-fills must not bypass the mode switch confirmation.
            if(side=="out"){
                var review=BindingHistory.ReserveGroups(reserved,choices);
                foreach(int index in review){
                    var options=choices[index];
                    pending.Add(new(index,side,"review",options.Select(o=>o.Id).Distinct().ToArray(),[],options));
                }
                requests.RemoveAll(r=>review.Contains(r.Index));
            }
            var decisions=Resolver.Solve(requests.ToArray(), reserved).ToArray();
            var gyroModes=decisions.Where(d=>d.Selected!=null)
                .SelectMany(d=>choices[d.Index].Where(o=>o.Id=="陀螺仪" &&
                    Resource(o.Id,o.Settings)==d.Selected))
                .Select(o=>Mode(o.Settings)).Distinct().ToArray();
            foreach (var result in decisions)
            {
                int i = result.Index;
                var eligible=choices[i].Where(o=>result.Selected is string resource
                    ? Resource(o.Id,o.Settings)==resource
                    : result.Available.Contains(Resource(o.Id,o.Settings))).ToArray();
                if(side=="in" && gyroModes.Length>1 && eligible.Any(o=>o.Id=="陀螺仪"))
                {
                    pending.Add(new(i,side,"review",eligible.Select(o=>o.Id).Distinct().ToArray(),[],eligible));
                    continue;
                }
                if (result.Selected==null || eligible.Length!=1)
                {
                    var available = eligible.Select(o=>o.Id).Distinct().ToArray();
                    bool clash = available.Length == 0 || (available.Length == 1 && result.Rivals.Length != 0);
                    pending.Add(new(i, side, clash ? "conflict" : "choice", available, result.Rivals,eligible));
                    continue;
                }
                string id = eligible[0].Id;
                rows[i][side] = new JsonArray(id);
                rows[i]["auto"] = new JsonObject { [side] = id, ["choices"] = history[i.ToString()]![side]!.DeepClone() };
                var key = Key(i,id);
                parameters[key] = eligible[0].Settings.DeepClone();
            }
        }
        return pending;
    }

    static string Mode(JsonNode? p) => p?["motion"]?["mode"]?.ToString() ?? "简单";
    static bool NeedsEditor(string id, string side, JsonNode? settings, Dictionary<int,JsonObject> rows,
        Func<int,string,JsonNode?> read,JsonNode? board)
    {
        if (id.StartsWith("group-") || id.StartsWith("part-")) return true;
        if(side=="in"&&id=="触摸板")return !TouchRegions.CanRestore(board,settings);
        if (side != "in" || id != "陀螺仪") return false;
        return rows.Any(x => Ports(x.Value, side).Contains(id) && Mode(read(x.Key,id)) != Mode(settings));
    }

}
