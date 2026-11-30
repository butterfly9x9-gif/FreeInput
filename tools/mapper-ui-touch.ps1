# Pure authoring expansion; no input polling, OS APIs or gesture evaluation.
function Expand-MapperTouchRegions($regions,[bool]$allowOverlap=$false) {
 if(!$allowOverlap){for($i=0;$i -lt @($regions).Count;$i++){for($j=0;$j -lt $i;$j++){
  $a=@($regions[$i].rect);$b=@($regions[$j].rect)
  if($a.Count -eq 4 -and $b.Count -eq 4 -and [Math]::Min($a[0]+$a[2],$b[0]+$b[2])-[Math]::Max($a[0],$b[0]) -gt 0.000000001 -and [Math]::Min($a[1]+$a[3],$b[1]+$b[3])-[Math]::Max($a[1],$b[1]) -gt 0.000000001){throw 'Touch regions overlap; enable overlapping regions or adjust bounds'}
 }}}
 if(@($regions).Count -gt 32){throw 'Maximum 32 touch regions'}
 foreach($region in $regions){
  $rect=@($region.rect);if($rect.Count -ne 4){throw 'Touch region needs x/y/width/height'}
  $x=[double]$rect[0];$y=[double]$rect[1];$w=[double]$rect[2];$h=[double]$rect[3]
  if(([double]::IsNaN($x+$y+$w+$h) -or [double]::IsInfinity($x+$y+$w+$h)) -or $x -lt 0 -or $y -lt 0 -or $w -le 0 -or $h -le 0 -or $x+$w -gt 1.000000001 -or $y+$h -gt 1.000000001){throw 'Touch rectangle outside surface'}
  if(@($region.actions).Count -gt 32){throw 'Maximum 32 actions per touch region'}
  foreach($action in $region.actions){
   $mode=[string]$action.mode
   if($mode -notin 'contact','click','mouse','stick','flick','swipe_up','swipe_right','swipe_down','swipe_left'){throw 'Unknown touch action'}
   $parts=if($mode -in 'mouse','stick'){@('x','y')}else{@('')}
   foreach($part in $parts){
    $target=[string]$action.target;$type=[string]$action.target_type
    if($mode -eq 'stick'){if($type -ne 'gamepad' -or $target -notin 'left_stick','right_stick'){throw 'Touch stick needs virtual left/right stick'};$target+="_$part"}
    if($mode -in 'mouse','flick'){if($type -ne 'mouse_motion'){throw 'Touch motion needs mouse output'};$target=if($part){$part}else{'x'}}
    $settings=@{rect=$rect;mode=$(if($part){"${mode}_$part"}else{$mode});gain=[double]$action.gain;radius=[double]$action.radius;minimum_speed=[double]$action.minimumSpeed;swipe_distance=[double]$action.swipeDistance}
    $settings.outside=if($mode -eq 'stick' -and $action.outside -eq 'continue'){'hold'}elseif($action.outside){[string]$action.outside}elseif($mode -eq 'stick'){'hold'}elseif($mode -eq 'flick'){'stop'}else{'continue'}
    if($mode -eq 'mouse' -and $action.mouseMode){
     $span=if($action.mouseSpan -eq 'vertical'){$h}else{$w}
     $amount=[double]$action.mouseAmount
     if($action.mouseMode -eq 'turns'){$amount=$amount*[double]$action.counts360/100}elseif($action.mouseMode -ne 'counts'){throw 'Invalid mouse distance mode'}
     if($amount -le 0 -or [double]::IsNaN($amount) -or [double]::IsInfinity($amount)){throw 'Mouse distance requires positive counts or calibrated 360 count'}
     $settings.gain=$amount/$span
    }
    $settings.shape='circle'
    if($mode -in 'stick','flick'){
     $settings.origin_zone=if($null -ne $action.originZone){[double]$action.originZone/100}else{.4}
     $settings.origin_circle=$action.originShape -eq 'circle'
     $settings.origin_any=$action.originShape -eq 'any'
    }
    if($mode -eq 'flick'){
     $settings.flick_tuning=ConvertTo-MapperFlickTuning $action.flickTuning
     $settings.flick_tuning.snap_only=$false
     if($null -ne $action.speedPercent){
      $percent=[double]$action.speedPercent
      if([double]::IsNaN($percent)-or[double]::IsInfinity($percent)-or $percent -lt 0 -or $percent -gt 100){throw 'Invalid touch flick speed percentage'}
      $settings.minimum_speed=10*[Math]::Pow($percent/100,2)
     }
    }
    $settings.surface_aspect=2
    $settings.geometry=if($action.geometry){[string]$action.geometry}else{'floating_radius'}
    $settings.center_size=if($null -ne $action.centerSize){[double]$action.centerSize}else{0}
    $settings.flick_mode=if($action.flickMode){[string]$action.flickMode}elseif($settings.minimum_speed -gt 0){'speed'}else{'stick'}
    [pscustomobject]@{input='touch_any';target_type=$type;target=$target;touch_action=$settings}
   }
  }
 }
}
