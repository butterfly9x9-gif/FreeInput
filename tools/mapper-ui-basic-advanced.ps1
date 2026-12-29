# Basic-only logical config to production Profile adapters. No runtime input or output.
function Get-MapperAdvancedSource($inputs,[string]$semantic) {
    $mask=@{dpad_up=1;dpad_right=2;dpad_down=4;dpad_left=8}[$semantic]
    $fieldSemantic=if($mask){'dpad_hat'}else{$semantic}
    $matches=@($inputs|Where-Object semantic -eq $fieldSemantic)
    if($matches.Count -ne 1){throw "高级映射来源不可用或不唯一：$semantic"}
    $field=$matches[0]
    $source=@{kind=$field.source_kind;hid=@{usage_page=$field.usage_page;usage=$field.usage;report_id=$field.report_id;occurrence=$field.occurrence;collection_path=$field.collection_path}}
    if($mask){
        if($field.source_kind -ne 'hat'){throw 'Direction member requires a hat field'}
        $source.hat_mask=$mask
    }
    return $source
}
function Add-MapperAdvancedProfileFields($binding,$mapping,$inputs,$configuration) {
    $advanced=$mapping.advanced
    # One logical control has one timing/arbitration contract. Older direct rows
    # participate as press actions when a new advanced action is added to it.
    $siblings=@($configuration.mappings|Where-Object {$_.input -eq $mapping.input -and $_.advanced -and $_.advanced.button})
    if($siblings.Count -and !$advanced.button){
        $button=($siblings[0].advanced.button|ConvertTo-Json -Depth 20|ConvertFrom-Json)
        $button.action='press';$button.chord=@()
    }else{$button=$advanced.button}
    if(!$button){
        $owners=@($configuration.mappings|Where-Object {$_.advanced.button.action -eq 'chord' -and
            $_.advanced.button.arbitration -eq 'exclusive' -and $mapping.input -in @($_.advanced.button.chord)})
        if($owners.Count){
            $button=($owners[0].advanced.button|ConvertTo-Json -Depth 20|ConvertFrom-Json)
            $button.action='press';$button.chord=@()
        }
    }
    if($button){
        if($binding.source.kind -ne 'button' -and !($binding.source.kind -eq 'hat' -and $binding.source.hat_mask -in 1,2,4,8 -and $mapping.input -in 'dpad_up','dpad_right','dpad_down','dpad_left')){throw '高级按键行为只适用于普通数字按键。'}
        $members=@();foreach($semantic in @($button.chord)){if($null -eq $semantic){continue};$members+=,(Get-MapperAdvancedSource $inputs $semantic)}
        $binding.button_behavior=@{action=[string]$button.action;arbitration=[string]$button.arbitration;
            hold_ns=[long]([double]$button.hold_ms*1000000);double_ns=[long]([double]$button.double_ms*1000000);
            chord_ns=[long]([double]$button.chord_ms*1000000);chord=$members}
        if($button.action -eq 'press' -and $button.PSObject.Properties['interruptible']){
            $binding.button_behavior.interruptible=[bool]$button.interruptible
        }
        if($button.PSObject.Properties['chord_mode']){
            $binding.button_behavior.chord_mode=[string]$button.chord_mode
            $binding.button_behavior.chord_match=[string]$button.chord_match
            $binding.button_behavior.chord_window_ns=[long]([double]$button.chord_window_ms*1000000)
        }
        if($button.PSObject.Properties['activator_version']){$binding.button_behavior.activator_version=[int]$button.activator_version}
    }
    if($advanced.stick){
        $stick=$advanced.stick
        if($mapping.input -notmatch '^(left|right|layout_[0-9]+)_stick_([xy])$'){throw '摇杆高级处理需要完整 X/Y 控件。'}
        $component=$Matches[2];$other=if($component -eq 'x'){'y'}else{'x'}
        $prefix=$mapping.input.Substring(0,$mapping.input.Length-1)
        $binding.stick_processing=@{other_axis=(Get-MapperAdvancedSource $inputs ($prefix+$other));component=$component;
            deadzone=[string]$stick.deadzone;inner=[double]$stick.inner;outer=[double]$stick.outer;
            curve=@($stick.curve|ForEach-Object {@{x=[double]$_.x;y=[double]$_.y;bend=[double]$_.bend;smooth=[bool]$_.smooth}})}
        if($stick.mode -eq 'flick'){
            $counts=[double]$configuration.gyro.game_counts_per_360
            if([double]::IsNaN($counts)-or[double]::IsInfinity($counts)-or $counts -le 0){throw 'Flick Stick 需要先填写与陀螺仪共用的 360° 标定（counts/360°）。'}
            if($component -ne 'x' -or $binding.target.kind -ne 'mouse_motion'){throw 'Flick Stick 必须映射到鼠标水平转向。'}
            $binding.axis_motion=$null
            $binding.flick=@{engage=[double]$stick.engage;release=[double]$stick.release;max_gap_ns=100000000;
                calibrated_counts_per_radian=$counts/(2*[Math]::PI)}
            if($stick.tuning){$binding.flick.tuning=$stick.tuning}
        }
    }
    if($advanced.sector){
        if($mapping.input -notmatch '^(left|right|layout_[0-9]+)_stick_x$' -or !$binding.axis_digital){throw 'Sector requires a stick and digital target'}
        $other=$mapping.input.Substring(0,$mapping.input.Length-1)+'y'
        $binding.stick_processing=@{other_axis=(Get-MapperAdvancedSource $inputs $other);component='x';deadzone='radial';inner=0;outer=0;curve=@(@{x=0;y=0},@{x=1;y=1});sector=@([double]$advanced.sector[0],[double]$advanced.sector[1])}
        $binding.axis_digital.release_threshold=$binding.axis_digital.threshold*.85
    }
    if($binding.stick_processing){
        $prefix=$mapping.input.Substring(0,$mapping.input.Length-1)
        foreach($axis in 'x','y'){
            $f=@($inputs|Where-Object semantic -eq ($prefix+$axis))
            $binding.stick_processing['unipolar_'+$axis]=[bool]($f.Count -eq 1 -and ($f[0].axis_unipolar -or (Test-MapperUiTriggerSource $f[0].semantic)))
        }
    }
    if($binding.stick_processing){
        $field=@($inputs|Where-Object semantic -eq $mapping.input)
        if($field.Count -eq 1 -and $field[0].composition_sources){$binding.stick_processing.sources=@($field[0].composition_sources)}
    }
    if($advanced.region){
        if(!$binding.stick_processing){throw 'Stick region requires XY processing'}
        $binding.stick_processing.region=@($advanced.region | ForEach-Object {[double]$_})
        if($advanced.region_magnitude){$binding.stick_processing.region_magnitude=$true}
        if($advanced.region_priority){$binding.priority=[int]$advanced.region_priority}
    }
    if($advanced.trigger){
        if(!(Test-MapperUiTriggerSource $mapping.input)){throw '扳机高级处理只适用于模拟扳机。'}
        $trigger=$advanced.trigger
        $binding.trigger_processing=@{start=[double]$trigger.start;full=[double]$trigger.full}
        if($binding.axis_digital){$binding.axis_digital.release_threshold=[double]$trigger.release_threshold}
    }
}

function ConvertTo-MapperFlickTuning($t) {
 $v=@{snap_tightness=.8;sweep_tightness=.7;release_speed=2.5;inner=.5;outer=.9}
 if($null -ne $t){
  $v.snap_tightness=[double]$t.snap/100;$v.sweep_tightness=[double]$t.sweep/100
  $v.release_speed=[double]$t.releaseSpeed;$v.inner=[double]$t.inner/100;$v.outer=[double]$t.outer/100
 }
 foreach($n in $v.Values){if([double]::IsNaN($n)-or[double]::IsInfinity($n)){throw 'Invalid FlickStick tuning'}}
 if($v.snap_tightness -lt 0 -or $v.snap_tightness -gt 1 -or $v.sweep_tightness -lt 0 -or $v.sweep_tightness -gt 1 -or $v.release_speed -lt 0 -or $v.release_speed -gt 100 -or $v.inner -lt 0 -or $v.inner -ge $v.outer -or $v.outer -gt 1){throw 'Invalid FlickStick tuning range'}
 $v.snap_only=($null -ne $t -and $t.snapOnly -eq $true)
 return $v
}
