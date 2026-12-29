using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using FreeInput.BehaviorMapping;

// Differential test only. The SDK and the desktop runtime do not load one another.
static class CompareOrbit
{
    const string Library="freeinput_mapping";
    [DllImport(Library, CallingConvention=CallingConvention.Cdecl)]
    static extern IntPtr fi_orbit_inspect_v1(byte[] data,uint count,[Out] byte[] error,uint capacity);
    [DllImport(Library, CallingConvention=CallingConvention.Cdecl)]
    static extern IntPtr fi_review_json_v1(IntPtr review);
    [DllImport(Library, CallingConvention=CallingConvention.Cdecl)]
    static extern void fi_review_close_v1(IntPtr review);

    static JsonElement Inspect(JsonObject doc){
        var data=JsonSerializer.SerializeToUtf8Bytes(doc);
        var error=new byte[512];
        var h=fi_orbit_inspect_v1(data,(uint)data.Length,error,(uint)error.Length);
        if(h==0)throw new InvalidDataException(Encoding.UTF8.GetString(error));
        try{
            using var result=JsonDocument.Parse(Marshal.PtrToStringUTF8(fi_review_json_v1(h))!);
            return result.RootElement.Clone();
        }finally{fi_review_close_v1(h);}
    }

    public static void Run(string path){
        NativeLibrary.SetDllImportResolver(typeof(CompareOrbit).Assembly,(name,_,_)=>
            name==Library?NativeLibrary.Load(Path.GetFullPath(path)):IntPtr.Zero);
        int same=0,projection=0,merged=0,angular=0,pressTravel=0;
        CompatibilityTests.Matrix((doc,old)=>{
            var row=Workspace.Active(doc)["bindings"]!["0"]!;
            var port=row["in"]![0]!.ToString();
            var target=row["out"]![0]!.ToString();
            if(port=="触摸板"&&Workspace.Active(doc)["params"]!["0|in|触摸板"]!["touchInput"] is JsonArray rows){
                rows[0]!["area"]!["id"]="left";
                Workspace.Active(doc)["touchBoard"]=JsonNode.Parse("""{"zones":[{"id":"left"}]}""");
            }
            var report=Inspect(doc);
            var actions=report.GetProperty("actions");
            var issues=report.GetProperty("issues");
            string reason=issues.GetArrayLength()==0?"":issues[0].GetProperty("code").GetString()!;
            if(target=="DSE / R2"&&port=="陀螺仪"&&old.Plan!=null){
                if(reason!="incompatible"||actions.GetArrayLength()!=0)
                    throw new Exception("a scalar target has no angular calibration");
                angular++;
                return;
            }
            if(target=="DSE / R2"&&port=="↑"){
                if(reason!=""||actions.GetArrayLength()!=1||
                   actions[0].GetProperty("routes")[0].GetProperty("conversion").GetString()!="press-travel")
                    throw new Exception("direction buttons require press travel on a scalar output");
                pressTravel++;
            }
            if(target=="DSE / R2"&&port is "LS" or "触摸板" && old.Plan!=null){
                if(reason!="projection-required")throw new Exception("missing explicit projection");
                projection++;
                return;
            }
            var lane=Workspace.Active(doc)["params"]!["0|out|"+target]?["analogOutput"]?["paths"]?["xy"];
            if(target=="鼠标 / 移动"&&port=="陀螺仪"&&lane?["mode"]?.ToString()=="speed"&&old.Plan!=null){
                if(reason!="incompatible"||issues[0].GetProperty("reason").GetString()!="angle-required"||actions.GetArrayLength()!=0)
                    throw new Exception("angular rates must not be normalized to cursor speed");
                angular++;
                return;
            }
            if(target=="鼠标 / 移动"&&lane?["mode"]?.ToString() is "relative" or "angle"){
                // The reference compiler predates the merge. Both spellings now
                // accept the union of the two old sets, with one canonical route.
                var other=doc.DeepClone().AsObject();
                Workspace.Active(other)["params"]!["0|out|"+target]!["analogOutput"]!["paths"]!["xy"]!["mode"]=
                    lane["mode"]!.ToString()=="angle"?"relative":"angle";
                var peer=DigitalCompiler.Compile(other);
                if(old.Plan==null&&peer.Plan!=null){old=peer;merged++;}
                if(actions.GetArrayLength()==1&&actions[0].GetProperty("outputs")[0].GetProperty("transfer").GetString()!="angle")
                    throw new Exception("mouse must use one angular calibration");
            }
            if((old.Plan!=null)!=(actions.GetArrayLength()==1))
                throw new Exception($"{port} -> {target}: old={old.Plan!=null}, new={reason}");
            if(old.Plan is { } plan){
                var a=actions[0];
                if(Guid.Parse(a.GetProperty("id").GetString()!)!=plan.Actions.Single()||
                   a.GetProperty("routes").GetArrayLength()!=1||a.GetProperty("outputs").GetArrayLength()!=plan.Outputs.Length||
                   a.GetProperty("inputs").GetArrayLength()!=plan.Inputs.Length)
                    throw new Exception("binding identity or route count changed");
                var item=a.GetProperty("inputs")[0];
                if(item.TryGetProperty("durationMs",out var t)&&t.GetInt32()!=plan.Inputs.Single().DurationMs)
                    throw new Exception("trigger time changed");
                if(target.StartsWith("键盘 / 方向组")&&report.GetProperty("targets").GetArrayLength()!=4)
                    throw new Exception("group expansion failed");
            }else if(reason!="incompatible")throw new Exception($"unexpected rejection: {reason}");
            same++;
        });
        if(pressTravel!=1||projection!=4||same!=314||merged!=5||angular!=2)throw new Exception("matrix coverage changed");
        Console.WriteLine($"PASS {same} comparisons including {merged} newly compatible turns, {projection} explicit projections, {pressTravel} direction press, {angular} angular correction");
    }
}
