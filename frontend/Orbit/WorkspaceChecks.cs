using System.IO;
using Access=FreeInput.Client.RuntimeClient.Permissions;
using System.Text.Json.Nodes;

// Runs only in the isolated self-test. Never calls SendInput or opens a pad.
internal static class WorkspaceChecks
{
    // Only attached to the isolated self-test store. The normal desktop
    // accepts receipts exclusively from the native output worker.
    internal static void AttachFixture(Microsoft.Web.WebView2.Core.CoreWebView2 web,WorkspaceClient store){
        string session="";
        web.WebMessageReceived+=(_,e)=>{
            if(e.WebMessageAsJson is not ("\"test-started\"" or "\"test-applied\""))return;
            bool update=e.WebMessageAsJson=="\"test-applied\"";
            if(!update)session=Guid.NewGuid().ToString("N");
            var before=store.Load();
            var doc=before.Document!;
            var profile=doc["profiles"]![doc["profile"]!.GetValue<int>()]!["profileId"]!.ToString();
            var result=store.Confirm(before.Revision,profile,null,session,update,false);
            web.PostWebMessageAsJson(System.Text.Json.JsonSerializer.Serialize(new {
                type="freeinput-started",expected=before.Revision,revision=result["revision"],document=result["editor"]}));
        };
    }
    static void Check(bool condition,string label){
        if(!condition)throw new InvalidDataException("映射回归失败 · "+label);
    }
    static void Visibility(){
        JsonObject info=new(){["state"]="ready"};
        var plan=new DesktopPlan{Actions=2,HideController=true};
        var keyboard=MappingStart.Prepare(plan,info);
        Check(keyboard.Permissions.HasFlag(Access.Hide)&&!keyboard.Permissions.HasFlag(Access.Virtual)
            &&keyboard.Prompt?.Hiding?.Contains("HidHide")==true,"键鼠输出也请求隐藏并确认");
        var virtualPad=MappingStart.Prepare(new(){Actions=1,VirtualPads=["DSE"],HideController=true},info);
        Check(virtualPad.Permissions.HasFlag(Access.Hide|Access.Virtual|Access.Maintenance)
            &&virtualPad.Prompt?.Devices?.Contains("DSE")==true,"虚拟输出与隐藏独立授权");
        var old=new StartDecision(3);
        old.Cancel();
        old.Resolve(3,old.Id,true);
        var retry=new StartDecision(3);
        retry.Resolve(3,old.Id,true);
        retry.Resolve(2,retry.Id,true);
        Check(old.Answer.IsCompletedSuccessfully&&!old.Answer.Result&&!retry.Answer.IsCompleted,"过期答复不能启动新会话");
        retry.Resolve(3,retry.Id,true);
        retry.Resolve(3,retry.Id,false);
        Check(retry.Answer.IsCompletedSuccessfully&&retry.Answer.Result,"只接受本次首次答复");
        var off=MappingStart.Prepare(new(){Actions=1},null);
        CheckPartialStart(off.Permissions);
        try{MappingStart.Prepare(new(){Actions=0,Checks=["缺少输入"]},null);throw new InvalidDataException("空计划不得启动");}
        catch(InvalidOperationException){}
        Check(!off.Permissions.HasFlag(Access.Hide)&&off.Prompt==null,"关闭隐藏不申请权限");
        foreach(string state in new[]{"other-devices","inverse","missing","unverified","unreadable"}){
            info["state"]=state;
            var degraded=MappingStart.Prepare(plan,info);
            Check(!degraded.Permissions.HasFlag(Access.Hide)&&degraded.Prompt?.Hiding?.Contains("不启用隐藏")==true,
                "隐藏不可用时须确认 "+state);
        }
        info["recoveryJournal"]=true;
        try{MappingStart.Prepare(plan,info);throw new InvalidDataException("不得覆盖恢复记录");}
        catch(InvalidOperationException){}
        Check(MappingStart.VisibilityLabel(new(){["visibilityHeld"]=true})=="实体手柄已隐藏"
            &&MappingStart.VisibilityLabel(new())=="本次未启用隐藏","仅显示已确认的隐藏状态");
    }
    static void CheckPartialStart(Access baseline){
        var mixed=JsonNode.Parse("""
            {"document":{"profile":0,"hideController":false,
              "names":["瞄准","左偏头","跳跃","射击","未使用"],"actionIds":["aim","lean","jump","fire","unused"],
              "profiles":[{"profileId":"mixed","controller":{"kind":"DSE","gyro":true,"accel":false},
                "bindings":{"0":{"in":["陀螺仪"],"out":["鼠标 / 移动"]},
                            "1":{"in":["陀螺仪"],"out":["键盘 / Q"]},
                            "2":{"in":["A"],"out":["键盘 / Space"]},
                            "3":{"in":["B"],"out":[]},"4":{"in":[],"out":[]}},
                "params":{"0|in|陀螺仪":{"motion":{"mode":"四元数"}},
                          "1|in|陀螺仪":{"motion":{"mode":"姿态","gestures":{"4":{"threshold":20}}}}}}]}}
            """)!.AsObject();
        var plan=DesktopPlan.Read(mixed,new(){["finish"]=true});
        using var recording=plan.Recording;
        var partial=MappingStart.Prepare(plan,null);
        Check(recording!=null&&partial.Permissions==baseline&&partial.Prompt is {Actions:2,Skipped.Length:2,Partial.Length:0} review
            &&review.Skipped.Any(s=>s.Contains("「瞄准」缺少加速度计"))&&review.Skipped.Any(s=>s.Contains("「射击」缺少输出"))
            &&review.Skipped.All(s=>!s.Contains("未使用")&&!s.Contains("左偏头")),"混合配置部分启动前确认跳过项");
        mixed["document"]!["profiles"]![0]!["bindings"]!["0"]!["in"]!.AsArray().Add("LS");
        var kept=DesktopPlan.Read(mixed,new(){["finish"]=true});
        using var keptRecording=kept.Recording;
        var summary=MappingStart.Prepare(kept,null).Prompt;
        Check(keptRecording!=null&&kept.PartialInputs.Count==1&&summary is {Actions:3,Skipped.Length:1,Partial.Length:1}
            &&summary.Partial[0].Contains("跳过四元数输入")&&summary.Skipped[0].Contains("「射击」缺少输出"),"同一行为保留可用输入");
        // The same row now has an available angular input and a speed output.
        // This is one invalid action, not a partial sensor or a separate warning.
        mixed["document"]!["profiles"]![0]!["controller"]!["accel"]=true;
        var conflict=DesktopPlan.Read(mixed,new(){["finish"]=true});
        using var remaining=conflict.Recording;
        var confirmation=MappingStart.Prepare(conflict,null).Prompt;
        Check(remaining!=null&&conflict.Actions==2&&conflict.Checks.Count==2&&conflict.PartialInputs.Count==0
            &&conflict.Issues.Count==1&&conflict.Issues[0].Contains("视角移动")
            &&confirmation is {Actions:2,Skipped.Length:2,Partial.Length:0}
            &&confirmation.Skipped.Count(s=>s.Contains("「瞄准」"))==1&&confirmation.Skipped.Any(s=>s.Contains("「射击」缺少输出")),
            "模式不兼容和缺少输出在同一份启动确认中各提示一次");
        Check(new SensorReport("active","rejected","idle",false,0).GravityNotice.Contains("其他映射仍可用"),
            "运行中失去加速度计时说明其余映射仍可用");
    }
    public static void Migration(string folder){
        Visibility();
        Directory.CreateDirectory(folder);
        const string previous="""
            {"revision":28,"schema":1,"document":{
             "profile":0,"names":["跳跃"],"history":{"0":{"in":["A"],"out":["键盘 / Space"]}},
             "profiles":[{"name":"旧配置","bindings":{"0":{"in":["A"],"out":[]}},"params":{}}]}}
            """;
        var file=Path.Combine(folder,"workspace.json");
        File.WriteAllText(file,previous);
        var store=new WorkspaceClient(folder);
        var seed=store.Load();
        Check(seed.Revision==0&&seed.Document!["names"]![0]!.ToString()=="跳跃","旧配置只读导入");
        Check(JsonNode.DeepEquals(seed.Document,store.Load().Document),"旧配置导入 ID 稳定");
        Check(store.Migration?["before"]?["bindings"]?.GetValue<int>()==1,"导入绑定统计");
        File.WriteAllText(file+".bak",previous);
        File.WriteAllText(file,"broken");
        Check(store.Load().Recovered,"损坏的旧配置从备份恢复");
        File.WriteAllText(file,"{\"schema\":2}");
        try{store.Load();throw new InvalidDataException("不能回退未来版本");}
        catch(NotSupportedException){}
        File.WriteAllText(file,"broken");
        File.WriteAllText(file+".bak","broken");
        try{store.Load();throw new Exception("不能覆盖损坏的旧配置");}
        catch(InvalidDataException){}
        File.Delete(file+".bak");
        File.WriteAllText(file,previous);
        JsonObject request=new(){["revision"]=0L,["transaction"]="bootstrap",["document"]=seed.Document!.DeepClone()};
        var saved=store.Save(request);
        var native=store.Load();
        Check(native.Revision==1&&JsonNode.DeepEquals(native.Document,saved["editor"]),"原生存储读回");
        Check(native.Document!["profiles"]![0]!["bindings"]!["0"]!["out"]![0]!.ToString()=="键盘 / Space",
            "恢复唯一候选");
        var editor=native.Document.AsObject();
        var inspect=new JsonObject{["document"]=editor.DeepClone()};
        Check(DesktopPlan.Read(inspect,new()).HideController,"默认请求隐藏");
        inspect["document"]!["hideController"]=false;
        Check(!DesktopPlan.Read(inspect,new()).HideController,"尊重用户关闭隐藏");
        Check(File.ReadAllText(file)==previous&&!File.Exists(file+".bak"),"旧版配置保持不变");
        File.WriteAllText(file,"invalid legacy store");
        Check(JsonNode.DeepEquals(store.Load().Document,native.Document),"已有新配置时不再加载旧版");
    }
}
