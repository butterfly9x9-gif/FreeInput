using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

// A binding stores a snapshot, but the board owns the region type. Compare
// identities, never geometry. Two overlapping regions may have identical bounds.
internal sealed class TouchRegions
{
    readonly Dictionary<string,string> types=[];
    readonly HashSet<(string Region,string Signal,string Trigger)> used=[];
    readonly HashSet<string> conflicts=[];
    readonly Dictionary<string,string> swipeWays=[];
    int rawOwners;

    public TouchRegions(JsonObject profile)
    {
        if(profile["touchBoard"]?["zones"] is JsonArray zones)
            foreach(var zone in zones)
                if(zone.Text("id") is {Length:>0} id && zone?["input"].Text("type") is {Length:>0} type)
                    types[id]=type;
        foreach(var (index,row) in profile["bindings"]!.AsObject()){
            if(row?["in"] is not JsonArray ports || !ports.Any(v=>v?.ToString()=="触摸板"))continue;
            var settings=profile["params"]?[$"{index}|in|触摸板"];
            if(BindingCompatibility.RawTouch(settings)){rawOwners++;continue;}
            if(settings?["touchInput"] is not JsonArray items)continue;
            foreach(var item in items){
                var id=item?["area"].Text("id");
                if(string.IsNullOrEmpty(id))continue; // Older unlabelled snapshots
                var op=item?["op"];
                var signal=op.Text("type","contact");
                types.TryAdd(id,signal);
                var trigger=signal switch{
                    "contact" or "click"=>op.Text("trigger","按下"),
                    "stick" or "delta" when op?["range"]!=null=>op.Text("id"),
                    "swipe"=>SwipeSlot(id,op!),
                    _=>""
                };
                if(types[id]!=signal||!used.Add((id,signal,trigger)))conflicts.Add(id);
            }
        }
    }

    string SwipeSlot(string id,JsonNode op)
    {
        var ways=op.Text("ways","4");
        if(!int.TryParse(op["direction"]?.ToString()??"0",out int direction))conflicts.Add(id);
        swipeWays.TryAdd(id,ways);
        if(swipeWays[id]!=ways||ways is not ("4" or "8" or "free")||direction is <0 or >7||
            (ways=="4"&&direction%2!=0))conflicts.Add(id);
        return ways=="free"?"free":direction.ToString();
    }

    public void CheckRaw(){
        if(rawOwners>1)throw new NotSupportedException("原始触摸只能绑定一个行为");
    }

    public JsonNode ForChannel(JsonNode item)
    {
        if(conflicts.Contains(item["area"].Text("id")))
            throw new NotSupportedException("同一区域不能混用类型或重复绑定同一触发方式、方向或范围");
        return item.DeepClone();
    }

    public static JsonNode? ChannelItem(Channel channel)=>
        channel.Settings?["touchInput"] is JsonArray {Count:1} items&&
        !BindingCompatibility.RawTouch(channel.Settings)?items[0]:null;

    public static string Resource(JsonNode? item)=>
        "touch:"+item?["area"].Text("id")+":"+item?["op"].Text("id");

    // Only compiled directions can consume a stroke. Unfinished mappings
    // and actions rejected by compatibility checks must not take it first.
    public static void LinkSwipes(IEnumerable<Channel> channels)
    {
        var items=channels.Where(c=>c.Id=="触摸板")
            .Select(ChannelItem)
            .Where(v=>v?["op"].Text("type")=="swipe"&&v["area"].Text("id").Length>0);
        foreach(var group in items.GroupBy(v=>v!["area"].Text("id"))){
            int mask=0;
            foreach(var item in group)mask|=1<<(item!["op"]!["direction"]?.GetValue<int>()??0);
            foreach(var item in group)item!["op"]!["activeDirections"]=mask;
        }
    }

    // Reuse a single existing slot only when its full physical layout and
    // settings still match. Creating regions and switching modes stay explicit.
    public static bool CanRestore(JsonNode? board,JsonNode? settings)
    {
        if(board==null||board.Flag("raw")!=BindingCompatibility.RawTouch(settings))return false;
        if(board.Flag("raw"))return settings?["touchInput"] is not JsonArray {Count:>0};
        if(settings?["touchInput"] is not JsonArray {Count:1} rows||
           rows[0]?["op"] is not JsonObject op||board["zones"] is not JsonArray zones)return false;
        var area=rows[0]!["area"];
        var z=zones.FirstOrDefault(v=>v.Text("id")==area.Text("id"));
        if(z?["input"] is not JsonObject input||input.Text("type")!=op.Text("type"))return false;
        foreach(string k in new[]{"x","y","w","h"})if(!JsonNode.DeepEquals(area?[k],z[k]))return false;
        if(settings["orientation"] is JsonObject orientation)
            foreach(var (k,v) in orientation)if(!JsonNode.DeepEquals(board[k],v))return false;
        if(input["gestures"] is JsonObject gestures)return JsonNode.DeepEquals(gestures[op.Text("trigger","按下")],op);
        if(input["slots"] is not JsonArray slots)return JsonNode.DeepEquals(input,op);
        if(slots.FirstOrDefault(v=>v.Text("id")==op.Text("id")) is not JsonObject slot)return false;
        var merged=input.DeepClone().AsObject();
        merged.Remove("slots");
        foreach(var (k,v) in slot)merged[k]=v?.DeepClone();
        return JsonNode.DeepEquals(merged,op);
    }
}
