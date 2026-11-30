param([Parameter(Mandatory)][string]$Inspector,[Parameter(Mandatory)][string]$OutputDirectory,[string]$AppExecutable)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../tools/mapper-ui-profile.ps1')
$script:testDirectory=[IO.Path]::GetFullPath($OutputDirectory)
$null=New-Item -ItemType Directory -Force -Path $script:testDirectory
function Get-MapperUiConfigurationDirectory {return $script:testDirectory}
$checks=0
function Assert-Basic($condition,$message){if(!$condition){throw $message};$script:checks++}
function Inspect-Basic($configuration,$name,$driver='ps5-wired-dualsense-edge') {
    $logical=Join-Path $script:testDirectory ($name+'-logical.json')
    Save-MapperUiConfiguration $configuration $logical
    $loaded=Get-Content -LiteralPath $logical -Raw -Encoding UTF8|ConvertFrom-Json
    Assert-Basic (($loaded.mappings|ConvertTo-Json -Depth 40 -Compress) -eq ($configuration.mappings|ConvertTo-Json -Depth 40 -Compress)) 'saved actions changed'
    foreach($module in 'gyro','touch'){
        Assert-Basic (($loaded.$module|ConvertTo-Json -Depth 40 -Compress) -eq ($configuration.$module|ConvertTo-Json -Depth 40 -Compress)) "$module changed during basic save"
    }
    $profile=ConvertTo-MapperUiProfile $loaded $driver
    $path=Join-Path $script:testDirectory ($name+'.json')
    $profile|ConvertTo-Json -Depth 60|Set-Content -LiteralPath $path -Encoding UTF8
    $actual=@{};& $Inspector $path|ForEach-Object {$pair=$_ -split '=';$actual[$pair[0]]=[double]::Parse($pair[1],[Globalization.CultureInfo]::InvariantCulture)}
    Assert-Basic ($LASTEXITCODE -eq 0) "Parser/CompiledPlan rejected $name"
    if($AppExecutable){& $AppExecutable --check-profile $path|Out-Null;Assert-Basic ($LASTEXITCODE -eq 0) "App rejected $name"}
    return $actual
}
foreach($driver in 'ps5-wired-dualsense-edge','ps5-bluetooth-dualsense-edge'){
foreach($action in 'press','release','tap','double','hold','chord'){
foreach($policy in 'independent','exclusive'){
    $c=New-MapperUiConfiguration;$c.output_persona='none'
    $c.mappings=@([pscustomobject]@{id='button';input='cross';target_type='keyboard';target='65';advanced=@{button=@{
        action=$action;arbitration=$policy;hold_ms=351;double_ms=207;chord_ms=61;chord=@(if($action -eq 'chord'){'circle'})}}})
    $a=Inspect-Basic $c "$driver-$action-$policy" $driver
    Assert-Basic ($a['b1.action'] -eq [Array]::IndexOf(@('press','release','tap','double','hold','chord'),$action)) 'action lost'
    Assert-Basic ($a['b1.hold_ns'] -eq 351000000 -and $a['b1.double_ns'] -eq 207000000 -and $a['b1.chord_ns'] -eq 61000000) 'timing units lost'
    Assert-Basic ($a['b1.arbitration'] -eq [int]($policy -eq 'exclusive')) 'arbitration lost'
}}}
foreach($mode in 'radial','axial'){
foreach($target in 'gamepad','mouse_motion','keyboard'){
    $c=New-MapperUiConfiguration
    $c.mappings=@([pscustomobject]@{id='stick';input='right_stick';target_type=$target;target=$(switch($target){'gamepad'{'left_stick'} 'mouse_motion'{'xy'} 'keyboard'{'WASD'}});speed=650;threshold=.6;
        advanced=@{stick=@{mode='normal';deadzone=$mode;inner=.12;outer=.08;engage=.9;release=.5;curve=@(@{x=0;y=0},@{x=.4;y=.2},@{x=1;y=1})}}})
    $a=Inspect-Basic $c "stick-$mode-$target"
    Assert-Basic ($a['bindings'] -eq $(if($target -eq 'keyboard'){4}else{2})) 'whole-stick expansion wrong'
    foreach($id in 1..([int]$a['bindings'])){Assert-Basic ($a["b$id.inner"] -eq .12 -and $a["b$id.outer"] -eq .08 -and $a["b$id.curve1x"] -eq .4 -and $a["b$id.curve1y"] -eq .2) 'paired curve not propagated'}
}}
$c=New-MapperUiConfiguration;$c.output_persona='none';$c.gyro.game_counts_per_360=14400
$c.mappings=@([pscustomobject]@{id='flick';input='right_stick';target_type='mouse_motion';target='xy';advanced=@{stick=@{mode='flick';deadzone='radial';inner=.1;outer=.05;engage=.88;release=.4;curve=@(@{x=0;y=0},@{x=1;y=1})}}})
$a=Inspect-Basic $c 'flick';Assert-Basic ($a.bindings -eq 1 -and [Math]::Abs($a['b1.counts']-14400/(2*[Math]::PI)) -lt 1e-10) 'Flick duplicated or wrong authoritative calibration'
foreach($target in 'gamepad','keyboard'){
    $c=New-MapperUiConfiguration;$c.mappings=@([pscustomobject]@{id='trigger';input='L2_analog';target_type=$target;target=$(if($target -eq 'gamepad'){'right_trigger'}else{'32'});threshold=.65;
        advanced=@{trigger=@{start=.15;full=.85;release_threshold=.55}}})
    $a=Inspect-Basic $c "trigger-$target";Assert-Basic ($a['b1.start'] -eq .15 -and $a['b1.full'] -eq .85) 'trigger range lost'
    if($target -eq 'keyboard'){Assert-Basic ($a['b1.press'] -eq .65 -and $a['b1.release'] -eq .55) 'hysteresis lost'}
}
$c=New-MapperUiConfiguration;$c.output_persona='none';$c.mappings=@([pscustomobject]@{id='old';input='cross';target_type='keyboard';target='65'})
$a=Inspect-Basic $c 'old-direct';Assert-Basic ($a.Count -eq 1) 'old configuration gained advanced state'
$c.gyro.mode='space_usb_latitude';$c.gyro.mouse=$true;$c.gyro.game_counts_per_360=14400
$c.touch.enabled=$true;$c.touch.whole_touch=[pscustomobject]@{target_type='keyboard';target='65'}
$c.mappings[0]|Add-Member -NotePropertyName advanced -NotePropertyValue @{button=@{action='hold';arbitration='independent';hold_ms=300;double_ms=200;chord_ms=40;chord=@()}}
$a=Inspect-Basic $c 'basic-gyro-touch-together'
Assert-Basic ($a.bindings -eq 2 -and $a['b1.hold_ns'] -eq 300000000) 'combined modules lost basic or touch mapping'
Write-Output "$checks UI save/load/compiler/Parser/CompiledPlan assertions passed"
