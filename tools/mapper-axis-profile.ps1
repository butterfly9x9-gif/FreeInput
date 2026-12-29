# Lower explicit axis intent into existing portable Core processing primitives.
function Set-MapperScalarAxisProfile($binding,$axis,$control=$null,$sources=@()) {
 if($binding.source.kind -ne 'axis'){throw 'Axis mapping requires an actual HID axis'}
 if($axis.domain -notin 'signed','unipolar' -or $axis.direction -notin -1,1){throw 'Invalid scalar axis settings'}
 $binding.Remove('stick_processing');$binding.Remove('trigger_processing')
 $sources=@($sources|Where-Object {$null -ne $_})
 if($control -or $sources.Count){
  if(!$control){$control=@{inner=[double]$axis.deadzone.inner;outer=(100-[double]$axis.deadzone.outer);points=@(@{x=0;y=0},@{x=1;y=1})}}
  $binding.scalar_control=@{unipolar=($axis.domain -eq 'unipolar');inner=([double]$control.inner/100);outer=(1-[double]$control.outer/100);curve=@(@{x=0;y=0},@{x=1;y=1});sources=$sources}
 }
 if($axis.curve -and !$binding.axis_digital){$binding.output_curve=@($axis.curve)}
 if($axis.range -and !$axis.whole){
  $binding.axis_range=@{unipolar=($axis.domain -eq 'unipolar');start=([double]$axis.range.start/100);end=([double]$axis.range.end/100);inner=([double]$axis.deadzone.inner/100);outer=([double]$axis.deadzone.outer/100)}
  if($binding.scalar_control){$binding.axis_range.inner=0;$binding.axis_range.outer=0}
  $binding.processing=@{domain='signed';operations=@()}
  if($axis.direction -eq -1){$binding.processing.operations=@(@{op='invert'})}
  if($binding.axis_digital){$binding.axis_digital=@{domain='signed';direction=1;threshold=.5};$binding.processing=$null}
  # Direction is applied by processing, not a second time by the mouse consumer.
  if($binding.axis_motion){$binding.axis_motion.sign=1}
  return
 }
 if($binding.axis_digital){
  $binding.axis_digital=@{domain=[string]$axis.domain;direction=$(if($axis.domain -eq 'unipolar'){1}else{[int]$axis.direction});threshold=([double]$axis.threshold/100);release_threshold=([double]$axis.release/100)}
  $binding.processing=$null
  if($axis.domain -eq 'unipolar' -and $axis.direction -eq -1){$binding.processing=@{domain='unipolar';operations=@(@{op='invert'})}}
 }else{
  # Signed processing can represent both + and - unipolar contributions, enabling R-L composition.
  $ops=@();if($axis.domain -eq 'unipolar' -and !$binding.scalar_control){$ops+=@(@{op='offset';amount=1.0},@{op='scale';factor=.5})}
  if($axis.direction -eq -1){$ops+=@{op='invert'}}
  $binding.processing=@{domain='signed';operations=$ops}
 }
}
