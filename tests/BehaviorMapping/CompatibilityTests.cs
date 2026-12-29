using FreeInput.BehaviorMapping;
using System.Text.Json.Nodes;

static class CompatibilityTests
{
    static void Require(bool valid,string label){
        if(!valid)throw new Exception(label);
    }

    static JsonObject Document(string input,string source,string output,string target){
        var doc=JsonNode.Parse("""
        {"names":["move"],"profile":0,"history":{},"profiles":[{"controller":{"kind":"DSE"},
          "bindings":{"0":{"in":[],"out":[]}},"params":{}}]}
        """)!.AsObject();
        var p=Workspace.Active(doc);
        var b=p["bindings"]!["0"]!;
        b["in"]=new JsonArray(input);
        b["out"]=new JsonArray(output);
        p["params"]!["0|in|"+input]=JsonNode.Parse(source);
        p["params"]!["0|out|"+output]=JsonNode.Parse(target);
        return doc;
    }

    // Rows are independent expectations. Columns follow Outputs below.
    public static void Matrix(Action<JsonObject,PlanResult>? compare=null){
        static string Touch(string type)=>"""{"touchInput":[{"area":{},"op":{"type":"TYPE"}}]}""".Replace("TYPE",type);
        static string Mouse(string mode)=>"""{"analogOutput":{"paths":{"xy":{"mode":"MODE"}}}}""".Replace("MODE",mode);
        const string key="1111 0111 0011 0000 1001";
        const string pulse="1101 0000 0010 0000 0000";
        const string vector="1111 1111 0111 0010 1101";
        const string scalar="1111 0111 0111 0010 1001";
        (string id,string json,string expected)[] inputs=[
            ("A","{}",key),("A","""{"trigger":"双击"}""",key),("↑","{}",vector),
            ("LS X","{}",scalar),("LT","{}",scalar),("LS","{}",vector),
            ("陀螺仪","""{"motion":{"mode":"姿态","gestures":{"0":{}}}}""",pulse),
            ("陀螺仪","""{"motion":{"mode":"简单"}}""","0000 0011 0100 0000 1100"),
            ("陀螺仪","""{"motion":{"mode":"穿透"}}""","0000 0000 1000 0000 0000"),
            ("触摸板","""{"passTouch":true,"touchMode":"raw"}""","0000 0000 0000 0001 0000"),
            ("触摸板",Touch("swipe"),"1111 0100 0011 0000 0001"),("触摸板",Touch("contact"),"1111 0100 0011 0000 0001"),("触摸板",Touch("click"),"1111 0100 0011 0000 0001"),
            ("触摸板",Touch("delta"),"0000 1011 0000 1010 1010"),
            ("触摸板",Touch("position"),"0000 1011 0000 0110 1000"),
            ("触摸板",Touch("stick"),"0000 1011 0100 0010 1100")
        ];
        (string id,string json)[] outputs=[
            ("键盘 / E","{}"),("鼠标 / 左键","{}"),("鼠标 / 滚轮上","{}"),("DSE / ×","{}"),
            ("键盘 / 方向组:W,D,S,A","{}"),("Xbox / LS",Mouse("fixed")),("Xbox / LS","{}"),("DSE / R2","{}"),
            ("DSE / 陀螺仪","{}"),("DSE / 陀螺仪","""{"analogOutput":{"imuMode":"match"}}"""),
            ("DSE / 触摸板","""{"touchOutput":{"mode":"click"}}"""),("DSE / 触摸板","""{"touchOutput":{"mode":"fixed"}}"""),
            ("DSE / 触摸板","""{"touchOutput":{"mode":"move","move":"relative"}}"""),
            ("DSE / 触摸板","""{"touchOutput":{"mode":"move","move":"absolute"}}"""),
            ("DSE / 触摸板","""{"touchOutput":{"mode":"move","move":"stick"}}"""),
            ("DSE / 触摸板","""{"touchOutput":{"mode":"raw"}}"""),
            ("鼠标 / 移动",Mouse("speed")),("鼠标 / 移动",Mouse("angle")),
            ("鼠标 / 移动",Mouse("relative")),("鼠标 / 移动",Mouse("fixed"))
        ];
        int accepted=0;
        foreach(var (input,source,bits) in inputs)for(int j=0;j<outputs.Length;++j){
            var (output,target)=outputs[j];
            bool expected=bits.Replace(" ","")[j]=='1';
            var doc=Document(input,source,output,target);
            Workspace.Reconcile(doc);
            var result=DigitalCompiler.Compile(doc);
            compare?.Invoke(doc,result);
            var label=input+source+" -> "+output+target;
            Require((result.Plan!=null)==expected&&result.Issues.ContainsKey(0)!=expected,label);
            if(expected)accepted++;
            foreach(var side in new[]{"in","out"}){
                var copy=doc.DeepClone().AsObject();
                var p=Workspace.Active(copy);
                var row=p["bindings"]!["0"]!;
                var history=row.DeepClone();
                history["settings"]=p["params"]!.DeepClone();
                copy["history"]!["0"]=history;
                row[side]=new JsonArray();
                p["params"]!.AsObject().Remove("0|"+side+"|"+(side=="in"?input:output));
                var pending=Workspace.Reconcile(copy);
                bool eligible=row[side]!.AsArray().Count!=0||pending.Any(x=>x.Options?.Length>0);
                Require(eligible==expected,"history "+side+" "+label);
            }
        }
        Console.WriteLine($"PASS: 320 signal contracts and 640 history checks ({accepted} accepted pairs)");
    }

