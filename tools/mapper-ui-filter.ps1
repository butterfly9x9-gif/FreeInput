# Developer tuning uses SI in the logical document and the formal Profile.
# Display units are converted only at the WinForms editing boundary.
function Get-MapperFilterParameterSpecs([int]$version=1) {
    $specs=@(
        [pscustomobject]@{Name='amplitude_window';Group='W';Label='RMS 窗口';Default=0.012;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='reference_speed';Group='W';Label='幅度参考';Default=1.0471975511965976;Unit='°/s';DisplayScale=(180 / [Math]::PI)}
        [pscustomobject]@{Name='direction_window';Group='D';Label='方向窗口';Default=0.02;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='event_window';Group='P';Label='事件记忆';Default=0.19;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='fade';Group='P';Label='淡出时间';Default=0.02;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='reverse_time';Group='P';Label='最小反向持续';Default=0.003;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='reverse_ratio';Group='P';Label='反向运动量比例';Default=0.2;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='opposition';Group='P';Label='对立度门槛';Default=0.75;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='lobe_age';Group='P';Label='运动段期限';Default=0.08;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='minimum_angle';Group='P';Label='最小反向角量';Default=1.74532925199433e-05;Unit='°';DisplayScale=(180 / [Math]::PI)}
        [pscustomobject]@{Name='reference_cap';Group='P';Label='参考角量上限';Default=0.00174532925199433;Unit='°';DisplayScale=(180 / [Math]::PI)}
        [pscustomobject]@{Name='base_tau';Group='B/R';Label='主运动时间常数';Default=0.025;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='mix_low';Group='B/R';Label='混合低阈值';Default=0.65;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='mix_high';Group='B/R';Label='混合高阈值';Default=0.9;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='rise_tau';Group='s';Label='抑制建立时间';Default=0.05;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='strength_limit';Group='s';Label='最大抑制';Default=0.25;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='peak_tau';Group='Peak';Label='峰值衰减时间';Default=0.04;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='brake_history';Group='Peak Stop 实验';Label='减速观察时间';Default=0.008;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='confirm';Group='Peak Stop 实验';Label='急停确认时间';Default=0.003;Unit='ms';DisplayScale=1000}
        [pscustomobject]@{Name='peak_min';Group='Peak Stop 实验';Label='最小峰值';Default=1.0471975511965976;Unit='°/s';DisplayScale=(180 / [Math]::PI)}
        [pscustomobject]@{Name='peak_limit';Group='Peak Stop 实验';Label='急停最大抑制';Default=0.1;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='correction_limit';Group='Safety / Timing';Label='修正比例上限';Default=0.3;Unit='';DisplayScale=1}
        [pscustomobject]@{Name='max_gap';Group='Safety / Timing';Label='有效间隔上限';Default=0.1;Unit='ms';DisplayScale=1000}
    )
    if($version -eq 6){
        return @(Get-MapperFilterParameterSpecs 5)+@(
            [pscustomobject]@{Name='wdp_version';Default=1;DisplayScale=1}
            [pscustomobject]@{Name='peak_version';Default=1;DisplayScale=1}
            [pscustomobject]@{Name='sample_count';Default=128;DisplayScale=1}
            [pscustomobject]@{Name='sample_reference';Default=1.0471975511965976;DisplayScale=(180/[Math]::PI)}
            [pscustomobject]@{Name='base_alpha';Default=.04;DisplayScale=1}
            [pscustomobject]@{Name='confidence_delta';Default=.1;DisplayScale=1}
            [pscustomobject]@{Name='direction_threshold';Default=.7;DisplayScale=1}
        )
    }
    if($version -eq 1){return $specs}
    if($version -in @(3,4,5,6)){
        $main=@('reference_speed','event_window','reverse_time','minimum_angle','base_tau','mix_low','mix_high','rise_tau','strength_limit','correction_limit','max_gap')
        $experiment=@('peak_tau','brake_history','confirm','peak_min','peak_limit')
        $selected=@($specs|Where-Object {$_.Name -in ($main+$experiment)})
        foreach($spec in $selected){if($spec.Name -in $experiment){$spec.Group=if($version -ge 4){'Peak Stop 额外辅助'}else{'Peak Stop 独立实验'}}}
        return @([pscustomobject]@{Name='observation_window';Group=$(if($version -ge 4){'W / D'}else{'W / D / PeakW'});Label='运动观察窗口';Default=.020;Unit='ms';DisplayScale=1000})+$selected
    }
    if($version -ne 2){throw '不支持的 Filter 参数版本'}
    @([pscustomobject]@{Name='observation_window';Group='W / D';Label='共同观察窗口';Default=.020;Unit='ms';DisplayScale=1000}) + @($specs|Where-Object Name -notin 'amplitude_window','direction_window')
}
function Get-MapperFilterParameters($values,[int]$version=1) {
    $result=[ordered]@{}
    $specs=@(Get-MapperFilterParameterSpecs $version)
    if($values){
        $keys=if($values -is [System.Collections.IDictionary]){@($values.Keys)}else{@($values.PSObject.Properties.Name)}
        foreach($key in $keys){if($key -notin $specs.Name){throw "未知 Filter 参数：$key"}}
    }
    foreach($spec in $specs){
        $value=$spec.Default
        if($values -and $spec.Name -in $keys){$value=$values.($spec.Name)}
        if($null -eq $value -or $value -is [bool]){throw "Filter $($spec.Name) 必须为数值"}
        $number=[double]$value
        if([double]::IsNaN($number) -or [double]::IsInfinity($number) -or $number -le 0){throw "Filter $($spec.Name) 必须是正有限值"}
        $result[$spec.Name]=$number
    }
    if($version -eq 6){
        if($result.wdp_version -notin @(1,2) -or $result.peak_version -notin @(1,2) -or
           $result.sample_count -lt 4 -or $result.sample_count -gt 2048 -or [Math]::Floor($result.sample_count) -ne $result.sample_count -or
           $result.base_alpha -gt 1 -or $result.confidence_delta -gt 1 -or $result.direction_threshold -gt 1){throw 'INVALID_SAMPLE_FILTER_PARAMETERS'}
    }
    if($version -in @(3,4,5,6)){
        if($result.mix_low -ge $result.mix_high -or $result.mix_high -gt 1 -or $result.strength_limit -gt $(if($version -ge 6){.99}elseif($version -ge 5){.95}else{.35}) -or $result.correction_limit -gt $(if($version -ge 6){.99}elseif($version -ge 5){.95}else{.35}) -or
           $result.observation_window -gt .1 -or $result.event_window -gt 1 -or [Math]::Ceiling($result.event_window/$result.reverse_time)+1 -gt 512 -or $result.brake_history -gt .1 -or $result.peak_limit -gt $(if($version -ge 6){.99}elseif($version -ge 5){.95}else{.15})){throw 'Filter v3 参数超出安全范围'}
        return [pscustomobject]$result
    }
    if($result.fade -gt $result.event_window -or $result.mix_low -ge $result.mix_high -or
       $result.mix_high -gt 1 -or $result.opposition -gt 1 -or $result.reverse_ratio -gt 1 -or
       $result.strength_limit -gt .35 -or $result.peak_limit -gt .15 -or $result.correction_limit -gt .35 -or
       (($version -eq 1 -and [Math]::Max($result.amplitude_window,$result.direction_window) -gt .1) -or ($version -eq 2 -and $result.observation_window -gt .1)) -or $result.event_window -gt 1 -or $result.brake_history -gt .1){
        throw 'Filter 参数超出正式 Parser 的保守范围（Safety 不可关闭）。'
    }
    return [pscustomobject]$result
}
function ConvertTo-MapperFilterDocument($gyro) {
    $version=if($gyro.filter_parameter_version){[int]$gyro.filter_parameter_version}else{1}
    if($version -ge 4 -and ($gyro.filter_peak_w -or
       ($gyro.filter_mode -eq 'wdp' -and $gyro.filter_peak_stop) -or
       ($gyro.filter_mode -in @('peak','combined_experimental') -and !$gyro.filter_peak_stop))){throw '新模式不允许 PeakW 或未开启的 Peak Stop。请明确迁移旧配置。'}
    $result=Get-MapperFilterParameters $gyro.filter_parameters $version
    if($version -ge 2){$result | Add-Member parameter_version $version}
    if($version -eq 6){$result.wdp_version=[int]$result.wdp_version;$result.peak_version=[int]$result.peak_version}
    if($version -in @(3,4,5,6)){
        $experiment=[ordered]@{enabled=[bool]$gyro.filter_peak_stop}
        foreach($field in 'peak_tau','brake_history','confirm','peak_min','peak_limit'){
            $experiment[$field]=$result.$field;$result.PSObject.Properties.Remove($field)
        }
        # Keep experiment values for explicit opt-in; they are never main WDP parameters.
        if($gyro.filter_peak_stop){$result | Add-Member peak_stop_experiment ([pscustomobject]$experiment)}
    }
    $result | Add-Member mode ([string]$gyro.filter_mode)
    $result | Add-Member peak_w ([bool]$gyro.filter_peak_w)
    if($version -lt 3){$result | Add-Member peak_stop ([bool]$gyro.filter_peak_stop)}
    return $result
}

