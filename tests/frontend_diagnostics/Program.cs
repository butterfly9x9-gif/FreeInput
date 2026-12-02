using Mapper.Frontend;
using System.Text.Json;
static void Check(bool value,string message){if(!value)throw new Exception(message);}
var draft=System.Text.Json.Nodes.JsonNode.Parse("""{"gyroEnabled":true,"gyro":{"module":"quaternion","postureMode":false},"routes":{"quaternion":"imu:virtual"},"aim":{"quaternion":{"imuMode":"直接穿透"}}}""")!;
Check(GyroCalibrationMode.IsPassthrough(draft),"Raw IMU skips inapplicable bias calibration");
draft["gyro"]!["postureMode"]=true;Check(!GyroCalibrationMode.IsPassthrough(draft),"Posture still uses calibration");draft["gyro"]!["postureMode"]=false;
draft["aim"]!["quaternion"]!["imuMode"]="匹配游戏空间";Check(!GyroCalibrationMode.IsPassthrough(draft),"Matched IMU still uses calibration");
Check(JsonSerializer.Serialize(GyroCalibrationMode.PassthroughStatus()).Contains("NOT_REQUIRED"),"Passthrough reports not required, never false Ready");
var calibration=new SessionCalibration();Check(calibration.Snapshot()==null,"No fabricated status");
calibration.Observe("GYRO_CALIBRATION status=READY source_instance=7 samples=120 old_bias_retained=0");
var state=JsonSerializer.SerializeToElement(calibration.Snapshot());Check(state.GetProperty("status").GetString()=="READY","Native ready");
calibration.Observe("unrelated error status=FAILED");Check(JsonSerializer.Serialize(calibration.Snapshot()).Contains("READY"),"Ignore unrelated logs");
calibration.Observe("GYRO_CALIBRATION status=RECALIBRATING source_instance=7 samples=4 old_bias_retained=1");state=JsonSerializer.SerializeToElement(calibration.Snapshot());Check(state.GetProperty("oldBiasRetained").GetBoolean(),"Retained bias");
var folder=Path.Combine(Path.GetTempPath(),"freeinput-diagnostics-test-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(folder);
try {
 var checkpointPath=Path.Combine(folder,"workspace.json");var prefs=new WorkspacePreferences(checkpointPath);
 Check(prefs.Read().Count==0,"Fresh workspace has no checkpoint");
 var preferences=JsonSerializer.SerializeToElement(new Dictionary<string,string>{{"freeinput.workspace.recovery.v1","{\"id\":\"last-profile\",\"draft\":{\"name\":\"未完成草稿\"}}"},{"freeinput.settings.theme.v1","light"},{"freeinput.settings.auto-save.v1","false"},{"freeinput.settings.language.v1","en"}});
 prefs.Write(preferences);var reopened=new WorkspacePreferences(checkpointPath);Check(reopened.Read()["freeinput.workspace.recovery.v1"]!.ToString().Contains("last-profile"),"Last profile and draft restored across host restart");
 Check(reopened.Read()["freeinput.settings.theme.v1"]!.ToString()=="light","Theme restored"); Check(reopened.Read()["freeinput.settings.language.v1"]!.ToString()=="en" && reopened.Script().Contains("__freeinputSystemLanguage"),"Language override restored with OS language supplied to the page");
 bool rejected=false;try{prefs.Write(JsonSerializer.SerializeToElement(new{unknown="bad"}));}catch(InvalidDataException){rejected=true;}Check(rejected&&prefs.Read().Count==4,"Unknown preference cannot overwrite checkpoint");
 File.WriteAllText(checkpointPath,"broken");Check(prefs.Read().Count==0&&File.ReadAllText(checkpointPath+".unreadable")=="broken","Corrupt checkpoint retained for recovery");
 Console.WriteLine("PASS durable last-profile/draft/theme restoration, atomic replacement, invalid-key rejection, corrupt-file preservation");

 var blocked=Path.Combine(folder,"file");File.WriteAllText(blocked,"test");
 var result=JsonSerializer.SerializeToElement(DiagnosticsExport.Write(new{state="running",deviceKey="test-device",outputName="Xbox One",calibration=calibration.Snapshot(),lastError="Test compile failure",log=new[]{"bounded session event"}},new[]{blocked,folder}));
 var path=result.GetProperty("path").GetString()!;Check(File.Exists(path),"Actual file export");var text=File.ReadAllText(path);Check(text.Contains("映射运行中")&&text.Contains("test-device")&&text.Contains("Xbox One")&&text.Contains("Test compile failure")&&text.Contains("bounded session event"),"Readable report and evidence");
 calibration.Reset();Check(calibration.Snapshot()==null,"New session clears old calibration");
 var sessions=Path.Combine(folder,"sessions");Directory.CreateDirectory(sessions);
 var failed=Path.Combine(sessions,"session-failed.log");
 File.WriteAllText(failed,"mode=REAL_DESKTOP_BASIC_CONTROLS\n"+new string('x',80000)+"\nERROR: synthetic keyboard output failure\n");
 var before=DateTime.UtcNow.AddMinutes(-20);File.SetLastWriteTimeUtc(failed,before);
 for(int i=0;i<9;i++){var monitor=Path.Combine(sessions,$"session-monitor-{i}.log");File.WriteAllText(monitor,"mode=REAL_INPUT_FAKE_OUTPUT\nM1_CAPTURE_READY\n");File.SetLastWriteTimeUtc(monitor,before.AddMinutes(i+1));}
 File.WriteAllText(Path.Combine(sessions,"private.profile"),"must not export profiles");
 var history=RecentSessionLogs.Read(sessions);
 Check(history.sessions.Length==7&&history.sessions.Count(e=>e.mapping)==1,"Prior mapping survives more than six subsequent preview sessions");
 Check(history.sessions.Last().truncated&&history.sessions.Last().excerpt.Contains("ERROR: synthetic keyboard output failure"),"Bounded first/tail excerpt preserves failure and marks truncation");
 var exported=JsonSerializer.SerializeToElement(DiagnosticsExport.Write(new{state="preview",lastError=(string?)null,log=new[]{"current preview only"}},new[]{folder},sessions));
 var report=File.ReadAllText(exported.GetProperty("path").GetString()!);
 Check(report.Contains("输入监看")&&report.Contains("synthetic keyboard output failure")&&report.Contains("current preview only")&&!report.Contains("must not export profiles"),"Recovered preview export retains independent historical failure without exporting profiles");
 Check(RecentSessionLogs.Read(Path.Combine(folder,"absent")).sessions.Length==0,"Absent legacy log directory remains exportable");
 Console.WriteLine("PASS failure evidence survives monitor recovery; bounded history, original logs, tail errors, truncation and profile exclusion");
 Console.WriteLine("PASS native calibration parsing/reset, real diagnostic file contents and unwritable-directory fallback");
}finally{Directory.Delete(folder,true);}
