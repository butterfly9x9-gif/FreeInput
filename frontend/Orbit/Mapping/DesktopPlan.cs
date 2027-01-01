using System.Text.Json;
using System.Text.Json.Nodes;
using FreeInput.Client;

internal sealed record DesktopChannel(string Id,int Type);

// An immutable execution request plus its presentation. Only the native
// compiler can decide which action and target IDs can be executed.
internal sealed class DesktopPlan
{
    public int Actions {get;init;}
    public int Targets {get;init;}
    public DesktopChannel[] Channels {get;init;}=[];
    public List<string> Checks {get;init;}=[];
    public List<string> PartialInputs {get;init;}=[];
    public Dictionary<int,string> Issues {get;init;}=[];
    public bool HideController {get;init;}
    public string[] VirtualPads {get;init;}=[];
    public bool RequiresCompositeUsb {get;init;}
    public Mapper.Frontend.EnvironmentRequirements Requirements=>new(HideController,VirtualPads.Length!=0,RequiresCompositeUsb);
    public string? Document {get;init;}
    public JsonObject? Inspection {get;init;}
    public IRecording? Recording {get;init;}

    public static DesktopPlan Read(JsonObject response,JsonObject request,bool tuning=false)
    {
        var doc=response["document"]!.AsObject();
        var profile=doc["profiles"]![doc["profile"]!.GetValue<int>()]!.AsObject();
        var finish=request["finish"]?.GetValue<bool>()==true;
        var preview=new MappingClient.Preview(new(){
            ["document"]=doc.DeepClone(),["physical"]=request["physical"]?.DeepClone(),
            ["inspectOnly"]=!finish});
        var transfer=false;
        try{
            var d=preview.Description;
            var report=d["inspection"]!.AsObject();
            var targets=report["targets"]!.Deserialize<string[]>()!;
            var count=report["actions"]!.AsArray().Select(a=>a!["id"]!.ToString()).Distinct().Count();
            var result=new DesktopPlan{
                Inspection=report,Actions=count,Targets=targets.Length,
                HideController=doc["hideController"]?.GetValue<bool>()??true,
                RequiresCompositeUsb=targets.Any(t=>t.StartsWith("pad/switch2/",StringComparison.Ordinal)),
                VirtualPads=targets.Where(t=>t.StartsWith("pad/",StringComparison.Ordinal))
                    .Select(t=>d["labels"]?[t]?.ToString().Split(" / ",2)[0]??t.Split('/')[1])
                    .Distinct(StringComparer.Ordinal).ToArray(),
                Document=finish||tuning?doc.ToJsonString():null,
                Channels=d["channels"]!.AsArray().Select(c=>new DesktopChannel(c!["id"]!.ToString(),
                    c["type"]!.GetValue<int>())).ToArray(),
                Recording=finish&&count>0?new NativeRecording(preview):null
            };
            result.Describe(doc,profile,report);
            transfer=result.Recording is NativeRecording;
            return result;
        }finally{if(!transfer)preview.Dispose();}
    }

    static string Explanation(JsonNode issue,JsonNode? row=null)
    {
        string code=issue["code"]!.ToString();
        return code switch{
            "incomplete" when row==null=>"映射未完成",
            "incomplete"=>row!["in"]!.AsArray().Count==0?"缺少输入":"缺少输出",
            "incompatible" when issue["reason"]?.ToString()=="angle-required"=>
                "陀螺仪角速度与鼠标「速度」不兼容，请改用「视角移动」",
            "incompatible"=>"当前输入与输出模式不兼容",
            "projection-required"=>"请选择水平轴或垂直轴",
            "missing-field"=>"当前手柄缺少控件 "+issue["detail"],
            "missing-sensor" when issue["field"]?.ToString()=="controller.accel"=>"缺少加速度计，无法使用四元数",
            "missing-sensor" when issue["field"]?.ToString()=="controller.gyro"=>"缺少陀螺仪",
            "unsupported-target"=>"该虚拟设备不支持 "+issue["detail"],
            _=>code+" · "+issue["field"]+" "+issue["detail"]
        };
    }

    void Describe(JsonObject doc,JsonObject profile,JsonObject report)
    {
        var ids=doc["actionIds"]!.Deserialize<string[]>()!;
        // A surviving base action does not imply its layer override survived.
        var running=report["actions"]!.AsArray()
            .Select(a=>(a!["id"]!.ToString(),a["layer"]?.ToString())).ToHashSet();
        foreach(var note in report["notes"]!.AsArray()){
            var action=note!["action"]!.ToString();
            var index=Array.IndexOf(ids,action);
            var label=index<0?"":"「"+doc["names"]![index]+"」";
            var code=note["code"]?.ToString();
            var scope=note["layerName"] is JsonNode layer?"操作层「"+layer+"」":"";
            if(code is "layer-unavailable" or "layer-invalid"){
                if(scope=="")scope="操作层「"+note["field"]+"」";
                string cause=note["cause"] is JsonNode issue?Explanation(issue):note["detail"]!.ToString();
                PartialInputs.Add(scope+label+cause+(code=="layer-invalid"?"，跳过本层设置，有其他有效映射时沿用":"，本层不可用"));
            }else if(code=="input-skipped"&&note["field"]?.ToString()=="controller.accel"&&
                     index>=0&&running.Contains((action,note["layer"]?.ToString()))){
                PartialInputs.Add(scope+label+"缺少加速度计，跳过四元数输入，其他输入仍可用");
            }
        }
        foreach(var issue in report["issues"]!.AsArray()){
            var index=Array.IndexOf(ids,issue!["action"]!.ToString());
            if(index<0)continue;
            var row=profile["bindings"]![index.ToString()]!;
            var message=Explanation(issue,row);
            Checks.Add("「"+doc["names"]![index]+"」"+message);
            if(row["in"]!.AsArray().Count!=0&&row["out"]!.AsArray().Count!=0)Issues[index]=message;
        }
    }
}