function Test-MapperUiAimFilterBuild([string]$root,[string]$app,[int]$contract=1) {
    $path=Join-Path $root 'DEVELOPMENT.json'
    if(!(Test-Path -LiteralPath $path) -or !(Test-Path -LiteralPath $app)){return $false}
    try{
        $manifest=Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json
        return $manifest.type -eq 'V1.5 DEVELOPMENT ONLY' -and $manifest.app_sha256 -eq (Get-MapperFilterFileHash $app) -and ($contract -le 1 -or [int]$manifest.aim_filter_contract -ge $contract)
    }catch{return $false}
}

function Get-MapperFilterFileHash([string]$path) {
    $stream=[IO.File]::OpenRead($path);$sha=[Security.Cryptography.SHA256]::Create()
    try{return ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace('-','')}finally{$sha.Dispose();$stream.Dispose()}
}

# Used by both compilation and session start; Raw Quaternion also adds a new
# schema field and cannot be sent to the old V1 parser.
function Assert-MapperUiProfileBuild($profile,[string]$root,[string]$app) {
    $contract=0
    if(@($profile.basic_controls.bindings | Where-Object {$_.enabled -and $_.gyro.filter.mode -notin @($null,'raw')}).Count){$contract=1}
    if(@($profile.basic_controls.quaternion_motions | Where-Object {$_.filter}).Count){$contract=2}
    $filters=@($profile.basic_controls.bindings|ForEach-Object {$_.gyro.filter})+@($profile.basic_controls.quaternion_motions|ForEach-Object {$_.filter})
    if(@($filters|Where-Object {$_.parameter_version -eq 2}).Count){$contract=3}
    if(@($filters|Where-Object {$_.parameter_version -eq 3}).Count){$contract=4}
    if(@($filters|Where-Object {$_.parameter_version -eq 4}).Count){$contract=5}
    if($contract -and !(Test-MapperUiAimFilterBuild $root $app $contract)){
        throw "当前校验器不匹配二维 Filter 配置（契约 $contract）。配置已保留。请打开通用 V1.5 开发包入口。App=$app SHA256=$(Get-MapperFilterFileHash $app) UI=$root"
    }
}
# Explicit conversion only. Legacy values remain archived in the logical draft;
# the compiler sends only the selected version, never both parameter sets.
function ConvertTo-MapperFrozenFilter($gyro) {
    $next=$gyro | ConvertTo-Json -Depth 30 | ConvertFrom-Json
    $version=if($gyro.filter_parameter_version){[int]$gyro.filter_parameter_version}else{1}
    if($version -in @(3,4,5,6)){return $next}
    $old=Get-MapperFilterParameters $gyro.filter_parameters $version
    $values=Get-MapperFilterParameters $null 3
    foreach($spec in Get-MapperFilterParameterSpecs 3){
        if($spec.Name -in $old.PSObject.Properties.Name){$values.($spec.Name)=$old.($spec.Name)}
    }
    if($version -eq 1){$values.observation_window=$old.direction_window}
    $values=Get-MapperFilterParameters $values 3
    $snapshot=[pscustomobject]@{parameter_version=$version;parameters=$old;mode=$gyro.filter_mode;peak_w=$gyro.filter_peak_w;peak_stop=$gyro.filter_peak_stop}
    $next | Add-Member filter_legacy_snapshot $snapshot -Force
    $next | Add-Member filter_parameter_version 3 -Force
    $next | Add-Member filter_parameters $values -Force
    return $next
}

