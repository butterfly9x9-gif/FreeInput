using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using FreeInput.BehaviorMapping;

static class CompareWorkspace
{
    const string Library="freeinput_mapping";
    [DllImport(Library, CallingConvention=CallingConvention.Cdecl)]
    static extern IntPtr fi_workspace_edit_v1(byte[] request,uint count,IntPtr directory,[Out] byte[] error,uint capacity);
    [DllImport(Library, CallingConvention=CallingConvention.Cdecl)]
    static extern IntPtr fi_review_json_v1(IntPtr review);
    [DllImport(Library, CallingConvention=CallingConvention.Cdecl)]
    static extern void fi_review_close_v1(IntPtr review);

    static JsonNode Edit(JsonObject doc)
    {
        var data=JsonSerializer.SerializeToUtf8Bytes(new {document=doc,expected=0,preview=true});
        var error=new byte[512];
        var handle=fi_workspace_edit_v1(data,(uint)data.Length,IntPtr.Zero,error,(uint)error.Length);
        if(handle==0)throw new InvalidDataException(Encoding.UTF8.GetString(error));
        try { return JsonNode.Parse(Marshal.PtrToStringUTF8(fi_review_json_v1(handle))!)!; }
        finally { fi_review_close_v1(handle); }
    }

    public static void Run(string path)
    {
        NativeLibrary.SetDllImportResolver(typeof(CompareWorkspace).Assembly,(name,_,_)=>
            name==Library?NativeLibrary.Load(Path.GetFullPath(path)):IntPtr.Zero);
        string[] ids=Enumerable.Range(0,4).Select(_=>Guid.NewGuid().ToString()).ToArray();
        int count=0;
        foreach(string side in new[]{"in","out"})
        foreach(bool reserved in new[]{false,true})
        for(int graph=0;graph<512;graph++) {
            string[] inputs=["A","B","X","Y"], outputs=["键盘 / Q","键盘 / E","键盘 / K","键盘 / W"];
            var doc=JsonNode.Parse("""
                {"profile":0,"names":["a","b","c","reserved"],"history":{},
                 "profiles":[{"bindings":{},"params":{},"controller":{"kind":"DSE","ports":["A","B","X","Y"]}}]}
                """)!.AsObject();
            doc["actionIds"]=JsonSerializer.SerializeToNode(ids);
            var bindings=Workspace.Active(doc)["bindings"]!;
            JsonObject Row(string[] left,string[] right)=>new(){
                ["in"]=JsonSerializer.SerializeToNode(left),["out"]=JsonSerializer.SerializeToNode(right)};
            for(int i=0;i<3;i++) {
                var ports=Enumerable.Range(0,3).Where(j=>(graph&(1<<(3*i+j)))!=0)
                    .Select(j=>side=="in"?inputs[j]:outputs[j]).ToArray();
                doc["history"]![i.ToString()]=side=="in"?Row(ports,[]):Row([],ports);
                bindings[i.ToString()]=side=="in"?Row([],[outputs[i]]):Row([inputs[i]],[]);
            }
            if(reserved)bindings["3"]=side=="in"?Row([inputs[0]],[outputs[3]]):Row([inputs[3]],[outputs[0]]);
            var report=Edit(doc);
            var pending=Workspace.Reconcile(doc);
            var actual=report["pending"]!.AsArray();
            void Verify(bool ok) {
                if(!ok)throw new Exception($"Workspace mismatch {side} graph={graph} reserved={reserved}");
            }
            Verify(actual.Count==pending.Count);
            for(int i=0;i<3;i++)
                Verify(JsonNode.DeepEquals(bindings[i.ToString()]![side],
                    report["document"]!["profiles"]![0]!["bindings"]![i.ToString()]![side]));
            foreach(var p in pending) {
                var item=actual.Single(r=>r!["action"]!.ToString()==ids[p.Index])!;
                Verify(item["kind"]!.ToString()==p.Kind && item["side"]!.ToString()==p.Side);
                Verify(item["rivals"]!.AsArray().Select(x=>x!.ToString()).ToHashSet().SetEquals(p.Rivals.Select(r=>ids[r])));
                Verify(item["options"]!.AsArray().Select(x=>x!["port"]!.ToString()).ToHashSet().SetEquals(p.Available));
            }
            count++;
        }
        Console.WriteLine($"PASS {count} desktop vs native workspace graphs including reservations, alternatives and rivals");
    }
}
