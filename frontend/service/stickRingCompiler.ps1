# UI annular sectors to existing typed Basic bindings. Core owns all gate evaluation.
function Add-MapperStickRingMappings($config,$draft) {
 foreach($entry in $draft.stickRings.PSObject.Properties){
  $ring=$entry.Value;if(!$ring.enabled){continue}
  if((SourceName $entry.Name) -notmatch '^(left|right|layout_[0-9]+)_stick$' -or $ring.inner -lt 0 -or $ring.inner -ge $ring.outer -or $ring.outer -gt 100 -or $ring.sectors.Count -gt 16){throw 'Invalid outer stick region'}
  for($i=0;$i -lt $ring.sectors.Count;$i++){for($j=$i+1;$j -lt $ring.sectors.Count;$j++){
   $a=$ring.sectors[$i];$b=$ring.sectors[$j];$distance=[Math]::Abs(((([double]$a.center-[double]$b.center)%360+540)%360)-180)
   if($distance -lt ([double]$a.width+[double]$b.width)/2-0.0000001){throw 'Outer stick sectors must not overlap'}
  }}
  foreach($sector in $ring.sectors){
   if(!$sector.target){continue}
   if($sector.width -le 0 -or $sector.width -gt 360){throw 'Invalid outer stick sector'}
   $target=Target ([string]$sector.target) $config.output_persona
   $analog=$target.target_type -eq 'gamepad' -and $target.target -in 'left_stick','right_stick','left_trigger','right_trigger'
   $flick=$sector.target -in 'mouse:flick','mouse:snap'
   if($target.target_type -eq 'mouse_motion' -and !$flick){throw 'Outer region supports buttons, axes and Flick'}
   $advanced=@{region=@(([double]$ring.inner/100),([double]$ring.outer/100),[double]$sector.center,([double]$sector.width/2));region_priority=10}
   $input=SourceName $entry.Name
   $m=[pscustomobject]@{id=('ring-'+$entry.Name+'-'+$sector.id);input=$input;target_type=$target.target_type;target=$target.target;advanced=$advanced}
   if($analog -or $flick){
    $advanced.stick=@{mode=$(if($flick){'flick'}else{'normal'});deadzone='radial';inner=0;outer=0;curve=@(@{x=0;y=0},@{x=1;y=1});engage=.9;release=.5}
    if($flick){$advanced.stick.tuning=ConvertTo-MapperFlickTuning $ring.flickTuning;if($sector.target -eq 'mouse:snap'){$advanced.stick.tuning.snap_only=$true}}
    if($target.target -in 'left_trigger','right_trigger'){$m.input=$input+'_x';$advanced.region_magnitude=$true}
   }else{
    $m.input=$input+'_x';$m|Add-Member axis_direction 1;$m|Add-Member threshold .0001
    $advanced.sector=@([double]$sector.center,([double]$sector.width/2))
   }
   $config.mappings+=,$m
  }
 }
}
