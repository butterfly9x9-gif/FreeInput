param([string]$App,[switch]$CompileOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if(!$CompileOnly){
 if(!$App){throw 'Pass -App <latest mapper_pc_app.exe>, or explicitly use -CompileOnly while native build is unavailable.'}
 $App=(Resolve-Path -LiteralPath $App).Path
}
. "$root/tools/mapper-ui-profile.ps1"
. "$root/frontend/service/profileCompiler.ps1"
$directions=@('pitch_up','pitch_down','roll_left','roll_right','yaw_left','yaw_right')
$device=[pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()}
$script:validCount=0;$script:invalidCount=0;$script:nativeCount=0
$profilePath=Join-Path ([IO.Path]::GetTempPath()) ('freeinput-posture-test-'+[guid]::NewGuid().ToString('N')+'.json')
function Check($condition,[string]$message){if(!$condition){throw $message}}
function New-Draft {
 $d=(Get-Content -LiteralPath "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
 $d.name='Posture production compiler contract';$d.gyroEnabled=$true;$d.buttons=[pscustomobject]@{};$d.touch=$false;$d.touchPassthrough=$false
 $d.gyro|Add-Member postureMode $true -Force
 $bindings=[ordered]@{}
 foreach($direction in $directions){$bindings[$direction]=@{enabled=$false;target='key:W';hold=$true;amount=50;axis='x';direction=1}}
 $d|Add-Member posture ([pscustomobject]@{threshold=25;hysteresis=7;windowSeconds=3;bindings=[pscustomobject]$bindings}) -Force
 return ($d|ConvertTo-Json -Depth 80|ConvertFrom-Json)
}
function Native-Check($profile,[bool]$accepted,[string]$label){
 if($CompileOnly){return}
 [IO.File]::WriteAllText($profilePath,($profile|ConvertTo-Json -Depth 80),(New-Object Text.UTF8Encoding($false)))
 $p=New-Object Diagnostics.Process
 $p.StartInfo.FileName=$App;$p.StartInfo.Arguments='--check-profile "'+$profilePath+'"'
 $p.StartInfo.UseShellExecute=$false;$p.StartInfo.CreateNoWindow=$true
 $p.StartInfo.RedirectStandardOutput=$true;$p.StartInfo.RedirectStandardError=$true
 try {
  $null=$p.Start();$stdout=$p.StandardOutput.ReadToEndAsync();$stderr=$p.StandardError.ReadToEndAsync()
  if(!$p.WaitForExit(30000)){$p.Kill();throw "Native check timed out: $label"}
  $text=$stdout.Result+$stderr.Result;$code=$p.ExitCode
  # A crash, including STATUS_STACK_OVERFLOW, must never count as successful rejection.
  Check ($code -ge 0 -and $code -le 255) "Native process crashed ($code): $label`n$text"
  if($accepted){Check ($code -eq 0) "Native profile rejected: $label`n$text"}
  else{Check ($code -ne 0) "Native accepted invalid profile: $label"}
  $script:nativeCount++
 }finally{$p.Dispose()}
}
function Compile-Reject([string]$label,[scriptblock]$mutate,[string]$expected){
 $d=New-Draft;$d.posture.bindings.pitch_up.enabled=$true
 & $mutate $d
 $rejected=$false
 try{$null=Compile $d $device}catch{if($_.Exception.Message -match $expected){$rejected=$true}else{throw "Unexpected error for ${label}: $($_.Exception.Message)"}}
 Check $rejected "Frontend compiler accepted invalid input: $label"
 $script:invalidCount++
}
try {
 $helper=[IO.File]::ReadAllBytes("$root/frontend/service/postureCompiler.ps1")
 Check ($helper.Length -gt 3 -and $helper[0] -eq 239 -and $helper[1] -eq 187 -and $helper[2] -eq 191) 'postureCompiler.ps1 needs UTF-8 BOM for Windows PowerShell 5'
 $targets=@(
  @{id='key:Space';kind='keyboard';code=32},
  @{id='key:F24';kind='keyboard';code=135},
  @{id='mouse:left';kind='mouse_button';code=1},
  @{id='pad:south';kind='hid_button'},
  @{id='pad:up';kind='hid_hat';mask=1},
  @{id='pad:left-stick';kind='hid_axis';axis='x';sign=1;semantic='left_stick_x'},
  @{id='pad:left-stick';kind='hid_axis';axis='y';sign=-1;semantic='left_stick_y'},
  @{id='pad:right-stick';kind='hid_axis';axis='x';sign=-1;semantic='right_stick_x'},
  @{id='pad:right-stick';kind='hid_axis';axis='y';sign=1;semantic='right_stick_y'},
  @{id='pad:lt';kind='hid_axis';axis='x';sign=1;semantic='left_trigger'},
  @{id='pad:rt';kind='hid_axis';axis='x';sign=1;semantic='right_trigger'}
 )
 foreach($direction in $directions){foreach($hold in @($true,$false)){foreach($target in $targets){
  $d=New-Draft;$b=$d.posture.bindings.$direction;$b.enabled=$true;$b.target=$target.id;$b.hold=$hold
  if($target.kind -eq 'hid_axis'){$b.axis=$target.axis;$b.direction=$target.sign;$b.amount=60}
  $result=Compile $d $device
  $bindings=@($result.profile.basic_controls.bindings|Where-Object {$_.gyro.posture})
  $label="$direction -> $($target.id) axis=$($b.axis) sign=$($b.direction) hold=$hold"
  Check ($result.logical.gyro.mode -eq 'posture') "Posture mode lost: $label"
  Check ($bindings.Count -eq 1) "Disabled directions emitted or selected direction missing: $label"
  $binding=$bindings[0];$posture=$binding.gyro.posture
  Check ($posture.direction -eq $direction -and $posture.hold -eq $hold -and $posture.threshold_deg -eq 25 -and $posture.hysteresis_deg -eq 7 -and $posture.window_seconds -eq 3) "Direction/hold/threshold contract lost: $label"
  Check ($binding.source.kind -eq 'gyro' -and $binding.target.kind -eq $target.kind) "Source/target kind lost: $label"
  Check (!$result.logical.gyro.mouse -and !$result.logical.gyro.joystick -and !$result.logical.gyro.virtual_imu) "Aim output accidentally enabled: $label"
  Check (@($result.profile.basic_controls.quaternion_motions|Where-Object {$_}).Count -eq 0) "Aim quaternion pipeline leaked into posture: $label"
  if($target.code){Check ($binding.target.code -eq $target.code) "Wrong key/button code: $label"}
  if($target.mask){Check ($binding.target.hat_mask -eq $target.mask) "Wrong D-pad mask: $label"}
  if($target.kind -eq 'hid_axis'){
   $canonicalSign=if($target.axis -eq 'y'){-1*$target.sign}else{$target.sign}
   Check ($posture.value -eq ([int][math]::Round(.6*32767)*$canonicalSign)) "Signed axis amount lost: $label"
   $expected=Get-MapperUiAxisTarget $result.logical.output_persona $target.semantic
   Check ($binding.target.hid.usage -eq $expected.hid.usage -and $binding.target.hid.usage_page -eq $expected.hid.usage_page) "Wrong axis selector: $label"
   if($target.id -like '*-stick'){
    Check (@($result.profile.basic_controls.axis_compositions|Where-Object {$_.strategy -eq 'vector_sum_radial_clamp'}).Count -eq 1) "Missing posture stick composition: $label"
   }
  }else{Check ($posture.value -eq 1) "Digital output value changed: $label"}
  Native-Check $result.profile $true $label;$script:validCount++
 }}}
 $d=New-Draft;foreach($direction in $directions){$d.posture.bindings.$direction.enabled=$true}
 $r=Compile $d $device
 Check (@($r.profile.basic_controls.bindings|Where-Object {$_.gyro.posture}).Count -eq 6) 'Six simultaneous directions lost'
 Native-Check $r.profile $true 'all six directions';$script:validCount++
 # The UI's Y-positive/up choice must produce negative canonical HID Y,
 # independently of output encoding. Exercise both sticks, signs and activations.
 foreach($persona in 'Xbox One','Xbox 360','DualShock 4','DualSense Edge','Switch Pro'){
  foreach($stick in 'pad:left-stick','pad:right-stick'){foreach($sign in @(1,-1)){foreach($hold in @($true,$false)){
   $d=New-Draft;$d.output=$persona;$b=$d.posture.bindings.pitch_up
   $b.enabled=$true;$b.target=$stick;$b.axis='y';$b.direction=$sign;$b.amount=100;$b.hold=$hold
   $r=Compile $d $device;$binding=@($r.profile.basic_controls.bindings|Where-Object {$_.gyro.posture})[0]
   Check ($binding.gyro.posture.value -eq (-32767*$sign)) "Canonical Y direction wrong: $persona/$stick UI sign=$sign"
   Check ($binding.gyro.posture.hold -eq $hold) "Y activation lost: $persona/$stick"
   $semantic=if($stick -eq 'pad:left-stick'){'left_stick_y'}else{'right_stick_y'}
   $axis=Get-MapperUiAxisTarget $r.logical.output_persona $semantic
   Check ($binding.target.hid.usage -eq $axis.hid.usage) "Y selector wrong: $persona/$stick"
   Native-Check $r.profile $true "canonical Y $persona/$stick sign=$sign hold=$hold";$script:validCount++
  }}}
 }
 $fields=@(Get-MapperUiSourceFields $device.Driver @($device.Fields))
 foreach($kind in 'button','axis'){foreach($mode in 'hold_off','hold_on','toggle'){
  $d=New-Draft;$d.posture.bindings.pitch_up.enabled=$true
  $source=@($fields|Where-Object {$_.source_kind -eq $kind})[0]
  Check ($null -ne $source) "No clutch source of kind $kind"
  $sign=if($kind -eq 'axis'){-1}else{1}
  $d|Add-Member gyroClutch ([pscustomobject]@{mode=$mode;input=$source.semantic;unipolar=$false;direction=$sign;press=.7;release=.4}) -Force
  $r=Compile $d $device;$clutch=$r.profile.basic_controls.gyro_clutch
  Check ($clutch.mode -eq $mode -and $clutch.source.kind -eq $kind -and $clutch.direction -eq $sign -and $clutch.press -eq .7 -and $clutch.release -eq .4) "Clutch contract lost: $kind/$mode"
  Native-Check $r.profile $true "clutch $kind/$mode";$script:validCount++
 }}
 Compile-Reject 'missing posture' {$args[0].posture=$null} '姿态配置缺失'
 Compile-Reject 'low threshold' {$args[0].posture.threshold=4} '姿态触发角度或回位范围无效'
 Compile-Reject 'high threshold' {$args[0].posture.threshold=86} '姿态触发角度或回位范围无效'
 Compile-Reject 'invalid window' {$args[0].posture.windowSeconds=0} '姿态检测时间须为1–5秒'
 Compile-Reject 'zero hysteresis' {$args[0].posture.hysteresis=0} '姿态触发角度或回位范围无效'
 Compile-Reject 'release angle too large' {$args[0].posture.hysteresis=91} '姿态触发角度或回位范围无效'
 Compile-Reject 'missing direction' {$args[0].posture.bindings.PSObject.Properties.Remove('yaw_right')} '姿态方向配置不完整'
 Compile-Reject 'nonboolean hold' {$args[0].posture.bindings.pitch_up.hold='false'} '姿态方向配置不完整'
 Compile-Reject 'motion target' {$args[0].posture.bindings.pitch_up.target='mouse:move'} '姿态输出支持'
 Compile-Reject 'unknown target' {$args[0].posture.bindings.pitch_up.target='pad:missing'} 'OUTPUT_TARGET_NOT_SUPPORTED'
 Compile-Reject 'zero axis amount' {$b=$args[0].posture.bindings.pitch_up;$b.target='pad:left-stick';$b.amount=0} '姿态轴输出幅度或方向无效'
 Compile-Reject 'oversized axis amount' {$b=$args[0].posture.bindings.pitch_up;$b.target='pad:left-stick';$b.amount=101} '姿态轴输出幅度或方向无效'
 Compile-Reject 'invalid axis sign' {$b=$args[0].posture.bindings.pitch_up;$b.target='pad:left-stick';$b.direction=0} '姿态轴输出幅度或方向无效'
 Compile-Reject 'invalid axis name' {$b=$args[0].posture.bindings.pitch_up;$b.target='pad:left-stick';$b.axis='z'} '姿态轴输出幅度或方向无效'
 Compile-Reject 'invalid clutch mode' {$args[0]|Add-Member gyroClutch @{mode='invalid'} -Force} 'GYRO_CLUTCH_MODE_INVALID'
 Compile-Reject 'missing clutch source' {$args[0]|Add-Member gyroClutch @{mode='hold_on';input='missing'} -Force} 'GYRO_CLUTCH_INPUT_UNAVAILABLE'
 foreach($mutation in @(
  @{label='direction';change={$args[0].direction='invalid'}},
  @{label='threshold';change={$args[0].threshold_deg=0}},
  @{label='hysteresis';change={$args[0].hysteresis_deg=91}},
  @{label='zero value';change={$args[0].value=0}},
  @{label='oversized value';change={$args[0].value=32768}},
  @{label='nonboolean hold';change={$args[0].hold='false'}}
 )){
  $d=New-Draft;$d.posture.bindings.pitch_up.enabled=$true;$r=Compile $d $device
  & $mutation.change $r.profile.basic_controls.bindings[0].gyro.posture
  Native-Check $r.profile $false ('invalid native '+$mutation.label)
 }
 if($CompileOnly){Write-Output "PASS frontend Compile -> mapper-ui-profile only: $script:validCount valid, $script:invalidCount rejected; NATIVE CHECKS SKIPPED (-CompileOnly)."}
 else{Write-Output "PASS posture production path: $script:validCount valid, $script:invalidCount frontend rejections, $script:nativeCount native checks. App=$App"}
 Write-Output "PASS Windows PowerShell $($PSVersionTable.PSVersion) helper encoding and localized validation errors; six directions, key/mouse/pad/hat, signed stick axes, triggers, hold/pulse, button/axis clutch."
}finally{if(Test-Path -LiteralPath $profilePath){Remove-Item -LiteralPath $profilePath -Force}}
