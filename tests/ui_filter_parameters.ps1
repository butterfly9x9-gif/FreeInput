param([Parameter(Mandatory)][string]$ReplayExecutable,[Parameter(Mandatory)][string]$OutputDirectory,[string]$AppExecutable)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '..\tools\mapper-ui-profile.ps1')
$script:testDirectory=[IO.Path]::GetFullPath($OutputDirectory)
$null=New-Item -ItemType Directory -Force -Path $script:testDirectory
# Exercise the production save function against test-owned files, never AppData.
function Get-MapperUiConfigurationDirectory {return $script:testDirectory}
foreach($version in 1,2,3,4){
$specs=@(Get-MapperFilterParameterSpecs $version)
if($specs.Count -ne $(if($version -ge 3){17}else{24-$version})){throw 'Wrong numeric parameter count'}
foreach($spatial in 'simple','gravity_ray','space_local_pitch','space_usb_latitude'){
foreach($filterMode in $(if($version -eq 4){@('raw','observe','wdp','peak','combined_experimental')}else{@('raw','observe','wdp','peakw')})){
foreach($scale in @(1.0,.97)){
    $c=New-MapperUiConfiguration;$c.output_persona='none';$c.gyro.mode=$spatial;$c.gyro.mouse=$true
    $c.gyro.filter_parameter_version=$version;$c.gyro.filter_parameters=Get-MapperFilterParameters $null $version
    $c.gyro.game_counts_per_360=12000;$c.gyro.filter_mode=if($filterMode -eq 'peakw'){'wdp'}else{$filterMode};$c.gyro.filter_peak_w=$filterMode -eq 'peakw';$c.gyro.filter_peak_stop=$filterMode -in @('peakw','peak','combined_experimental')
    foreach($spec in $specs){$c.gyro.filter_parameters.($spec.Name)=$spec.Default*$scale}
    $saved=Join-Path $script:testDirectory "logical-v$version-$spatial-$filterMode-$scale.json"
    Save-MapperUiConfiguration $c $saved
    $loaded=Get-Content -LiteralPath $saved -Raw | ConvertFrom-Json
    foreach($driver in 'ps5-wired-dualsense-edge','ps5-bluetooth-dualsense-edge'){
        $profile=ConvertTo-MapperUiProfile $loaded $driver
        $path=Join-Path $script:testDirectory "v$version-$spatial-$driver-$filterMode-$scale.json"
        $profile|ConvertTo-Json -Depth 50|Set-Content -LiteralPath $path -Encoding UTF8
        $actual=@{};& $ReplayExecutable $path --inspect | ForEach-Object {$parts=$_ -split '=';$actual[$parts[0]]=[double]::Parse($parts[1],[Globalization.CultureInfo]::InvariantCulture)}
        if($LASTEXITCODE -ne 0 -or $actual.Count -ne ($specs.Count+4) -or $actual.parameter_version -ne $version){throw 'Formal parser rejected parameters'}
        $modeNumber=if($filterMode -eq 'raw'){0}elseif($filterMode -eq 'observe'){1}elseif($filterMode -eq 'peak'){3}elseif($filterMode -eq 'combined_experimental'){4}else{2}
        if($actual.mode -ne $modeNumber -or $actual.peak_w -ne [int]$c.gyro.filter_peak_w -or $actual.peak_stop -ne [int]$c.gyro.filter_peak_stop){throw 'CompiledPlan flags lost'}
        if($AppExecutable){& $AppExecutable --check-profile $path;if($LASTEXITCODE -ne 0){throw 'Actual App rejected UI Profile'}}
        foreach($spec in $specs){$expected=$spec.Default*$scale;if($version -ge 3 -and !$c.gyro.filter_peak_stop -and $spec.Name -in @('peak_tau','brake_history','confirm','peak_min','peak_limit')){$expected=$spec.Default};if([Math]::Abs($actual[$spec.Name]-$expected) -gt 1e-12){throw "Parameter lost: $($spec.Name)"}}
    }
}
}
}
}
$specs=@(Get-MapperFilterParameterSpecs 1)
$old=New-MapperUiConfiguration
$old.gyro.PSObject.Properties.Remove('filter_parameter_version');$old.gyro.PSObject.Properties.Remove('filter_parameters')
Initialize-MapperUiAimSettings $old.gyro
if($old.gyro.filter_mode -ne 'raw' -or $old.gyro.filter_parameters.reference_speed -ne 1.0471975511965976){throw 'Legacy defaults changed'}
$bad=Get-MapperFilterParameters $null;$bad.correction_limit=0
$rejected=$false;try{$null=Get-MapperFilterParameters $bad}catch{$rejected=$true}
if(!$rejected){throw 'Safety disabled'}
foreach($mode in 'raw','observe','wdp','peakw'){
    $c=New-MapperUiConfiguration;$c.output_persona='none';$c.gyro.mode='simple';$c.gyro.mouse=$true;$c.gyro.game_counts_per_360=12000
    $c.gyro.filter_parameter_version=3;$c.gyro.filter_parameters=Get-MapperFilterParameters $null 3
    $c.gyro.filter_mode=if($mode -eq 'peakw'){'wdp'}else{$mode};$c.gyro.filter_peak_w=$mode -eq 'peakw'
    $profile=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'
    $profile | ConvertTo-Json -Depth 50 | Set-Content -LiteralPath (Join-Path $script:testDirectory "$mode.json") -Encoding UTF8
}
Write-Output '23_PARAMETERS_SAVE_LOAD_UI_COMPILER_FORMAL_PARSER_USB_BT_OK'

