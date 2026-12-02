. (Join-Path $PSScriptRoot 'mapper-ui-input-model.ps1')
. (Join-Path $PSScriptRoot 'mapper-ui-touch.ps1')
. (Join-Path $PSScriptRoot 'mapper-ui-filter.ps1')
. (Join-Path $PSScriptRoot 'mapper-ui-basic-advanced.ps1')
# Logical editor contract. This module does not perform device I/O.
$script:MapperUiCatalogRoot=Join-Path ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))) 'docs\profile-catalog'
function Get-MapperUiCatalog([string]$name) {
    $path=Join-Path $script:MapperUiCatalogRoot $name
    if (!(Test-Path -LiteralPath $path)) { throw "Required field catalog missing: $path" }
    return (Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json)
}
function Get-MapperUiInputFields([string]$driver,$actualFields=@()) {
    $catalog=@(Get-MapperUiCatalogInputFields $driver $actualFields)
    if(!@($actualFields).Count){return $catalog}
    $used=@{}
    foreach($field in $actualFields){
        $matches=@($catalog | Where-Object {
            $_.source_kind -eq $field.source_kind -and $_.usage_page -eq $field.usage_page -and
            $_.usage -eq $field.usage -and $_.report_id -eq $field.report_id -and
            $_.occurrence -eq $field.occurrence -and
            ((($_.collection_path|ForEach-Object {"$($_.usage_page):$($_.usage):$($_.instance)"}) -join '/') -eq (($field.collection_path|ForEach-Object {"$($_.usage_page):$($_.usage):$($_.instance)"}) -join '/'))
        })
        $copy=$field.PSObject.Copy()
        if($matches.Count -eq 1){$copy.semantic=$matches[0].semantic;$copy.neutral=$matches[0].neutral}
        $used[$copy.semantic]=$true
        $copy
    }
    # Digitizer contact IDs are not offered by the ordinary field listing.
    foreach($field in $catalog){if((Test-MapperUiTouchField $field) -and !$used.ContainsKey($field.semantic)){$field}}
}
function Get-MapperUiSourceFields([string]$driver,$actualFields=@()) {
    return @(Get-MapperUiInputFields $driver $actualFields | Where-Object {
        $_.profile_bindable_as_basic_mapping_source -and $_.source_kind -in @('button','axis','hat') -and
        !(Test-MapperUiTouchField $_)
    })
}
function Test-MapperUiTouchField($field) {
    if(!$field){return $false}
    if($field.semantic -in @('touchpad_click','touch_any','touch_left','touch_middle','touch_right') -or
       $field.semantic -match '^finger_\d+_(contact|contact_id|x|y|id)$'){return $true}
    if([int]$field.usage_page -eq 0x0d){return $true}
    return @($field.collection_path | Where-Object { [int]$_.usage_page -eq 0x0d -and [int]$_.usage -eq 0x22 }).Count -gt 0
}
function Get-MapperUiCatalogInputFields([string]$driver,$actualFields=@()) {
    if($driver -in @('flydigi-hid','gamesir-enhanced-hid')){return @($actualFields)}
    if($driver -eq 'joycon-pair'){
        if(!@($actualFields).Count){throw 'Joy-Con Pair requires the combined descriptor of both selected members'}
        foreach($field in $actualFields){
            $copy=$field.PSObject.Copy()
            $right=$field.collection_path[0].instance -eq 1
            if($field.source_kind -eq 'button'){
                $copy.semantic="$(if($right){'right'}else{'left'})_button_$($field.usage)"
            }elseif($field.source_kind -eq 'hat'){$copy.semantic='dpad_hat'}
            elseif($field.source_kind -eq 'sensor' -and !$right){
                # The right-hand IMU supplies the default quaternion binding.
                $copy.semantic="left_$($field.semantic)"
            }
            $copy
        }
        return
    }
    if($driver -eq 'generic-hid'){
        if(!@($actualFields).Count){throw 'Generic HID requires actual fields from the selected device descriptor'}
        return @($actualFields)
    }
    if($driver -in @('switch-joycon-left-bt','switch-joycon-right-bt')) {
        # Individual Joy-Con protocol declarations contain eleven numbered
        # buttons and one stick. Keep uncertain player-facing labels numbered;
        # the captured field identity itself comes from switch_description.
        $sony=@((Get-MapperUiCatalog 'dse-input-fields.json').inputs | Where-Object connection -eq 'USB')[0].fields
        $fields=@()
        for($index=0;$index -lt 11;$index++){
            $field=@($sony|Where-Object {$_.source_kind -eq 'button' -and $_.usage -eq ($index+1)})[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.semantic="button_$($index+1)";$field.report_id=1
            $fields+=,$field
        }
        $right=$driver -eq 'switch-joycon-right-bt'
        foreach($axis in @('x','y')){
            $field=@($sony|Where-Object semantic -eq "left_stick_$axis")[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.semantic="$(if($right){'right'}else{'left'})_stick_$axis"
            $field.report_id=1;$field.logical_range=@(-32768,32767);$field.neutral=0
            $fields+=,$field
        }
        if(!$right){$fields+=,@($sony|Where-Object semantic -eq 'dpad_hat')[0]}
        foreach($semantic in @('gyro_x','gyro_y','gyro_z','accel_x','accel_y','accel_z')){
            $field=@($sony|Where-Object semantic -eq $semantic)[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.report_id=1;$fields+=,$field
        }
        return $fields
    }
    if($driver -in @('native-state','xbox-bluetooth-hid','xbox360-wired-usb','xbox360-wireless-receiver','xbox-gip-wired-usb')) {
        # The current Windows native-state discovery is XInput only. Xbox
        # native/basic, Bluetooth/GIP and 360 publish these same base logical
        # controls (xbox_hid_state.h / xbox360_state.h); optional Guide,
        # Share and paddles need per-instance capability checks and are omitted.
        $sony=@((Get-MapperUiCatalog 'dse-input-fields.json').inputs | Where-Object connection -eq 'USB')[0].fields
        $order=@('face_a','face_b','face_x','face_y','L1','R1','view','menu',
                 'left_stick_click','right_stick_click')
        $fields=@()
        for($index=0;$index -lt $order.Count;$index++){
            $field=@($sony|Where-Object {$_.source_kind -eq 'button' -and $_.usage -eq ($index+1)})[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.semantic=$order[$index];$field.report_id=1
            $fields+=,$field
        }
        foreach($semantic in @('left_stick_x','left_stick_y','right_stick_x','right_stick_y','L2_analog','R2_analog','dpad_hat')){
            $field=@($sony|Where-Object semantic -eq $semantic)[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.report_id=1
            if($field.source_kind -eq 'axis'){
                $trigger=$semantic -in @('L2_analog','R2_analog')
                $field.logical_range=if($trigger){@(0, $(if($driver -in @('xbox-bluetooth-hid','xbox-gip-wired-usb')){1023}else{255}))}else{@(-32768,32767)}
                $field.neutral=0
            }
            if($semantic -eq 'L2_analog'){$field.semantic='LT_analog'}
            if($semantic -eq 'R2_analog'){$field.semantic='RT_analog'}
            $fields+=,$field
        }
        return $fields
    }
    if($driver -in @('switch-pro-usb','switch-pro-bt')) {
        # switch_pro.cpp:switch_description(Pro) publishes one logical report
        # 1 for USB and Bluetooth, independent of the Nintendo wire report.
        $sony=@((Get-MapperUiCatalog 'dse-input-fields.json').inputs | Where-Object connection -eq 'USB')[0].fields
        $order=@('face_b','face_a','face_y','face_x','minus','home','plus',
                 'left_stick_click','right_stick_click','L1','R1','capture')
        $fields=@()
        for($index=0;$index -lt $order.Count;$index++){
            $field=@($sony|Where-Object {$_.source_kind -eq 'button' -and $_.usage -eq ($index+1)})[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.semantic=$order[$index];$field.report_id=1
            $fields+=,$field
        }
        foreach($semantic in @('left_stick_x','left_stick_y','right_stick_x','right_stick_y','L2_analog','R2_analog','dpad_hat','gyro_x','gyro_y','gyro_z','accel_x','accel_y','accel_z')){
            $field=@($sony|Where-Object semantic -eq $semantic)[0] |
                ConvertTo-Json -Depth 20 | ConvertFrom-Json
            $field.report_id=1
            if($field.source_kind -eq 'axis'){
                $field.logical_range=@(-32768,32767)
                $field.neutral=if($semantic -in @('L2_analog','R2_analog')){-32768}else{0}
            }
            if($semantic -eq 'L2_analog'){$field.semantic='ZL_axis'}
            if($semantic -eq 'R2_analog'){$field.semantic='ZR_axis'}
            $fields+=,$field
        }
        return $fields
    }
    $connection=switch ($driver) {
        'ps5-wired-dualsense-edge' {'USB'}
        'ps5-bluetooth-dualsense-edge' {'Bluetooth'}
        'ps5-wired-dualsense' {'USB'}
        'ps5-bluetooth-dualsense' {'Bluetooth'}
        'ps4-hid' {'USB'} # PS4 protocol uses logical Report ID 1 on USB and Bluetooth.
        default {if(@($actualFields).Count){return @($actualFields)};throw "No verified field catalog for input driver '$driver'. Mapping edits are disabled until its standard HID field catalog is added."}
    }
    $input=@((Get-MapperUiCatalog 'dse-input-fields.json').inputs | Where-Object connection -eq $connection)[0]
    if (!$input) {throw "Sony $connection field catalog missing"}
    if($driver -like 'ps5-*-dualsense-edge') {return @($input.fields)}
    if($driver -like 'ps5-*-dualsense') {
        # ps5_dse.cpp:dse_description(false, bluetooth) retains the first 13
        # buttons, six axes, hat, touch and sensors with these same logical IDs.
        return @($input.fields | Where-Object {$_.semantic -notlike 'edge_extra_*'})
    }
    # ps4.cpp:ps4_description declares the same gamepad collection, axis
    # usages, hat and sensor usages with logical Report ID 1. Its button
    # channel order differs from PS5 after the four face buttons.
    $buttonOrder=@('cross','circle','square','triangle','L1','R1','create','options',
                   'left_stick_click','right_stick_click','ps','touchpad_click')
    $sony=@($input.fields)
    $fields=@()
    for($index=0;$index -lt $buttonOrder.Count;$index++){
        $field=@($sony | Where-Object semantic -eq $buttonOrder[$index])[0] |
            ConvertTo-Json -Depth 20 | ConvertFrom-Json
        $field.usage=$index+1;$field.report_id=1
        $fields+=,$field
    }
    foreach($field in $sony | Where-Object {$_.semantic -in @('left_stick_x','left_stick_y','right_stick_x','right_stick_y','L2_analog','R2_analog','dpad_hat','gyro_x','gyro_y','gyro_z','accel_x','accel_y','accel_z','finger_0_contact','finger_1_contact','finger_0_x','finger_0_y','finger_1_x','finger_1_y','finger_0_contact_id','finger_1_contact_id')}){
        $copy=$field | ConvertTo-Json -Depth 20 | ConvertFrom-Json
        $copy.report_id=1
        if($copy.semantic -in @('finger_0_y','finger_1_y')){$copy.logical_range=@(0,941)}
        $fields+=,$copy
    }
    return $fields
}
function Test-MapperUiTriggerSource([string]$semantic) {
    return $semantic -in @('L2_analog','R2_analog','ZL_axis','ZR_axis','LT_analog','RT_analog')
}
function Get-MapperUiPersonaFields([string]$persona) {
    if($persona -eq 'switch-pro-source-follow'){$persona='switch-pro'}
    if($persona -eq 'switch2-pro-controller-composite-source-follow'){$persona='switch2-pro-controller-composite'}
    $catalog=Get-MapperUiCatalog 'virtual-output-fields.json'
    $found=@($catalog.personas | Where-Object profile_id -eq $persona)[0]
    if (!$found) {throw "Unknown or unverified output persona '$persona'"}
    return @($found.writable_descriptor_fields | Where-Object { ($_.semantic -notmatch '^(vendor_|unassigned_|combined_)' -or ($persona -eq 'dualsense-edge' -and $_.semantic -in @('vendor_button_occurrence_1','vendor_button_occurrence_2','vendor_button_occurrence_3','vendor_button_occurrence_4'))) })
}
function New-MapperUiGyroConfiguration {
    $configuration=[pscustomobject]@{filter_parameter_version=4;filter_parameters=(Get-MapperFilterParameters $null 4);filter_mode='raw';filter_peak_w=$false;filter_peak_stop=$false;mode='off';mouse=$false;joystick=$false;virtual_imu=$false;
        imu_game_space='trajectory';imu_response_h=1;imu_response_v=1;
        game_counts_per_360=0;natural_sensitivity_multiplier=1;rotation_gain=1;
        aim_mode='circular';legacy_projection_gain=1;horizontal_sensitivity=1;vertical_sensitivity=1;
        horizontal_deadzone_deg_s=$null;vertical_deadzone_deg_s=$null;
        horizontal_reduction_end_deg_s=$null;vertical_reduction_end_deg_s=$null;trajectory_shaping=@{};
        gyro_deadzone_deg_s=0;reduction_end_speed_deg_s=0;
        acceleration_min_speed_deg_s=20;acceleration_max_speed_deg_s=200;
        acceleration_max_multiplier=1;acceleration_curve_type='linear';acceleration_curve_strength=2;
        gyro_min_speed_deg_s=2;gyro_max_speed_deg_s=300;inner_radius=0;outer_radius=1;
        horizontal_sign=0;vertical_sign=0}
    $configuration.trajectory_shaping=Get-MapperUiCommonShaping $configuration
    return $configuration
}
function Get-MapperUiCommonShaping($gyro) {
    $shaping=@{gyro_deadzone_deg_s=[double]$gyro.gyro_deadzone_deg_s;
        reduction_end_speed_deg_s=[double]$gyro.reduction_end_speed_deg_s;
        acceleration_min_speed_deg_s=[double]$gyro.acceleration_min_speed_deg_s;
        acceleration_max_speed_deg_s=[double]$gyro.acceleration_max_speed_deg_s;
        acceleration_max_multiplier=[double]$gyro.acceleration_max_multiplier;
        acceleration_curve_type=[string]$gyro.acceleration_curve_type;
        acceleration_curve_strength=[double]$gyro.acceleration_curve_strength}
    if($null -ne $gyro.acceleration_segment_bends){$shaping.acceleration_segment_bends=@($gyro.acceleration_segment_bends)}
    if($null -ne $gyro.acceleration_control_point_smooth){$shaping.acceleration_control_point_smooth=[bool]$gyro.acceleration_control_point_smooth}
    if($null -ne $gyro.acceleration_boundary_smooth){$shaping.acceleration_boundary_smooth=[bool]$gyro.acceleration_boundary_smooth}
    if($null -ne $gyro.acceleration_control_point){$shaping.acceleration_control_point=@($gyro.acceleration_control_point)}
    return $shaping
}
function Initialize-MapperUiAimSettings($gyro) {
    if(!$gyro.PSObject.Properties['filter_parameter_version']){$gyro | Add-Member filter_parameter_version 1}
    if(!$gyro.PSObject.Properties['filter_parameters']){$gyro | Add-Member filter_parameters (Get-MapperFilterParameters $null $gyro.filter_parameter_version)}
    foreach($entry in @{filter_mode='raw';filter_peak_w=$false;filter_peak_stop=$false;imu_game_space='trajectory';imu_response_h=1;imu_response_v=1}.GetEnumerator()){
        if(!$gyro.PSObject.Properties[$entry.Key]){$gyro | Add-Member $entry.Key $entry.Value}
    }
    if(!$gyro.PSObject.Properties['aim_mode']){
        $gyro | Add-Member aim_mode 'circular'
        $gyro | Add-Member legacy_projection_gain ([double]$gyro.rotation_gain)
        foreach($axis in 'horizontal','vertical'){
            $gyro | Add-Member ("${axis}_sensitivity") ([double]$gyro.natural_sensitivity_multiplier)
            $gyro | Add-Member ("${axis}_deadzone_deg_s") $null
            $gyro | Add-Member ("${axis}_reduction_end_deg_s") $null
        }
        $gyro | Add-Member trajectory_shaping (Get-MapperUiCommonShaping $gyro)
    }
}
function Test-MapperUiVirtualImuPersona([string]$persona) {
    return $persona -in @('dualsense-edge','dualshock-4-v2','switch-pro-source-follow','switch2-pro-controller-composite-source-follow')
}
function Get-MapperUiSensorField([string]$driver,[string]$semantic,$actualFields=@()) {
    $field=@(Get-MapperUiInputFields $driver $actualFields | Where-Object semantic -eq $semantic)
    if($field.Count -ne 1){throw "Missing verified $semantic field for $driver"}
    return @{usage_page=$field[0].usage_page;usage=$field[0].usage;report_id=$field[0].report_id;
        occurrence=$field[0].occurrence;collection_path=$field[0].collection_path}
}
function Get-MapperUiAxisTarget([string]$persona,[string]$semantic) {
    $found=@(Get-MapperUiPersonaFields $persona | Where-Object {$_.semantic -eq $semantic -and $_.target_kind -eq 'hid_axis'})
    if($found.Count -ne 1){throw "Persona '$persona' has no unique writable $semantic"}
    $f=$found[0]
    return @{kind='hid_axis';slot=0;hid=@{usage_page=$f.usage_page;usage=$f.usage;
        report_id=$f.report_id;occurrence=$f.occurrence;collection_path=$f.collection_path}}
}
function New-MapperUiConfiguration {
    return [pscustomobject]@{version=1;name='New mapping';output_persona='xbox-one-original';mappings=@();gyro=(New-MapperUiGyroConfiguration);touch=(New-MapperUiTouchConfiguration)}
}
function New-MapperUiTouchConfiguration {
    return [pscustomobject]@{enabled=$false;mode='whole';whole_touch=$null;whole_click=$null;
        left_touch=$null;middle_touch=$null;right_touch=$null;left_click=$null;middle_click=$null;right_click=$null}
}
function Move-MapperUiLegacyTouchActions($configuration) {
    if(!$configuration.touch){$configuration|Add-Member -NotePropertyName touch -NotePropertyValue (New-MapperUiTouchConfiguration) -Force}
    if($configuration.touch.enabled){return}
    # A disabled touch page can still contain a saved draft. Enabling it here
    # would change the effective mappings, so keep the legacy entries intact.
    foreach($name in @('whole_touch','whole_click','left_touch','middle_touch','right_touch','left_click','middle_click','right_click')){
        if($configuration.touch.$name){return}
    }
    $slots=@{touch_any='whole_touch';touchpad_click='whole_click';touch_left='left_touch';touch_middle='middle_touch';touch_right='right_touch'}
    $candidates=@($configuration.mappings|Where-Object {$slots.ContainsKey([string]$_.input)})
    if(!$candidates.Count){return}
    $modes=@($candidates|ForEach-Object {if($_.input -in @('touch_any','touchpad_click')){'whole'}else{'regions'}}|Select-Object -Unique)
    if($modes.Count -ne 1){return} # Both modes were previously live; preserve that behavior.
    $seen=@{}
    foreach($mapping in $candidates){
        $slot=$slots[[string]$mapping.input]
        if($seen.ContainsKey($slot) -or $mapping.target_type -notin @('keyboard','mouse_button','gamepad') -or
           $null -ne $mapping.speed -or $null -ne $mapping.threshold -or $configuration.touch.$slot){return}
        $seen[$slot]=$true
    }
    foreach($mapping in $candidates){
        $slot=$slots[[string]$mapping.input]
        $configuration.touch.$slot=[pscustomobject]@{target_type=$mapping.target_type;target=$mapping.target}
    }
    $configuration.touch.enabled=$true;$configuration.touch.mode=$modes[0]
    $configuration.mappings=@($configuration.mappings|Where-Object {-not $slots.ContainsKey([string]$_.input)})
}
function Assert-MapperUiConfiguration($configuration) {
    if ($configuration.version -ne 1 -or !$configuration.name -or $null -eq $configuration.output_persona -or $null -eq $configuration.mappings) {throw 'Invalid logical mapping configuration'}
    if($configuration.output_persona -isnot [string] -or $configuration.output_persona -notin @('none','dualsense-edge','dualshock-4-v2','xbox-360-wired','xbox-one-original','switch-pro-source-follow','switch2-pro-controller-composite-source-follow')){throw "Unsupported or ambiguous output Persona $($configuration.output_persona)"}
    if(@($configuration.PSObject.Properties.Name | Where-Object {$_ -in @('output_personas','virtual_outputs')}).Count){throw 'Multi-target logical configuration needs explicit conversion to one output Persona'}
    if($configuration.touch -and $configuration.touch.enabled -and $configuration.touch.mode -notin @('whole','regions','passthrough','custom')){throw 'Unsupported touch mode'}
    $ids=@{}
    foreach($mapping in $configuration.mappings) {
        if (!$mapping.id -or !$mapping.input -or !$mapping.target_type -or !$mapping.target) {throw 'Mapping needs id, input, target_type and target'}
        if ($ids.ContainsKey([string]$mapping.id)) {throw "Duplicate mapping ID $($mapping.id)"}
        $ids[[string]$mapping.id]=$true
        if ($mapping.target_type -notin @('keyboard','mouse_button','mouse_motion','mouse_wheel','gamepad')) {throw "Unsupported target type $($mapping.target_type)"}
    }
}
function ConvertTo-MapperUiProfile($configuration,[string]$driver,$actualFields=@()) {
    Assert-MapperUiConfiguration $configuration
    $inputs=@(Get-MapperUiSourceFields $driver $actualFields)
    # UI composites add aliases to existing fields, never fabricate HID sources.
    foreach($pair in @($configuration.input_axis_pairs)){
        if($null -eq $pair){continue}
        if($pair.id -notmatch '^layout_[0-9]+_stick$' -or $pair.x -eq $pair.y){throw 'Invalid composite stick'}
        foreach($component in 'x','y'){
            $found=@($inputs|Where-Object {$_.semantic -eq $pair.$component -and $_.source_kind -eq 'axis'})
            if($found.Count -ne 1 -or (Test-MapperUiTriggerSource $found[0].semantic)){throw 'Composite stick requires two available signed axes'}
            $alias=$found[0].PSObject.Copy();$alias.semantic=$pair.id+'_'+$component
            if(@($inputs|Where-Object semantic -eq $alias.semantic).Count){throw 'Duplicate composite stick'}
            $inputs+=,$alias
        }
    }
    $outputs=if($configuration.output_persona -eq 'none'){@()}else{@(Get-MapperUiPersonaFields $configuration.output_persona)}
    if($configuration.touch.enabled){
        $persona=@((Get-MapperUiCatalog 'virtual-output-fields.json').personas|Where-Object profile_id -eq $configuration.output_persona)[0]
        $outputs+=@($persona.raw_compatibility_fields|Where-Object {$_.semantic -match '^finger_\d+_(contact|tracking_id|x|y)$'})
    }
    $bindings=@();$id=0;$hasVirtual=$false
    $expanded=@()
    $configured=@($configuration.mappings)
    if($configuration.touch.enabled -and $configuration.touch.mode -eq 'passthrough'){
        if($configuration.output_persona -notin @('dualsense-edge','dualshock-4-v2')){throw 'Touch passthrough requires DualSense or DualShock output'}
        foreach($finger in 0,1){foreach($part in 'contact','contact_id','x','y'){
            $configured+=,[pscustomobject]@{input="finger_${finger}_${part}";target_type='gamepad';target=$(if($part -eq 'contact_id'){"finger_${finger}_tracking_id"}else{"finger_${finger}_${part}"})}
        }}
        $configured+=,[pscustomobject]@{input='touchpad_click';target_type='gamepad';target='touchpad_click'}
    }
    if($configuration.touch -and $configuration.touch.enabled -and $configuration.touch.mode -in @('whole','regions')){
        $names=if($configuration.touch.mode -eq 'whole'){@('whole_touch','whole_click')}else{@('left_touch','middle_touch','right_touch','left_click','middle_click','right_click')}
        foreach($name in $names){
            $action=$configuration.touch.$name
            if(!$action -or $action.target_type -eq 'none'){continue}
            if($action.target_type -notin @('keyboard','mouse_button','gamepad')){throw "Touch action $name requires a digital target"}
            $semantic=switch($name){'whole_touch'{'touch_any'} 'whole_click'{'touchpad_click'} default{"touch_$name"}}
            $configured+=,[pscustomobject]@{input=$semantic;target_type=$action.target_type;target=$action.target}
        }
    }
    if($configuration.touch.enabled -and $configuration.touch.regions){$configured+=@(Expand-MapperTouchRegions $configuration.touch.regions ([bool]$configuration.touch.allowOverlap))}
    foreach($mapping in $configured) {
        $firstExpanded=$expanded.Count
        if($mapping.input -match '^(left|right|layout_[0-9]+)_stick$') {
            if($mapping.advanced.stick.mode -eq 'flick') {
                if($mapping.target_type -ne 'mouse_motion' -or $mapping.target -ne 'xy'){throw 'Flick Stick 需要选择鼠标移动 X/Y 作为目标。'}
                $expanded+=[pscustomobject]@{input="$($mapping.input)_x";target_type='mouse_motion';target='x';speed=500}
            } elseif($mapping.target_type -eq 'gamepad' -and $mapping.target -in @('left_stick','right_stick')) {
                foreach($axis in @('x','y')){$expanded+=[pscustomobject]@{input="$($mapping.input)_$axis";target_type='gamepad';target="$($mapping.target)_$axis";speed=$null}}
            } elseif($mapping.target_type -eq 'gamepad' -and $mapping.target -match '^(left|right)_stick_([xy])$') {
                $component=$Matches[2]
                $expanded+=[pscustomobject]@{input="$($mapping.input)_$component";target_type='gamepad';target=$mapping.target;speed=$null}
            } elseif($mapping.target_type -eq 'mouse_motion' -and $mapping.target -eq 'xy') {
                foreach($axis in @('x','y')){$expanded+=[pscustomobject]@{input="$($mapping.input)_$axis";target_type='mouse_motion';target=$axis;speed=$mapping.speed}}
            } elseif($mapping.target_type -eq 'keyboard' -and $mapping.target -in @('WASD','Arrows')) {
                $keys=if($mapping.target -eq 'WASD'){@(65,68,87,83)}else{@(37,39,38,40)}
                $axes=@('x','x','y','y');$directions=@(-1,1,-1,1)
                for($part=0;$part -lt 4;$part++){
                    $expanded+=[pscustomobject]@{input="$($mapping.input)_$($axes[$part])";target_type='keyboard';target=[string]$keys[$part];speed=$null;axis_direction=$directions[$part];threshold=$mapping.threshold}
                }
            } else {throw "Whole stick requires a whole stick, X/Y mouse or explicit four-direction keyboard target: $($mapping.input)"}
        } else {$expanded+=$mapping}
        if($mapping.advanced){for($part=$firstExpanded;$part -lt $expanded.Count;$part++){
            $expanded[$part]|Add-Member -NotePropertyName advanced -NotePropertyValue $mapping.advanced -Force
        }}
    }
    foreach($mapping in $expanded) {
        $directions=@{dpad_up=1;dpad_right=2;dpad_down=4;dpad_left=8}
        $sourceMask=$directions[[string]$mapping.input]
        $targetMask=$directions[[string]$mapping.target]
        if($targetMask -and @($outputs|Where-Object semantic -eq $mapping.target).Count){$targetMask=0}
        $inputSemantic=if($sourceMask){'dpad_hat'}else{$mapping.input}
        $targetSemantic=if($targetMask){'dpad_hat'}else{$mapping.target}
        $zone=@{touch_any='any';touch_left='left';touch_middle='middle';touch_right='right';
            touch_left_touch='left';touch_middle_touch='middle';touch_right_touch='right';
            touch_left_click='left';touch_middle_click='middle';touch_right_click='right'}[[string]$mapping.input]
        if($zone){
            if(!$mapping.touch_action -and $mapping.target_type -notin @('gamepad','keyboard','mouse_button')){throw 'Touch region requires a digital output target'}
            $click=([string]$mapping.input -like 'touch_*_click') -or $mapping.touch_action.mode -eq 'click'
            $sourceField=[pscustomobject]@{source_kind='touch_region';semantic=$mapping.input}
            $source=@{kind=$(if($click){'touch_click_region'}else{'touch_region'});zone=$zone}
            if($click){$source.hid=Get-MapperUiSensorField $driver 'touchpad_click' $actualFields}
        }else{
            # Legacy touch bindings remain compilable, although new touch
            # actions are edited only on the touch page.
            $pool=if($mapping.input -match '^finger_\d+_(contact|contact_id|x|y|id)$' -or $mapping.input -eq 'touchpad_click'){
                @(Get-MapperUiInputFields $driver $actualFields)
            }else{$inputs}
            $matches=@($pool | Where-Object semantic -eq $inputSemantic)
            if ($matches.Count -ne 1) {throw "Input '$($mapping.input)' is unavailable or ambiguous for $driver"}
            $sourceField=$matches[0]
            if($mapping.input -match '^finger_\d+_contact_id$'){$sourceField=$sourceField|ConvertTo-Json -Depth 20|ConvertFrom-Json;$sourceField.source_kind='axis'}
            $source=@{kind=$sourceField.source_kind;hid=@{usage_page=$sourceField.usage_page;usage=$sourceField.usage;report_id=$sourceField.report_id;occurrence=$sourceField.occurrence;collection_path=$sourceField.collection_path}}
            if ($sourceField.source_kind -eq 'hat') { $source.hat_mask=if($sourceMask){$sourceMask}else{1}; if(!$sourceMask -and !($mapping.target_type -eq 'gamepad' -and $mapping.target -eq 'dpad_hat')){throw 'Whole hat source requires explicit direction'} }
        }
        $target=$null;$axisMotion=$null;$processing=$null;$axisDigital=$null
        $threshold=0.55
        if($null -ne $mapping.threshold){$threshold=[double]$mapping.threshold}
        if([double]::IsNaN($threshold) -or [double]::IsInfinity($threshold) -or $threshold -le 0 -or $threshold -gt 1){throw 'Digital threshold must be in (0,1]'}
        if ($mapping.target_type -eq 'gamepad') {
            $matches=@($outputs | Where-Object {$_.semantic -eq $targetSemantic -or @($_.semantic_aliases) -contains $targetSemantic})
            if ($matches.Count -ne 1) {throw "Persona '$($configuration.output_persona)' has no unique writable '$($mapping.target)' field"}
            $field=$matches[0]
            $allowed=($sourceField.source_kind -in @('button','touch_region','touch_click_region') -and $field.target_kind -eq 'hid_button') -or
                     ((Test-MapperUiTriggerSource $sourceField.semantic) -and $field.target_kind -eq 'hid_button') -or
                     ($sourceField.source_kind -eq 'axis' -and $field.target_kind -eq 'hid_axis') -or
                     ($sourceField.source_kind -eq 'hat' -and $field.target_kind -eq 'hid_hat')
            if($sourceMask -and $field.target_kind -eq 'hid_button'){$allowed=$true}
            if($targetMask -and ($sourceField.source_kind -in @('button','hat','touch_region','touch_click_region') -or (Test-MapperUiTriggerSource $sourceField.semantic) -or $null -ne $mapping.axis_direction)){$allowed=$true}
            if($field.target_kind -eq 'hid_hat' -and !$targetMask -and $sourceMask){throw 'Select target hat direction'}
            if($sourceField.source_kind -eq 'axis' -and ($targetMask -or ($field.target_kind -eq 'hid_button' -and $null -ne $mapping.axis_direction))){
                if(!(Test-MapperUiTriggerSource $sourceField.semantic) -and $null -eq $mapping.axis_direction){throw 'Axis requires explicit direction'}
                $allowed=$true
                $domain=if(Test-MapperUiTriggerSource $sourceField.semantic){'unipolar'}else{'signed'}
                $direction=if($null -ne $mapping.axis_direction){[int]$mapping.axis_direction}else{1}
                if($direction -notin @(-1,1)){throw 'Invalid axis direction'}
                $axisDigital=@{domain=$domain;direction=$direction;threshold=$threshold}
            }
            if($mapping.touch_action.mode -in 'stick_x','stick_y' -and $field.target_kind -eq 'hid_axis'){$allowed=$true}
            if (!$allowed) {throw "Incompatible mapping $($mapping.input) -> $($mapping.target); analog-to-button needs explicit directional mode"}
            if($field.target_kind -eq 'hid_button' -and (Test-MapperUiTriggerSource $sourceField.semantic)){$axisDigital=@{domain='unipolar';direction=1;threshold=$threshold}}
            if($sourceField.source_kind -eq 'axis' -and $field.target_kind -eq 'hid_axis'){
                $sourceTrigger=Test-MapperUiTriggerSource $sourceField.semantic
                $targetTrigger=$field.semantic -in @('left_trigger','right_trigger')
                if($sourceTrigger -ne $targetTrigger -and !(!$sourceTrigger -and $targetTrigger -and $mapping.advanced.region -and $mapping.advanced.region_magnitude -and $mapping.advanced.stick)){throw "Axis domain mismatch: $($mapping.input) -> $($mapping.target). Trigger and stick semantics require explicit conversion."}
                if($sourceTrigger){
                    # Input Compatibility exposes every absolute HID axis as a signed
                    # -32768..32767 carrier. A released physical trigger is -32768;
                    # the established unipolar Processing contract maps that to
                    # target neutral 0 without changing stick displacement.
                    $processing=@{domain='unipolar';operations=@()}
                }
            }
            $target=@{kind=$field.target_kind;slot=0;hid=@{usage_page=$field.usage_page;usage=$field.usage;report_id=$field.report_id;occurrence=$field.occurrence;collection_path=$field.collection_path}}
            if($targetMask){$target.hat_mask=$targetMask}
            $hasVirtual=$true
        } elseif ($mapping.target_type -eq 'keyboard') {
            if (($sourceField.source_kind -notin @('button','hat','touch_region','touch_click_region') -and !(Test-MapperUiTriggerSource $sourceField.semantic) -and $null -eq $mapping.axis_direction) -or [int]$mapping.target -lt 1 -or [int]$mapping.target -gt 254) {throw 'Keyboard requires a button, touch region, trigger or explicit stick direction and key code 1..254'}
            if($sourceField.source_kind -eq 'axis'){
                $domain=if(Test-MapperUiTriggerSource $sourceField.semantic){'unipolar'}else{'signed'}
                $direction=if($null -ne $mapping.axis_direction){[int]$mapping.axis_direction}else{1}
                if($direction -notin @(-1,1)){throw 'Invalid stick direction'}
                $axisDigital=@{domain=$domain;direction=$direction;threshold=$threshold}
            }
            $target=@{kind='keyboard';code=[int]$mapping.target}
        } elseif ($mapping.target_type -eq 'mouse_wheel') {
            if($sourceField.source_kind -notin @('button','hat')){throw 'Wheel requires a digital source'}
            $steps=[double]$mapping.target
            if($steps -eq 0 -or [Math]::Truncate($steps) -ne $steps -or [Math]::Abs($steps) -gt 100){throw 'Wheel steps must be a nonzero integer from -100 to 100'}
            $target=@{kind='mouse_wheel';steps=[int]$steps}
        } elseif ($mapping.target_type -eq 'mouse_motion' -and $mapping.advanced.camera) {
            if($sourceField.source_kind -notin @('button','hat') -and !(Test-MapperUiTriggerSource $sourceField.semantic)){throw 'Camera actions require button or trigger'}
            $target=@{kind='mouse_motion';code=0}
            if(Test-MapperUiTriggerSource $sourceField.semantic){$axisDigital=@{domain='unipolar';direction=1;threshold=$threshold}}
        } elseif ($mapping.target_type -eq 'mouse_motion') {
            $speed=500.0
            if ($null -ne $mapping.speed) {$speed=[double]$mapping.speed}
            if ((!$mapping.touch_action -and $sourceField.source_kind -ne 'axis') -or $mapping.target -notin @('x','y') -or [double]::IsNaN($speed) -or [double]::IsInfinity($speed) -or $speed -le 0 -or $speed -gt 100000) {throw 'Mouse movement requires an axis, x/y target and finite speed in (0,100000] counts/s'}
            $target=@{kind='mouse_motion';code=0}
            $axisMotion=@{axis=$mapping.target;sign=1;counts_per_second=$speed;max_gap_ns=100000000}
        } else {
            if (($sourceField.source_kind -notin @('button','hat','touch_region','touch_click_region') -and !(Test-MapperUiTriggerSource $sourceField.semantic) -and $null -eq $mapping.axis_direction) -or [int]$mapping.target -lt 1 -or [int]$mapping.target -gt 5) {throw 'Mouse button requires a button, touch region or trigger source and code 1..5'}
            if(Test-MapperUiTriggerSource $sourceField.semantic){$axisDigital=@{domain='unipolar';direction=1;threshold=$threshold}}
            if($null -ne $mapping.axis_direction){$axisDigital=@{domain='signed';direction=1;threshold=$threshold}}
            $target=@{kind='mouse_button';code=[int]$mapping.target}
        }
        $id++
        $binding=@{id=$id;enabled=$true;priority=0;source=$source;target=$target;condition=@{mode='direct';threshold_ns=250000000;layer=$null;chord_buttons=@()};processing=$processing;axis_digital=$axisDigital;axis_motion=$axisMotion}
        if($mapping.touch_action){$binding.touch_action=$mapping.touch_action;$binding.axis_motion=$null}
        if($mapping.advanced.camera){$binding.camera_action=$mapping.advanced.camera}
        Add-MapperAdvancedProfileFields $binding $mapping $inputs $configuration
        $bindings+=$binding
    }
    $profile=@{schema_version=1;id=('ui-'+[guid]::NewGuid().ToString('N'));name=$configuration.name;basic_controls=@{layers=@();bindings=$bindings}}
    $gyro=$configuration.gyro
    if($gyro -and $gyro.mode -eq 'passthrough'){
        if(!$gyro.virtual_imu -or $gyro.mouse -or $gyro.joystick){throw 'RAW_IMU_REQUIRES_IMU_ONLY'}
        if(!(Test-MapperUiVirtualImuPersona $configuration.output_persona)){throw 'RAW_IMU_OUTPUT_UNSUPPORTED'}
        $templates=(Get-MapperUiCatalog 'gyro-profile-templates.json').templates
        $imu=(@($templates|Where-Object mode -eq 'quaternion_virtual_imu')[0].quaternion_motion_fragment).virtual_imu | ConvertTo-Json -Depth 30 | ConvertFrom-Json
        $imu.PSObject.Properties.Remove('aim_match')
        $profile.basic_controls.raw_imu=@(@{id=++$id;gyro_field=(Get-MapperUiSensorField $driver 'gyro_x' $actualFields);accel_field=(Get-MapperUiSensorField $driver 'accel_x' $actualFields);virtual_imu=$imu})
        $hasVirtual=$true
    }
    if($gyro -and $gyro.mode -eq 'posture'){
        $threshold=20.0;$hysteresis=5.0
        if($null -ne $gyro.posture_angle_deg){$threshold=[double]$gyro.posture_angle_deg}
        if($null -ne $gyro.posture_hysteresis_deg){$hysteresis=[double]$gyro.posture_hysteresis_deg}
        if([double]::IsNaN($threshold) -or [double]::IsInfinity($threshold) -or $threshold -le 0 -or $threshold -gt 90 -or [double]::IsNaN($hysteresis) -or [double]::IsInfinity($hysteresis) -or $hysteresis -le 0 -or $hysteresis -gt 90){throw 'POSTURE_THRESHOLDS_INVALID'}
        $window=2.0;if($null -ne $gyro.posture_window_seconds){$window=[double]$gyro.posture_window_seconds}
        if([double]::IsNaN($window) -or [double]::IsInfinity($window) -or $window -lt 1 -or $window -gt 5){throw 'POSTURE_WINDOW_INVALID'}
        $gyroField=Get-MapperUiSensorField $driver 'gyro_x' $actualFields
        foreach($entry in @($gyro.posture_entries)){
            if($entry.direction -notin @('pitch_up','pitch_down','roll_left','roll_right','yaw_left','yaw_right')){throw 'POSTURE_DIRECTION_INVALID'}
            $value=32767
            if($null -ne $entry.value){$value=[int]$entry.value}
            if($value -lt -32768 -or $value -gt 32767 -or $value -eq 0){throw 'POSTURE_VALUE_INVALID'}
            $target=$null
            if($entry.target_type -eq 'keyboard'){
                $code=0
                if(![int]::TryParse([string]$entry.target,[ref]$code)){
                    $key=([string]$entry.target).ToUpperInvariant()
                    if($key.Length -ne 1 -or $key -notmatch '^[A-Z0-9]$'){throw 'POSTURE_KEY_INVALID'}
                    $code=[int][char]$key
                }
                if($code -lt 1 -or $code -gt 254){throw 'POSTURE_KEY_INVALID'}
                $target=@{kind='keyboard';code=$code}
            }elseif($entry.target_type -in @('mouse_button','mousebutton')){
                $code=[int]$entry.target;if($code -lt 1 -or $code -gt 5){throw 'POSTURE_MOUSE_BUTTON_INVALID'}
                $target=@{kind='mouse_button';code=$code}
            }elseif($entry.target_type -in @('gamepad','padbutton','axis')){
                $mask=@{dpad_up=1;dpad_right=2;dpad_down=4;dpad_left=8}[[string]$entry.target]
                if($mask -and @($outputs|Where-Object semantic -eq $entry.target).Count){$mask=0}
                $semantic=if($mask){'dpad_hat'}else{[string]$entry.target}
                $matches=@($outputs|Where-Object {$_.semantic -eq $semantic -or @($_.semantic_aliases) -contains $semantic})
                if($matches.Count -ne 1){throw 'POSTURE_TARGET_UNAVAILABLE'}
                $f=$matches[0]
                if($f.target_kind -notin @('hid_button','hid_axis','hid_hat') -or ($f.target_kind -eq 'hid_hat' -and !$mask)){throw 'POSTURE_TARGET_INVALID'}
                if($f.semantic -in @('left_trigger','right_trigger') -and $value -lt 0){throw 'POSTURE_TRIGGER_VALUE_INVALID'}
                $target=@{kind=$f.target_kind;slot=0;hid=@{usage_page=$f.usage_page;usage=$f.usage;report_id=$f.report_id;occurrence=$f.occurrence;collection_path=$f.collection_path}}
                if($mask){$target.hat_mask=$mask}
                $hasVirtual=$true
            }else{throw 'POSTURE_TARGET_TYPE_INVALID'}
            $hold=$true;if($null -ne $entry.hold){$hold=[bool]$entry.hold}
            $profile.basic_controls.bindings+=@{id=++$id;enabled=$true;priority=0;source=@{kind='gyro';hid=$gyroField};target=$target;condition=@{mode='direct';threshold_ns=250000000;layer=$null;chord_buttons=@()};processing=$null;axis_digital=$null;axis_motion=$null;gyro=@{posture=@{direction=$entry.direction;threshold_deg=$threshold;hysteresis_deg=$hysteresis;window_seconds=$window;hold=$hold;value=$value}}}
        }
        foreach($side in @('left_stick','right_stick')){
            if(!$hasVirtual){continue}
            $x=Get-MapperUiAxisTarget $configuration.output_persona "${side}_x"
            $y=Get-MapperUiAxisTarget $configuration.output_persona "${side}_y"
            if(@($profile.basic_controls.bindings|Where-Object {$_.gyro.posture -and $_.target.kind -eq 'hid_axis' -and $_.target.hid.usage -in @($x.hid.usage,$y.hid.usage)}).Count){
                $profile.basic_controls.axis_compositions=@($profile.basic_controls.axis_compositions|Where-Object {$_})+@(@{strategy='vector_sum_radial_clamp';x=$x;y=$y})
            }
        }
    }
    if($gyro -and $gyro.mode -notin @('off','passthrough','posture')){
        foreach($sign in @('horizontal_sign','vertical_sign')){
            if($null -ne $gyro.$sign -and [int]$gyro.$sign -notin @(-1,0,1)){throw "$sign must be -1, 0 (Profile default) or 1"}
        }
        if($gyro.mode -in @('dynamic_ray','dynamic_ray_local_pitch')){throw '旧动态射线模式已停用，请在陀螺仪页重新选择模式。'}
        if($gyro.mode -notin @('simple','gravity_ray','space_usb_latitude','space_local_pitch') -or !($gyro.mouse -or $gyro.joystick -or $gyro.virtual_imu)){
            throw 'Gyro requires Simple or Gravity-Ray mode and at least one output'}

        if($gyro.mouse -and ([double]::IsNaN([double]$gyro.game_counts_per_360) -or [double]::IsInfinity([double]$gyro.game_counts_per_360) -or [double]$gyro.game_counts_per_360 -le 0)){
            throw 'Gyro Mouse requires an actual positive game Counts/360 value'}
        $gyro=$gyro.PSObject.Copy()
        Initialize-MapperUiAimSettings $gyro
        $matched=$gyro.virtual_imu -and $gyro.imu_game_space -ne 'trajectory'
        if($gyro.virtual_imu){
            if(!(Test-MapperUiVirtualImuPersona $configuration.output_persona)){throw '当前虚拟目标不支持六轴输出。'}
            if(!$matched -and $gyro.mode -eq 'simple'){throw 'Simple Gyro 的 Virtual IMU 需要目标瞄准反求。'}
            $templates=(Get-MapperUiCatalog 'gyro-profile-templates.json').templates
            $imu=(@($templates|Where-Object mode -eq 'quaternion_virtual_imu')[0].quaternion_motion_fragment).virtual_imu |
                ConvertTo-Json -Depth 30 | ConvertFrom-Json
            if($matched){
                if($gyro.imu_game_space -notin 'local_yaw','local_roll','world','player'){throw '请选择目标游戏空间算法。'}
                foreach($value in $gyro.imu_response_h,$gyro.imu_response_v){
                    if(!( [double]$value) -or [double]::IsNaN($value) -or [double]::IsInfinity($value)){throw '游戏响应必须是非零有限数。'}
                }
                $imu | Add-Member aim_match @{game_space=$gyro.imu_game_space;horizontal_response=$gyro.imu_response_h;vertical_response=$gyro.imu_response_v}
            }
            $hasVirtual=$true
        }
        $common=Get-MapperUiCommonShaping $gyro
        $aim=@{mode=$gyro.aim_mode;common=$common;
            horizontal_sensitivity=[double]$gyro.horizontal_sensitivity;vertical_sensitivity=[double]$gyro.vertical_sensitivity}
        if($gyro.aim_mode -ne 'circular'){
            $common.gyro_deadzone_deg_s=0;$common.reduction_end_speed_deg_s=0
            foreach($axis in 'horizontal','vertical'){
                foreach($suffix in 'deadzone_deg_s','reduction_end_deg_s'){
                    $key="${axis}_$suffix"
                    $fallback=if($suffix -eq 'deadzone_deg_s'){$gyro.gyro_deadzone_deg_s}else{$gyro.reduction_end_speed_deg_s}
                    $aim[$key]=if($null -eq $gyro.$key){[double]$fallback}else{[double]$gyro.$key}
                }
            }
        }
        if($aim.mode -eq 'elliptical' -and (($aim.horizontal_reduction_end_deg_s -eq 0) -ne ($aim.vertical_reduction_end_deg_s -eq 0))){
            throw 'Elliptical 的水平和垂直缩减结束速度必须同时启用，或同时设为 0。要只关闭一个方向，请选 Per Axis。'
        }
        $mouse=@{game_counts_per_360=[double]$gyro.game_counts_per_360;natural_sensitivity_multiplier=1}
        $stick=@{gyro_min_speed_deg_s=[double]$gyro.gyro_min_speed_deg_s;
            gyro_max_speed_deg_s=[double]$gyro.gyro_max_speed_deg_s;
            inner_radius=[double]$gyro.inner_radius;outer_radius=[double]$gyro.outer_radius}
        if($gyro.joystick){
            if($null -ne $gyro.game_response){$stick.game_response=$gyro.game_response}
            $stickX=Get-MapperUiAxisTarget $configuration.output_persona 'right_stick_x'
            $stickY=Get-MapperUiAxisTarget $configuration.output_persona 'right_stick_y'
            $hasVirtual=$true
            if(@($bindings | Where-Object {$_.target.kind -eq 'hid_axis' -and
                ($_.target.hid.usage -eq $stickX.hid.usage -or $_.target.hid.usage -eq $stickY.hid.usage)}).Count -gt 0){
                $profile.basic_controls.axis_compositions=@(@{strategy='vector_sum_radial_clamp';x=$stickX;y=$stickY})
            }
        }
        if($gyro.mode -eq 'simple'){
            $template=Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\profiles\gyro-test-dse-usb.json') -Raw -Encoding UTF8|ConvertFrom-Json
            $index=if($gyro.mouse){0}else{1}
            $binding=$template.basic_controls.bindings[$index]|ConvertTo-Json -Depth 30|ConvertFrom-Json
            $binding.source=@{kind='gyro';hid=(Get-MapperUiSensorField $driver 'gyro_x' $actualFields)}
            $binding.id=++$id;$binding.enabled=$true
            $binding.gyro | Add-Member aim_shaping $aim
            $binding.gyro | Add-Member filter (ConvertTo-MapperFilterDocument $gyro)
            foreach($sign in @('horizontal_sign','vertical_sign')){if($gyro.$sign){$binding.gyro.$sign=[int]$gyro.$sign}}
            if($matched){
                $binding.gyro | Add-Member virtual_imu $imu
                if(!$gyro.mouse -and !$gyro.joystick){
                    $binding.target=$imu.gyro_x_target
                    foreach($key in 'joystick_mapping','joystick_x_target','joystick_y_target'){$binding.gyro.PSObject.Properties.Remove($key)}
                }
            }
            if($gyro.mouse){$binding.gyro.mouse_mapping=$mouse}
            if($gyro.joystick){
                if($gyro.mouse){$binding.gyro | Add-Member joystick_x_target $stickX}
                else{$binding.target=$stickX}
                $binding.gyro | Add-Member -NotePropertyName joystick_y_target -NotePropertyValue $stickY -Force
                $binding.gyro | Add-Member -NotePropertyName joystick_mapping -NotePropertyValue $stick -Force
            }
            $bindings+=,$binding
            $profile.basic_controls.bindings=$bindings
        }else{
            $templates=(Get-MapperUiCatalog 'gyro-profile-templates.json').templates
            $templateMode=if($gyro.mouse -or ($matched -and !$gyro.joystick)){'gravity_ray_mouse'}elseif($gyro.joystick){'gravity_ray_virtual_joystick'}else{'quaternion_virtual_imu'}
            $motion=(@($templates | Where-Object mode -eq $templateMode)[0].quaternion_motion_fragment)|ConvertTo-Json -Depth 30|ConvertFrom-Json
            if($matched -and !$gyro.mouse -and !$gyro.joystick){
                $motion.laser_pointer.target='virtual_imu'
                $motion.PSObject.Properties.Remove('mouse_mapping')
            }
            if($gyro.mode -in @('space_usb_latitude','space_local_pitch')){
                if(!$motion.laser_pointer){throw '空间瞄准需要选择鼠标或虚拟摇杆。仅输出 Virtual IMU 时请选择 Gravity-Ray。'}
                $motion.laser_pointer | Add-Member -NotePropertyName space_strategy -NotePropertyValue $gyro.mode
            }
            $motion.gyro_field=Get-MapperUiSensorField $driver 'gyro_x' $actualFields
            $motion.accel_field=Get-MapperUiSensorField $driver 'accel_x' $actualFields
            $motion.rotation_gain=[double]$gyro.rotation_gain
            if($motion.laser_pointer){foreach($sign in @('horizontal_sign','vertical_sign')){if($gyro.$sign){$motion.laser_pointer.$sign=[int]$gyro.$sign}}}
            $motion | Add-Member -NotePropertyName shaping -NotePropertyValue $gyro.trajectory_shaping -Force
            if($matched){
                $motion.rotation_gain=1
                $motion.PSObject.Properties.Remove('shaping')
            }
            if($gyro.mouse -or $gyro.joystick -or $matched){
                if($gyro.legacy_projection_gain -ne 1){$aim.legacy_projection_gain=$gyro.legacy_projection_gain}
                $motion | Add-Member aim_shaping $aim
            }
            if($gyro.mouse){$motion.mouse_mapping=$mouse}
            if($gyro.joystick){
                $motion | Add-Member -NotePropertyName joystick_mapping -NotePropertyValue $stick -Force
                $motion | Add-Member -NotePropertyName joystick_x_target -NotePropertyValue $stickX -Force
                $motion | Add-Member -NotePropertyName joystick_y_target -NotePropertyValue $stickY -Force
            }
            if($gyro.virtual_imu){
                $motion | Add-Member -NotePropertyName virtual_imu -NotePropertyValue $imu -Force
                $hasVirtual=$true
            }
            if($gyro.mouse -or $gyro.joystick -or $matched){
                $motion | Add-Member -Force NoteProperty filter (ConvertTo-MapperFilterDocument $gyro)
            }elseif($gyro.filter_mode -ne 'raw'){
                throw '二维滤波需要鼠标、摇杆或 Aim-Matched 输出；原生三维轨迹不经过二维滤波，设置已保留。'
            }
            $profile.basic_controls.quaternion_motions=@($motion)
        }
    }
    # Touch and physical sticks are independent producers of the same vector.
    # Explicit target composition avoids an idle earlier binding winning forever.
    foreach($side in @('left_stick','right_stick')) {
        if(@($configured | Where-Object {$_.touch_action.mode -eq 'stick_x' -and $_.target -eq "${side}_x"}).Count){
            $sx=Get-MapperUiAxisTarget $configuration.output_persona "${side}_x"
            $sy=Get-MapperUiAxisTarget $configuration.output_persona "${side}_y"
            if(!@($profile.basic_controls.axis_compositions | Where-Object {$_.x.hid.usage -eq $sx.hid.usage -and $_.x.hid.usage_page -eq $sx.hid.usage_page}).Count){
                $profile.basic_controls.axis_compositions=@($profile.basic_controls.axis_compositions | Where-Object {$_})+@(@{strategy='vector_sum_radial_clamp';x=$sx;y=$sy})
            }
        }
    }
    if ($hasVirtual) {$profile.virtual_outputs=@(@{slot=0;profile_id=$configuration.output_persona})}
    return $profile
}
function Get-MapperUiConfigurationDirectory {
    $path=Join-Path ([Environment]::GetFolderPath('ApplicationData')) 'MapperV1\Configurations'
    [IO.Directory]::CreateDirectory($path) | Out-Null
    return $path
}
function Assert-MapperUiConfigurationPath([string]$path) {
    $directory=Get-MapperUiConfigurationDirectory
    $full=[IO.Path]::GetFullPath($path)
    if (![string]::Equals([IO.Path]::GetDirectoryName($full).TrimEnd('\'),$directory.TrimEnd('\'),[StringComparison]::OrdinalIgnoreCase)) {throw 'Logical configurations must be stored in the user configuration directory'}
    return $full
}
function Save-MapperUiConfiguration($configuration,[string]$path,[bool]$backupOriginal=$false) {
    Assert-MapperUiConfiguration $configuration
    $full=Assert-MapperUiConfigurationPath $path
    $json=ConvertTo-Json -InputObject $configuration -Depth 30
    $temporary=$full+'.tmp-'+[guid]::NewGuid().ToString('N')
    try {
        [IO.File]::WriteAllText($temporary,$json,(New-Object System.Text.UTF8Encoding($false)))
        if($backupOriginal -and (Test-Path -LiteralPath $full -PathType Leaf)){
            $backup=$full+'.before-touch-migration-'+[guid]::NewGuid().ToString('N')+'.bak'
            [IO.File]::Copy($full,$backup,$false)
        }
        Move-Item -LiteralPath $temporary -Destination $full -Force
    }
    finally {if(Test-Path -LiteralPath $temporary){Remove-Item -LiteralPath $temporary}}
}
