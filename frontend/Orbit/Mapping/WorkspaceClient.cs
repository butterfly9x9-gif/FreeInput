using FreeInput.Client;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;

internal sealed record Snapshot(long Revision,JsonObject? Document,bool Recovered=false,string[]? MotionView=null,JsonObject? PadRoutes=null,JsonObject? EditorView=null);

internal sealed class WorkspaceClient(string folder)
{
    readonly string directory=Path.Combine(folder,"Native");
    internal JsonObject? Migration {get;private set;}

    public Snapshot Load()
    {
        Migration=null;
        var saved=MappingClient.Edit(new(){["inspect"]=false,["view"]="editor",["load"]=true,["optional"]=true},directory);
        var editorView=saved["editorView"] as JsonObject;
        var motionView=saved["motionView"]?.Deserialize<string[]>();
        if(saved["editor"] is JsonObject doc)
            return new(saved["revision"]!.GetValue<long>(),doc,saved["recovered"]!.GetValue<bool>(),motionView,saved["padRoutes"] as JsonObject,editorView);
        // Import is memory-only. Never write through to a previous client.
        var errors=new List<Exception>();
        foreach(var suffix in new[]{"",".bak"}){
            try{
                var bytes=File.ReadAllBytes(Path.Combine(folder,"workspace.json"+suffix));
                var legacy=JsonNode.Parse(bytes) as JsonObject??throw new InvalidDataException("旧配置格式错误");
                if(legacy["schema"] is JsonValue v && v.TryGetValue<int>(out var schema) && schema!=1)
                    throw new NotSupportedException("旧配置版本不受支持，文件已保留");
                var result=MappingClient.Edit(new(){["import"]=legacy});
                Migration=result["migration"]!.AsObject();
                return new(0,result["editor"]!.AsObject(),suffix.Length>0,motionView,EditorView:editorView);
            }
            catch(Exception ex)when(ex is FileNotFoundException or DirectoryNotFoundException){}
            catch(Exception ex)when(ex is InvalidDataException or JsonException or InvalidOperationException){
                errors.Add(ex);
            }
        }
        if(errors.Count!=0)throw new InvalidDataException("配置与备份无法恢复，原文件已保留",new AggregateException(errors));
        return new(0,null,MotionView:motionView,EditorView:editorView);
    }
    public JsonObject ExportProfile(string profileId,long revision) =>
        MappingClient.Edit(new(){["exportProfile"]=profileId,["expected"]=revision},directory);

    // The confirmation path is owned by the live host. No flag in a WebView
    // save or a preview request can turn a draft into a learned preference.
    public JsonObject Confirm(long revision,string profile,JsonObject? physical,string session,
        bool update,bool gravityBlocked) => MappingClient.Edit(new(){
            ["id"]=Guid.NewGuid().ToString("N"),["expected"]=revision,[update?"applied":"started"]=profile,
            ["session"]=session,["gravityBlocked"]=gravityBlocked,
            ["physical"]=physical?.DeepClone(),["view"]="editor",["inspect"]=false
        },directory);

    public JsonObject Save(JsonObject message)
    {
        var request=new JsonObject{
            ["inspect"]=false,
            ["view"]="editor",["id"]=message["transaction"]!.GetValue<string>(),
            ["expected"]=message["revision"]!.GetValue<long>()};
        if(request["expected"]!.GetValue<long>()==0)request["document"]=message["document"]!.DeepClone();
        else if(message["undo"] is JsonValue undo)request["undo"]=undo.DeepClone();
        else request["edits"]=message["edits"]!.DeepClone();
        if(message["catalog"] is JsonArray catalog)request["catalog"]=catalog.DeepClone();
        if(message["physical"] is JsonObject physical){
            var source=new JsonObject();
            foreach(var field in new[]{"key","driver","vendor","product","buttons","axes","hats","contacts","gyro","accel"})
                if(physical[field] is JsonValue value)source[field]=value.DeepClone();
            request["physical"]=source;
        }
        if(message["commands"] is JsonArray commands)request["commands"]=commands.DeepClone();
        if(message["preview"]?.GetValue<bool>()==true)request["preview"]=true;
        return MappingClient.Edit(request,directory);
    }
}