$fakeApp=Join-Path $script:testDirectory 'test-app.bin'
[IO.File]::WriteAllText($fakeApp,'test only; not executable')
$manifest=Join-Path $script:testDirectory 'DEVELOPMENT.json'
[ordered]@{type='V1.5 DEVELOPMENT ONLY';app_sha256=(Get-MapperFilterFileHash $fakeApp)}|ConvertTo-Json|Set-Content -LiteralPath $manifest
if(!(Test-MapperUiAimFilterBuild $script:testDirectory $fakeApp)){throw 'Matching developer artifact rejected'}
[IO.File]::WriteAllText($fakeApp,'different test bytes')
if(Test-MapperUiAimFilterBuild $script:testDirectory $fakeApp){throw 'Mismatched runtime accepted'}
if(Test-MapperUiAimFilterBuild (Join-Path $script:testDirectory 'missing') $fakeApp){throw 'Old unmarked runtime accepted'}
Write-Output 'MATCHED_DEVELOPMENT_ARTIFACT_GUARD_OK'

# A hash-matched old Simple-only package is insufficient for Quaternion.
[IO.File]::WriteAllText($fakeApp,'test only; not executable')
$qprofile=[pscustomobject]@{basic_controls=[pscustomobject]@{bindings=@();quaternion_motions=@([pscustomobject]@{filter=[pscustomobject]@{mode='raw'}})}}
$rejected=$false;try{Assert-MapperUiProfileBuild $qprofile $script:testDirectory $fakeApp}catch{$rejected=$true}
if(!$rejected){throw 'Simple-only manifest accepted Quaternion schema'}
[ordered]@{type='V1.5 DEVELOPMENT ONLY';aim_filter_contract=2;app_sha256=(Get-MapperFilterFileHash $fakeApp)}|ConvertTo-Json|Set-Content -LiteralPath $manifest
Assert-MapperUiProfileBuild $qprofile $script:testDirectory $fakeApp
Write-Output 'QUATERNION_SCHEMA_GUARD_RECOVERY_OK'

