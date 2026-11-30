$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../tools/mapper-ui-session.ps1')
# Capability fixtures only; no device opening, hiding or output.
function Get-MapperUiSessionCapabilities($row,$persona){return [pscustomobject]@{FeedbackSupported=$false;HidHideCandidate=$true}}
$p=[pscustomobject]@{basic_controls=@{bindings=@(@{enabled=$true;target=@{kind='mouse_motion'}})}}
$plan=New-MapperUiSessionPlan $p 'fixture.json' 'fixture-device' 'fixture-driver' '' $true $true 'bridge.dll' ''
if(!$plan.Desktop -or $plan.Virtual -or $plan.Feedback -or $plan.Arguments -contains '--feedback-selected'){throw 'Desktop feedback preference incorrectly blocks/enables feedback'}
$p|Add-Member virtual_outputs @(@{slot=0;profile_id='xbox-one-original'})
$rejected=$false
try{New-MapperUiSessionPlan $p 'fixture.json' 'fixture-device' 'fixture-driver' 'xbox-one-original' $true $true 'bridge.dll' ''|Out-Null}catch{$rejected=$_.Exception.Message -like 'Feedback requires*'}
if(!$rejected){throw 'Unsupported virtual feedback must remain rejected'}
'Desktop feedback preference and virtual capability guard passed'
