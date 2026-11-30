# Translate editor choices only. Orientation and trigger state belong to Core.
function Set-MapperPostureConfiguration($configuration,$draft){
 $g=$configuration.gyro;$p=$draft.posture
 $g.mode='posture';$g.mouse=$false;$g.joystick=$false;$g.virtual_imu=$false
 if(!$p){throw '姿态配置缺失'}
 $angle=[double]$p.threshold;$margin=[double]$p.hysteresis
 if([double]::IsNaN($angle) -or [double]::IsInfinity($angle) -or $angle -lt 5 -or $angle -gt 85 -or [double]::IsNaN($margin) -or [double]::IsInfinity($margin) -or $margin -lt 1 -or $margin -gt 90){throw '姿态触发角度或回位范围无效'}
 $window=2.0;if($null -ne $p.windowSeconds){$window=[double]$p.windowSeconds}
 if([double]::IsNaN($window) -or [double]::IsInfinity($window) -or $window -lt 1 -or $window -gt 5){throw '姿态检测时间须为1–5秒'}
 $g | Add-Member posture_window_seconds $window -Force
 $entries=@()
 foreach($direction in 'pitch_up','pitch_down','roll_left','roll_right','yaw_left','yaw_right'){
  $b=$p.bindings.$direction
  if(!$b -or $b.enabled -isnot [bool] -or $b.hold -isnot [bool]){throw '姿态方向配置不完整'}
  if(!$b.enabled){continue}
  $t=Target ([string]$b.target) $configuration.output_persona
  if($t.target_type -notin 'keyboard','mouse_button','gamepad'){throw '姿态输出支持键盘、鼠标按键、手柄按键与轴'}
  $value=1
  if($t.target_type -eq 'gamepad' -and $t.target -in 'left_stick','right_stick','left_trigger','right_trigger'){
   $amount=[double]$b.amount
   if([double]::IsNaN($amount) -or [double]::IsInfinity($amount) -or $amount -lt 1 -or $amount -gt 100 -or $b.direction -notin -1,1 -or $b.axis -notin 'x','y'){throw '姿态轴输出幅度或方向无效'}
   $value=[int][math]::Round($amount/100*32767)
   if($t.target -in 'left_stick','right_stick'){
    $t.target=('{0}_{1}' -f $t.target,$b.axis);$value*=[int]$b.direction
    # Editor Y positive means up; canonical HID Y positive means down for every persona.
    if($b.axis -eq 'y'){$value=-$value}
   }
  }
  $entries+=@{direction=$direction;hold=[bool]$b.hold;target_type=$t.target_type;target=$t.target;value=$value}
 }
 $g | Add-Member posture_angle_deg $angle -Force
 $g | Add-Member posture_hysteresis_deg $margin -Force
 $g | Add-Member posture_entries @($entries) -Force
}
