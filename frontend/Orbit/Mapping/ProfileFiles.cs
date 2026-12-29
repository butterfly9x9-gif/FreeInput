using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using Microsoft.Web.WebView2.Core;
using Microsoft.Win32;

// The web client may request a picker, never a file system path. Workspace
// ownership, grouping, conversion and merging stay in the portable editor.
internal static class ProfileFiles
{
    const string Topic="freeinput-profile-file";
    const string Filter="FreeInput 配置 (*.json)|*.json";
    const int MaxBytes=16*1024*1024;

    internal static void Attach(CoreWebView2 web,WorkspaceClient store,string? testFolder)
    {
        var window=System.Windows.Application.Current.MainWindow;
        bool busy=false;
        web.WebMessageReceived+=(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal) ||
               !e.WebMessageAsJson.Contains(Topic,StringComparison.Ordinal))return;
            if(JsonNode.Parse(e.WebMessageAsJson) is not JsonObject req||req["type"]?.ToString()!=Topic)return;
            var reply=new JsonObject{["type"]=Topic,["id"]=req["id"]?.DeepClone()};
            void Send(){
                try{web.PostWebMessageAsJson(reply.ToJsonString());}
                catch(Exception ex)when(ex is InvalidOperationException or System.Runtime.InteropServices.COMException){}
            }
            if(busy){reply["error"]="请先完成当前文件操作";Send();return;}
            busy=true;
            // A native modal picker must be opened outside the WebView callback.
            _=window.Dispatcher.InvokeAsync(async ()=>{
                try{
                    string? path=testFolder==null?null:Path.Combine(testFolder,"profile.json");
                    if(req["operation"]?.ToString()=="export"){
                        var id=req["profile"]!.GetValue<string>();
                        var revision=req["revision"]!.GetValue<long>();
                        var file=await Task.Run(()=>store.ExportProfile(id,revision));
                        if(req["includeFilters"]?.GetValue<bool>()==true)FilterHost.Bundle(file);
                        var doc=file["document"]!;
                        string title=doc["profiles"]![doc["profile"]!.GetValue<int>()]!["name"]!.GetValue<string>();
                        if(path==null){
                            string safe=string.Join("_",title.Split(Path.GetInvalidFileNameChars()));
                            var picker=new SaveFileDialog{Title="导出配置",Filter=Filter,DefaultExt=".json",
                                FileName=safe+".freeinput.json",AddExtension=true,OverwritePrompt=true};
                            if(picker.ShowDialog(window)!=true)return;
                            path=picker.FileName;
                        }
                        var bytes=JsonSerializer.SerializeToUtf8Bytes(file);
                        if(bytes.Length>MaxBytes)throw new InvalidDataException("配置文件超过 16 MB");
                        var temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
                        try{
                            await File.WriteAllBytesAsync(temp,bytes);
                            File.Move(temp,path,true);
                        }finally{File.Delete(temp);}
                    }else if(req["operation"]?.ToString()=="import"){
                        if(path==null){
                            var picker=new OpenFileDialog{Title="导入配置",Filter=Filter,CheckFileExists=true};
                            if(picker.ShowDialog(window)!=true)return;
                            path=picker.FileName;
                        }
                        await using var stream=File.OpenRead(path);
                        if(stream.Length>MaxBytes)throw new InvalidDataException("配置文件超过 16 MB");
                        reply["file"]=await JsonNode.ParseAsync(stream) as JsonObject ??
                            throw new InvalidDataException("请选择 FreeInput 导出的配置文件");
                    }else return;
                    reply["name"]=Path.GetFileName(path);
                }catch(JsonException){reply["error"]="文件内容不完整或格式有误";}
                catch(Exception ex){reply["error"]=ex.Message;}
                finally{busy=false;Send();}
            });
        };
    }
}
