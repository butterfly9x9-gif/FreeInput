using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

public sealed record BindingOption(string Id, JsonObject Settings);

// The latest snapshot keeps the legacy key. Previous settings are indexed
// inside this action, independent of its position in the editor.
public static class BindingHistory
{
    public static IEnumerable<BindingOption> Options(JsonObject history,int index,string side,string id)
    {
        var latest=history["settings"]?[$"{index}|{side}|{id}"]?.AsObject() ?? new JsonObject();
        yield return new(id,latest);
        if(history["variants"]?[$"{side}|{id}"] is not JsonArray prior)yield break;
        var seen=new List<JsonObject>{Effective(latest,side)};
        foreach(var value in prior)
        {
            var settings=value?.AsObject() ?? throw new InvalidDataException("缺少候选参数");
            var signature=Effective(settings,side);
            if(seen.Any(s=>JsonNode.DeepEquals(s,signature)))continue;
            seen.Add(signature);
            yield return new(id,settings);
        }
    }

    public static bool StillUnique(JsonObject history,int index,string side,string id,JsonObject saved)
    {
        var matches=Options(history,index,side,id).Take(2).ToArray();
        return matches.Length==1 && JsonNode.DeepEquals(Effective(matches[0].Settings,side),Effective(saved,side));
    }

    static JsonObject Effective(JsonObject p,string side)
    {
        var copy=p.DeepClone().AsObject();
        copy["threshold"]??=20;
        copy["gain"]??=100;
        copy["trigger"]??="按下";
        copy["hold"]??=400;
        if(side=="in")
        {
            string gesture=p["trigger"]?.ToString()??"按下";
            copy["trigger"]=gesture;
            if(copy["exclusive"]?.GetValue<bool>()!=true)copy.Remove("exclusive");
            if(gesture!="长按")copy.Remove("hold");
            if(gesture!="松开")copy.Remove("releaseMs");
            if(gesture!="双击")copy.Remove("doubleMs");
            if(gesture!="组合键")
                foreach(var k in new[]{"members","chordMs","order","any"})copy.Remove(k);
        }
        else if(copy["repeat"]?.GetValue<bool>()!=true)copy.Remove("hz");
        return copy;
    }

    // The matching graph has one key per candidate. Reserve all members
    // of explicit groups; leave competing compound choices to the player.
    public static HashSet<int> ReserveGroups(HashSet<string> reserved,
        Dictionary<int,BindingOption[]> choices)
    {
        var contenders=choices.SelectMany(pair=>pair.Value
            .Where(o=>o.Id.StartsWith("键盘 / ",StringComparison.Ordinal))
            .SelectMany(o=>OutputPorts.Expand(o.Id,o.Settings).Select(key=>(index:pair.Key,o.Id,key)))).ToArray();
        foreach(var c in contenders)
            if(reserved.Contains(c.key))reserved.Add(c.Id);
        return contenders.Where(c=>!reserved.Contains(c.Id)).GroupBy(c=>c.key)
            .Where(g=>g.Any(c=>OutputPorts.IsGroup(c.Id))&&g.Select(c=>c.Id).Distinct().Skip(1).Any()
                &&g.Select(c=>c.index).Distinct().Skip(1).Any())
            .SelectMany(g=>g.Select(c=>c.index)).ToHashSet();
    }
}