# Explicit product-mode migration, with a full reversible snapshot. Never called on load.
function ConvertTo-MapperProductFilter($gyro) {
    if($gyro.filter_parameter_version -eq 4){return ($gyro|ConvertTo-Json -Depth 40|ConvertFrom-Json)}
    $next=ConvertTo-MapperFrozenFilter $gyro
    $next | Add-Member filter_product_snapshot ($gyro|ConvertTo-Json -Depth 40|ConvertFrom-Json) -Force
    $next.filter_parameter_version=4
    $next.filter_peak_w=$false
    if($next.filter_mode -eq 'wdp' -and $next.filter_peak_stop){$next.filter_mode='combined_experimental'}
    if($next.filter_mode -in @('peak','combined_experimental')){$next.filter_peak_stop=$true}else{$next.filter_peak_stop=$false}
    $next | Add-Member filter_migration_notice '已明确转换：PeakW 不参与新模式；Peak Stop 自动随模式启用；组合改为对 WDP 候选有限衰减。旧设置保存在 filter_product_snapshot，可恢复。' -Force
    return $next
}
function Restore-MapperProductFilter($gyro) {
    if(!$gyro.filter_product_snapshot){throw '没有可恢复的旧滤波配置'}
    $next=$gyro|ConvertTo-Json -Depth 40|ConvertFrom-Json
    $old=$gyro.filter_product_snapshot
    foreach($name in 'filter_parameter_version','filter_parameters','filter_mode','filter_peak_w','filter_peak_stop'){
        $next|Add-Member $name $old.$name -Force
    }
    $next.PSObject.Properties.Remove('filter_product_snapshot')
    return $next
}