    public static void Run(){
        Matrix();
        foreach(var mode in new[]{"speed","fixed"}){
            var doc=Document("触摸板","""{"touchInput":[{"area":{"id":"pad"},"op":{"type":"click"}}]}""","鼠标 / 移动","{}");
            doc["names"]![0]="打药";
            var p=Workspace.Active(doc);
            var row=p["bindings"]!["0"]!;
            row["out"]=new JsonArray();
            p["params"]!.AsObject().Remove("0|out|鼠标 / 移动");
            doc["history"]!["0"]=JsonNode.Parse("""
            {"in":["触摸板"],"out":["键盘 / Q","鼠标 / 移动"],"settings":{"0|out|鼠标 / 移动":{"analogOutput":{"paths":{"xy":{"mode":"MODE"}}}}}}
            """.Replace("MODE",mode));
            var pending=Workspace.Reconcile(doc);
            if(mode=="speed")Require(row["out"]!.AsArray().Single()!.ToString()=="键盘 / Q","only compatible candidate");
            else Require(row["out"]!.AsArray().Count==0&&pending.Single().Options!.Length==2,"do not discard fixed mouse output");
        }
        foreach(bool reserve in new[]{false,true}){
            var doc=JsonNode.Parse("""
            {"names":["打药","交互"],"profile":0,"history":{
              "0":{"in":[],"out":["键盘 / Q","鼠标 / 移动"],"settings":{}},
              "1":{"in":[],"out":["键盘 / Q","键盘 / E"],"settings":{}}},
             "profiles":[{"controller":{"kind":"DSE"},"bindings":{
              "0":{"in":["触摸板"],"out":[]},"1":{"in":["A"],"out":[]}},
              "params":{"0|in|触摸板":{"touchInput":[{"area":{"id":"t"},"op":{"type":"click"}}]}}}]}
            """)!.AsObject();
            var resolved=Workspace.Active(doc)["bindings"]!;
            if(reserve)resolved["1"]!["out"]=new JsonArray("键盘 / Q");
            for(int pass=0;pass<2;pass++){
                Workspace.Reconcile(doc);
                Require(resolved["0"]!["out"]!.AsArray().SingleOrDefault()?.ToString()==(reserve?null:"键盘 / Q"),"filtered candidate obeys ownership");
                Require(resolved["1"]!["out"]!.AsArray().Single()!.ToString()==(reserve?"键盘 / Q":"键盘 / E"),"filtered uniqueness propagates");
            }
        }
        foreach(bool changed in new[]{false,true}){
            var doc=JsonNode.Parse("""
            {"names":["打药"],"profile":0,"history":{"0":{"in":["触摸板","陀螺仪"],"out":["键盘 / Q"],"settings":{
              "0|in|触摸板":{"touchInput":[{"area":{"id":"t","x":0},"op":{"id":"slot","type":"click","trigger":"按下"}}]},
              "0|in|陀螺仪":{"motion":{"mode":"简单"}}}}},
             "profiles":[{"controller":{"kind":"DSE"},"bindings":{"0":{"in":[],"out":["键盘 / Q"]}},
              "touchBoard":{"raw":false,"zones":[{"id":"t","x":0,"input":{"type":"click","gestures":{"按下":{"id":"slot","type":"click","trigger":"按下"}}}}]},"params":{}}]}
            """)!.AsObject();
            var p=Workspace.Active(doc);
            if(changed)p["touchBoard"]!["zones"]![0]!["x"]=10;
            var pending=Workspace.Reconcile(doc);
            var inputs=p["bindings"]!["0"]!["in"]!.AsArray();
            if(changed)Require(inputs.Count==0&&pending.Single().Kind=="review","layout changes require review");
            else Require(inputs.Single()!.ToString()=="触摸板","only the matching contact can supply a key");
        }
        Console.WriteLine("PASS: type filtering, fixed amounts, unique ownership and reverse touch restoration");
        var occupied=JsonNode.Parse("""
        {"names":["方向组","另一个行为"],"profile":0,"history":{"1":{"in":["触摸板"],"out":["Xbox / LS"],"settings":{
          "1|in|触摸板":{"touchInput":[{"area":{"id":"t"},"op":{"type":"stick","id":"up","range":{"direction":0}}}]}}}},
        "profiles":[{"controller":{"kind":"DSE"},"bindings":{"0":{"in":["触摸板"],"out":[]},"1":{"in":[],"out":["Xbox / LS"]}},
        "touchBoard":{"raw":false,"zones":[{"id":"t","input":{"type":"stick","slots":[{"id":"up","range":{"direction":0}},{"id":"right","range":{"direction":2}}]}}]},
        "params":{"0|in|触摸板":{"touchInput":[{"area":{"id":"t"},"op":{"type":"stick","id":"up","range":{"direction":0}}},
          {"area":{"id":"t"},"op":{"type":"stick","id":"right","range":{"direction":2}}}]}}}]}
        """)!.AsObject();
        Require(Workspace.Reconcile(occupied).Single().Kind=="conflict","whole group must reserve each slot");
        var mixed=Document("触摸板","""
            {"touchInput":[{"area":{"id":"a"},"op":{"type":"contact"}},
                           {"area":{"id":"a"},"op":{"type":"stick"}}]}
            ""","键盘 / E","{}");
        Workspace.Reconcile(mixed);
        Require(DigitalCompiler.Compile(mixed).Plan==null,"mixed types on one touch region");
        var rows=Workspace.Active(mixed)["params"]!["0|in|触摸板"]!["touchInput"]!;
        rows[1]!["op"]!["type"]="click";
        Require(DigitalCompiler.Compile(mixed).Plan==null,"touch and click need separate regions");
        rows[1]!["area"]!["id"]="b";
        Require(DigitalCompiler.Compile(mixed).Plan!=null,"distinct overlapping touch regions");
        rows[1]!["area"]!["id"]="a";
        rows[1]!["op"]!["type"]="contact";
        Require(DigitalCompiler.Compile(mixed).Plan==null,"same contact trigger repeated");
        rows[1]!["op"]!["trigger"]="双击";
        Require(DigitalCompiler.Compile(mixed).Plan!=null,"different contact gestures should coexist");
        Console.WriteLine("PASS: one type per touch region, separate physical endpoints and gestures");
        foreach(var (kind,json) in new[]{
            ("DSE","""{"trigger":"长按","hold":800}"""),("Switch 2","""{"axisBand":[80,100]}""")
        }){
            var doc=Document("LT",json,"键盘 / E","{}");
            var p=Workspace.Active(doc);
            p["controller"]!["kind"]=kind;
            Workspace.Reconcile(doc);
            Require(DigitalCompiler.Compile(doc).Plan==null,"incompatible retained trigger "+kind);
            var row=p["bindings"]!["0"]!;
            doc["history"]!["0"]=row.DeepClone();
            doc["history"]!["0"]!["settings"]=p["params"]!.DeepClone();
            row["in"]=new JsonArray();
            p["params"]=new JsonObject();
            Workspace.Reconcile(doc);
            Require(row["in"]!.AsArray().Count==0,"history changed trigger semantics "+kind);
        }
        foreach(string gate in new[]{"""{"mode":"hold","members":["P8"]}""","""{"mode":"pause","key":"P8"}"""}){
            var doc=Document("陀螺仪","""{"motion":{"activation":GATE}}""".Replace("GATE",gate),"鼠标 / 移动","{}");
            var p=Workspace.Active(doc);
            p["controller"]!["ports"]=new JsonArray("A","陀螺仪");
            Workspace.Reconcile(doc);
            Require(DigitalCompiler.Compile(doc).Issues[0].Contains("P8"),"missing gate");
            p["controller"]!["ports"]!.AsArray().Add("P8");
            Require(DigitalCompiler.Compile(doc).Plan!=null,"gate came back");
        }
        var raw=Document("陀螺仪","""{"motion":{"mode":"穿透"}}""","DSE / 陀螺仪","{}");
        Workspace.Reconcile(raw);
        foreach(var flag in new[]{"0","1","false","true"}){
            var capabilities=JsonNode.Parse("""{"ports":["陀螺仪"],"accel":FLAG}""".Replace("FLAG",flag));
            Require((DigitalCompiler.Compile(raw,connected:capabilities).Plan!=null)==(flag is "1" or "true"),"active sensor flag "+flag);
        }
        var live=JsonNode.Parse("""{"ports":["A","陀螺仪"],"accel":1}""");
        var pad=Document("触摸板","""{"passTouch":true}""","DSE / 触摸板","""{"touchOutput":{"mode":"raw"}}""");
        Workspace.Reconcile(pad);
        Require(DigitalCompiler.Compile(pad,connected:live).Plan==null,"no physical touch surface");
        var group=Document("陀螺仪","""{"motion":{"activation":{"members":["group-1"]}}}""","键盘 / E","{}");
        Workspace.Active(group)["layout"]=JsonNode.Parse("""
            {"boards":{"DSE":{"bundles":[{"id":"group-1","shape":"trigger","members":["P8"]}]}}}
            """);
        Workspace.Reconcile(group);
        Require(DigitalCompiler.Compile(group,connected:live).Plan==null,"missing activation group member");
        var unsupported=Document("A","{}","Xbox / 分享","{}");
        var binding=Workspace.Active(unsupported)["bindings"]!["0"]!;
        unsupported["history"]!["0"]=binding.DeepClone();
        binding["out"]=new JsonArray();
        Workspace.Reconcile(unsupported,null,id=>id!="Xbox / 分享");
        Require(binding["out"]!.AsArray().Count==0,"unsupported protocol auto-paired");
        Console.WriteLine("PASS: trigger conversion, unavailable activation and descriptor checks");
    }
}
