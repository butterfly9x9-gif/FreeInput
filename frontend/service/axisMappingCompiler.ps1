# Scalar mapping intent, independent of physical names and layout roles.
function Set-MapperAxisMapping($mapping,$axis) {
 if($axis.domain -notin 'signed','unipolar' -or $axis.direction -notin -1,1 -or $axis.component -notin 'x','y'){throw 'Invalid axis mapping mode'}
 foreach($key in 'threshold','release','speed'){if($null -eq $axis.$key -or ([double]::IsNaN([double]$axis.$key) -or [double]::IsInfinity([double]$axis.$key))){throw 'Invalid axis mapping number'}}
 if($axis.threshold -le 0 -or $axis.threshold -gt 100 -or $axis.release -le 0 -or $axis.release -gt $axis.threshold -or $axis.speed -le 0 -or $axis.speed -gt 100000){throw 'Invalid axis mapping range'}
 if($axis.deadzone){foreach($key in 'inner','outer'){if($null -eq $axis.deadzone.$key -or [double]::IsNaN([double]$axis.deadzone.$key) -or [double]::IsInfinity([double]$axis.deadzone.$key) -or $axis.deadzone.$key -lt 0){throw 'Invalid axis deadzone'}};if(($axis.deadzone.inner+$axis.deadzone.outer) -ge 100){throw 'Axis deadzones must leave usable travel'}}
 if($axis.range){
  $lo=if($axis.domain -eq 'unipolar'){0}else{-100}
  foreach($key in 'start','end'){if($null -eq $axis.range.$key -or [double]::IsNaN([double]$axis.range.$key) -or [double]::IsInfinity([double]$axis.range.$key) -or $axis.range.$key -lt $lo -or $axis.range.$key -gt 100){throw 'Invalid axis interval'}}
  if($axis.range.start -eq $axis.range.end){throw 'Axis interval must have a nonzero span'}
 }
 if($axis.whole -and ($axis.domain -ne 'signed' -or !($mapping.target_type -eq 'mouse_motion' -or ($mapping.target_type -eq 'gamepad' -and $mapping.target -match '^(left|right)_stick(_[xy])?$')))){throw 'Whole bipolar axis requires a stick or mouse target'}
 $mapping|Add-Member axis_direction ([int]$axis.direction)
 $mapping|Add-Member threshold ([double]$axis.threshold/100)
 if($axis.range -and $mapping.target_type -eq 'gamepad' -and $mapping.target -in 'left_trigger','right_trigger'){$axis=$axis|ConvertTo-Json -Depth 12|ConvertFrom-Json;$axis.direction=1}
 $mapping.advanced|Add-Member axis $axis
 if($mapping.target_type -eq 'gamepad' -and $mapping.target -in 'left_stick','right_stick'){$mapping.target += '_'+$axis.component}
 if($mapping.target_type -eq 'mouse_motion'){$mapping.target=[string]$axis.component;$mapping|Add-Member speed ([double]$axis.speed)}
}
