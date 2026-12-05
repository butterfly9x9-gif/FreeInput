using Mapper.Frontend;
using System.Diagnostics;

static void Check(bool ok,string message){if(!ok)throw new Exception(message);}
var topology="switch";var calls=0;
var cache=new DeviceInventoryCache(()=>topology);
Task<string[]> Discover(CancellationToken token){calls++;return Task.FromResult(new[]{topology});}
var first=await cache.Read(Discover,default);first[0]="mutated";
for(var i=0;i<30;i++)Check((await cache.Read(Discover,default))[0]=="switch","cache owns its snapshot");
Check(calls==1,"periodic UI refresh must not restart native discovery");
topology="switch+xbox";await cache.Read(Discover,default);
Check(calls==2,"hotplug refreshes discovery");
topology="xbox";await cache.Read(Discover,default);
Check(calls==3,"unplug refreshes discovery");
topology="race";
await cache.Read(ct=>{calls++;topology="changed-during-discovery";return Task.FromResult(new[]{"race"});},default);
await cache.Read(Discover,default);Check(calls==5,"changing topology during discovery is not cached");
topology="failure";
try{await cache.Read(ct=>throw new IOException("probe failed"),default);}catch(IOException){}
await cache.Read(Discover,default);Check(calls==6,"failed discovery is retryable");
cache.Invalidate();await cache.Read(Discover,default);Check(calls==7,"explicit stop/reconnect refreshes metadata after the reader stops");
Console.WriteLine("Inventory cache: refresh isolation, hotplug, race, failure and snapshot ownership passed.");
// Optional physical validation: exercise the exact passive Windows topology
// path used by the host while a separate raw recorder observes the controller.
if(args.Length==1){
 var windows=new DeviceInventoryCache();var count=0;var watch=Stopwatch.StartNew();
 for(var i=0;i<5;i++){
  var rows=await windows.Read(async token=>{
   count++;using var process=new Process{StartInfo=new(args[0]){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true}};
   process.StartInfo.ArgumentList.Add("--list-devices");process.StartInfo.ArgumentList.Add("--authorize-input-read");
   process.Start();var output=process.StandardOutput.ReadToEndAsync();var error=process.StandardError.ReadToEndAsync();
   await process.WaitForExitAsync(token);Check(process.ExitCode==0,await error);
   return (await output).Split('\n');
  },default);
  Console.WriteLine($"poll={i} elapsed={watch.Elapsed.TotalSeconds:F3} native_discoveries={count} rows={rows.Length}");
  if(i!=4)await Task.Delay(5000);
 }
}
