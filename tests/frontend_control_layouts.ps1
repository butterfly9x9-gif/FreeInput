param([Parameter(Mandatory)][string]$App,[Parameter(Mandatory)][string]$DescriptorTool)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root/tools/mapper-ui-profile.ps1"
. "$root/tools/mapper-ui-device-state.ps1"
. "$root/frontend/service/profileCompiler.ps1"
$fields=@(& $DescriptorTool --descriptors | ForEach-Object {ConvertFrom-MapperUiFieldRow $_}|Where-Object device_id -eq '0')
if(!$fields.Count){throw 'Missing generic receiver descriptor'}
$device=[pscustomobject]@{Driver='flydigi-hid';Fields=$fields}
$pair='Pair:axis_2:axis_1' # deliberately reversed, not a baked-in XY convention
$draft=[pscustomobject]@{name='custom layout';output='DualShock 4';counts360=5000;buttons=[pscustomobject]@{};exclusive=@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;stick=@{inner=8;outer=98;points=@(@{x=0;y=0;smooth=$true},@{x=1;y=1})};stickDirections=[pscustomobject]@{};stickRings=[pscustomobject]@{}}
$temp=Join-Path ([IO.Path]::GetTempPath()) ('layout-profile-'+[guid]::NewGuid().ToString('N')+'.json')
function Verify($d){$r=Compile $d $device;$r.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $temp -Encoding UTF8;& $App --check-profile $temp|Out-Null;if($LASTEXITCODE){throw 'Production parser rejected composite'};return $r}
try{
 $draft.buttons|Add-Member $pair @(@{id='pair';type='press';ms=200;target='pad:right-stick'})
 $r=Verify $draft;$b=@($r.profile.basic_controls.bindings)
 $named=@(Get-MapperUiInputFields 'flydigi-hid' $fields)
 $x=@($named|Where-Object semantic -eq 'axis_2')[0];$y=@($named|Where-Object semantic -eq 'axis_1')[0]
 if($b.Count -ne 2 -or $b[0].source.hid.usage -ne $x.usage -or $b[1].source.hid.usage -ne $y.usage -or $b[0].stick_processing.other_axis.hid.usage -ne $y.usage -or $b[1].stick_processing.other_axis.hid.usage -ne $x.usage){throw 'XY sources or counterpart were redirected'}
 $draft.buttons.$pair[0].target='pad:left-stick-y';$r=Verify $draft
 if($r.profile.basic_controls.bindings.Count -ne 1 -or $r.profile.basic_controls.bindings[0].source.hid.usage -ne $y.usage){throw 'Composite-to-scalar component mismatch'}
 $draft.buttons.$pair[0].target='mouse:flick';$r=Verify $draft
 if(!$r.profile.basic_controls.bindings[0].flick){throw 'Composite flick missing'}
 $draft.buttons=[pscustomobject]@{}
 $draft.stickDirections|Add-Member $pair @{enabled=$true;threshold=30;outer=100;sectors=@(@{id=0;center=0;width=90;target='key:W'})}
 $r=Verify $draft;if(!$r.profile.basic_controls.bindings[0].stick_processing.sector){throw 'Composite sector missing'}
 $draft.stickDirections=[pscustomobject]@{}
 $draft.stickRings|Add-Member $pair @{enabled=$true;inner=80;outer=100;sectors=@(@{id=0;center=0;width=360;target='key:Shift'})}
 $r=Verify $draft;if(!$r.profile.basic_controls.bindings[0].stick_processing.region){throw 'Composite ring missing'}
 $draft.stickRings=[pscustomobject]@{}
 foreach($bad in 'Pair:axis_1:axis_1','Pair:axis_1:missing','Pair:button_1:axis_2'){
  $draft.buttons=[pscustomobject]@{};$draft.buttons|Add-Member $bad @(@{id='bad';type='press';ms=200;target='pad:left-stick'})
  $rejected=$false;try{Compile $draft $device|Out-Null}catch{$rejected=$true};if(!$rejected){throw "Invalid composite accepted $bad"}
 }
 $device=[pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()}
 $draft.buttons=[pscustomobject]@{};$draft.buttons|Add-Member 'Pair:LSY:RSX' @(@{id='raw-pair';type='press';ms=200;target='pad:right-stick'})
 $r=Verify $draft
 $rawFields=@(Get-MapperUiSourceFields $device.Driver @())
 $expectedX=@($rawFields|Where-Object semantic -eq 'left_stick_y')[0].usage
 $expectedY=@($rawFields|Where-Object semantic -eq 'right_stick_x')[0].usage
 if($r.profile.basic_controls.bindings[0].source.hid.usage -ne $expectedX -or $r.profile.basic_controls.bindings[0].stick_processing.other_axis.hid.usage -ne $expectedY){throw 'Ungrouped known controller axes did not compile independently'}
 'PASS custom layout -> production Profile: reordered XY identity, paired processing, single-axis destination, Flick, direction, outer ring; invalid members rejected'
}finally{Remove-Item -LiteralPath $temp -ErrorAction SilentlyContinue}
