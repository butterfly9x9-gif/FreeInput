param([string]$App='build/v03/windows/Release/mapper_pc_app.exe',[string]$Bridge='build/v03/bridge/OfficialBridge.dll')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
$t=$null;$e=$null;$ast=[Management.Automation.Language.Parser]::ParseFile("$PSScriptRoot/../frontend/service/profileCompiler.ps1",[ref]$t,[ref]$e)
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
if($e.Count){throw $e[0]}
$d=[pscustomobject]@{name='Touch advanced';output='DualSense Edge';counts360=1000;buttons=[pscustomobject]@{};exclusive=[pscustomobject]@{};gyroEnabled=$false;touch=$true;touchPassthrough=$false;routes=@{touch=@{}};touchRegions=@()}
$actions=@();foreach($mode in 'contact','click','mouse','stick','flick','swipe_up','swipe_right','swipe_down','swipe_left'){
 $actions+=,[pscustomobject]@{mode=$mode;target=$(if($mode -eq 'stick'){'pad:right-stick'}elseif($mode -in 'mouse','flick'){'mouse:move'}else{'key:A'});gain=1000;radius=.15;minimumSpeed=1;swipeDistance=.12;geometry='floating_edge';centerSize=.1;flickMode='speed'}
}
$d.touchRegions=@([pscustomobject]@{rect=@(.1,.1,.8,.8);actions=$actions})
foreach($driver in 'ps5-wired-dualsense-edge','ps5-bluetooth-dualsense-edge','ps4-hid'){
 $r=Compile $d ([pscustomobject]@{Driver=$driver;Fields=@()})
 $path=Join-Path $env:TEMP ('touch-check-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8;& $App --check-profile $path;if($LASTEXITCODE){throw "Profile failed: $driver"};$report=& $App --check-hidmaestro203-targets $path dualsense-edge $Bridge;if($LASTEXITCODE){throw ($report -join "`n")};$report|Select-Object -Last 1}finally{Remove-Item -LiteralPath $path}
 if(@($r.profile.basic_controls.axis_compositions).Count -ne 1){throw 'Touch stick target composition missing'}
 if(@($r.profile.basic_controls.bindings|Where-Object {$_.touch_action.geometry -eq 'floating_edge'}).Count -ne 11){throw 'Geometry did not survive authoring compile'}
 if(@($r.profile.basic_controls.bindings).Count -ne 11){throw 'Expected 11 region bindings'}
}
$d.output='DualShock 4';$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 11){throw 'DS4 output missing touch fields'}
$path=Join-Path $env:TEMP ('touch-ds4-'+[guid]::NewGuid().ToString('N')+'.json')
try{$r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8;$report=& $App --check-hidmaestro203-targets $path dualshock-4-v2 $Bridge;if($LASTEXITCODE){throw ($report -join "`n")};$report|Select-Object -Last 1}finally{Remove-Item -LiteralPath $path}
$d.touchPassthrough=$false;$d.touchRegions=@();$d.routes.touch=@{'legacy-old-key'='key:A'}
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 0){throw 'Deleted regions must not reactivate legacy mappings'}
$d.output='Xbox One';$d.touchPassthrough=$true;$rejected=$false
try{$null=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})}catch{$rejected=$true}
if(!$rejected){throw 'Unsupported passthrough must be rejected'}
$d.touchPassthrough=$false;$d.output='仅键鼠';$d.touchRegions=@([pscustomobject]@{rect=@(0,0,1,1);actions=@($actions|Where-Object mode -eq 'mouse')})
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 2){throw 'Mouse-only custom region must compile'}
$d.touchRegions=@([pscustomobject]@{rect=@(0,0,.6,1);actions=$actions},[pscustomobject]@{rect=@(.5,0,.5,1);actions=$actions})
$d.output='DualSense Edge';$rejected=$false
try{$null=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})}catch{if($_ -notmatch 'overlap'){throw};$rejected=$true}
if(!$rejected){throw 'Default backend overlap prohibition missing'}
$d|Add-Member touchAllowOverlap $true
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 22){throw 'Explicit overlap must retain both regions'}
if(@($r.profile.basic_controls.axis_compositions).Count -ne 1){throw 'Duplicate stick regions must share one target composition'}
$d.touchAllowOverlap=$false;$d.touchRegions[0].rect=@(0,0,.5,1)
$null=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
'Touch service profile checks passed' 

