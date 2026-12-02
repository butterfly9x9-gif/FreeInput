param([Parameter(Mandatory)][string]$App)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
foreach($target in 'mouse:wheel-up','mouse:wheel-down') {foreach($source in 'L3','R3','Cross'){foreach($behavior in 'press','hold','double'){
 $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
 $d.gyroEnabled=$false;$d.buttons=[pscustomobject]@{}
 $b=[pscustomobject]@{id='wheel-test';type=$behavior;ms=200;target=$target;wheelSteps=2}
 $d.buttons|Add-Member $source @($b)
 $result=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 $bindings=@($result.profile.basic_controls.bindings|Where-Object {$_.target.kind -eq 'mouse_wheel'})
 $expected=if($target -eq 'mouse:wheel-up'){2}else{-2}
 if($bindings.Count -ne 1 -or $bindings[0].target.steps -ne $expected){throw "Wheel count lost: $source $behavior $target"}
 $path=Join-Path $env:TEMP ('wheel-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $path -Encoding UTF8
 & $App --check-profile $path | Out-Null
 if($LASTEXITCODE){throw 'Wheel production profile rejected'}
 }finally{Remove-Item -LiteralPath $path}
}}}
Write-Output 'PASS wheel compilation: both directions, L3/R3/face key, press/hold/double, two notches, native profile validation'
