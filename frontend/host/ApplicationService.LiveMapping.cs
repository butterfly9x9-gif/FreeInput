using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace Mapper.Frontend;
// Desktop control-plane only. Native App retains Input/Core/Output ownership.
public sealed partial class ApplicationService {
 bool mappingPaused,activeDesktop,activeFeedback;
 string? liveProfilePath;
 string activeMouseOutput="standard";
 JsonNode? activeDocument;
 TaskCompletionSource<string>? commandReply;
 void ObserveCommand(string line){
   if(line=="PROFILE_RELOADED"||line.StartsWith("MAPPING_PAUSED ",StringComparison.Ordinal))commandReply?.TrySetResult(line);
   else if(line.StartsWith("PROFILE_RELOAD_REJECTED:",StringComparison.Ordinal)||line.StartsWith("MAPPING_PAUSE_REJECTED:",StringComparison.Ordinal))commandReply?.TrySetException(new InvalidDataException(line));
 }
 async Task SendRuntimeCommand(string command,CancellationToken token){
   if(session==null||session.HasExited||preview)throw new InvalidOperationException("MAPPING_RUNTIME_UNAVAILABLE");
   var reply=new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);commandReply=reply;
   try{
     await session.StandardInput.WriteLineAsync(command);await session.StandardInput.FlushAsync();
     await reply.Task.WaitAsync(TimeSpan.FromSeconds(15),token);
   }catch(TimeoutException){await Stop();throw new IOException("映射更新未确认，已停止输出。输入监看将重新连接。");}
   catch(OperationCanceledException){await Stop();throw;}
   finally{commandReply=null;}
 }
 async Task<object> PauseMapping(CancellationToken token){
   if(session==null||session.HasExited||preview||mappingPaused)return Status(true);
   await SendRuntimeCommand("P",token);mappingPaused=true;activeNeedsAccel=false;activeRawPassthrough=false;outputName=null;appliedRevision=null;
   return Status(true);
 }
 static bool HasDesktop(JsonNode profile){
   var basic=profile["basic_controls"];
   return MouseOutputChoice.HasMouse(profile) || basic?["bindings"] is JsonArray a&&a.Any(b=>b?["target"]?["kind"]?.ToString()=="keyboard");
 }
 async Task<object> ApplyMapping(JsonElement p,CancellationToken token){
   if(session==null||session.HasExited||preview||activeDocument==null||liveProfilePath==null)return Status();
   var bytes=await File.ReadAllBytesAsync(Profile(Str(p,"id")),token);
   if(Hash(bytes)!=Str(p,"revision"))throw new InvalidDataException("PROFILE_CONFLICT");
   var next=JsonNode.Parse(bytes)!;var source=next["profilePath"]!.ToString();var compiled=await File.ReadAllBytesAsync(source,token);
   if(Hash(compiled)!=next["profileSha256"]!.ToString())throw new InvalidDataException("COMPILED_PROFILE_CHANGED");
   var nextProfile=JsonNode.Parse(compiled)!;
   var oldProfile=JsonNode.Parse(await File.ReadAllBytesAsync(liveProfilePath,token))!;
   var feedback=p.TryGetProperty("feedback",out var fb)&&fb.GetBoolean();
   var restart=next["deviceKey"]!.ToString()!=deviceKey||next["draft"]!["output"]!.ToString()!=activeDocument["draft"]!["output"]!.ToString()||feedback!=activeFeedback||(!activeDesktop&&HasDesktop(nextProfile))||
       new[]{"input_sources","virtual_outputs","feedback_routes"}.Any(k=>!JsonNode.DeepEquals(oldProfile[k],nextProfile[k]));
   if(restart){
     if(!authorizedSessionTest&&ConfirmStart?.Invoke(UiLanguage.Choose("重新启动映射？","Restart mapping?"),UiLanguage.Choose("此更改需要更换输入或输出资源。确定后将释放当前输出，再按新选择运行；取消将保持原来的映射。","This change replaces input or output resources. Restart releases current outputs and starts the new selection. Cancel keeps the current mapping."),token)!=true)
       return new{cancelled=true,draft=activeDocument["draft"]!.DeepClone(),deviceKey,feedback=activeFeedback};
     return await StartMapping(p,token,true);
   }
   if(NeedsAcceleration(next["draft"]!)&&!IsAccelVerified(deviceKey))throw new InvalidDataException("加速度计尚未通过检查，原映射继续运行。");
   var previous=await File.ReadAllBytesAsync(liveProfilePath,token);
   var temporary=liveProfilePath+".next";
   await File.WriteAllBytesAsync(temporary,compiled,token);File.Move(temporary,liveProfilePath,true);
   try{await SendRuntimeCommand("R",token);}
   catch{await File.WriteAllBytesAsync(temporary,previous,CancellationToken.None);File.Move(temporary,liveProfilePath,true);throw;}
   activeDocument=next.DeepClone();mappingPaused=false;outputName=next["draft"]!["output"]?.ToString();activeNeedsAccel=NeedsAcceleration(next["draft"]!);activeRawPassthrough=GyroCalibrationMode.IsPassthrough(next["draft"]!);appliedRevision=Str(p,"revision");
   return Status();
 }
 async Task<object> StartMapping(JsonElement p,CancellationToken token,bool restart=false){

 if(session!=null&&!session.HasExited&&!preview&&!restart)return await ApplyMapping(p,token);
 var clock=Stopwatch.StartNew();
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
 var mouseOutput=restart&&hasMouse?activeMouseOutput:"standard";
 var startTitle=UiLanguage.Choose("启动映射？","Start mapping?");
 var startDetail=UiLanguage.Choose($"配置：{draft["name"]}\n\n启动后，手柄会按这份配置产生虚拟手柄或键鼠输入。实体手柄将按当前设置临时隐藏，停止会话后恢复。\n\n虚拟输出组件可能准备或维护所需驱动；若 Windows 请求管理员授权，请确认系统提示。",$"Profile: {draft["name"]}\n\nThis session will produce virtual controller or keyboard/mouse input. The physical controller is temporarily hidden according to your settings and restored when the session stops.\n\nThe output component may prepare or maintain required drivers. Confirm the Windows administrator prompt if requested.")+gyroReminder;
 if(!authorizedSessionTest&&!restart){
   if(hasMouse&&ChooseMouseStart!=null)mouseOutput=ChooseMouseStart(startTitle,startDetail,token)??throw new OperationCanceledException("USER_CANCELLED");
   else if(ConfirmStart?.Invoke(startTitle,startDetail,token)!=true)throw new OperationCanceledException("USER_CANCELLED");
 }
 clock.Restart(); // User decision time is not startup latency.

 using var identity=System.Security.Principal.WindowsIdentity.GetCurrent();
 if(!new System.Security.Principal.WindowsPrincipal(identity).IsInRole(System.Security.Principal.WindowsBuiltInRole.Administrator))throw new InvalidOperationException("ELEVATION_REQUIRED: close and use the administrator integration entry");
 token.ThrowIfCancellationRequested();
 // Keep preview input alive throughout preparation. Active mappings release only after consent.
 if(restart&&session!=null&&!session.HasExited)await Stop();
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
 if(NeedsAcceleration(draft)&&IsAccelRejected(requestedDeviceKey))throw new InvalidDataException("加速度计异常：当前设备仅可使用简单陀螺仪模式。");
 var nextSession="session-"+Guid.NewGuid().ToString("N");var snapshot=Path.Combine(store,nextSession+".profile");await File.WriteAllBytesAsync(snapshot,compiledBytes,token);
 var plan=await Adapter(new{method="plan",deviceKey=doc["deviceKey"]!.ToString(),profilePath=snapshot,feedback=p.TryGetProperty("feedback",out var fb)&&fb.GetBoolean()},token);
 var arguments=MouseOutputChoice.Arguments(plan["Arguments"]!.AsArray().Select(x=>x!.ToString()),mouseOutput,Backend).Concat(hiddenConsent).Append("--ui-telemetry").ToArray();
 var preparationMs=clock.ElapsedMilliseconds;
 if(session!=null&&!session.HasExited)await Stop();
 deviceKey=requestedDeviceKey;sessionId=nextSession;healthStopRequested=false;
 Launch(arguments,false);activeNeedsAccel=NeedsAcceleration(draft);activeRawPassthrough=passthrough;outputName=draft["output"]?.ToString();appliedRevision=Str(p,"revision");
 Log("SESSION_START_PHASE preparation_ms="+preparationMs);
 liveProfilePath=snapshot;activeDocument=doc.DeepClone();activeMouseOutput=mouseOutput;activeFeedback=p.TryGetProperty("feedback",out var activeFb)&&activeFb.GetBoolean();activeDesktop=arguments.Contains("--desktop-basic");
 Log("SESSION_START_PHASE launched_ms="+clock.ElapsedMilliseconds);
 return Status();
 
 }
}
