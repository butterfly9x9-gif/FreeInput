param([string]$App='build/v03-input-fix/windows/Release/mapper_pc_app.exe')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$d=[pscustomobject]@{name='Outer ring contract';output='DualSense Edge';counts360=3600;buttons=[pscustomobject]@{};exclusive=[pscustomobject]@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;routes=@{touch=@{}};stickDirections=@{LS=@{enabled=$true;threshold=20;outer=80;sectors=@(@{id=0;center=0;width=90;target='key:W'})}};stickRings=@{LS=@{enabled=$true;inner=80;outer=100;sectors=@()}}}
$d=$d|ConvertTo-Json -Depth 40|ConvertFrom-Json
foreach($target in 'key:Shift','mouse:left','pad:south','pad:up','pad:left-stick','pad:right-stick','pad:lt','pad:rt','mouse:flick','mouse:snap'){
 $d.stickRings.LS.sectors=@(@{id=0;center=90;width=360;target=$target})
 $r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 $bindings=@($r.profile.basic_controls.bindings)
 if($bindings[0].stick_processing.region[1] -ne .8){throw 'Inner digital upper bound lost'}
 $rings=@($bindings|Where-Object {$_.stick_processing.region[0] -eq .8})
 if(!$rings.Count){throw "Ring gate lost: $target"}
 foreach($b in $rings){if($b.priority -ne 10 -and !$b.axis_digital){throw 'Outer analog priority lost'}}
 $path=Join-Path $env:TEMP ('ring-contract-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$r.profile|ConvertTo-Json -Depth 70|Set-Content $path -Encoding UTF8;& $App --check-profile $path|Out-Null;if($LASTEXITCODE){throw "Production parser failed: $target"}}finally{Remove-Item -LiteralPath $path}
 Write-Output "PASS ring target $target"
}
$d.stickRings.LS.sectors=@(@{id=0;center=270;width=180;target='key:Shift'},@{id=1;center=90;width=180;target='key:E'})
$r=Compile $d ([pscustomobject]@{Driver='ps4-hid';Fields=@()})
if(@($r.profile.basic_controls.bindings).Count -ne 3){throw 'Multiple ring sectors lost'}
Write-Output 'PASS nonoverlapping independent ring sectors and preserved inner mappings'

$d.stickRings.LS.sectors=@(@{id=0;center=0;width=360;target='key:Shift'},@{id=1;center=90;width=90;target='key:E'})
$rejected=$false;try{$null=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})}catch{if($_.Exception.Message -like '*must not overlap*'){$rejected=$true}else{throw}}
if(!$rejected){throw 'Overlapping outer sectors accepted'}
$d.stickRings.LS.sectors=@(@{id=0;center=0;width=360;target='key:Shift'})
$d.buttons=[pscustomobject]@{LS=@([pscustomobject]@{id='inner-stick';type='press';ms=0;target='pad:left-stick';stickOutput=@{inner=8;outer=98;points=@(@{x=0;y=0},@{x=1;y=1})}})}
$r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
$axes=@($r.profile.basic_controls.bindings|Where-Object {$_.target.kind -eq 'hid_axis' -and !$_.stick_processing.region})
if(!$axes.Count -or @($axes|Where-Object {[Math]::Abs($_.stick_processing.outer-.2) -gt .000001}).Count){throw 'Outer ring start not linked to stick saturation'}
Write-Output 'PASS overlap rejection and analog full-travel linkage'
