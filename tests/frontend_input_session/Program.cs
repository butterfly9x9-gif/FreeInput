using System.IO;
using System.Reflection;
using System.Text.Json;
using System.Text.Json.Nodes;
using Mapper.Frontend;

if(args.Length!=2||args[1]!="--authorize-input-only")throw new ArgumentException("Stage directory and explicit input-only authorization required");
var service=new ApplicationService(false,true);
typeof(ApplicationService).GetField("root",BindingFlags.Instance|BindingFlags.NonPublic)!.SetValue(service,Path.GetFullPath(args[0])+Path.DirectorySeparatorChar);
using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(55));
async Task<JsonNode> Call(string method,object parameters)=>JsonSerializer.SerializeToNode(await service.Handle(method,JsonSerializer.SerializeToElement(parameters),timeout.Token))!;
string? savedId=null,savedRevision=null;
try {
 var devices=(await Call("service.devices",new{})).AsArray();
 var device=devices.Single(d=>d!["Driver"]!.ToString()=="flydigi-hid")!;
 var key=device["Key"]!.ToString();
 if(device["Controls"]!.AsArray().Count!=0)throw new Exception("Expected cold discovery with no guessed Flydigi fields");
 await Call("service.preview",new{deviceKey=key});
 JsonNode? initialized=null;
 for(int i=0;i<15;i++){
  await Task.Delay(300,timeout.Token);
  initialized=(await Call("service.devices",new{})).AsArray().Single(d=>d!["Key"]!.ToString()==key);
  if(initialized!["Controls"]!.AsArray().Count>0)break;
 }
 var controls=initialized!["Controls"]!.AsArray();
 if(controls.Count!=33||initialized["Fields"]!.AsArray().Count!=30)throw new Exception("Runtime descriptor did not reach production discovery");
 var status=await Call("service.status",new{});
 if(status["input"]==null||status["state"]!.ToString()!="preview")throw new Exception("No real input telemetry");
 var buttons=new JsonObject();var index=0;
 foreach(var control in controls){var c=control!;buttons[c["id"]!.ToString()]=new JsonArray(new JsonObject{["id"]="control-"+index++,["type"]="press",["ms"]=200,["target"]=c["kind"]!.ToString()=="axis"?"pad:right-stick-x":"key:Q"});}
 var draft=new JsonObject{["name"]="Input session regression",["device"]=key,["output"]="Xbox One",["counts360"]=1000,["buttons"]=buttons,["exclusive"]=new JsonObject(),["gyroEnabled"]=false,["touch"]=false,["touchPassthrough"]=false};
 var id="input-session-test-"+Guid.NewGuid().ToString("N");
 var saved=await Call("service.save",new{id,revision=(string?)null,draft,deviceKey=key});
 savedId=id;savedRevision=saved["revision"]!.ToString();
 Console.WriteLine($"PASS production ApplicationService: cold discovery -> real receiver preview -> native stdout -> host descriptor cache -> discovery {controls.Count} controls -> save/compile all controls; no output session started");
}finally{
 await service.Stop();
 if(savedId!=null)await Call("service.delete",new{id=savedId,revision=savedRevision});
}
