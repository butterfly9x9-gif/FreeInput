param([string]$App='build/v03/windows/Release/mapper_pc_app.exe')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
$t=$null;$e=$null;$ast=[Management.Automation.Language.Parser]::ParseFile("$PSScriptRoot/../frontend/service/profileCompiler.ps1",[ref]$t,[ref]$e)
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
if($e.Count){throw $e[0]}
foreach($module in 'simple','quaternion'){
 foreach($route in 'mouse:move','pad:right-stick','imu:virtual'){
  if($module -eq 'simple' -and $route -eq 'imu:virtual'){continue}
  $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
  $d.gyro.module=$module;$d.routes.$module=$route
  $a=$d.aim.$module;$a.curve='Linear';$a.accelGain=3;$a|Add-Member accelPoint @(.25,.75);$a|Add-Member accelBends @(50,-50);$a|Add-Member accelSmooth $true
  $r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
  $common=if($module -eq 'simple'){@($r.profile.basic_controls.bindings|Where-Object {$_.gyro})[0].gyro.aim_shaping.common}else{$r.profile.basic_controls.quaternion_motions[0].aim_shaping.common}
  if($common.acceleration_control_point.Count -ne 2 -or $common.acceleration_control_point[0] -ne .25 -or $common.acceleration_control_point[1] -ne .75){throw 'Control point coordinates changed in compilation'}
  if($common.acceleration_segment_bends[0] -ne 50 -or $common.acceleration_segment_bends[1] -ne -50){throw 'Lost segment bends'}
  if(!$common.acceleration_control_point_smooth){throw 'Lost smooth acceleration junction'}
  $json=$r.profile|ConvertTo-Json -Depth 70
  if($json -notmatch 'acceleration_control_point'){throw "Lost control point: $module $route"}
  $path=Join-Path $env:TEMP ('acceleration-'+[guid]::NewGuid().ToString('N')+'.json')
  try{
   $json|Set-Content -LiteralPath $path -Encoding UTF8
   & $App --check-profile $path | Out-Null
   if($LASTEXITCODE){throw 'Native acceleration profile rejected'}
  }finally{Remove-Item -LiteralPath $path}
  "PASS acceleration control point: $module -> $route"
 }
}
