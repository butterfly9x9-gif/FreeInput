using System.Text.Json;
using System.Text.Json.Serialization;

namespace FreeInput.BehaviorMapping;

internal static class SessionPlan
{
    static readonly JsonSerializerOptions Format=new(){
        Converters={new JsonStringEnumConverter(allowIntegerValues:false)}
    };

    // Mirrors core/behavior/plan.h. Port numbers, including direction group
    // members, are local to the snapshot and independent of display labels.
    internal static (string json,OutputAddress[] ports) Encode(DigitalPlan plan,string[] order){
        var ports=new Dictionary<string,int>(StringComparer.Ordinal);
        int Port(string name){
            if(!ports.TryGetValue(name,out int slot))ports.Add(name,slot=ports.Count);
            return slot;
        }
        var routes=plan.Targets.Select(t=>{
            var (kind,transfer)=OutputContract.Read(t.Id,t.Settings,t.Type);
            int[] keys=[];
            if(kind==RouteKind.Keys){
                keys=OutputPorts.Expand(t.Id,t.Settings).Select(Port).ToArray();
                if(keys.Length!=4||keys.Distinct().Count()!=4)throw new InvalidDataException("方向组需要四个不同的按键");
            }
            double limitDps=kind==RouteKind.Motion
                ?Contracts.VirtualGyro.AxisLimitDps(t.Id.Split(" / ",2)[0]):0;
            return new {kind,transfer,port=Port(t.Id),keys,t.Action,t.Settings,limitDps};
        }).ToArray();
        int mouse=Port("鼠标 / 移动");
        var json=JsonSerializer.Serialize(new{
            order,plan.Device,plan.Board,plan.Calibration,plan.Surface,plan.Inputs,plan.Outputs,
            actions=plan.Actions.Length,channels=plan.Channels.Select(c=>new {c.Id,c.Type,c.Settings}),
            routes,mouse,ports=ports.Count
        },Format);
        return (json,ports.OrderBy(k=>k.Value).Select(k=>OutputAddress.Parse(k.Key)).ToArray());
    }
}
