param([Parameter(Mandatory)][string]$App)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
foreach($module in 'simple','quaternion'){
 $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
 $d.gyro.module=$module;$d.routes.$module='pad:right-stick'
 $r=@{version=1;horizontal_sign=1;vertical_sign=-1;curves=@(@(@(.1,0),@(.5,60),@(1,180)),@(@(.1,0),@(.5,55),@(1,170)),@(@(.1,0),@(.5,40),@(1,120)),@(@(.1,0),@(.5,35),@(1,110)))}
 $persona=(@{'DualSense Edge'='dualsense-edge';'Xbox One'='xbox-one-original';'DualShock 4'='dualshock-4-v2'})[$d.output]
 $d.aim.$module|Add-Member useGameCalibration $true
 $d.aim.$module|Add-Member gameCalibration @{schema=1;method='perspective-rotation-lut-v1';output=$persona;validationErrorPercent=3;closureErrorDegrees=1;response=$r}
 $result=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 $motion=if($module -eq 'simple'){@($result.profile.basic_controls.bindings|Where-Object {$_.gyro})[0].gyro}else{$result.profile.basic_controls.quaternion_motions[0]}
 if($motion.joystick_mapping.game_response.version -ne 1 -or $motion.joystick_mapping.game_response.curves.Count -ne 4){throw 'Lost calibration in production compiler'}
 $path=Join-Path $env:TEMP ('game-calibration-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $path -Encoding UTF8
  & $App --check-profile $path|Out-Null;if($LASTEXITCODE){throw 'Native Core rejected calibrated profile'}
  $motion.joystick_mapping.game_response.curves[0][1][1]=0
  $result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $path -Encoding UTF8
  $ErrorActionPreference='Continue'
  & $App --check-profile $path 2>$null|Out-Null
  $rejected=$LASTEXITCODE -ne 0;$ErrorActionPreference='Stop'
  if(!$rejected){throw 'Native Core accepted non-monotone calibration'}
 }finally{Remove-Item -LiteralPath $path}
 "PASS calibrated profile $module -> right stick; invalid model rejected"
}
