function SourceName($name){
 if($script:MapperSelectedSources -and $script:MapperSelectedSources.ContainsKey($name)){return $script:MapperSelectedSources[$name]}
 $map=@{Up='dpad_up';Right='dpad_right';Down='dpad_down';Left='dpad_left';Cross='cross';Circle='circle';Square='square';Triangle='triangle';LS='left_stick';RS='right_stick';LSX='left_stick_x';LSY='left_stick_y';RSX='right_stick_x';RSY='right_stick_y';L1='L1';R1='R1';L2='L2_analog';R2='R2_analog';L3='left_stick_click';R3='right_stick_click';Share='create';View='create';Options='options';Menu='options';PS='ps';Mute='mute';FnL='edge_extra_0';FnR='edge_extra_1';BackL='edge_extra_2';BackR='edge_extra_3'}
 if($map.ContainsKey($name)){return $map[$name]};return $name
}
function Target($id,[string]$persona='xbox-one-original'){
 if($id -match '^key:(.+)$'){
 $key=$Matches[1];$keys=@{Space=32;Enter=13;Escape=27;Tab=9;Shift=16;Ctrl=17;Control=17;Alt=18;ArrowUp=38;ArrowDown=40;ArrowLeft=37;ArrowRight=39;Backspace=8;Up=38;Down=40;Left=37;Right=39}
 $code=if($keys.ContainsKey($key)){$keys[$key]}elseif($key -match '^[A-Z0-9]$'){[int][char]$key}elseif($key -match '^F([1-9]|1[0-9]|2[0-4])$'){111+[int]$Matches[1]}else{throw "KEY_NOT_SUPPORTED: $key"}
 return @{target_type='keyboard';target=[string]$code}
 }
 if($id -match '^mouse:(left|right|middle|x1|x2)$'){return @{target_type='mouse_button';target=[string](@{left=1;right=2;middle=3;x1=4;x2=5}[$Matches[1]])}}
 if($id -in 'mouse:wheel-up','mouse:wheel-down'){return @{target_type='mouse_wheel';target=$(if($id -eq 'mouse:wheel-up'){'1'}else{'-1'})}}
 if($id -in 'mouse:angle','mouse:center'){return @{target_type='mouse_motion';target='x'}}
 if($id -in 'mouse:move','mouse:flick','mouse:snap'){return @{target_type='mouse_motion';target='xy'}}
 $targets=@{'up'='dpad_up';'right'='dpad_right';'down'='dpad_down';'left'='dpad_left';'fn-left'='vendor_button_occurrence_1';'fn-right'='vendor_button_occurrence_2';'system'='guide';'mute'='mute';'touch'='touchpad_click';'back-left'='vendor_button_occurrence_3';'back-right'='vendor_button_occurrence_4';'south'='face_a';'east'='face_b';'west'='face_x';'north'='face_y';'left-stick'='left_stick';'right-stick'='right_stick';'left-stick-x'='left_stick_x';'left-stick-y'='left_stick_y';'right-stick-x'='right_stick_x';'right-stick-y'='right_stick_y';'lt'='left_trigger';'rt'='right_trigger';'lb'='left_bumper';'rb'='right_bumper';'view'='view';'menu'='menu';'ls'='left_stick_click';'rs'='right_stick_click'}
 # UI slots are stable; descriptor semantics belong to the selected persona.
 if($persona -in 'dualsense-edge','dualshock-4-v2'){$targets.view='share';$targets.menu='options';$targets.system='ps'}
 elseif($persona -in 'xbox-360-wired','switch-pro-source-follow','switch-pro'){$targets.view='back';$targets.menu='start'}
 if($persona -in 'switch-pro-source-follow','switch-pro'){$targets.lt='left_trigger_click';$targets.rt='right_trigger_click'}
 if($persona -in 'switch2-pro-controller-composite','switch2-pro-controller-composite-source-follow'){
  $targets.view='back';$targets.menu='start';$targets.system='home';$targets.capture='capture';$targets.c='misc1'
  $targets.'back-left'='paddle_p2';$targets.'back-right'='paddle_p1';$targets.lt='left_trigger_click';$targets.rt='right_trigger_click'
  $targets.south='face_b';$targets.east='face_a';$targets.west='face_y';$targets.north='face_x'
 }
 if($id.StartsWith('pad:') -and $targets.ContainsKey($id.Substring(4))){return @{target_type='gamepad';target=$targets[$id.Substring(4)]}}
 throw "OUTPUT_TARGET_NOT_SUPPORTED: $id"
}
function Compile($d,$device){
 $script:MapperSelectedSources=@{}
 foreach($c in @(Get-MapperDeviceControls $device.Driver @($device.Fields))){$script:MapperSelectedSources[$c.id]=$c.semantic}
 $config=New-MapperUiConfiguration;$config.name=$d.name
 . (Join-Path $PSScriptRoot 'controlLayoutCompiler.ps1')
 Register-MapperLayoutPairs $d $device $config
 $personas=@{'Xbox One'='xbox-one-original';'Xbox 360'='xbox-360-wired';'DualShock 4'='dualshock-4-v2';'DualSense Edge'='dualsense-edge';'Switch Pro'='switch-pro-source-follow';'Switch 2'='switch2-pro-controller-composite-source-follow';'仅键鼠'='none'}
 if(!$personas.ContainsKey([string]$d.output)){throw 'OUTPUT_PERSONA_NOT_SUPPORTED'}
 $config.output_persona=$personas[[string]$d.output];$config.gyro.game_counts_per_360=[double]$d.counts360
 foreach($prop in $d.buttons.PSObject.Properties){
 $inputName=SourceName $prop.Name;$actions=@($prop.Value)
 foreach($gesture in 'hold','double') {if(@($actions|Where-Object type -eq $gesture|ForEach-Object ms|Select-Object -Unique).Count -gt 1){throw "SHARED_GESTURE_TIMING_CONFLICT: $($prop.Name) $gesture"}}
 $hold=@($actions|Where-Object type -eq 'hold'|Select-Object -First 1);$double=@($actions|Where-Object type -eq 'double'|Select-Object -First 1)
 foreach($b in $actions){
 if($b.type -eq 'chord' -and $b.chordMode -and [string]::IsNullOrWhiteSpace([string]$b.chord)){continue}
 # Recover the explicit threshold chosen by the old output-conversion dialog.
 # Work on local settings; do not mutate the submitted draft or saved Profile.
 $triggerSettings=$b.triggerOutput
 if($b.conversion.kind -eq 'threshold' -and (Test-MapperUiTriggerSource $inputName)){
  $start=[double]$b.conversion.threshold
  if([double]::IsNaN($start) -or [double]::IsInfinity($start) -or $start -lt 0 -or $start -ge 100){throw '扳机转换阈值须在 0–100% 之间（不含 100%）'}
  $triggerSettings=@{start=$start;end=[Math]::Max($(if($b.triggerOutput){[double]$b.triggerOutput.end}else{95.}),$start+1);hysteresis=[Math]::Min($(if($b.triggerOutput){[double]$b.triggerOutput.hysteresis}else{3.}),$start)}
 }
 if($b.conversion -and !((($inputName -match '^(left|right|layout_[0-9]+)_stick$') -and $b.target -in 'mouse:move','mouse:flick','mouse:snap' -and $b.conversion.kind -eq 'speed') -or ((Test-MapperUiTriggerSource $inputName) -and $b.conversion.kind -eq 'threshold' -and $triggerSettings -and [double]$b.conversion.threshold -eq [double]$triggerSettings.start))){throw "映射转换参数不适用于此输入，请重新设置：$($prop.Name) → $($b.target)"}
 $target=Target ([string]$b.target) $config.output_persona
 if($target.target_type -eq 'mouse_wheel'){$count=if($null -ne $b.wheelSteps){[double]$b.wheelSteps}else{1};if($count -lt 1 -or $count -gt 100 -or [Math]::Truncate($count) -ne $count){throw '滚轮次数需要是 1–100 的整数'};$target.target=[string]([int]$target.target*$count)}

 $m=[pscustomobject]@{id=$b.id;input=$inputName;target_type=$target.target_type;target=$target.target;advanced=[pscustomobject]@{}}
 if($b.conversion.kind -eq 'speed' -and $b.target -eq 'mouse:move'){$m|Add-Member speed ([double]$b.conversion.threshold)}
 if($b.region){
 $r=$b.region
 foreach($v in @($r.inner,$r.outer,$r.center,$r.width)){if($null -eq $v -or [double]::IsNaN([double]$v) -or [double]::IsInfinity([double]$v)){throw 'Invalid mapping region'}}
 if($inputName -notmatch '^(left|right|layout_[0-9]+)_stick$' -or $r.inner -lt 0 -or $r.outer -gt 100 -or $r.inner -ge $r.outer -or $r.width -le 0 -or $r.width -gt 360){throw 'Invalid mapping region'}
 $m.advanced|Add-Member region @(([double]$r.inner/100),([double]$r.outer/100),[double]$r.center,([double]$r.width/2))
 $s=if($b.stickOutput){$b.stickOutput}else{$d.stick}
 if($target.target_type -in 'keyboard','mouse_button','mouse_wheel' -or ($target.target_type -eq 'gamepad' -and $target.target -notmatch '(stick|trigger)')){
  $m.input=$inputName+'_x';$m|Add-Member axis_direction 1;$m|Add-Member threshold .0001;$m.advanced|Add-Member sector @([double]$r.center,([double]$r.width/2))
 }else{
  $m.advanced|Add-Member stick @{mode=$(if($b.target -in 'mouse:flick','mouse:snap'){'flick'}else{'normal'});deadzone='radial';inner=([double]$s.inner/100);outer=(1-[double]$s.outer/100);curve=@($s.points);engage=.9;release=.5;tuning=$(if($b.target -in 'mouse:flick','mouse:snap'){ConvertTo-MapperFlickTuning $s.flickTuning}else{$null})}
  if($target.target -in 'left_trigger','right_trigger'){$m.input=$inputName+'_x';$m.advanced|Add-Member region_magnitude $true}
 }
 }elseif($b.axisMapping){
 . (Join-Path $PSScriptRoot 'axisMappingCompiler.ps1')
 Set-MapperAxisMapping $m $b.axisMapping
 }elseif(($inputName -match '^(left|right|layout_[0-9]+)_stick$') -or $inputName -match '^(left|right)_stick_[xy]$'){
 $s=if($b.stickOutput){$b.stickOutput}else{$d.stick}
 $ring=$d.stickRings.($prop.Name);$full=if($ring.enabled -and $b.target -match '^pad:(left|right)-stick(-[xy])?$'){[double]$ring.inner}else{[double]$s.outer}
 $m.advanced|Add-Member stick @{mode=$(if($b.target -in 'mouse:flick','mouse:snap'){'flick'}else{'normal'});deadzone=$(if($inputName -match '_stick_[xy]$'){'axial'}else{'radial'});inner=([double]$s.inner/100);outer=(1-$full/100);curve=@($s.points);engage=.9;release=.5;tuning=$(if($b.target -in 'mouse:flick','mouse:snap'){ConvertTo-MapperFlickTuning $s.flickTuning}else{$null})}
 if($b.target -eq 'mouse:snap'){$m.advanced.stick.tuning.snap_only=$true}
 }elseif((Test-MapperUiTriggerSource $inputName)){
 if($triggerSettings){$t=$triggerSettings;$m.advanced|Add-Member trigger @{start=([double]$t.start/100);full=([double]$t.end/100);release_threshold=(.55-[double]$t.hysteresis/100)}}
 }elseif(@(Get-MapperUiSourceFields $device.Driver @($device.Fields)|Where-Object {$_.semantic -eq $inputName -and $_.source_kind -eq 'axis'}).Count){
 # Independent signed axes (for example Apex 2's wheel) are ordinary HID axes.
 # They must not acquire digital button activators just because they are not LS/RS.
 }else{
 $chord=@();if($b.type -eq 'chord'){if(!$b.chord){throw 'CHORD_MEMBERS_REQUIRED'};$chord=@($b.chord -split '\s*\+\s*'|ForEach-Object {SourceName $_})}
 $m.advanced|Add-Member button ([pscustomobject]@{action=$b.type;arbitration=$(if($d.exclusive.($prop.Name)){'exclusive'}else{'independent'});interruptible=[bool]$d.exclusive.($prop.Name);activator_version=1;hold_ms=$(if($hold.Count){$hold[0].ms}else{200});double_ms=$(if($double.Count){$double[0].ms}else{190});chord_ms=80;chord=$chord})
 if($b.type -eq 'chord' -and $b.chordMode){
  if($b.chordMode -notin 'held','unordered','ordered' -or $b.chordMatch -notin 'any','all'){throw 'INVALID_CHORD_RULE'}
  if($b.chordMode -ne 'held' -and ([double]$b.ms -lt 1 -or [double]$b.ms -gt 2000)){throw 'INVALID_CHORD_WINDOW'}
  $m.advanced.button|Add-Member chord_mode ([string]$b.chordMode)
  $m.advanced.button|Add-Member chord_match ([string]$b.chordMatch)
  $m.advanced.button|Add-Member chord_window_ms $(if($b.chordMode -eq 'held'){0}else{[double]$b.ms})
 }

 }
 if($b.target -in 'mouse:angle','mouse:center'){
  if(($inputName -match '^(left|right|layout_[0-9]+)_stick$')){throw '视角动作需要按键或扳机输入'}
  $m.advanced|Add-Member camera @{counts_per_360=[double]$d.counts360;degrees=$(if($null -ne $b.cameraDegrees){[double]$b.cameraDegrees}else{90.});recenter=($b.target -eq 'mouse:center')}
 }
 $config.mappings+=,$m
 }
 }
 foreach($entry in $d.stickDirections.PSObject.Properties){
  if((SourceName $entry.Name) -notmatch '^(left|right|layout_[0-9]+)_stick$'){throw 'Invalid directional stick'}
  $cfg=$entry.Value;if(!$cfg.enabled){continue}
  if($null -ne $cfg.outer -and ($cfg.outer -le $cfg.threshold -or $cfg.outer -gt 100)){throw 'Invalid stick direction outer bound'}
  foreach($sector in $cfg.sectors){
   if(!$sector.target){continue}
   if($cfg.sectors.Count -gt 8 -or $cfg.threshold -le 0 -or $cfg.threshold -gt 100 -or $sector.width -le 0 -or $sector.width -gt 360){throw 'Invalid stick sector'}
   $t=Target $sector.target $config.output_persona
   if($t.target_type -eq 'mouse_motion' -or ($t.target_type -eq 'gamepad' -and $t.target -in 'left_stick','right_stick','left_trigger','right_trigger')){throw 'Stick sectors require digital targets'}
   $config.mappings+=,[pscustomobject]@{id=('direction-'+$entry.Name+'-'+$sector.id);input=((SourceName $entry.Name)+'_x');target_type=$t.target_type;target=$t.target;axis_direction=1;threshold=([double]$cfg.threshold/100);advanced=@{sector=@([double]$sector.center,([double]$sector.width/2));region=@(0.,$(if($null -ne $cfg.outer){[double]$cfg.outer/100}else{1.}),0.,180.)}}
  }
 }
 . (Join-Path $PSScriptRoot 'stickRingCompiler.ps1')
 Add-MapperStickRingMappings $config $d
 if($d.touchPassthrough){$config.touch.enabled=$true;$config.touch.mode='passthrough'}
 if($d.touch -and !$d.touchPassthrough -and $null -eq $d.touchRegions){
 $config.touch.enabled=$true;$config.touch.mode='regions'
 foreach($entry in $d.routes.touch.PSObject.Properties){$slot=@{'左侧接触'='left_touch';'右侧接触'='right_touch';'中部接触'='middle_touch';'左侧按压'='left_click';'中部按压'='middle_click';'右侧按压'='right_click'}[$entry.Name];if(!$slot){throw "TOUCH_GESTURE_NOT_CONNECTED: $($entry.Name)"};$config.touch.$slot=[pscustomobject](Target $entry.Value $config.output_persona)}
 }
 if($d.gyroEnabled -and $d.gyro.postureMode){
 . (Join-Path $PSScriptRoot 'postureCompiler.ps1')
 Set-MapperPostureConfiguration $config $d
 }
 if($d.gyroEnabled -and !$d.gyro.postureMode){
 $g=$config.gyro;$module=$d.gyro.module;$a=$d.aim.$module;$route=$d.routes.$module
 if([string]::IsNullOrWhiteSpace([string]$route)){throw '请选择陀螺仪的输出目标'}
 if($module -eq 'simple' -and $route -eq 'imu:virtual' -and $a.imuMode -ne '直接穿透'){throw '简单模式不支持虚拟 IMU，请重新选择输出目标'}
 if($route -notin @('mouse:move','pad:left-stick','pad:right-stick','imu:virtual')){throw '当前陀螺仪输出目标不可用，请重新选择'}
 if($a.imuMode -eq '直接穿透' -and $route -ne 'imu:virtual'){throw 'RAW_IMU_REQUIRES_IMU_ONLY'}
 $g.mode=if($module -eq 'simple'){'simple'}else{@{'Gravity-Ray'='gravity_ray';AxisSpace='space_local_pitch';AxisRay='space_usb_latitude'}[[string]$d.gyro.quaternion.algorithm]}
 $g.mouse=$route -eq 'mouse:move';$g.joystick=$route -in 'pad:left-stick','pad:right-stick';$g.virtual_imu=$route -eq 'imu:virtual'
 $g.aim_mode=@{Circular='circular';Elliptical='elliptical';'Per Axis'='per_axis'}[[string]$a.shape]
 $g.horizontal_sensitivity=[double]$d.gyro.$module.sensitivity;$g.vertical_sensitivity=$g.horizontal_sensitivity*[double]$a.gainV
  if($route -eq 'pad:right-stick' -and $a.useGameCalibration){
   $cal=$a.gameCalibration
   if(!$cal -or $cal.schema -ne 1 -or $cal.method -ne 'perspective-rotation-lut-v1' -or $cal.output -ne $config.output_persona -or $cal.validationErrorPercent -lt 0 -or $cal.validationErrorPercent -gt 12 -or $cal.closureErrorDegrees -lt 0 -or $cal.closureErrorDegrees -gt 4){throw '游戏校准结果无效、验证未通过或输出设备不匹配'}
   $g | Add-Member game_response $cal.response -Force
  }
 $g.gyro_deadzone_deg_s=[double]$a.deadH;$g.reduction_end_speed_deg_s=[double]$a.endH
 $g.horizontal_deadzone_deg_s=[double]$a.deadH;$g.vertical_deadzone_deg_s=[double]$a.deadV
 $g.horizontal_reduction_end_deg_s=[double]$a.endH;$g.vertical_reduction_end_deg_s=[double]$a.endV
 $g.acceleration_min_speed_deg_s=[double]$a.accelMin;$g.acceleration_max_speed_deg_s=[double]$a.accelMax;$g.acceleration_max_multiplier=if($a.curve -eq 'Off'){1}else{[double]$a.accelGain}
 $g.acceleration_curve_type=if($a.curve -eq 'Off'){'linear'}else{([string]$a.curve).ToLowerInvariant()};$g.acceleration_curve_strength=[double]$a.curveStrength
 if($null -ne $a.accelBends){$g | Add-Member acceleration_segment_bends @($a.accelBends) -Force}
 if($null -ne $a.accelSmooth){$g | Add-Member acceleration_control_point_smooth ([bool]$a.accelSmooth) -Force}
 if($null -ne $a.accelBoundarySmooth){$g | Add-Member acceleration_boundary_smooth ([bool]$a.accelBoundarySmooth) -Force}
 if($null -ne $a.accelPoint){$g | Add-Member acceleration_control_point @($a.accelPoint) -Force}
 $g.gyro_min_speed_deg_s=[double]$a.minSpeed;$g.gyro_max_speed_deg_s=[double]$a.maxSpeed;$g.inner_radius=[double]$a.inner/100;$g.outer_radius=[double]$a.outer/100
 if($g.virtual_imu){if($a.imuMode -eq '直接穿透'){$g.mode='passthrough'};$g.imu_game_space=([string]$a.gameSpace).ToLowerInvariant().Replace(' ','_');# Virtual IMU owns space/direction, not camera sensitivity. Legacy signed
 # response values retain direction only; mouse settings remain untouched.
 $g.horizontal_sensitivity=1;$g.vertical_sensitivity=1
 $g.imu_response_h=if([double]$a.responseH -lt 0){-1}else{1}
 $g.imu_response_v=if([double]$a.responseV -lt 0){-1}else{1}}
 if($d.filterTuning.modules){
 . (Join-Path $PSScriptRoot 'independentFilterCompiler.ps1')
 Set-MapperIndependentFilters $g $d.filterTuning.modules
 }else{
 $g.filter_mode=@{Raw='raw';Observe='observe';WDP='wdp';'Peak Stop（实验）'='peak';'WDP + Peak Stop（实验）'='combined_experimental'}[[string]$d.gyro.filter]
 $g.filter_peak_stop=$g.filter_mode -in 'peak','combined_experimental'
 if($g.filter_mode -ne 'raw' -and $g.mode -ne 'passthrough'){
 $kind=if($g.filter_mode -eq 'combined_experimental'){'combined'}elseif($g.filter_mode -eq 'peak'){'peak'}else{'wdp'};$t=$d.filterTuning.$kind
 if(!$t.advanced -and !$t.custom){
 if($t.curveVersion -notin @(1,2) -or $t.level -lt 0 -or $t.level -gt 100 -or [math]::Floor($t.level) -ne $t.level){throw 'FILTER_STRENGTH_CURVE_VERSION_INVALID'}
 $family=if($t.PSObject.Properties['curveFamily']){[string]$t.curveFamily}else{'original'}
 if($family -notin @('original','window','joint')){throw 'FILTER_STRENGTH_FAMILY_INVALID'}
 $families=Get-Content -LiteralPath (Join-Path $PSScriptRoot ("filter-strength-families-v{0}.json" -f $t.curveVersion)) -Raw|ConvertFrom-Json
 $expected=$families.families.$family.$kind[[int]$t.level]
 foreach($p in $expected.PSObject.Properties){if($null -eq $t.values.($p.Name) -or [math]::Abs([double]$t.values.($p.Name)-[double]$p.Value) -gt 1e-9){throw 'FILTER_STRENGTH_VALUES_MISMATCH'}}
 }
 $g.filter_parameter_version=if($t.curveVersion -eq 2){5}else{4}
 foreach($spec in @(Get-MapperFilterParameterSpecs $g.filter_parameter_version)){if($null -ne $t.values.($spec.Name)){$g.filter_parameters.($spec.Name)=[double]$t.values.($spec.Name)/[double]$spec.DisplayScale}}
 }
 }
 }
 if($d.touch -and !$d.touchPassthrough -and $null -ne $d.touchRegions){
  $config.touch.enabled=$true
  if(!$d.touchPassthrough){$config.touch.mode='custom'}
  $regions=@()
  foreach($region in $d.touchRegions){
   $expandedActions=@();foreach($a in $region.actions){
    if($a.mode -eq 'directional'){
     foreach($dir in 'up','right','down','left'){if($a.directions.$dir){$copy=$a|ConvertTo-Json -Depth 20|ConvertFrom-Json;$copy.mode="swipe_$dir";$copy|Add-Member target $a.directions.$dir -Force;$expandedActions+=,$copy}}
    }else{$expandedActions+=,$a}
   }
   $actions=@();foreach($action in $expandedActions){
    $t=Target ([string]$action.target) $config.output_persona
    $gain=if($action.mode -eq 'flick'){[double]$d.counts360}else{[double]$action.gain}
    if($action.mode -eq 'flick' -and $gain -le 0){throw 'FlickStick 需要先填写 360° count'}
    $actions+=,[pscustomobject]@{mode=$action.mode;target_type=$t.target_type;target=$t.target;gain=$gain;radius=$action.radius;minimumSpeed=$action.minimumSpeed;swipeDistance=$action.swipeDistance;geometry=$action.geometry;shape=$action.shape;originZone=$action.originZone;originShape=$action.originShape;speedPercent=$action.speedPercent;flickTuning=$action.flickTuning;centerSize=$action.centerSize;flickMode=$action.flickMode;outside=$action.outside;mouseMode=$action.mouseMode;mouseSpan=$action.mouseSpan;mouseAmount=$action.mouseAmount;counts360=$d.counts360}
   }
   $regions+=,[pscustomobject]@{rect=$region.rect;actions=$actions}
  }
  $config.touch|Add-Member regions $regions -Force
  $config.touch|Add-Member allowOverlap ([bool]$d.touchAllowOverlap) -Force
 }
 # Control-owned response is lowered uniformly for every mapping using it.
 foreach($entry in $d.controlResponses.PSObject.Properties){
  $name=SourceName $entry.Name;$shape=$entry.Value
  foreach($m in $config.mappings){if($m.input -eq $name -or $m.input -eq ($name+'_x') -or $m.input -eq ($name+'_y')){
   $m.advanced|Add-Member -NotePropertyName control_response -NotePropertyValue $shape -Force
  }}
 }
 $profile=ConvertTo-MapperUiProfile $config $device.Driver @($device.Fields)
 # App compiler already supports either axis pair; the legacy UI compiler fixes right.
 if($d.gyroEnabled -and !$d.gyro.postureMode -and $d.routes.($d.gyro.module) -eq 'pad:left-stick'){
 $x=Get-MapperUiAxisTarget $config.output_persona 'left_stick_x';$y=Get-MapperUiAxisTarget $config.output_persona 'left_stick_y'
 foreach($b in $profile.basic_controls.bindings){if($b.gyro){$b.target=$x;$b.gyro.joystick_y_target=$y}}
 foreach($m in $profile.basic_controls.quaternion_motions){$m.joystick_x_target=$x;$m.joystick_y_target=$y}
 # Preserve touch-owned pairs while redirecting only the gyro destination.
 $profile.basic_controls.axis_compositions=@($profile.basic_controls.axis_compositions | Where-Object {
  $usage=$_.x.hid.usage
  @($profile.basic_controls.bindings | Where-Object {$_.touch_action.mode -eq 'stick_x' -and $_.target.hid.usage -eq $usage}).Count
 })
 if(@($profile.basic_controls.bindings|Where-Object {!$_.gyro -and $_.target.kind -eq 'hid_axis' -and $_.target.hid.usage -in @($x.hid.usage,$y.hid.usage)}).Count -and !@($profile.basic_controls.axis_compositions|Where-Object {$_.x.hid.usage -eq $x.hid.usage}).Count){$profile.basic_controls.axis_compositions+=@(@{strategy='vector_sum_radial_clamp';x=$x;y=$y})}
 }
 if($d.gyroEnabled -and $d.gyroClutch -and $d.gyroClutch.mode -ne 'none'){
 $c=$d.gyroClutch
 if($c.mode -notin 'hold_off','hold_on','toggle'){throw 'GYRO_CLUTCH_MODE_INVALID'}
 $fields=@(Get-MapperUiSourceFields $device.Driver @($device.Fields) | Where-Object {$_.semantic -ceq $c.input -and $_.source_kind -in 'button','axis'})
 if($fields.Count -ne 1){throw 'GYRO_CLUTCH_INPUT_UNAVAILABLE'}
 $f=$fields[0]
 if($c.direction -notin -1,1 -or ([double]::IsNaN([double]$c.press) -or [double]::IsInfinity([double]$c.press)) -or ([double]::IsNaN([double]$c.release) -or [double]::IsInfinity([double]$c.release)) -or $c.release -lt 0 -or $c.press -gt 1 -or $c.release -ge $c.press){throw 'GYRO_CLUTCH_THRESHOLDS_INVALID'}
 $profile.basic_controls.gyro_clutch=@{mode=$c.mode;source=@{kind=$f.source_kind;hid=@{usage_page=$f.usage_page;usage=$f.usage;report_id=$f.report_id;occurrence=$f.occurrence;collection_path=$f.collection_path}};unipolar=[bool]$c.unipolar;direction=[int]$c.direction;press=[double]$c.press;release=[double]$c.release}
 }
 return @{profile=$profile;logical=$config}
}
