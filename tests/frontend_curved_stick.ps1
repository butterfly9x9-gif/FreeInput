param([string]$App='build/v03/windows/Release/mapper_pc_app.exe')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
$t=$null;$e=$null;$ast=[Management.Automation.Language.Parser]::ParseFile("$PSScriptRoot/../frontend/service/profileCompiler.ps1",[ref]$t,[ref]$e)
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
if($e.Count){throw $e[0]}
foreach($target in 'pad:left-stick','mouse:move'){
 $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
 $d.gyroEnabled=$false
 $d.buttons=[pscustomobject]@{LS=@([pscustomobject]@{id='curved';type='press';target=$target;ms=200;stickOutput=@{inner=10;outer=95;points=@(@{x=0;y=.1;bend=50},@{x=.4;y=.7;bend=-50;smooth=$true},@{x=1;y=.9})}})}
 $r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 $bindings=@($r.profile.basic_controls.bindings|Where-Object {$_.stick_processing})
 if($bindings.Count -ne 2){throw 'Missing paired stick bindings'}
 foreach($b in $bindings){if($b.stick_processing.curve[0].bend -ne 50 -or $b.stick_processing.curve[1].bend -ne -50){throw 'Lost stick bend'}}
 foreach($b in $bindings){if(!$b.stick_processing.curve[1].smooth){throw 'Lost smooth stick junction'}}
 $path=Join-Path $env:TEMP ('curved-stick-'+[guid]::NewGuid().ToString('N')+'.json')
 try{
  $r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8
  & $App --check-profile $path | Out-Null
  if($LASTEXITCODE){throw 'Native curved stick rejected'}
  $bindings[0].stick_processing.curve[0].bend=101
  $r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $path -Encoding UTF8
  $ErrorActionPreference='Continue'
  & $App --check-profile $path 2>$null | Out-Null
  $code=$LASTEXITCODE;$ErrorActionPreference='Stop'
  if(!$code){throw 'Invalid bend accepted'}
 }finally{Remove-Item -LiteralPath $path}
 "PASS curved stick and invalid range: $target"
}
