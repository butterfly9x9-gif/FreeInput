param([string]$App,[string]$DescriptorTool,[string]$Runtime)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$toolRoot=if($Runtime){Join-Path $Runtime 'backend/tools'}else{Join-Path $root 'tools'}
$serviceRoot=if($Runtime){Join-Path $Runtime 'service'}else{Join-Path $root 'frontend/service'}
. "$toolRoot/mapper-ui-profile.ps1"
. "$toolRoot/mapper-ui-device-state.ps1"
. "$serviceRoot/profileCompiler.ps1"
$rows=@(& $DescriptorTool | ForEach-Object {ConvertFrom-MapperUiFieldRow $_})
$device=[pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@($rows|Where-Object device_id -eq 'ps5-wired-dualsense-edge')}
if(!$device.Fields.Count){throw 'Missing actual parsed HID descriptor fixture'}
$d=[pscustomobject]@{name='scalar axis';output='DualShock 4';counts360=5000;buttons=[pscustomobject]@{};exclusive=@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;stick=@{inner=0;outer=100;points=@(@{x=0;y=0},@{x=1;y=1})};stickDirections=[pscustomobject]@{};stickRings=[pscustomobject]@{}}
$temp=Join-Path $env:TEMP ('scalar-'+[guid]::NewGuid()+'.json')
$count=0
try{
 foreach($source in 'LSX','LSY','L2','R2') {foreach($target in 'key:A','mouse:left','pad:south','pad:left-stick-x','pad:rt','mouse:move'){foreach($domain in 'signed','unipolar'){foreach($direction in -1,1){
 $a=@{domain=$domain;direction=$direction;threshold=50;release=40;speed=500;component='y'}
 $d.buttons=[pscustomobject]@{$source=@(@{id='scalar';type='press';ms=200;target=$target;axisMapping=$a})}
 $r=Compile $d $device
 $b=$r.profile.basic_controls.bindings[0]
 if($target -in 'key:A','mouse:left','pad:south'){
 if($b.axis_digital.domain -ne $domain -or $b.axis_digital.release_threshold -ne .4){throw 'Digital axis settings lost'}
 if($domain -eq 'signed' -and $b.axis_digital.direction -ne $direction){throw 'Negative direction lost'}
 }
 $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
 & $App --check-profile $temp | Out-Null
 if($LASTEXITCODE){throw "Core rejected $source -> $target $domain $direction"}
 $count++
 }}}}
 $d.buttons=[pscustomobject]@{L2=@(@{id='left';type='press';ms=200;target='pad:left-stick-x';axisMapping=@{domain='unipolar';direction=-1;threshold=50;release=40;speed=500;component='x'}});R2=@(@{id='right';type='press';ms=200;target='pad:left-stick-x';axisMapping=@{domain='unipolar';direction=1;threshold=50;release=40;speed=500;component='x'}})}
 $r=Compile $d $device
 if(@($r.profile.basic_controls.axis_compositions).Count -ne 1){throw 'Opposite scalar contributions must use explicit sum composition'}
 $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
 & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw 'Core rejected subtracting trigger contributions'}
 $d.buttons=[pscustomobject]@{'Pair:L2:R2' =@(@{id='pair';type='press';ms=200;target='pad:left-stick'})}
 $r=Compile $d $device
 $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
 & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw 'Core rejected trigger pair'}
 foreach($target in 'key:A','mouse:left','pad:south','pad:left-stick','pad:rt','mouse:move'){
  $d.buttons=[pscustomobject]@{L2=@(@{id='range';type='press';ms=200;target=$target;axisMapping=@{domain='unipolar';direction=-1;threshold=50;release=40;speed=500;component='y';range=@{start=20;end=50}}})}
  $r=Compile $d $device;$b=$r.profile.basic_controls.bindings[0]
  if(!$b.axis_range.unipolar -or $b.axis_range.start -ne .2 -or $b.axis_range.end -ne .5){throw 'Range was not preserved in production profile'}
  $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
  & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw "Core rejected interval -> $target"}
 }
 $d.buttons=[pscustomobject]@{L2=@(1..5|ForEach-Object {@{id="range$_";type='press';ms=200;target='key:A';axisMapping=@{domain='unipolar';direction=1;threshold=50;release=40;speed=500;component='x';range=@{start=($_-1)*20;end=$_*20}}}})}
 $r=Compile $d $device;if(@($r.profile.basic_controls.bindings).Count -ne 5){throw 'Compiler limited range count'}
 $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
 & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw 'Core rejected five intervals'}

 foreach($parts in @(
  @(@{id='L2';direction='left'},@{id='R2';direction='right'},@{id='LSY';direction='y'}),
  @(@{id='L2';direction='left'},@{id='LSY';direction='y'}),
  @(@{id='L2';direction='left'},@{id='R2';direction='right'})
 )) {
  $key='Axes:'+ [Uri]::EscapeDataString(($parts|ConvertTo-Json -Compress))
  foreach($target in 'pad:left-stick','mouse:move','mouse:flick') {
   $d.buttons=[pscustomobject]@{$key=@(@{id='composed';type='press';ms=200;target=$target})}
   $r=Compile $d $device
   if(@($r.profile.basic_controls.bindings[0].stick_processing.sources).Count -ne $parts.Count){throw 'Directional sources lost in compiler'}
   $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
   & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw "Core rejected directional composition -> $target"}
  }
 }
 $d.buttons=[pscustomobject]@{L2=@(@{id='deadzone';type='press';ms=200;target='key:A';axisMapping=@{domain='unipolar';direction=1;threshold=50;release=40;speed=500;component='x';range=@{start=0;end=100};deadzone=@{inner=10;outer=5}}})}
 $r=Compile $d $device
 if($r.profile.basic_controls.bindings[0].axis_range.inner -ne .1 -or $r.profile.basic_controls.bindings[0].axis_range.outer -ne .05){throw 'Deadzones lost in compilation'}
 $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
 & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw 'Core rejected deadzone profile'}

 $key='Bipolar:'+ [Uri]::EscapeDataString((@(@{id='L2';direction='left'},@{id='R2';direction='right'})|ConvertTo-Json -Compress))
 $shape=@{inner=10;outer=90;points=@(@{x=0;y=0},@{x=.5;y=.25},@{x=1;y=1})}
 $d|Add-Member controlResponses ([pscustomobject]@{$key=$shape;L2=@{inner=80;outer=100;points=@(@{x=0;y=0},@{x=1;y=1})}}) -Force
 foreach($target in 'pad:left-stick','mouse:move','key:A','pad:rt'){
  $whole=$target -in 'pad:left-stick','mouse:move'
  $d.buttons=[pscustomobject]@{$key=@(@{id='bipolar';type='press';ms=200;target=$target;axisMapping=@{domain='signed';direction=1;threshold=50;release=40;speed=500;component='x';whole=$whole;range=@{start=0;end=100}}})}
  $r=Compile $d $device;$b=$r.profile.basic_controls.bindings[0]
  if($b.scalar_control.sources.Count -ne 2 -or $b.scalar_control.inner -ne .1 -or $b.scalar_control.curve[1].y -ne 1){throw 'Control-owned shape/composition lost or child shape applied'}
  if($whole -and $b.axis_range){throw 'Whole bipolar axis incorrectly range-gated'}
  if(!$whole -and $b.axis_range.inner -ne 0){throw 'Deadzone applied twice'}
  $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
  & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw "Core rejected bipolar control -> $target"}
 }

 $d.buttons=[pscustomobject]@{LS=@(
 @{id='whole';type='press';ms=200;target='pad:left-stick';region=@{inner=0;outer=100;center=0;width=360};stickOutput=$shape},
 @{id='outer';type='press';ms=200;target='key:Shift';region=@{inner=80;outer=100;center=0;width=360}})}
 $d.controlResponses=[pscustomobject]@{LS=@{inner=10;outer=100;points=@(@{x=0;y=0},@{x=1;y=1})}}
 $r=Compile $d $device;$bindings=@($r.profile.basic_controls.bindings)
 $analog=@($bindings|Where-Object {$_.stick_processing -and !$_.axis_digital});$digital=@($bindings|Where-Object axis_digital)
 if($analog.Count -ne 2 -or $digital.Count -ne 1 -or $analog[0].stick_processing.region[0] -ne 0 -or $digital[0].stick_processing.region[0] -ne .8 -or $analog[0].stick_processing.outer -ne 0){throw 'Independent overlapping region mappings changed original response'}
 $r.profile|ConvertTo-Json -Depth 80|Set-Content $temp -Encoding UTF8
 & $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw 'Core rejected whole stick plus outer button'}
 $expected=$r.profile.basic_controls|ConvertTo-Json -Depth 80 -Compress
 $d|Add-Member regionDrafts ([pscustomobject]@{LS=@(@{id='pending';target='';type='press';region=@{inner=20;outer=70;center=0;width=360}})}) -Force
 $pendingResult=Compile $d $device
 if(($pendingResult.profile.basic_controls|ConvertTo-Json -Depth 80 -Compress) -ne $expected){throw 'Unmapped range draft changed executable mappings'}
 "PASS unmapped range remains editor-only and leaves compiled mappings unchanged"
 "PASS whole-stick output plus independent overlapping outer button"
 "PASS bipolar layout -> shared control response -> scalar output compiler, no child shaping"
 "PASS directional compositions and deadzones through actual descriptor -> compiler -> Core"
 "PASS six interval output types and five-range profile through production compiler"
 "PASS $count scalar mappings through parsed HID fields -> service compiler -> production Core; trigger pair accepted"
}finally{Remove-Item -LiteralPath $temp -ErrorAction SilentlyContinue}
