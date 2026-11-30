param([Parameter(Mandatory)][string]$App)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
foreach($target in 'mouse:angle','mouse:center') {
 foreach($source in 'Cross','Left','L2') {
  $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
  $d.gyroEnabled=$false;$d.counts360=3600;$d.buttons=[pscustomobject]@{}
  $b=[pscustomobject]@{id='camera-test';type='press';ms=200;target=$target;cameraDegrees=-135}
  if($source -eq 'L2'){$b|Add-Member triggerOutput @{start=20;end=95;hysteresis=3};$b|Add-Member conversion @{kind='threshold';threshold=20}}
  $d.buttons|Add-Member $source @($b)
  $result=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
  $compiled=@($result.profile.basic_controls.bindings|Where-Object camera_action)
  if($compiled.Count -ne 1 -or $compiled[0].camera_action.counts_per_360 -ne 3600 -or $compiled[0].camera_action.degrees -ne -135 -or $compiled[0].camera_action.recenter -ne ($target -eq 'mouse:center')){throw 'Camera action lost during production translation'}
  $path=Join-Path $env:TEMP ('camera-profile-'+[guid]::NewGuid().ToString('N')+'.json')
  try {
   $result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $path -Encoding UTF8
   & $App --check-profile $path | Out-Null
   if($LASTEXITCODE){throw "Camera production profile rejected: $source -> $target"}
   $compiled[0].camera_action.counts_per_360=0
   $result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $path -Encoding UTF8
   $ErrorActionPreference='Continue'
   & $App --check-profile $path 2>$null | Out-Null
   $rejected=$LASTEXITCODE -ne 0
   $ErrorActionPreference='Stop'
   if(!$rejected){throw 'Missing camera calibration accepted'}
  } finally {Remove-Item -LiteralPath $path}
 }
}
Write-Output 'PASS camera actions: shared calibration, signed angle, recenter, button/hat/trigger, invalid calibration rejection'
