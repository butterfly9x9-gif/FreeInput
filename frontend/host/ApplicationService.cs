using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Windows;
namespace Mapper.Frontend;
// Non-realtime application facade: the existing App owns Input/Core/Output and teardown.
public sealed class ApplicationService {
 readonly string root=AppContext.BaseDirectory;
 readonly bool authorizedSessionTest;
 readonly string store;
 internal readonly WorkspacePreferences Preferences;
 internal readonly WindowCloseSettings CloseSettings;
 readonly EnvironmentSetup environment;
 internal Action<string>? ThemeChanged;
 internal Func<string,string,CancellationToken,bool>? ConfirmStart;
 internal Func<string,string,CancellationToken,string?>? ChooseMouseStart;
 readonly SemaphoreSlim gate=new(1,1);
 readonly DeviceInventoryCache deviceInventory=new();
 Process? session;
 FreeInput.Shared.OutputLease? outputLease;
 string? appliedRevision,sessionId,deviceKey;
 bool ready,initialized,preview,closing,activeRawPassthrough;
 public void PrepareClose()=>closing=true;
 string? outputName;
 JsonNode? input;
 readonly SessionCalibration calibration=new();
 string? lastError;
 object? environmentSnapshot,outputPreparationSnapshot;
 public void RecordError(string method,string error){lock(log)lastError=method+": "+error;}
 readonly HashSet<string> accelRejected=new();
 readonly HashSet<string> accelVerified=new();
 bool activeNeedsAccel,healthStopRequested;
 long logBytes;
 readonly Queue<string> log=new();
 readonly Dictionary<string,JsonNode> observedInputFields=new();
 public ApplicationService(bool authorizedTest=false,bool verificationStore=false){authorizedSessionTest=authorizedTest;store=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"MapperFrontendV02",verificationStore?"Verification":"Profiles");HostStorage.VerifyProfiles(store);Preferences=new(Path.Combine(Path.GetDirectoryName(store)!,verificationStore?"verification-workspace.json":"workspace-preferences.json"));CloseSettings=new(Path.Combine(Path.GetDirectoryName(store)!,verificationStore?"verification-window.json":"window-settings.json"));environment=new(Path.Combine(Path.GetDirectoryName(store)!,verificationStore?"verification-environment.json":"environment-settings.json"));}
 string Backend=>Path.Combine(root,"backend");
 string App=>Path.Combine(Backend,"build","v1-win","Release","mapper_pc_app.exe");
 static string Hash(byte[] bytes)=>Convert.ToHexString(SHA256.HashData(bytes));
 string Profile(string id){if(!Regex.IsMatch(id,"^[a-zA-Z0-9-]{1,80}$"))throw new InvalidDataException("INVALID_PROFILE_ID");return Path.Combine(store,id+".json");}
 static string Str(JsonElement p,string key)=>p.GetProperty(key).GetString()??throw new InvalidDataException(key);
 public object Status(bool includeLogs=false)=>new {protocol=1,state=session==null?"idle":session.HasExited?"exited":ready?(preview?"preview":"running"):initialized?"waiting":"starting",pid=session?.Id,exitCode=session?.HasExited==true?session.ExitCode:(int?)null,appliedRevision,sessionId,deviceKey,outputName,accelRejected=IsAccelRejected(deviceKey),accelVerified=IsAccelVerified(deviceKey),calibration=CalibrationSnapshot(),lastError,environment=environmentSnapshot,outputPreparation=outputPreparationSnapshot,input=InputSnapshot(),log=includeLogs?LogSnapshot():Array.Empty<string>()};
 object? CalibrationSnapshot(){lock(log)return activeRawPassthrough?GyroCalibrationMode.PassthroughStatus():calibration.Snapshot();}
 bool IsAccelRejected(string? key){lock(log)return key!=null&&accelRejected.Contains(key);}
 bool IsAccelVerified(string? key){lock(log)return key!=null&&!accelRejected.Contains(key)&&accelVerified.Contains(key);}
 static bool NeedsAcceleration(JsonNode draft)=>draft["gyroEnabled"]?.GetValue<bool>()==true && draft["gyro"]?["postureMode"]?.GetValue<bool>()!=true &&
   (draft["gyro"]?["module"]?.ToString()!="simple" || (draft["routes"]?["simple"]?.ToString()=="imu:virtual" && draft["aim"]?["simple"]?["imuMode"]?.ToString()=="直接穿透"));
 string[] LogSnapshot(){lock(log)return log.ToArray();}
 JsonNode? InputSnapshot(){lock(log)return session?.HasExited==false?input?.DeepClone():null;}
 void Log(string? line){if(line==null)return;lock(log){
   if(line.StartsWith("UI_DESCRIPTOR ",StringComparison.Ordinal)){
     try{if(deviceKey!=null)observedInputFields[deviceKey]=InputDescriptorTelemetry.Read(line);}
     catch(Exception e) when(e is JsonException or InvalidDataException){lastError="输入控件声明读取失败："+e.Message;}
     return;
   }
   if(line.StartsWith("UI_STATE ",StringComparison.Ordinal)){try{input=JsonNode.Parse(line[9..]);ready=input!=null;
     if(input?["accelVerified"]?.GetValue<bool>()==true && deviceKey!=null)accelVerified.Add(deviceKey);
     if(input?["accelRejected"]?.GetValue<bool>()==true && deviceKey!=null){
       accelRejected.Add(deviceKey);
       if(activeNeedsAccel && !healthStopRequested && session?.HasExited==false){healthStopRequested=true;try{session.StandardInput.WriteLine("Q");session.StandardInput.Flush();}catch(IOException){}catch(InvalidOperationException){}}
     }}catch(JsonException){}return;}
   calibration.Observe(line);
   if(line.StartsWith("HIDMAESTRO203_SESSION_DETAIL ",StringComparison.Ordinal))lastError="虚拟手柄输出失败："+line;
   if(line.StartsWith("HIDHIDE_CLOAK_FAILED ",StringComparison.Ordinal))lastError=UiLanguage.Choose("设备隐藏列表在确认后发生变化，或开启隐藏失败。请重新启动并确认；详细原因：", "The hidden-device list changed after confirmation, or hiding could not be enabled. Start again to confirm; details: ")+line;
   if(line.Contains("ACCEL_UNUSABLE")&&deviceKey!=null)accelRejected.Add(deviceKey);
   if(line.Contains("session_controls=")||line.Contains("M1_CAPTURE_READY"))initialized=true;
   var failureAt=line.IndexOf("input_initialization_diagnostic=",StringComparison.Ordinal);if(failureAt>=0 && !line[(failureAt+32)..].StartsWith("NONE",StringComparison.Ordinal))lastError=line[failureAt..];
   log.Enqueue(line);while(log.Count>120)log.Dequeue();
   if(sessionId!=null&&logBytes<4*1024*1024)try{File.AppendAllText(Path.Combine(store,sessionId+".log"),line+Environment.NewLine);logBytes+=line.Length*2;}catch(IOException){}
 }}
 async Task<(int,string,string)> Run(string exe,IEnumerable<string> args,CancellationToken token){
 using var p=new Process{StartInfo=new(exe){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,StandardOutputEncoding=new UTF8Encoding(false,true),StandardErrorEncoding=new UTF8Encoding(false,true),WorkingDirectory=Backend}};
 foreach(var a in args)p.StartInfo.ArgumentList.Add(a);p.Start();
 using var reg=token.Register(()=>{try{if(!p.HasExited)p.Kill(true);}catch(InvalidOperationException){}});
 var output=p.StandardOutput.ReadToEndAsync();var error=p.StandardError.ReadToEndAsync();await p.WaitForExitAsync(token);return(p.ExitCode,await output,await error);
 }
 async Task<JsonNode> Adapter(object request,CancellationToken token){
 var path=Path.Combine(store,"request-"+Guid.NewGuid().ToString("N")+".tmp");
 try{var data=JsonSerializer.SerializeToNode(request)!;
 if(data["method"]?.ToString() is "devices" or "compile" or "preview" or "plan") {
  var rows=await deviceInventory.Read(async ct=>{
   var result=await Run(App,new[]{"--list-devices","--authorize-input-read"},ct);
   if(result.Item1!=0)throw new IOException("DEVICE_ENUMERATION_FAILED: "+result.Item3);
   return result.Item2.Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);
  },token);
  data["deviceRows"]=JsonSerializer.SerializeToNode(rows);
 }
 lock(log){var descriptions=new JsonObject();foreach(var entry in observedInputFields)descriptions[entry.Key]=entry.Value.DeepClone();data["observedInputFields"]=descriptions;}
 await File.WriteAllTextAsync(path,data.ToJsonString(),token);
 var result=await Run("powershell.exe",new[]{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-File",Path.Combine(root,"service","adapter.ps1"),"-RequestPath",path,"-BackendRoot",Backend},token);
 return AdapterResponse.Read(result.Item1,result.Item2,result.Item3,
   Path.Combine(store,"adapter-invalid-"+Guid.NewGuid().ToString("N")+".txt"));
 }finally{File.Delete(path);}
 }
 async Task Verify(CancellationToken token){
 var m=JsonNode.Parse(await File.ReadAllTextAsync(Path.Combine(root,"INTEGRATION.json"),token))!;
 foreach(var item in m["trusted"]!.AsArray()){
 var p=Path.GetFullPath(Path.Combine(root,item!["path"]!.ToString()));
 if(!p.StartsWith(Path.GetFullPath(root),StringComparison.OrdinalIgnoreCase)||Hash(await File.ReadAllBytesAsync(p,token))!=item["sha256"]!.ToString())throw new InvalidDataException("ARTIFACT_HASH_MISMATCH");
 }
 }
 public async Task<object> Handle(string method,JsonElement p,CancellationToken token){
 if(closing)throw new InvalidOperationException("UI_CLOSING");
 var allowed=method switch {
 "service.workspace.checkpoint"=>new[]{"values"},
 "service.window-close-settings"=>new[]{"behavior"},
 "service.delete"=>new[]{"id","revision"},
 "service.save"=>new[]{"id","revision","draft","deviceKey"},
 "service.start"=>new[]{"id","revision","feedback"},
 "service.preview" or "service.monitor"=>new[]{"deviceKey"},
 "service.status"=>new[]{"logs"},
 "service.environment.prepare-base" or "service.environment.prepare-usb" or "service.environment.probe"=>Array.Empty<string>(),
 "service.environment.browser" or "service.environment.browser-download"=>Array.Empty<string>(),
 "service.environment.check" or "service.environment.select-hidhide" or "service.environment.reset-hidhide" or "service.environment.download" or "service.environment.install" or "service.environment.download-page" or "service.environment.help" or "service.environment.recovery-folder" or "service.environment.verify-recovery"=>Array.Empty<string>(),
 "service.session.recalibrate" or "service.diagnostics.export" or "service.calibration.status" or "service.calibration.open" or "service.calibration.import"=>Array.Empty<string>(),
 "service.capabilities" or "service.devices" or "service.profiles" or "service.stop"=>Array.Empty<string>(),
 _=>throw new InvalidDataException("METHOD_NOT_ALLOWED")};
 if(p.EnumerateObject().Any(x=>!allowed.Contains(x.Name)))throw new InvalidDataException("UNKNOWN_SERVICE_PARAMETER");
 if(method=="service.status")return Status(p.TryGetProperty("logs",out var includeLogs)&&includeLogs.GetBoolean());
 // Network download must never hold the session gate and delay Stop.
 if(method=="service.environment.download")return await HidHideInstaller.Download(token);
 await gate.WaitAsync(token);try{
 switch(method){
 case "service.environment.browser":return new{browser=BrowserPrerequisite.InstalledVersion(),bundled=Directory.Exists(Path.Combine(root,"runtime","WebView2")),dotnet=Environment.Version.ToString()};
 case "service.environment.browser-download":BrowserPrerequisite.OpenDownload();return new{opened=true};
 case "service.environment.prepare-base":case "service.environment.prepare-usb":case "service.environment.probe":{
 if(session!=null&&!session.HasExited)throw new InvalidOperationException("请先停止映射和输入监看，再准备或自检虚拟输出。");
 if(!EnvironmentSetup.IsAdministrator())throw new InvalidOperationException("请使用管理员入口启动 FreeInput 后再操作。");
 var outputCheck=OutputEnvironment.Check();
 if(outputCheck.state is "unsupported" or "restart")throw new InvalidOperationException(outputCheck.detail);
 await Verify(token);
 var action=method["service.environment.".Length..];
 var detail=action=="prepare-usb"?"将安装或维护随包的 USB/IP 虚拟主控制器驱动，供复合输出使用。首次安装可能引起 USB 设备重新枚举，请先关闭游戏和其他手柄软件。":action=="probe"?"将短暂创建并释放 Xbox 360 测试设备，只提交中立状态。SDK 可能同时准备或更新所需驱动，并在本机建立受信任证书。请先关闭游戏和其他手柄软件。":"将通过随包的 HIDMaestro 2.0.3 准备基础驱动：可能在本机受信任根和受信任发布者证书库建立证书，并注册或更新驱动。不自动卸载其他软件的驱动。";
 var englishDetail=action=="prepare-usb"?"Install or maintain the bundled USB/IP host-controller driver for composite output. USB devices may be re-enumerated. Close games and other controller software first.":action=="probe"?"Briefly create and release an Xbox 360 test device, submitting only neutral input. The SDK may prepare or update drivers and add a trusted certificate. Close games and other controller software first.":"Prepare base drivers with bundled HIDMaestro 2.0.3. This may add certificates to the local trusted-root and trusted-publisher stores and register or update drivers. Other software's drivers are not automatically removed.";
 if(MessageBox.Show(UiLanguage.Choose(detail+"\n操作中请勿退出程序。失败或中止不代表系统变更已回滚。是否继续？",englishDetail+"\nKeep FreeInput open. Failure or cancellation does not imply that system changes were rolled back. Continue?"),UiLanguage.Choose("虚拟输出环境","Virtual output setup"),MessageBoxButton.YesNo,MessageBoxImage.Warning)!=MessageBoxResult.Yes)return new{cancelled=true};
 try{var result=await OutputSetupRunner.Run(root,action,token);outputPreparationSnapshot=new{action,state="completed",result,at=DateTimeOffset.UtcNow};return result;}
 catch(Exception e){outputPreparationSnapshot=new{action,state="failed",message=e.Message,at=DateTimeOffset.UtcNow};throw;}
 }
 case "service.environment.check":return environmentSnapshot=await environment.Check(token);
 case "service.environment.download-page":Process.Start(new ProcessStartInfo(EnvironmentSetup.DownloadUrl){UseShellExecute=true});return new{opened=true};
 case "service.environment.install":{
 if(session!=null&&!session.HasExited)throw new InvalidOperationException("请先停止映射和输入监看，再安装驱动。");
 await Task.Run(()=>HidHideInstaller.Verify(HidHideInstaller.InstallerPath,token),token);
 if(MessageBox.Show(UiLanguage.Choose("将打开官方 HidHide "+HidHideInstaller.Version+" 安装器。\n这会安装或更新系统驱动，可能需要重启 Windows。请按安装器提示操作。\n现有 FreeInput 配置不会删除。是否继续？","Open the official HidHide "+HidHideInstaller.Version+" installer?\nIt installs or updates a system driver and may require a Windows restart. Follow the installer prompts.\nExisting FreeInput profiles will be kept."),UiLanguage.Choose("安装 HidHide","Install HidHide"),MessageBoxButton.YesNo,MessageBoxImage.Warning)!=MessageBoxResult.Yes)return new{cancelled=true};
 Process.Start(new ProcessStartInfo(HidHideInstaller.InstallerPath){UseShellExecute=true,Verb="runas"});return new{opened=true};
 }
 case "service.environment.help":Process.Start(new ProcessStartInfo(EnvironmentSetup.HelpUrl){UseShellExecute=true});return new{opened=true};
 case "service.environment.recovery-folder":{
 var directory=Path.GetDirectoryName(EnvironmentSetup.JournalPath)!;
 if(!Directory.Exists(directory))throw new IOException("尚无恢复记录目录。");
 Process.Start(new ProcessStartInfo("explorer.exe"){UseShellExecute=true,ArgumentList={directory}});return new{opened=true};
 }
 case "service.environment.verify-recovery":return await environment.ArchiveRestored(token);
 case "service.environment.select-hidhide":{
 if(session!=null&&!session.HasExited&&!preview)throw new InvalidOperationException("请先停止映射，再修改 HidHide 位置。");
 var picker=new Microsoft.Win32.OpenFileDialog{Title=UiLanguage.Choose("选择已安装的 HidHideCLI.exe","Select the installed HidHideCLI.exe"),Filter="HidHide CLI (HidHideCLI.exe)|HidHideCLI.exe",CheckFileExists=true};
 if(picker.ShowDialog()!=true)return new{cancelled=true};
 await environment.SetCli(picker.FileName,token);return new{saved=true};
 }
 case "service.environment.reset-hidhide":
 if(session!=null&&!session.HasExited&&!preview)throw new InvalidOperationException("请先停止映射，再修改 HidHide 位置。");
 environment.ResetCli();return new{saved=true};
 case "service.window-close-settings":
 if(p.EnumerateObject().Any(x=>x.Name!="behavior"))throw new InvalidDataException("Unexpected window settings");
 if(p.TryGetProperty("behavior",out var behavior))CloseSettings.Write(behavior.GetString()??"");
 return new {behavior=CloseSettings.Read()};
 case "service.workspace.checkpoint":Preferences.Write(p.GetProperty("values"));UiLanguage.Set(Preferences.Read()["freeinput.settings.language.v1"]?.ToString());if(p.GetProperty("values").TryGetProperty("freeinput.settings.theme.v1",out var theme))ThemeChanged?.Invoke(theme.GetString()??"dark");return new {saved=true};
 case "service.diagnostics.export":return DiagnosticsExport.Write(Status(true),sessionLogDirectory:store);
 case "service.session.recalibrate":
 if(session==null||session.HasExited||preview||!ready)throw new InvalidOperationException("请先启动映射会话，再重新静止校准。");
 if(activeRawPassthrough)throw new InvalidOperationException("穿透模式保留设备运动数据，不使用 FreeInput 静止校准；如需额外校准，请在接收软件中操作。");
 if(input?["gyroSupported"]?.GetValue<bool>()!=true)throw new InvalidOperationException("当前来源尚未报告可用的陀螺仪。");
 await session.StandardInput.WriteLineAsync("C");await session.StandardInput.FlushAsync();return Status();
 case "service.calibration.status":return CalibrationPlugin.Status();
 case "service.calibration.import":return CalibrationPlugin.Import();
 case "service.calibration.open":
 if(session!=null&&!session.HasExited&&!preview)throw new InvalidOperationException("请先停止映射会话，再开始游戏校准。");
 return CalibrationPlugin.Open();
 case "service.capabilities": await Verify(token);return new{protocol=1,backend="Mapper App (verified integration package)",profileSchema=1,real=true,outputs=new[]{"Xbox 360","Xbox One","Switch Pro","DualSense Edge","DualShock 4","Switch 2","仅键鼠"},touch=new{regions=true,passthroughOutputs=new[]{"DualShock 4","DualSense Edge"}},unsupported=new[]{"automatic-profile-conversion"}};
 case "service.devices":{
 var rows=await Adapter(new{method="devices"},token);
 var keys=rows.AsArray().Select(d=>d!["Key"]!.ToString()).ToHashSet();
 // A running session can temporarily hide its physical input. Absence from
 // discovery must not erase an observed health failure during that session.
 if(session==null||session.HasExited)lock(log){accelRejected.RemoveWhere(key=>!keys.Contains(key));accelVerified.RemoveWhere(key=>!keys.Contains(key));}
 lock(log)foreach(var key in observedInputFields.Keys.Where(key=>!keys.Contains(key)).ToArray())observedInputFields.Remove(key);
 return rows;
 }
 case "service.status":return Status();
 case "service.profiles":return Directory.GetFiles(store,"*.json").Where(f=>!Path.GetFileName(f).StartsWith("session-")&&!Path.GetFileName(f).StartsWith("runtime-")).Select(f=>{var bytes=File.ReadAllBytes(f);return new{id=Path.GetFileNameWithoutExtension(f),revision=Hash(bytes),document=JsonNode.Parse(bytes)};}).ToArray();
 case "service.delete": {
 var id=Str(p,"id");var path=Profile(id);
 ProfileDeletion.Delete(store,path,Str(p,"revision"));
 return new{deleted=id};
 }
 case "service.save": {
 await Verify(token);
 var id=Str(p,"id");var path=Profile(id);var revision=p.TryGetProperty("revision",out var rv)?rv.GetString():null;
 if(File.Exists(path)?Hash(File.ReadAllBytes(path))!=revision:revision!=null)throw new InvalidDataException("PROFILE_CONFLICT: reload external changes before saving");
 var draft=p.GetProperty("draft");var deviceKey=Str(p,"deviceKey");
 var compiled=await Adapter(new{method="compile",draft,deviceKey},token);
 var runtime=Path.Combine(store,"runtime-"+Guid.NewGuid().ToString("N")+".json");
 await File.WriteAllTextAsync(runtime,compiled["profile"]!.ToJsonString(),token);
 var check=await Run(App,new[]{"--check-profile",runtime},token);if(check.Item1!=0){File.Delete(runtime);throw new InvalidDataException("PROFILE_COMPILE_FAILED: "+check.Item2+check.Item3);}
 // Existing App atomic Profile save and formal Parser, never browser-only success.
 var official=Path.Combine(store,id+"-"+Guid.NewGuid().ToString("N")+".profile");var save=await Run(App,new[]{"--check-profile",runtime,"--save-profile",official},token);
 if(save.Item1!=0)throw new IOException("PROFILE_SAVE_FAILED: "+save.Item3);
 var document=new {version=1,draft,logical=compiled["logical"],deviceKey,profilePath=official,profileSha256=Hash(File.ReadAllBytes(official)),compiledAt=DateTimeOffset.UtcNow};
 if(File.Exists(path)&&Hash(File.ReadAllBytes(path))!=revision)throw new InvalidDataException("PROFILE_CONFLICT");
 var bytes=JsonSerializer.SerializeToUtf8Bytes(document);var tmp=path+".tmp";await File.WriteAllBytesAsync(tmp,bytes,token);File.Move(tmp,path,true);File.Delete(runtime);
 return new{id,revision=Hash(bytes),profilePath=official,compiler=check.Item2,document};
 }
 case "service.monitor":
 case "service.preview":{
 var requestedKey=Str(p,"deviceKey");
 if(session!=null&&!session.HasExited){
   if(!preview||deviceKey==requestedKey)return Status();
   await Stop();
 }
 await Verify(token);deviceKey=Str(p,"deviceKey");
 var plan=await Adapter(new{method="preview",deviceKey},token);
 if(plan["offline"]?.GetValue<bool>()==true){deviceKey=null;return Status();}
 activeNeedsAccel=false;healthStopRequested=false;
 sessionId="session-"+Guid.NewGuid().ToString("N");
 var profile=Path.Combine(store,sessionId+".profile");await File.WriteAllTextAsync(profile,"{\"schema_version\":1,\"id\":\"input-preview\",\"name\":\"Input preview\",\"basic_controls\":{\"layers\":[],\"bindings\":[]}}",token);
 token.ThrowIfCancellationRequested();
 var inputArguments=InputPreviewArguments.Read(plan);
 Launch(new[]{"--m1-capture","--seconds","1800","--authorize-input-read","--authorize-input-initialization","--profile",profile}.Concat(inputArguments).Append("--ui-telemetry"),true);appliedRevision=null;return Status();
 }
 case "service.start":{
 if(session!=null&&!session.HasExited&&!preview)throw new InvalidOperationException("SESSION_ALREADY_RUNNING");
 // Read/hash the selected profile before consent; defer costly environment,
 // package and plan checks until the user has confirmed. No output is created.
 var path=Profile(Str(p,"id"));var bytes=await File.ReadAllBytesAsync(path,token);
 if(Hash(bytes)!=Str(p,"revision"))throw new InvalidDataException("PROFILE_CONFLICT");
 var doc=JsonNode.Parse(bytes)!;var requestedDeviceKey=doc["deviceKey"]!.ToString();var source=doc["profilePath"]!.ToString();if(Hash(File.ReadAllBytes(source))!=doc["profileSha256"]!.ToString())throw new InvalidDataException("COMPILED_PROFILE_CHANGED");
 var draft=doc["draft"]!;
 if(NeedsAcceleration(draft)&&!IsAccelVerified(requestedDeviceKey))throw new InvalidDataException(IsAccelRejected(requestedDeviceKey)
   ?UiLanguage.Choose("加速度计异常：请使用简单或姿态模式。","The accelerometer is unusable. Choose Simple or Gesture mode.")
   :UiLanguage.Choose("加速度计尚未完成检查：请保持输入监看并轻轻倾斜手柄，检查通过后再启动此模式。","The accelerometer check is pending. Keep input monitoring active and gently tilt the controller before starting this mode."));
 var passthrough=GyroCalibrationMode.IsPassthrough(draft);
 var gyroReminder=!passthrough && draft["gyroEnabled"]?.GetValue<bool>()==true
   ? UiLanguage.Choose("\n\n此配置已启用陀螺仪：\n可直接使用手柄；需要改善漂移时，请将手柄放稳并保持静止，或在陀螺仪页面点击重新静止校准。", "\n\nGyro is enabled. You can use the controller immediately. To reduce drift, keep it still or select Recalibrate while still on the Gyro Aim page.") : "";
 var hasMouse=MouseOutputChoice.HasMouse(JsonNode.Parse(File.ReadAllBytes(source))!);
 var mouseOutput="standard";
 var startTitle=UiLanguage.Choose("启动映射？","Start mapping?");
 var startDetail=UiLanguage.Choose($"配置：{draft["name"]}\n\n启动后，手柄会按这份配置产生虚拟手柄或键鼠输入。实体手柄将按当前设置临时隐藏，停止会话后恢复。\n\n虚拟输出组件可能准备或维护所需驱动；若 Windows 请求管理员授权，请确认系统提示。",$"Profile: {draft["name"]}\n\nThis session will produce virtual controller or keyboard/mouse input. The physical controller is temporarily hidden according to your settings and restored when the session stops.\n\nThe output component may prepare or maintain required drivers. Confirm the Windows administrator prompt if requested.")+gyroReminder;
 if(!authorizedSessionTest){
   if(hasMouse&&ChooseMouseStart!=null)mouseOutput=ChooseMouseStart(startTitle,startDetail,token)??throw new OperationCanceledException("USER_CANCELLED");
   else if(ConfirmStart?.Invoke(startTitle,startDetail,token)!=true)throw new OperationCanceledException("USER_CANCELLED");
 }

 using var identity=System.Security.Principal.WindowsIdentity.GetCurrent();
 if(!new System.Security.Principal.WindowsPrincipal(identity).IsInRole(System.Security.Principal.WindowsBuiltInRole.Administrator))throw new InvalidOperationException("ELEVATION_REQUIRED: close and use the administrator integration entry");
 token.ThrowIfCancellationRequested();
 if(session!=null&&!session.HasExited)await Stop();
 var preparation=await environment.Check(token);
 if(!preparation.canStartMapping){
 var reason=!preparation.administrator?"请关闭程序后使用管理员入口重新启动。":preparation.recovery.state!="clear"?preparation.recovery.detail:preparation.restartPending?"HidHide 有待重启的文件变更，请重启 Windows 后重新检测。":preparation.hidHide.detail;
 throw new InvalidOperationException("启动准备未完成："+reason+" 请打开诊断 → 运行环境。");
 }
 var hiddenConsent=HidHideConsent.Authorize(preparation.inactiveHiddenDevices??[],(title,detail)=>ConfirmStart?.Invoke(title,detail,token)==true);
 await Verify(token);
 // Consent can remain open while files change: recheck before planning/output.
 var compiledBytes=await File.ReadAllBytesAsync(source,token);
 if(Hash(await File.ReadAllBytesAsync(path,token))!=Str(p,"revision")||Hash(compiledBytes)!=doc["profileSha256"]!.ToString())throw new InvalidDataException("PROFILE_CONFLICT");
 deviceKey=requestedDeviceKey;healthStopRequested=false;
 activeNeedsAccel=NeedsAcceleration(draft);
 if(activeNeedsAccel&&IsAccelRejected(deviceKey))throw new InvalidDataException("加速度计异常：当前设备仅可使用简单陀螺仪模式。");
 sessionId="session-"+Guid.NewGuid().ToString("N");var snapshot=Path.Combine(store,sessionId+".profile");await File.WriteAllBytesAsync(snapshot,compiledBytes,token);
 var plan=await Adapter(new{method="plan",deviceKey=doc["deviceKey"]!.ToString(),profilePath=snapshot,feedback=p.TryGetProperty("feedback",out var fb)&&fb.GetBoolean()},token);
 Launch(MouseOutputChoice.Arguments(plan["Arguments"]!.AsArray().Select(x=>x!.ToString()),mouseOutput,Backend).Concat(hiddenConsent).Append("--ui-telemetry"),false);activeRawPassthrough=passthrough;outputName=draft["output"]?.ToString();appliedRevision=Str(p,"revision");return Status();
 }
 case "service.stop":await Stop();deviceInventory.Invalidate();return Status(true);
 default:throw new InvalidDataException("METHOD_NOT_ALLOWED");
 }
 }finally{gate.Release();}
 }
 void Launch(IEnumerable<string> args,bool isPreview){
 outputLease?.Dispose();outputLease=null;
 if(!isPreview)outputLease=new FreeInput.Shared.OutputLease();
 session?.Dispose();ready=false;initialized=false;preview=isPreview;activeRawPassthrough=false;outputName=null;lock(log){log.Clear();input=null;logBytes=0;calibration.Reset();lastError=null;}
 var info=new ProcessStartInfo(App){UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true,WorkingDirectory=Backend};
 if(!isPreview)environment.Configure(info);
 foreach(var arg in args)info.ArgumentList.Add(arg);
 session=new Process{StartInfo=info,EnableRaisingEvents=true};var launched=session;session.OutputDataReceived+=(_,e)=>{if(ReferenceEquals(session,launched))Log(e.Data);};session.ErrorDataReceived+=(_,e)=>{if(ReferenceEquals(session,launched))Log(e.Data);};
 var lease=outputLease;session.Exited+=(_,_)=>lease?.Dispose();
 try{session.Start();session.BeginOutputReadLine();session.BeginErrorReadLine();}catch{lease?.Dispose();outputLease=null;throw;}
 }
 public async Task Stop(){if(session==null||session.HasExited)return;await session.StandardInput.WriteLineAsync(preview?"QUIT":"Q");await session.StandardInput.FlushAsync();using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(15));try{await session.WaitForExitAsync(timeout.Token);}catch(OperationCanceledException){throw new InvalidOperationException("STOP_TIMEOUT: App cleanup pending; UI will remain open. Do not force terminate.");}}
}