function Get-MapperFilterParameterHelp([string]$name) {
    $catalog=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'filter-parameter-help.json') -Raw -Encoding UTF8|ConvertFrom-Json
    $help=$catalog.parameters|Where-Object name -eq $name|Select-Object -First 1
    if(!$help){return '旧版兼容参数：保留原值。转换新模式前请另存配置。'}
    $spec=Get-MapperFilterParameterSpecs 4|Where-Object Name -eq $name
    $default=$spec.Default*$spec.DisplayScale
    return "$($help.label) [$($help.unit)]`n默认：$default`n作用：$($help.meaning)`n增大：$($help.increase)`n减小：$($help.decrease)`n何时检查：$($help.when)`n风险：$($help.risk)`n适用：$($help.modes)`n实验范围（不是已验证推荐）：$($help.search_range_basis)"
}

function Set-MapperFilterTrialParameters($gyro) {
    if($gyro.filter_parameter_version -ne 4){throw '请先明确转换旧版本；不会自动改变旧 Profile 行为。'}
    $trial=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'filter-recommended-trial.json') -Raw -Encoding UTF8|ConvertFrom-Json
    $values=@{}
    foreach($group in @($trial.main,$trial.peak_stop)){foreach($property in $group.PSObject.Properties){$values[$property.Name]=$property.Value}}
    $next=$gyro|ConvertTo-Json -Depth 40|ConvertFrom-Json
    $next|Add-Member filter_pre_trial_parameters $next.filter_parameters -Force
    $values.correction_limit=$gyro.filter_parameters.correction_limit
    $values.max_gap=$gyro.filter_parameters.max_gap
    $next.filter_parameters=Get-MapperFilterParameters $values 4
    return $next
}