# Omitted Filter retains exact defaults; unknown-field rejection remains strict.
$c=New-MapperUiConfiguration;$c.output_persona='none';$c.gyro.mode='gravity_ray';$c.gyro.mouse=$true;$c.gyro.game_counts_per_360=12000
$legacy=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'
$legacy.basic_controls.quaternion_motions[0].PSObject.Properties.Remove('filter')
$legacyPath=Join-Path $script:testDirectory 'legacy-no-filter.profile.json'
$legacy|ConvertTo-Json -Depth 50|Set-Content -LiteralPath $legacyPath -Encoding UTF8
$actual=@{};& $ReplayExecutable $legacyPath --inspect|ForEach-Object {$v=$_ -split '=';$actual[$v[0]]=[double]::Parse($v[1],[Globalization.CultureInfo]::InvariantCulture)}
if($LASTEXITCODE -ne 0 -or $actual.mode -ne 0){throw 'Legacy Profile not Raw'}
foreach($spec in $specs){if($actual[$spec.Name] -ne $spec.Default){throw 'Legacy defaults changed'}}
if($AppExecutable){& $AppExecutable --check-profile $legacyPath;if($LASTEXITCODE -ne 0){throw 'App rejected legacy Profile'}}
$legacy.basic_controls.quaternion_motions[0]|Add-Member NoteProperty filter_typo @{}
$invalid=Join-Path $script:testDirectory 'unknown-field.profile.json'
$legacy|ConvertTo-Json -Depth 50|Set-Content -LiteralPath $invalid -Encoding UTF8
$process=New-Object Diagnostics.Process
$process.StartInfo.FileName=$ReplayExecutable;$process.StartInfo.Arguments='"'+$invalid+'" --inspect'
$process.StartInfo.UseShellExecute=$false;$process.StartInfo.CreateNoWindow=$true;$process.StartInfo.RedirectStandardError=$true
$null=$process.Start();$errorText=$process.StandardError.ReadToEnd();$process.WaitForExit()
if($process.ExitCode -eq 0 -or $errorText -notmatch 'unknown field filter_typo'){throw 'Unknown fields no longer rejected'}
$process.Dispose()
Write-Output 'LEGACY_DEFAULTS_AND_STRICT_SCHEMA_OK'

