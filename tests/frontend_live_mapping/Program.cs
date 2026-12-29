using System.Diagnostics;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
using Mapper.Frontend;
if(args.Contains("--child")){string? line;while((line=Console.ReadLine())!=null){if(line=="Q")break;Console.WriteLine(line=="P"?"MAPPING_PAUSED input_retained=1 outputs_neutral=1":"PROFILE_RELOADED");Console.Out.Flush();}return;}
var service=new ApplicationService(verificationStore:true);
var flags=BindingFlags.Instance|BindingFlags.NonPublic;
void Set(string key,object? value)=>typeof(ApplicationService).GetField(key,flags)!.SetValue(service,value);
string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b));
void Check(bool ok,string message){if(!ok)throw new Exception(message);}
var store=(string)typeof(ApplicationService).GetField("store",flags)!.GetValue(service)!;
var id="live-test-"+Guid.NewGuid().ToString("N");
var documentPath=Path.Combine(store,id+".json");var profilePath=Path.Combine(store,id+"-compiled.profile");var livePath=Path.Combine(store,id+"-live.profile");
var compiled=JsonNode.Parse("{\"schema_version\":1,\"id\":\"test\",\"name\":\"test\",\"basic_controls\":{\"bindings\":[]}}")!;
var doc=new JsonObject{["deviceKey"]="test-input",["draft"]=new JsonObject{["name"]="test",["output"]="仅键鼠",["gyroEnabled"]=false},["profilePath"]=profilePath};
async Task<JsonElement> Write(){var b=System.Text.Encoding.UTF8.GetBytes(compiled.ToJsonString());await File.WriteAllBytesAsync(profilePath,b);doc["profileSha256"]=Hash(b);var data=System.Text.Encoding.UTF8.GetBytes(doc.ToJsonString());await File.WriteAllBytesAsync(documentPath,data);return JsonSerializer.SerializeToElement(new{id,revision=Hash(data),feedback=false});}
using var child=new Process{StartInfo=new(Environment.ProcessPath!){UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true}};child.StartInfo.ArgumentList.Add("--child");
var log=typeof(ApplicationService).GetMethod("Log",flags)!;child.OutputDataReceived+=(_,e)=>{if(e.Data!=null)log.Invoke(service,[e.Data]);};child.Start();child.BeginOutputReadLine();
try{
 var request=await Write();await File.WriteAllTextAsync(livePath,compiled.ToJsonString());
 Set("session",child);Set("ready",true);Set("deviceKey","test-input");Set("liveProfilePath",livePath);Set("activeDocument",doc.DeepClone());Set("activeDesktop",true);Set("outputName","仅键鼠");
 var empty=JsonSerializer.SerializeToElement(new{});
 var paused=JsonSerializer.SerializeToNode(await service.Handle("service.stop",empty,CancellationToken.None))!;
 Check(paused["state"]!.ToString()=="preview"&&!child.HasExited,"pause retains input process");
 var resumed=JsonSerializer.SerializeToNode(await service.Handle("service.start",request,CancellationToken.None))!;
 Check(resumed["state"]!.ToString()=="running"&&resumed["pid"]!.GetValue<int>()==child.Id,"resume uses same runtime");
 doc["draft"]!["name"]="edited";request=await Write();
 var applied=JsonSerializer.SerializeToNode(await service.Handle("service.apply",request,CancellationToken.None))!;
 Check(applied["appliedRevision"]!.ToString()==request.GetProperty("revision").GetString(),"acknowledged revision applied");
 Set("ConfirmStart",new Func<string,string,CancellationToken,bool>((_,_,_)=>false));doc["draft"]!["output"]="DualShock 4";request=await Write();
 var cancelled=JsonSerializer.SerializeToNode(await service.Handle("service.apply",request,CancellationToken.None))!;
 Check(cancelled["cancelled"]!.GetValue<bool>()&&!child.HasExited&&cancelled["draft"]!["output"]!.ToString()=="仅键鼠","resource cancellation preserves old runtime and selection");
 await File.WriteAllTextAsync(profilePath,"tampered");bool rejected=false;try{await service.Handle("service.apply",request,CancellationToken.None);}catch(InvalidDataException){rejected=true;}
 Check(rejected&&!child.HasExited,"invalid candidate preserves running input");
 Console.WriteLine("PASS persistent input pause/resume, acknowledged live apply, resource cancellation, invalid candidate retention (no hardware)");
}finally{await service.Stop();foreach(var path in new[]{documentPath,profilePath,livePath,livePath+".next"})File.Delete(path);}
