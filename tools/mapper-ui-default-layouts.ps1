# FreeInput presentation presets over exact standard HID field selectors.
# Names are application preferences; translation and report parsing do not use them.
function Get-MapperUiCatalogInputFields([string]$driver,$actualFields=@()) {
    if($driver -in @('sdl-luna-hid','sdl-stadia-hid')) {
        $buttons=@('face_a','face_b','face_x','face_y','L1','R1','back','start','left_stick_click','right_stick_click','guide')
        $axes=@{48='left_stick_x';49='left_stick_y';51='right_stick_x';52='right_stick_y';50='LT_analog';53='RT_analog'}
        foreach($field in $actualFields){
            $copy=$field.PSObject.Copy()
            $root=$field.collection_path[0]
            if($field.report_id -eq 1 -and $field.occurrence -eq 0 -and $field.collection_path.Count -eq 1 -and $root.usage_page -eq 1 -and $root.usage -eq 5 -and $root.instance -eq 0){
                if($field.source_kind -eq 'button' -and $field.usage_page -eq 9 -and $field.usage -ge 1 -and $field.usage -le $buttons.Count){$copy.semantic=$buttons[$field.usage-1]}
                elseif($field.source_kind -eq 'axis' -and $field.usage_page -eq 1 -and $axes.ContainsKey([int]$field.usage)){
                    $copy.semantic=$axes[[int]$field.usage]
                    if($copy.semantic -in @('LT_analog','RT_analog')){$copy.neutral=$field.logical_range[0]}
                }elseif($field.source_kind -eq 'hat' -and $field.usage_page -eq 1 -and $field.usage -eq 57){$copy.semantic='dpad_hat'}
            }
            $copy
        }
        return
    }
    if($driver -in @('flydigi-hid','gamesir-enhanced-hid') -or $driver -like 'switch2-*') {
        # Presentation policy owned by FreeInput. A shared receiver is not a
        # model identity: its 23-channel legacy layout stays explicitly numbered.
        $buttons=@($actualFields | Where-Object {$_.source_kind -eq 'button' -and $_.usage_page -eq 9})
        $names=@();$axes=@('left_stick_x','left_stick_y','right_stick_x','right_stick_y','LT_analog','RT_analog')
        if($driver -eq 'gamesir-enhanced-hid'){
            $names=@('face_a','face_b','face_x','face_y','L1','R1','back','start','left_stick_click','right_stick_click','guide','capture','L4','R4','L5','R5')
            if($buttons.Count -eq 23){$names+=@('L6','R6','L7','R7','L8')}
            $names+=@('LT_digital','RT_digital')
        }elseif($driver -eq 'flydigi-hid'){
            if($buttons.Count -ne 23){
                $names=@('face_a','face_b','face_x','face_y','L1','R1','back','start','left_stick_click','right_stick_click','guide','M1','M2','M3','M4')
                # Uncertain extra roles remain numbered; the layout editor can
                # name/group them without changing field selectors.
            }else{$axes=@('axis_1','axis_2','axis_3','axis_4','axis_5','axis_6')}
        }else{
            $axes=@('left_stick_x','left_stick_y','right_stick_x','right_stick_y','ZL_axis','ZR_axis')
            if(@($actualFields|Where-Object source_kind -eq 'axis').Count -eq 2 -and !@($actualFields|Where-Object source_kind -eq 'hat').Count){$axes=@('right_stick_x','right_stick_y')}
        }
        foreach($field in $actualFields){
            $copy=$field.PSObject.Copy()
            if($field.report_id -eq 1 -and $field.occurrence -eq 0 -and $field.collection_path.Count -eq 1 -and $field.collection_path[0].usage_page -eq 1 -and $field.collection_path[0].usage -eq 5){
                if($field.source_kind -eq 'button' -and $field.usage_page -eq 9){
                    $copy.semantic=if($field.usage -ge 1 -and $field.usage -le $names.Count){$names[$field.usage-1]}elseif($driver -eq 'flydigi-hid'){'button_'+$field.usage}else{$field.semantic}
                }elseif($field.source_kind -eq 'axis' -and $field.usage_page -eq 1){
                    $index=[Array]::IndexOf(@(48,49,51,52,50,53),[int]$field.usage)
                    if($index -ge 0 -and $index -lt $axes.Count){$copy.semantic=$axes[$index];if($copy.semantic -in @('LT_analog','RT_analog','ZL_axis','ZR_axis')){$copy.neutral=$field.logical_range[0]}}
                }elseif($field.source_kind -eq 'hat'){$copy.semantic='dpad_hat'}
            }
            $copy
        }
        return
    }
    if($driver -eq 'joycon-pair'){
        if(!@($actualFields).Count){throw 'Joy-Con Pair requires the combined descriptor of both selected members'}
        foreach($field in $actualFields){
            $copy=$field.PSObject.Copy()
            $right=$field.collection_path[0].instance -eq 1
            if($field.source_kind -eq 'button'){
                $copy.semantic="$(if($right){'right'}else{'left'})_button_$($field.usage)"
            }elseif($field.source_kind -eq 'hat'){$copy.semantic='dpad_hat'}
            elseif($field.source_kind -eq 'axis' -and $field.usage_page -eq 1 -and $field.usage -in @(48,49)){
                $copy.semantic="$(if($right){'right'}else{'left'})_stick_$(if($field.usage -eq 48){'x'}else{'y'})"
            }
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
