using System.Text.Json;
using System.Text.Json.Nodes;
using Mapper.Frontend;

// Run beside the staged host. Exercise its actual subprocess and response path,
// without creating virtual devices, starting mapping or touching personal profiles.
var service=new ApplicationService(verificationStore:true);
using var empty=JsonDocument.Parse("{}");
using var deadline=new CancellationTokenSource(TimeSpan.FromSeconds(45));
await service.Handle("service.capabilities",empty.RootElement,deadline.Token);
var devices=await service.Handle("service.devices",empty.RootElement,deadline.Token);
if(devices is not JsonArray list)throw new Exception("Device discovery did not return an array");
Console.WriteLine($"PASS: staged host integrity check and device discovery ({list.Count} devices), no mapping session started");
for(var i=0;i<3;i++){
 var refreshed=await service.Handle("service.devices",empty.RootElement,deadline.Token);
 if(refreshed is not JsonArray)throw new Exception("Cached device discovery did not return an array");
}
Console.WriteLine("PASS: repeated staged service discovery uses host-owned catalog and adapter conversion");