# Version fields are strict and incompatible old windows cannot be silently lost.
$c=New-MapperUiConfiguration;$c.output_persona='none';$c.gyro.mode='gravity_ray';$c.gyro.mouse=$true;$c.gyro.game_counts_per_360=12000
$v2=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'
foreach($badVersion in 6,4294967297){
    $v2.basic_controls.quaternion_motions[0].filter.parameter_version=$badVersion
    $path=Join-Path $script:testDirectory 'bad-version.json'
    $v2|ConvertTo-Json -Depth 50|Set-Content -LiteralPath $path -Encoding UTF8
    $p=New-Object Diagnostics.Process;$p.StartInfo.FileName=$ReplayExecutable;$p.StartInfo.Arguments='"'+$path+'" --inspect'
    $p.StartInfo.UseShellExecute=$false;$p.StartInfo.CreateNoWindow=$true;$p.StartInfo.RedirectStandardError=$true
    $null=$p.Start();$err=$p.StandardError.ReadToEnd();$p.WaitForExit()
    if($p.ExitCode -eq 0){throw 'Invalid version accepted'};$p.Dispose()
}
Write-Output 'VERSIONED_PARAMETER_COMPATIBILITY_OK'
# Explicit migration preserves unrelated settings and every original nondefault value.
foreach($version in 1,2){
 $c=New-MapperUiConfiguration;$c.gyro.filter_parameter_version=$version
 $c.gyro.filter_parameters=Get-MapperFilterParameters $null $version
 foreach($spec in Get-MapperFilterParameterSpecs $version){$c.gyro.filter_parameters.($spec.Name)=$spec.Default*.97}
 $c.gyro.mode='gravity_ray';$c.gyro.mouse=$true;$c.gyro.game_counts_per_360=12345
 $before=$c.gyro|ConvertTo-Json -Depth 30 -Compress
 $converted=ConvertTo-MapperFrozenFilter $c.gyro
 if(($c.gyro|ConvertTo-Json -Depth 30 -Compress) -ne $before){throw 'Migration mutated source'}
 if($converted.mode -ne 'gravity_ray' -or !$converted.mouse -or $converted.game_counts_per_360 -ne 12345){throw 'Migration lost mapping'}
 foreach($spec in Get-MapperFilterParameterSpecs $version){if($converted.filter_legacy_snapshot.parameters.($spec.Name) -ne $c.gyro.filter_parameters.($spec.Name)){throw 'Migration lost original field'}}
 $c.gyro=$converted;$c.output_persona='none'
 $path=Join-Path $script:testDirectory "migrated-v$version.json"
 Save-MapperUiConfiguration $c $path
 $loaded=Get-Content $path -Raw|ConvertFrom-Json
 if($loaded.gyro.filter_legacy_snapshot.parameter_version -ne $version){throw 'Migration archive not saved'}
 $profile=ConvertTo-MapperUiProfile $loaded 'ps5-wired-dualsense-edge'
 $path=Join-Path $script:testDirectory "migrated-profile-v$version.json"
 $profile|ConvertTo-Json -Depth 50|Set-Content $path -Encoding UTF8
 & $ReplayExecutable $path --inspect|Out-Null
 if($LASTEXITCODE -ne 0){throw 'Migrated Profile rejected'}
}
Write-Output 'EXPLICIT_MIGRATION_AND_ARCHIVE_OK'
# v3 must reject old tuning fields instead of silently ignoring their intent.
$c=New-MapperUiConfiguration;$c.output_persona='none';$c.gyro.mode='simple';$c.gyro.mouse=$true;$c.gyro.game_counts_per_360=12000
foreach($removed in 'fade','reverse_ratio','opposition','lobe_age','reference_cap','amplitude_window','direction_window','peak_tau','peak_stop'){
 $profile=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'
 $profile.basic_controls.bindings[0].gyro.filter|Add-Member $removed .1
 $path=Join-Path $script:testDirectory 'removed-v3-field.json'
 $profile|ConvertTo-Json -Depth 50|Set-Content $path -Encoding UTF8
 $p=New-Object Diagnostics.Process;$p.StartInfo.FileName=$ReplayExecutable;$p.StartInfo.Arguments='"'+$path+'" --inspect'
 $p.StartInfo.UseShellExecute=$false;$p.StartInfo.CreateNoWindow=$true;$p.StartInfo.RedirectStandardError=$true
 $null=$p.Start();$errorText=$p.StandardError.ReadToEnd();$p.WaitForExit()
 if($p.ExitCode -eq 0){throw "Removed field silently accepted: $removed"};$p.Dispose()
}
Write-Output 'V3_REMOVED_FIELDS_STRICTLY_REJECTED'

$c=New-MapperUiConfiguration;$c.gyro.filter_parameter_version=3;$c.gyro.filter_parameters=Get-MapperFilterParameters $null 3
$c.gyro.filter_mode='wdp';$c.gyro.filter_peak_w=$true;$c.gyro.filter_peak_stop=$true
$before=$c.gyro|ConvertTo-Json -Depth 40 -Compress
$new=ConvertTo-MapperProductFilter $c.gyro
if(($c.gyro|ConvertTo-Json -Depth 40 -Compress) -cne $before -or $new.filter_peak_w -or $new.filter_mode -ne 'combined_experimental'){throw 'Explicit migration failed'}
$new.game_counts_per_360=23456
$restored=Restore-MapperProductFilter $new
if(!$restored.filter_peak_w -or $restored.filter_mode -ne 'wdp' -or $restored.game_counts_per_360 -ne 23456){throw 'Rollback lost newer unrelated edits'}
Write-Output 'V4_MIGRATION_AND_FILTER_ONLY_ROLLBACK_OK'

$c=New-MapperUiConfiguration;$c.gyro.game_counts_per_360=12345;$before=$c.gyro.filter_parameters
$trial=Set-MapperFilterTrialParameters $c.gyro
if($trial.game_counts_per_360 -ne 12345 -or $trial.filter_mode -ne 'raw' -or $trial.filter_parameters.observation_window -ne .013 -or $trial.filter_pre_trial_parameters.observation_window -ne $before.observation_window){throw 'Trial changed mapping/mode or lost prior values'}
Write-Output 'SHARED_TRIAL_GROUPS_PRESERVE_MODE_AND_MAPPING_OK'
