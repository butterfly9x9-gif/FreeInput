using System.IO;
using System.Text.Json.Nodes;
using System.Windows.Threading;
using FreeInput.Client;
using Microsoft.Web.WebView2.Core;
using Microsoft.Win32;

// Desktop transport and pickers. Only the trusted client can select a catalog.
// Never use a profile or a WebView message as a directory name.
internal static class FilterHost
{
    const string Topic="freeinput-filters";
    static JsonObject Call(string action,string? key=null,string? file=null,string? directory=null)=>
        MappingClient.Filters(new(){["action"]=action,["key"]=key,["file"]=file},directory);

    internal static void Bundle(JsonObject file)
    {
        var wanted=new HashSet<string>();
        void Collect(JsonNode? node)
        {
            if (node is JsonArray list) {
                foreach (var item in list) Collect(item);
            } else if (node is JsonObject obj) {
                if (obj["customFilters"] is JsonArray chain)
                    foreach (var entry in chain)
                        if (entry?["key"] is JsonValue key && key.TryGetValue<string>(out var id)) wanted.Add(id);
                foreach (var pair in obj) Collect(pair.Value);
            }
        }
        Collect(file["document"]!["profiles"]);
        var packages=new JsonArray();
        foreach(var key in wanted)packages.Add(Call("export",key)["file"]!.GetValue<string>());
        if(packages.Count>0)file["filterPackages"]=packages;
    }

    internal static async Task Attach(CoreWebView2 web,string root,SessionDiagnostics diagnostics,bool test)
    {
        var dir=Path.Combine(root,"Filters");
        var window=System.Windows.Application.Current.MainWindow;
        bool busy=false;
        async Task<JsonObject> Run(string action,string? key=null,string? file=null)
        {
            var data=await Task.Run(()=>Call(action,key,file,dir));
            if(action is "load" or "install" or "remove"){
                await Task.Run(()=>RuntimeClient.Filters(dir));
                if(data["warnings"] is JsonArray warnings)
                    foreach(var warning in warnings)diagnostics.Log(warning!.ToString(),true);
            }
            return data;
        }
        try{await Run("load");}
        catch(Exception ex){diagnostics.Log("整形脚本库加载失败 · "+ex.Message,true);}
        var poll=new DispatcherTimer{Interval=TimeSpan.FromSeconds(1)};
        poll.Tick+=(_,_)=>{
            if(busy)return;
            try{
                foreach(var issues in new[]{Call("issues"),RuntimeClient.Filters(null,true)}){
                    foreach(var note in issues["issues"]!.AsArray()){
                        var text="已跳过整形脚本 · "+note;
                        diagnostics.Log(text,true);
                        web.PostWebMessageAsJson(new JsonObject{["type"]=Topic,["warning"]=text}.ToJsonString());
                    }
                }
            }catch(Exception ex){diagnostics.Log(ex.Message,true);poll.Stop();}
        };
        window.Closed+=(_,_)=>poll.Stop();
        poll.Start();
        web.WebMessageReceived+=(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)||
               !e.WebMessageAsJson.Contains(Topic,StringComparison.Ordinal))return;
            if(JsonNode.Parse(e.WebMessageAsJson) is not JsonObject r||r["type"]?.ToString()!=Topic)return;
            var reply=new JsonObject{["type"]=Topic,["id"]=r["id"]?.DeepClone()};
            void Send(){
                try{web.PostWebMessageAsJson(reply.ToJsonString());}
                catch(Exception e)when(e is InvalidOperationException or System.Runtime.InteropServices.COMException){}
            }
            if(busy){reply["error"]="请等待当前操作完成";Send();return;}
            busy=true;
            _=window.Dispatcher.InvokeAsync(async ()=>{
                try{
                    var action=r["action"]?.ToString();
                    var key=r["key"]?.ToString();
                    if(action=="download"){
                        var data=await Run("export",key);
                        string path=Path.Combine(root,"export.fifilter");
                        if(!test){
                            var picker=new SaveFileDialog{Title="导出整形脚本",Filter="FreeInput 整形脚本|*.fifilter",
                                FileName=key+".fifilter",OverwritePrompt=true};
                            if(picker.ShowDialog(window)!=true)return;
                            path=picker.FileName;
                        }
                        await File.WriteAllTextAsync(path,data["file"]!.GetValue<string>());
                        reply["data"]=new JsonObject{["name"]=Path.GetFileName(path)};
                    }else if(action is "list" or "check" or "export" or "install" or "remove"){
                        reply["data"]=await Run(action,key,r["file"]?.GetValue<string>());
                    }
                }catch(Exception ex){reply["error"]=ex.Message;}
                finally{busy=false;Send();}
            });
        };
    }
}
