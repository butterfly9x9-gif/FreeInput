using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

internal static class OutputPorts
{
    const string Prefix="键盘 / 方向组:";
    public static bool IsGroup(string id)=>id.StartsWith(Prefix,StringComparison.Ordinal);

    public static Destination? Kind(string id,JsonNode? p)
    {
        var port=id.Split(" / ",2);
        if(port.Length!=2 || port[1].Length==0)return null;
        string name=port[1];
        return port[0] switch {
            "键盘" when IsGroup(id)=>Destination.Stream,
            "鼠标" when name=="移动"=>Destination.Stream,
            "Xbox" or "Switch 1" or "Switch 2" or "DS4" or "DSE" when
                name is "陀螺仪" or "触摸板" or "LS" or "RS" or "LT" or "RT" or "L2" or "R2" || p?["analogOutput"]!=null=>Destination.Stream,
            "键盘"=>Destination.Keyboard,
            "鼠标" when name is "滚轮上" or "滚轮下"=>Destination.Wheel,
            "鼠标" when name is "左键" or "右键" or "中键" or "侧键1" or "侧键2"=>Destination.MouseButton,
            "Xbox" or "Switch 1" or "Switch 2" or "DS4" or "DSE"
                when name is not ("陀螺仪" or "触摸板" or "LS" or "RS" or "LT" or "RT" or "L2" or "R2")
                     && p?["analogOutput"]==null =>Destination.PadButton,
            _=>null
        };
    }

    public static bool IsClick(string id,JsonNode? p) =>
        id.EndsWith(" / 触摸板",StringComparison.Ordinal) && p?["touchOutput"].Text("mode","")=="click";

    public static IEnumerable<string> Expand(string id,JsonNode? settings)
    {
        if(!IsGroup(id))return [id];
        var keys=settings?["keyDirections"]?.AsArray().Select(k=>k!.ToString())??
            id[Prefix.Length..].Split(',').Select(Uri.UnescapeDataString);
        return keys.Select(k=>"键盘 / "+k);
    }
}
