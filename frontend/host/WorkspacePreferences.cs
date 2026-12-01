using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace Mapper.Frontend;
// Small durable workspace checkpoint, separate from compiled Profiles and sessions.
internal sealed class WorkspacePreferences(string path)
{
    internal static readonly string[] Keys=["freeinput.workspace.recovery.v1","freeinput.settings.auto-save.v1","freeinput.settings.theme.v1","freeinput.settings.language.v1","freeinput.control-layouts.v1"];
    internal JsonObject Read(){
        if(!File.Exists(path))return new();
        try{return JsonNode.Parse(File.ReadAllText(path)) as JsonObject ?? new();}
        catch(JsonException){File.Copy(path,path+".unreadable",true);return new();}
    }
    internal void Write(JsonElement values){
        if(values.ValueKind!=JsonValueKind.Object || values.GetRawText().Length>500000)throw new InvalidDataException("Invalid workspace checkpoint");
        var result=new JsonObject();
        foreach(var p in values.EnumerateObject()){
            if(!Keys.Contains(p.Name)||p.Value.ValueKind!=JsonValueKind.String)throw new InvalidDataException("Unknown workspace preference");
            result[p.Name]=p.Value.GetString();
        }
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temp=path+".tmp";File.WriteAllText(temp,result.ToJsonString());File.Move(temp,path,true);
    }
    internal string Script(){
        var state=Read().ToJsonString();var keys=JsonSerializer.Serialize(Keys);var language=JsonSerializer.Serialize(System.Globalization.CultureInfo.CurrentUICulture.Name);
        return $$$"""
        (()=>{const saved={{{state}}},keys={{{keys}}};
        window.__freeinputSystemLanguage={{{language}}};
        for(const k of keys)if(typeof saved[k]==='string')localStorage.setItem(k,saved[k]);
        window.__freeinputPreferences=()=>Object.fromEntries(keys.filter(k=>localStorage.getItem(k)!==null).map(k=>[k,localStorage.getItem(k)]));
        let seq=0,pending=false;
        addEventListener('freeinput:preferences-changed',()=>{if(pending)return;pending=true;setTimeout(()=>{pending=false;chrome.webview.postMessage({v:1,id:'preferences-'+(++seq),method:'service.workspace.checkpoint',params:{values:window.__freeinputPreferences()}})},200)});
        })();
        """;
    }
}
