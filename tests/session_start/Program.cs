using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using Mapper.Frontend;

var folder=Path.Combine(Path.GetTempPath(),"freeinput-start-test-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(folder);
var service=new ApplicationService(false,true);
void Set(string field,object value)=>typeof(ApplicationService).GetField(field,BindingFlags.Instance|BindingFlags.NonPublic)!.SetValue(service,value);
Set("store",folder);Set("root",Path.Combine(folder,"missing-runtime")+Path.DirectorySeparatorChar);
string Hash(byte[] bytes)=>Convert.ToHexString(SHA256.HashData(bytes));
var source=Path.Combine(folder,"compiled.profile");File.WriteAllText(source,"{}");
var bytes=JsonSerializer.SerializeToUtf8Bytes(new{deviceKey="synthetic",profilePath=source,profileSha256=Hash(File.ReadAllBytes(source)),draft=new{name="Synthetic start",output="Xbox One",gyroEnabled=false}});
File.WriteAllBytes(Path.Combine(folder,"fixture.json"),bytes);
var asked=0;var watch=Stopwatch.StartNew();double promptMs=0;
Set("ConfirmStart",(Func<string,string,CancellationToken,bool>)((_,_,_)=>{asked++;promptMs=watch.Elapsed.TotalMilliseconds;return false;}));
try{
 try{await service.Handle("service.start",JsonSerializer.SerializeToElement(new{id="fixture",revision=Hash(bytes),feedback=false}),CancellationToken.None);throw new Exception("Expected cancellation");}
 catch(OperationCanceledException e) when(e.Message=="USER_CANCELLED"){}
 if(asked!=1)throw new Exception("Consent not reached before environment/plan/integrity checks");
 if(Directory.GetFiles(folder).Length!=2)throw new Exception("Cancellation wrote session files");
 var status=JsonSerializer.SerializeToElement(service.Status());
 if(status.GetProperty("state").GetString()!="idle"||status.GetProperty("deviceKey").ValueKind!=JsonValueKind.Null||status.GetProperty("sessionId").ValueKind!=JsonValueKind.Null)throw new Exception("Cancelled start mutated session state");
 try{await service.Handle("service.start",JsonSerializer.SerializeToElement(new{id="fixture",revision="wrong",feedback=false}),CancellationToken.None);throw new Exception("Expected conflict");}catch(InvalidDataException e)when(e.Message=="PROFILE_CONFLICT"){}
 if(asked!=1)throw new Exception("Conflicting revision prompted");
 File.WriteAllText(source,"changed");
 try{await service.Handle("service.start",JsonSerializer.SerializeToElement(new{id="fixture",revision=Hash(bytes),feedback=false}),CancellationToken.None);throw new Exception("Expected compiled conflict");}catch(InvalidDataException e)when(e.Message=="COMPILED_PROFILE_CHANGED"){}
 if(asked!=1)throw new Exception("Changed compiled profile prompted");
 Console.WriteLine($"SESSION_START_PASS: consent reached in {promptMs:F1}ms; cancel creates no session/output/plan; revision and compiled hash conflicts rejected; missing runtime proves expensive preparation was not run before consent");
}finally{Directory.Delete(folder,true);}
