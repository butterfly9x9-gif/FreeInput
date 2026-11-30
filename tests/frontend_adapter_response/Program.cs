using Mapper.Frontend;
using System.Diagnostics;
using System.Text;

var root=Path.Combine(Path.GetTempPath(),"freeinput-adapter-response-"+Guid.NewGuid().ToString("N"));
Directory.CreateDirectory(root);
try {
    if(args.Length>0){
      var producer=new ProcessStartInfo(args[0]){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
      producer.ArgumentList.Add("--descriptor-telemetry");
      using var app=Process.Start(producer)!;
      var lines=new List<string>();while(await app.StandardOutput.ReadLineAsync() is string line)lines.Add(line);
      await app.WaitForExitAsync();
      if(app.ExitCode!=0||lines.Count!=1)throw new Exception("Descriptor line framing failed: "+await app.StandardError.ReadToEndAsync());
      var fields=InputDescriptorTelemetry.Read(lines[0]);
      if(fields.Count!=30||!fields.Any(f=>f!.ToString().Contains("semantic=button_23"))||!fields.Any(f=>f!.ToString().Contains("semantic=axis_6")))throw new Exception("Controller fields lost in host read");
      foreach(var bad in new[]{"UI_DESCRIPTOR [","UI_DESCRIPTOR []","UI_DESCRIPTOR [12]"}){
        try{InputDescriptorTelemetry.Read(bad);throw new Exception("Malformed descriptor accepted");}catch(Exception e) when(e is System.Text.Json.JsonException or InvalidDataException){}
      }
      Console.WriteLine("PASS production native descriptor -> redirected stdout ReadLine -> production host parser: 23 buttons, 6 axes, hat");
    }
    var single=System.Text.Json.Nodes.JsonNode.Parse("""{"Id":"a","InputArguments":["--device","a"]}""")!;
    var pair=System.Text.Json.Nodes.JsonNode.Parse("""{"Id":"pair","InputArguments":["--pair-left","l","--pair-right","r"]}""")!;
    if(!InputPreviewArguments.Read(single).SequenceEqual(new[]{"--device","a"}) || !InputPreviewArguments.Read(pair).SequenceEqual(new[]{"--pair-left","l","--pair-right","r"}))throw new Exception("preview source selection lost");
    foreach(var bad in new[]{"""{"Id":"a"}""","""{"Id":"a","InputArguments":["--device","b"]}""","""{"Id":"p","InputArguments":["--pair-left","l","--pair-right","l"]}"""}) {
      try {InputPreviewArguments.Read(System.Text.Json.Nodes.JsonNode.Parse(bad)!);throw new Exception("invalid preview source accepted");}catch(InvalidDataException){}
    }
    Console.WriteLine("PASS single/pair preview source arguments and malformed source rejection");
    var profile=Path.Combine(root,"personal.json");File.WriteAllText(profile,"personal data");
    var revision=Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(profile)));
    try{ProfileDeletion.Delete(root,profile,"stale");throw new Exception("stale deletion accepted");}catch(InvalidDataException){}
    if(!File.Exists(profile))throw new Exception("conflicted profile lost");
    try{ProfileDeletion.Delete(root,Path.Combine(root,"outside","personal.json"),revision);throw new Exception("outside deletion accepted");}catch(InvalidDataException){}
    ProfileDeletion.Delete(root,profile,revision);
    if(File.Exists(profile)||File.ReadAllText(Directory.GetFiles(Path.Combine(root,"Deleted")).Single())!="personal data")throw new Exception("profile archive contract failed");
    foreach(var archived in Directory.GetFiles(Path.Combine(root,"Deleted")))File.Delete(archived);Directory.Delete(Path.Combine(root,"Deleted"));
    var log=Path.Combine(root,"failure.txt");
    void Failure(int code,string stdout,string stderr,string expected) {
        try { AdapterResponse.Read(code,stdout,stderr,log);throw new Exception("Failure accepted"); }
        catch(InvalidDataException e) {
            if(!e.Message.Contains(expected))throw new Exception(e.Message);
            var evidence=File.ReadAllText(log);
            if(!evidence.Contains("exitCode="+code)||!evidence.Contains("[stdout]\n"+stdout)||!evidence.Contains("[stderr]\n"+stderr))throw new Exception("Lost process evidence");
        }
    }
    // Real Windows PowerShell subprocess fails before it can produce any JSON.
    var script=Path.Combine(root,"broken.ps1");
    File.WriteAllText(script,"[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)\n$ErrorActionPreference='Stop'\nthrow 'DEPENDENCY_BOOT_FAILURE'",new UTF8Encoding(true));
    var info=new ProcessStartInfo("powershell.exe"){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,StandardOutputEncoding=Encoding.UTF8,StandardErrorEncoding=Encoding.UTF8};
    foreach(var arg in new[]{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-File",script})info.ArgumentList.Add(arg);
    using(var p=Process.Start(info)!){var output=p.StandardOutput.ReadToEndAsync();var error=p.StandardError.ReadToEndAsync();await p.WaitForExitAsync();if(p.ExitCode==0||!string.IsNullOrWhiteSpace(await output)||!(await error).Contains("DEPENDENCY_BOOT_FAILURE"))throw new Exception("Invalid reproduction");Failure(p.ExitCode,await output,await error,"CONFIG_SERVICE_PROCESS_FAILED");}
    Failure(0,"not json","parser detail","CONFIG_SERVICE_RESPONSE_INVALID");
    Failure(0,"[]","","CONFIG_SERVICE_RESPONSE_INVALID");
    Failure(0,"{\"ok\":\"yes\"}","","CONFIG_SERVICE_RESPONSE_INVALID");
    Failure(1,"{\"ok\":false,\"error\":\"DEVICE_OFFLINE\",\"location\":\"line 12\"}","","DEVICE_OFFLINE");
    var valid=AdapterResponse.Read(0,"\uFEFF{\"ok\":true,\"result\":{\"name\":\"新配置\"}}","",log);
    if(valid["name"]?.ToString()!="新配置")throw new Exception("UTF8 response changed");
    Console.WriteLine("PASS: empty stdout, real subprocess failure, malformed response, structured errors and UTF8 success");
}finally{foreach(var path in Directory.GetFiles(root))File.Delete(path);Directory.Delete(root);}
