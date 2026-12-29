# Compile independent UI algorithm selections to one portable filter document.
# SI conversion occurs here; shared sample settings have exactly one owner.
function Set-MapperIndependentFilters($gyro,$modules) {
    if($modules.schema -notin @(1,2) -or !$modules.shared){throw 'INVALID_FILTER_MODULES'}
    foreach($kind in 'wdp','peak') {
        $item=$modules.$kind
        if($null -eq $item.version -or $item.version -notin @(0,1,2)){throw 'INVALID_FILTER_ALGORITHM'}
        if($item.version -eq 2){throw '旧版滤波已停用，请重新打开配置以恢复现版参数。'}
        foreach($variant in 'v1','v2') {
            $group=$item.$variant
            if(!$group -or $null -eq $group.level -or [double]::IsNaN([double]$group.level) -or $group.level -lt 0 -or $group.level -gt 100 -or !$group.values){throw 'INVALID_FILTER_GROUP'}
        }
    }
    $gyro.filter_mode=if($modules.wdp.version){if($modules.peak.version){'combined_experimental'}else{'wdp'}}elseif($modules.peak.version){'peak'}else{'raw'}
    $gyro.filter_peak_stop=[bool]$modules.peak.version
    $gyro.filter_peak_w=$false
    $gyro.filter_parameter_version=6
    $values=Get-MapperFilterParameters $null 6
    $specs=@(Get-MapperFilterParameterSpecs 6)
    foreach($kind in 'wdp','peak') {
        $item=$modules.$kind
        $values.($kind+'_version')=1
        $group=$item.v1
        $keys=if($kind -eq 'wdp'){@('observation_window','reference_speed','event_window','reverse_time','minimum_angle','base_tau','mix_low','mix_high','rise_tau','strength_limit')}else{@('peak_tau','brake_history','confirm','peak_min','peak_limit')}
        foreach($key in $keys) {
            $display=$group.values.$key
            if($null -eq $display -or $display -is [bool]){throw "MISSING_FILTER_PARAMETER: $key"}
            $spec=$specs|Where-Object Name -eq $key
            $values.$key=[double]$display/[double]$spec.DisplayScale
        }
    }
    foreach($key in @('sample_count')) {
        if($null -eq $modules.shared.$key -or $modules.shared.$key -is [bool]){throw "MISSING_SHARED_FILTER_PARAMETER: $key"}
        $spec=$specs|Where-Object Name -eq $key
        $values.$key=[double]$modules.shared.$key/[double]$spec.DisplayScale
    }
    # Derive independently from the canonical strength table, never trust a saved shared override.
    $curves=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'filter-strength-families-v3.json') -Raw|ConvertFrom-Json
    $limits=@(foreach($kind in 'wdp','peak') {
        if(!$modules.$kind.version){continue}
        $level=[double]$modules.$kind.v1.level
        $lo=[int][Math]::Floor($level);$hi=[int][Math]::Ceiling($level);$u=$level-$lo
        $rows=$curves.families.joint.$kind
        [double]$rows[$lo].correction_limit*(1-$u)+[double]$rows[$hi].correction_limit*$u
    })
    $values.correction_limit=if($limits.Count){($limits|Measure-Object -Maximum).Maximum}else{.3}
    $gyro.filter_parameters=Get-MapperFilterParameters $values 6
}
