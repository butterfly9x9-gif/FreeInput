param([Parameter(Mandatory)][string]$App,[Parameter(Mandatory)][string]$Bridge,[string]$Cases='')
$ErrorActionPreference='Stop'
if(!$Cases){$Cases=Join-Path $PSScriptRoot '../build/output-conversion-tests/cases.json'}
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$entries=Get-Content -LiteralPath $Cases -Raw -Encoding UTF8|ConvertFrom-Json
$resultDirectory=Join-Path (Split-Path ([IO.Path]::GetFullPath($Cases))) 'compiled'
New-Item -ItemType Directory -Force -Path $resultDirectory | Out-Null
foreach($case in $entries){
 $before=$case.draft|ConvertTo-Json -Depth 70
 $r=Compile $case.draft ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 if(($case.draft|ConvertTo-Json -Depth 70) -cne $before){throw 'Compiler mutated submitted draft'}
 if($null -ne $case.start){
  $triggers=@($r.profile.basic_controls.bindings|Where-Object {$_.trigger_processing})
  if($triggers.Count -ne 2){throw "Missing trigger processing: $($case.name)"}
  foreach($t in $triggers){if([Math]::Abs($t.trigger_processing.start-$case.start/100) -gt .00001){throw "Wrong compiled threshold: $($case.name)"}}
 }
 $file=Join-Path $resultDirectory ($case.name+'.json')
 $r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $file -Encoding UTF8
 & $App --check-profile $file | Out-Null
 if($LASTEXITCODE){throw "Invalid compiled profile: $($case.name)"}
 $persona=switch($case.draft.output){'Switch Pro'{'switch-pro'} 'Switch 2'{'switch2-pro-controller-composite'} 'Xbox 360'{'xbox-360-wired'} 'DualSense Edge'{'dualsense-edge'} 'DualShock 4'{'dualshock-4-v2'} 'Xbox One'{'xbox-one-original'}}
 $result=& $App --check-hidmaestro203-targets $file $persona $Bridge
 if($LASTEXITCODE){throw ($result -join "`n")}
 "PASS $($case.name) compile + native validation + real output descriptor"
}
