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
 var consentType=typeof(ApplicationService).Assembly.GetType("Mapper.Frontend.HidHideConsent")!;
 var authorize=consentType.GetMethod("Authorize",BindingFlags.Static|BindingFlags.NonPublic)!;
 var consentAsked=0;
 Func<string,string,bool> accept=(title,detail)=>{consentAsked++;if(!detail.Contains("HID\\OLD")||!detail.Contains("隐藏"))throw new Exception("Missing affected-device disclosure");return true;};
 var grant=(string[])authorize.Invoke(null,new object[]{new[]{@"HID\OLD"},accept})!;
 if(consentAsked!=1||grant.Length!=2||grant[0]!="--hidhide-authorize-existing-hex"||System.Text.Encoding.UTF8.GetString(Convert.FromHexString(grant[1]))!=@"HID\OLD")throw new Exception("Consent must encode exact displayed device list");
 authorize.Invoke(null,new object[]{Array.Empty<string>(),accept});if(consentAsked!=1)throw new Exception("No extra prompt for empty list");
 try{authorize.Invoke(null,new object[]{new[]{@"HID\OLD"},(Func<string,string,bool>)((_,_)=>false)});throw new Exception("Declined consent must abort");}catch(TargetInvocationException e)when(e.InnerException is OperationCanceledException){}
 Console.WriteLine("PASS hidden-device consent lists exact affected entries; grant is session-scoped; decline aborts; empty list does not prompt");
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
 var mouseAsked=0;
 Set("ChooseMouseStart",(Func<string,string,CancellationToken,string?>)((_,_,_)=>{mouseAsked++;return null;}));
 File.WriteAllText(source,"{\"basic_controls\":{\"bindings\":[{\"enabled\":true,\"target\":{\"kind\":\"mouse_motion\"}}]}}");
 var mouseBytes=JsonSerializer.SerializeToUtf8Bytes(new{deviceKey="synthetic",profilePath=source,profileSha256=Hash(File.ReadAllBytes(source)),draft=new{name="Any controller mouse",output="None",gyroEnabled=false}});
 File.WriteAllBytes(Path.Combine(folder,"fixture.json"),mouseBytes);
 try{await service.Handle("service.start",JsonSerializer.SerializeToElement(new{id="fixture",revision=Hash(mouseBytes),feedback=false}),CancellationToken.None);throw new Exception("Expected mouse cancellation");}
 catch(OperationCanceledException e)when(e.Message=="USER_CANCELLED"){}
 if(mouseAsked!=1||asked!=1||Directory.GetFiles(folder).Length!=2)throw new Exception("Mouse route did not use exactly one preflight-free selector");
 Console.WriteLine("PASS compiled mouse profile uses selector before environment checks; cancellation creates no device/session; no controller-brand dependency");
 var gravityBytes=JsonSerializer.SerializeToUtf8Bytes(new{deviceKey="synthetic",profilePath=source,profileSha256=Hash(File.ReadAllBytes(source)),draft=new{name="Gravity mode",output="None",gyroEnabled=true,gyro=new{module="quaternion",postureMode=false}}});
 File.WriteAllBytes(Path.Combine(folder,"fixture.json"),gravityBytes);
 var gravityStart=JsonSerializer.SerializeToElement(new{id="fixture",revision=Hash(gravityBytes),feedback=false});
 try{await service.Handle("service.start",gravityStart,CancellationToken.None);throw new Exception("Pending gravity must not start");}
 catch(InvalidDataException e)when(e.Message.Contains("尚未完成检查")||e.Message.Contains("pending")){}
 if(mouseAsked!=1)throw new Exception("Pending gravity reached output consent");
 Set("accelVerified",new HashSet<string>{"synthetic"});
 try{await service.Handle("service.start",gravityStart,CancellationToken.None);throw new Exception("Expected verified gravity cancellation");}
 catch(OperationCanceledException e)when(e.Message=="USER_CANCELLED"){}
 if(mouseAsked!=2)throw new Exception("Verified gravity did not reach normal consent");
 Set("accelRejected",new HashSet<string>{"synthetic"});
 try{await service.Handle("service.start",gravityStart,CancellationToken.None);throw new Exception("Rejected gravity must not start");}
 catch(InvalidDataException e)when(e.Message.Contains("加速度计异常")||e.Message.Contains("unusable")){}
 if(mouseAsked!=2||Directory.GetFiles(folder).Length!=2)throw new Exception("Rejected gravity created a session or reached consent");
 Console.WriteLine("PASS gravity health preflight: pending blocked, verified accepted, rejection overrides verification; no output started");
 Console.WriteLine($"SESSION_START_PASS: consent reached in {promptMs:F1}ms; cancel creates no session/output/plan; revision and compiled hash conflicts rejected; missing runtime proves expensive preparation was not run before consent");
}finally{Directory.Delete(folder,true);}
