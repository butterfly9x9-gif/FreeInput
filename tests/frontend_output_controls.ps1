param([string]$App='build/v03/windows/Release/mapper_pc_app.exe')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
. "$root/tools/mapper-ui-profile.ps1"
$tokens=$null;$errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile("$root/frontend/service/profileCompiler.ps1",[ref]$tokens,[ref]$errors)
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
if($errors.Count){throw $errors[0]}
$draft=[pscustomobject]@{name='Output controls contract';output='DualSense Edge';counts360=1000;buttons=[pscustomobject]@{};exclusive=[pscustomobject]@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false}
$device=[pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()}
foreach($pair in @(@('Cross','pad:ls'),@('Circle','pad:rs'),@('BackL','pad:back-left'),@('BackR','pad:back-right'),@('Up','pad:right'),@('Right','key:A'),@('Down','mouse:left'),@('Left','pad:south'),@('Triangle','pad:up'),@('L1','pad:down'),@('R1','pad:left'))){
 $draft.buttons|Add-Member $pair[0] @([pscustomobject]@{id=$pair[0];target=$pair[1];type='press';ms=200})
}
$r=Compile $draft $device
$bindings=@($r.profile.basic_controls.bindings)
if($bindings.Count -ne 11){throw "Expected 11 bindings, got $($bindings.Count)"}
foreach($usage in 11,12){if(!@($bindings|Where-Object {$_.target.hid.usage_page -eq 9 -and $_.target.hid.usage -eq $usage}).Count){throw "Missing stick click $usage"}}
foreach($occurrence in 3,4){if(!@($bindings|Where-Object {$_.target.hid.usage_page -eq 65280 -and $_.target.hid.usage -eq 33 -and $_.target.hid.occurrence -eq $occurrence}).Count){throw "Missing vendor field $occurrence"}}
foreach($direction in 'Up','Right','Down','Left'){if((SourceName $direction) -ne ('dpad_'+$direction.ToLowerInvariant())){throw 'Source direction lost'}}
foreach($mask in 1,2,4,8){
 if(!@($bindings|Where-Object {$_.source.kind -eq 'hat' -and $_.source.hat_mask -eq $mask}).Count){throw "Missing source mask $mask"}
 if(!@($bindings|Where-Object {$_.target.kind -eq 'hid_hat' -and $_.target.hat_mask -eq $mask}).Count){throw "Missing target mask $mask"}
}
'PASS frontend adapter formal profile controls contract'


$temp=Join-Path ([IO.Path]::GetTempPath()) ('mapper-output-controls-'+[guid]::NewGuid().ToString('N')+'.json')
try {
 $r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $temp -Encoding UTF8
 & $(if([IO.Path]::IsPathRooted($App)){$App}else{Join-Path $root $App}) --check-profile $temp
 if($LASTEXITCODE -ne 0){throw 'Production App rejected frontend output controls profile'}
 'PASS production App --check-profile'
} finally {Remove-Item -LiteralPath $temp -ErrorAction SilentlyContinue}

# Compile each direction as a chord member through the actual frontend adapter.
foreach($entry in @(@('Up',1),@('Right',2),@('Down',4),@('Left',8))){
 $chordDraft=$draft|ConvertTo-Json -Depth 70|ConvertFrom-Json
 $chordDraft.buttons=[pscustomobject]@{Cross=@([pscustomobject]@{id='chord';target='pad:ls';type='chord';chord=$entry[0];ms=200})}
 $chordResult=Compile $chordDraft $device
 $member=@($chordResult.profile.basic_controls.bindings[0].button_behavior.chord)[0]
 if($member.kind -ne 'hat' -or $member.hat_mask -ne $entry[1] -or $member.hid.usage_page -ne 1 -or $member.hid.usage -ne 57){throw 'Chord direction identity lost'}
 $temp=Join-Path ([IO.Path]::GetTempPath()) ('mapper-chord-controls-'+[guid]::NewGuid().ToString('N')+'.json')
 try {
  $chordResult.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $temp -Encoding UTF8
  & $(if([IO.Path]::IsPathRooted($App)){$App}else{Join-Path $root $App}) --check-profile $temp
  if($LASTEXITCODE -ne 0){throw 'Production App rejected directional chord profile'}
 } finally {Remove-Item -LiteralPath $temp -ErrorAction SilentlyContinue}
}
'PASS all four frontend chord members and production App checks'
