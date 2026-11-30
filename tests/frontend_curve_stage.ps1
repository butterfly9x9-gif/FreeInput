#requires -Version 7.0
param([Parameter(Mandatory)][string]$Stage,[Parameter(Mandatory)][string]$Evidence)
$ErrorActionPreference='Stop'
$stagePath=(Resolve-Path -LiteralPath $Stage).Path
$rows=Get-Content -LiteralPath $Evidence -Raw|ConvertFrom-Json
$draft=@($rows|Where-Object {$_.data.draft})[-1].data.draft
if(!$draft){throw 'No UI-authored draft evidence'}
$request=Join-Path $stagePath 'evidence/curve-stage-request.json'
function Invoke-StageAdapter($body){
 [IO.File]::WriteAllText($request,($body|ConvertTo-Json -Depth 80),[Text.UTF8Encoding]::new($false))
 $info=[Diagnostics.ProcessStartInfo]::new('powershell.exe')
 $info.UseShellExecute=$false;$info.CreateNoWindow=$true;$info.RedirectStandardOutput=$true;$info.RedirectStandardError=$true
 $info.StandardOutputEncoding=[Text.Encoding]::UTF8;$info.StandardErrorEncoding=[Text.Encoding]::UTF8
 foreach($arg in @('-NoProfile','-NonInteractive','-ExecutionPolicy','Bypass','-File',"$stagePath/service/adapter.ps1",'-RequestPath',$request,'-BackendRoot',"$stagePath/backend")){$info.ArgumentList.Add($arg)}
 $p=[Diagnostics.Process]::Start($info)
 try{$o=$p.StandardOutput.ReadToEndAsync();$e=$p.StandardError.ReadToEndAsync();$p.WaitForExit();if($p.ExitCode){throw "$($e.Result) $($o.Result)"};$result=$o.Result|ConvertFrom-Json;if(!$result.ok){throw $result.error};return $result.result}finally{$p.Dispose()}
}
try{
 $devices=@(Invoke-StageAdapter @{method='devices'})
 $dse=@($devices|Where-Object Driver -like '*dualsense-edge*')
 if($dse.Count -ne 1){throw 'This integration check requires one discoverable DSE; no mapping session is started'}
 $result=Invoke-StageAdapter @{method='compile';deviceKey=$dse[0].Key;draft=$draft}
 $profile=Join-Path $stagePath 'evidence/curved-ui.profile.json'
 $saved=Join-Path $stagePath 'evidence/curved-ui.saved.profile.json'
 $result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $profile -Encoding utf8
 & "$stagePath/backend/build/v1-win/Release/mapper_pc_app.exe" --check-profile $profile --save-profile $saved | Out-Null
 if($LASTEXITCODE){throw 'Production parser/save rejected UI draft'}
 $loaded=Get-Content $saved -Raw|ConvertFrom-Json
 $stick=@($loaded.basic_controls.bindings|Where-Object {$_.stick_processing -and !$_.stick_processing.sector})
 if($stick.Count -ne 2 -or $stick[0].stick_processing.curve[0].bend -ne 50){throw 'UI stick curvature not persisted'}
 $gyro=@($loaded.basic_controls.bindings|Where-Object {$_.gyro})[0].gyro.aim_shaping.common
 if($gyro.acceleration_segment_bends[0] -ne 50 -or $gyro.acceleration_segment_bends[1] -ne -50){throw 'UI gyro curvature not persisted'}
 'PASS: UI draft -> full staged Windows PowerShell adapter -> native parser/save/reload, no mapping session started'
}finally{if(Test-Path -LiteralPath $request){Remove-Item -LiteralPath $request}}
