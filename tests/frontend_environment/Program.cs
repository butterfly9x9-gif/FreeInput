using Mapper.Frontend;
using System.Text.Json;
static void Check(bool value,string message){if(!value)throw new Exception(message);}
static void Reject(Action action,string message){try{action();}catch(InvalidDataException){return;}throw new Exception(message);}
if(args.Contains("--eof-child")){Console.Write(Console.In.ReadToEnd().Length==0?"EOF":"BAD");return;}
OutputChecks.Run();
var apps=EnvironmentChecks.ReadPaths("--app-reg \"C:\\Tools\\mapper_pc_app.exe\"\r\n--app-reg \"C:\\Other\\other.exe\"\n","app-reg");
var hidden=EnvironmentChecks.ReadPaths("--dev-hide \"HID\\OLD\"\n--dev-hide \"HID\\OTHER\"\n","dev-hide");
Check(apps.Count==2&&apps.Contains(@"c:\tools\MAPPER_PC_APP.exe"),"Case-insensitive exact paths");
Reject(()=>EnvironmentChecks.ReadPaths("--app-reg fake","app-reg"),"Reject unquoted list");
Reject(()=>EnvironmentChecks.ReadPaths("--dev-hide \"a\"","app-reg"),"Reject wrong verb");
Reject(()=>EnvironmentChecks.ReadPaths("--app-reg \"a\" more \"b\"","app-reg"),"Reject malformed paths");
Check(!EnvironmentChecks.ReadFlag("--cloak-off\r\n","cloak"),"Read false state");
Reject(()=>EnvironmentChecks.ReadFlag("not enabled","cloak"),"Unknown flag must not become false");
// A successful CLI process can stop halfway through a redirected Unicode path.
// Startup must not accept its partial prefix or drop the next player's entries.
Reject(()=>EnvironmentChecks.ReadPaths("--app-reg \"C:\\Old.exe\"\r\n--app-reg \"X:\\","app-reg"),"Incomplete redirected list");
var appPath=@"X:\手柄 测试\FreeInput.Orbit.exe";
var baseline=new EnvironmentSetup("unused",app=>{
    var listed=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    if(app==appPath)listed.Add(app);
    return new(listed,new(StringComparer.OrdinalIgnoreCase){@"HID\OTHER"},false,false);
});
var startup=baseline.Inspect("unused",default);
Check(startup.Hidden.Contains(@"HID\OTHER")&&!startup.Cloak&&startup.Apps.Count==0,"Native read keeps hidden devices private at startup");
var reviewed=baseline.Inspect("unused",default,appPath);
Check(reviewed.Apps.SetEquals([appPath])&&reviewed.Hidden.SetEquals(startup.Hidden),"Exact Unicode recovery query");
Reject(()=>new EnvironmentSetup("unused",_=>throw new InvalidDataException()).Inspect("unused",default),"Broken driver state cannot fall back to an empty list");
var journal=EnvironmentChecks.JournalHeader+"\nmapper_executable=C:\\Tools\\mapper_pc_app.exe preexisting=1\ncloak_preexisting=1\nselected_hid_interface=\\\\?\\hid#new\nhidden_device_instance=HID\\NEW preexisting=0\nselected_hid_interface=\\\\?\\hid#old\nhidden_device_instance=HID\\OLD preexisting=1\n";
var record=EnvironmentChecks.ReadRecovery(journal);
var orbit=EnvironmentChecks.ReadRecovery(journal.Replace("mapper_pc_app.exe","FreeInput.Orbit.exe"));
Check(EnvironmentChecks.Differences(orbit,apps,hidden,false,false).Count()==2,"Orbit app and cloak recovery steps");
Reject(()=>EnvironmentChecks.ReadRecovery(journal.Replace("mapper_pc_app.exe","unknown.exe")),"Unknown owner");
var newRecord=EnvironmentChecks.ReadRecovery(journal+"cloak_existing_device=HID\\OTHER\n");
Check(EnvironmentChecks.IsRestored(newRecord,apps,hidden,true,false),"New journal preserves unrelated preexisting entries");
hidden.Remove(@"HID\OTHER");Check(!EnvironmentChecks.IsRestored(newRecord,apps,hidden,true,false),"Original global list is verified before archiving recovery");hidden.Add(@"HID\OTHER");
Check(EnvironmentChecks.IsRestored(record,apps,hidden,true,false),"Preserve preexisting app/device/cloak and other software entries");
hidden.Add(@"HID\NEW");Check(!EnvironmentChecks.IsRestored(record,apps,hidden,true,false),"Newly hidden device not restored");hidden.Remove(@"HID\NEW");
hidden.Remove(@"HID\OLD");Check(!EnvironmentChecks.IsRestored(record,apps,hidden,true,false),"Missing preexisting device not restored");hidden.Add(@"HID\OLD");
Check(!EnvironmentChecks.IsRestored(record,apps,hidden,false,false),"Global switch must match recorded baseline");
Check(!EnvironmentChecks.IsRestored(record,apps,hidden,true,true),"Inverse list cannot be interpreted as allow list");
apps.Remove(@"C:\Tools\mapper_pc_app.exe");Check(!EnvironmentChecks.IsRestored(record,apps,hidden,true,false),"Preexisting app must remain");
Reject(()=>EnvironmentChecks.ReadRecovery(journal.Replace("preexisting=1","preexisting=x")),"Malformed journal rejected");
Reject(()=>EnvironmentChecks.ReadRecovery(journal+"unknown=value\n"),"Unexpected trailing data rejected");
Reject(()=>EnvironmentChecks.ReadRecovery(journal.Replace("C:\\Tools\\mapper_pc_app.exe","relative.exe")),"Relative app rejected");
using var cancel=new CancellationTokenSource(TimeSpan.FromSeconds(30));
Reject(()=>EnvironmentSetup.ValidateCli("HidHideCLI.exe",cancel.Token),"Relative executable never runs");
Reject(()=>EnvironmentSetup.ValidateCli(@"C:\missing\other.exe",cancel.Token),"Wrong executable never runs");
Check(EnvironmentSetup.Run(Environment.ProcessPath!,new[]{"--eof-child"},cancel.Token)=="EOF","One-shot helper gets EOF, not live session stdin");
var testMutex=@"Local\FreeInputEnvironmentTest-"+Guid.NewGuid().ToString("N");
EnvironmentSetup.Exclusive(()=>{
 var blocked=Task.Run(()=>{try{EnvironmentSetup.Exclusive(()=>true,testMutex);return false;}catch(InvalidOperationException){return true;}}).GetAwaiter().GetResult();
 Check(blocked,"No inspection/archive alongside native session mutex owner");return true;
},testMutex);
Console.WriteLine("PASS environment parsers, recovery ownership/baseline, malformed state rejection, process EOF, session exclusion");
var temporary=Path.Combine(Path.GetTempPath(),"freeinput-environment-test-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(temporary);
try{
 var settings=Path.Combine(temporary,"settings.json");
 var missing=Path.Combine(temporary,"HidHideCLI.exe");
 File.WriteAllText(settings,JsonSerializer.Serialize(new{version=1,hidHideCli=missing}));
 Check(new EnvironmentSetup(settings).SelectedCli()==missing,"Invalid explicit path must not silently fall back to another install");
 var fake=Path.Combine(temporary,"installer.exe");File.WriteAllText(fake,"not the official installer");
 Reject(()=>HidHideInstaller.Verify(fake,cancel.Token),"Corrupt installer must never run");
 using(var file=File.OpenWrite(fake))file.SetLength(8078016);
 Reject(()=>HidHideInstaller.Verify(fake,cancel.Token),"Matching size does not bypass content hash validation");
}finally{Directory.Delete(temporary,true);}
if(args.Length==2&&args[0]=="--verify-installer"){
 HidHideInstaller.Verify(args[1],cancel.Token);Console.WriteLine("PASS official installer content hash and publisher signature; installer was not run");
}
if(args.Contains("--inspect-installed")) {
 var setup=new EnvironmentSetup(Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString("N"),"settings.json"));
 Console.WriteLine("Detected CLI: "+setup.SelectedCli());
 var report=await setup.Check(cancel.Token);
 Console.WriteLine(JsonSerializer.Serialize(report,new JsonSerializerOptions{WriteIndented=true,Encoder=System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping}));
 // Read-only actual-machine check. No virtual devices, installs or hidden-state changes.
}
