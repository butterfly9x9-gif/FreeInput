param([Parameter(Mandatory)][string]$App)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$checks=0
foreach($mode in 'held','unordered','ordered'){foreach($match in 'any','all'){
 $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
 $d.gyroEnabled=$false;$d.buttons=[pscustomobject]@{Cross=@([pscustomobject]@{id='new-chord';type='chord';ms=175;target='key:Q';chord='L1 + R1';chordMode=$mode;chordMatch=$match})}
 $result=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 $bindings=@($result.profile.basic_controls.bindings|Where-Object {$_.button_behavior.action -eq 'chord'})
 if($bindings.Count -ne 1){throw 'Missing chord binding'}
 $c=$bindings[0].button_behavior
 $window=if($mode -eq 'held'){0}else{175000000}
 if($c.chord_mode -ne $mode -or $c.chord_match -ne $match -or $c.chord_window_ns -ne $window -or @($c.chord).Count -ne 2){throw 'Chord contract lost'}
 $path=Join-Path $env:TEMP ('chord-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$result.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $path -Encoding UTF8
 & $App --check-profile $path | Out-Null
 if($LASTEXITCODE){throw 'Native chord profile rejected'};$checks++
 }finally{Remove-Item -LiteralPath $path}
}}
$d.buttons.Cross[0].chord=''
$empty=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
if(@($empty.profile.basic_controls.bindings|Where-Object {$_.button_behavior.action -eq 'chord'}).Count){throw 'Incomplete chord should not output'}
$d.buttons.Cross[0].chord='L1'
$d.buttons.Cross[0].PSObject.Properties.Remove('chordMode');$d.buttons.Cross[0].PSObject.Properties.Remove('chordMatch')
$legacy=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
$c=@($legacy.profile.basic_controls.bindings|Where-Object {$_.button_behavior.action -eq 'chord'})[0].button_behavior
if($c.chord_mode -or $c.chord_ns -ne 80000000){throw 'Legacy chord changed'}
Write-Output "PASS $checks new chord contracts, unfinished draft, and legacy timing"