$d.touch=$true;$d.touchPassthrough=$true
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 9){throw 'Passthrough must exclude regional actions'}
$d.touchPassthrough=$false;$d.counts360=4000
$d.touchRegions=@([pscustomobject]@{rect=@(0,0,.5,1);actions=@([pscustomobject]@{mode='mouse';target='mouse:move';gain=1000;radius=.15;minimumSpeed=1;swipeDistance=.12;mouseMode='turns';mouseSpan='horizontal';mouseAmount=250;outside='stop'},[pscustomobject]@{mode='directional';directions=@{up='key:W';down='key:S';left='key:A';right='key:D'};gain=1000;radius=.15;minimumSpeed=1;swipeDistance=.12})})
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 6){throw 'Direction group expansion failed'}
if($r.profile.basic_controls.bindings[0].touch_action.gain -ne 20000){throw 'Mouse span/count calibration failed'}
if($r.profile.basic_controls.bindings[0].touch_action.outside -ne 'stop'){throw 'Outside policy missing'}
'Outside, directional and span calibration passed'

foreach($shape in 'circle','region','any'){
 $d.touchRegions=@([pscustomobject]@{rect=@(.1,.1,.8,.8);actions=@([pscustomobject]@{mode='flick';target='mouse:flick';gain=1000;radius=.15;minimumSpeed=1;swipeDistance=.12;geometry='fixed_edge';centerSize=.2;flickMode='stick';originShape=$shape;originZone=35;flickTuning=@{snapOnly=$true;snap=65;sweep=45;releaseSpeed=3;inner=40;outer=85}})})
 $r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 $a=$r.profile.basic_controls.bindings[0].touch_action
 if($a.origin_any -ne ($shape -eq 'any') -or $a.shape -ne 'circle' -or $a.origin_circle -ne ($shape -eq 'circle') -or $a.origin_zone -ne .35 -or $a.flick_tuning.snap_tightness -ne .65 -or $a.geometry -ne 'fixed_edge' -or $a.flick_mode -ne 'stick' -or $a.surface_aspect -ne 2){throw 'Shape/fixed-center flick contract lost'}
 $path=Join-Path $env:TEMP ('touch-shape-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8;& $App --check-profile $path;if($LASTEXITCODE){throw 'Native shape/flick parsing failed'}}finally{Remove-Item -LiteralPath $path}
}
'Touch shape and fixed-center flick roundtrip passed'

foreach($p in 0,50,100){
 $d.touchRegions[0].actions[0]|Add-Member speedPercent $p -Force
 $r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 if($r.profile.basic_controls.bindings[0].touch_action.minimum_speed -ne (10*[Math]::Pow($p/100,2))){throw 'Speed percentage contract failed'}
}
$d.touch=$false;$d.buttons=[pscustomobject]@{LS=@([pscustomobject]@{id='flick';type='press';target='mouse:flick';ms=0;stickOutput=@{inner=12;outer=90;points=@(@{x=0;y=0},@{x=1;y=1});flickTuning=@{snapOnly=$true;snap=65;sweep=45;releaseSpeed=3;inner=40;outer=85}}})}
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if($r.profile.basic_controls.bindings[0].flick.tuning.snap_only -ne $true -or $r.profile.basic_controls.bindings[0].flick.tuning.snap_tightness -ne .65 -or $r.profile.basic_controls.bindings[0].flick.tuning.outer -ne .85){throw 'Basic flick tuning lost'}
$path=Join-Path $env:TEMP ('basic-flick-'+[guid]::NewGuid().ToString('N')+'.json')
try{$r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8;& $App --check-profile $path;if($LASTEXITCODE){throw 'Basic tuned flick parsing failed'}}finally{Remove-Item -LiteralPath $path}
'Both FlickStick authoring paths, center regions and speed endpoints passed'

$d.buttons=[pscustomobject]@{};$d.touch=$false
$d|Add-Member stickDirections ([pscustomobject]@{LS=@{enabled=$true;threshold=35;sectors=@(@{id=0;center=0;width=135;target='key:W'},@{id=1;center=90;width=135;target='mouse:left'},@{id=2;center=180;width=90;target='pad:south'})}}) -Force
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 3){throw 'Directional bindings missing'}
$path=Join-Path $env:TEMP ('sectors-'+[guid]::NewGuid().ToString('N')+'.json')
try{$r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8;& $App --check-profile $path;if($LASTEXITCODE){throw 'Directional native validation failed'}}finally{Remove-Item -LiteralPath $path}
'Directional keyboard, mouse and virtual button compilation passed'

$d.touch=$true;$d.stickDirections=[pscustomobject]@{}
$d.touchRegions=@([pscustomobject]@{rect=@(0,0,1,1);actions=@([pscustomobject]@{mode='stick';target='pad:left-stick';gain=1000;radius=.15;minimumSpeed=1;swipeDistance=.12;outside='continue'})})
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 2 -or @($r.profile.basic_controls.bindings|Where-Object {$_.touch_action.outside -ne 'hold'}).Count){throw 'Legacy stick follow must compile as boundary hold'}
'Legacy stick outside compatibility passed'
