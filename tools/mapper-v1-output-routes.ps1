function Get-MapperV1OutputRoutes($profile) {
    $bindings = @($profile.basic_controls.bindings | Where-Object { $_.enabled })
    $motions = @($profile.basic_controls.quaternion_motions)
    $desktop = @($bindings | Where-Object {
        $_.target.kind -in @('keyboard','mouse_button','mouse_motion','mouse_wheel')
    }).Count -gt 0
    $desktop = $desktop -or @($motions | Where-Object { $null -ne $_.mouse_mapping -or $_.laser_pointer.target -eq 'mouse' }).Count -gt 0
    $virtual = @($bindings | Where-Object {
        $_.target.kind -in @('hid_button','hid_axis','hid_hat','sensor_field',
            'hid_relative_axis','gamepad_button','gamepad_axis','gamepad_hat') -or $null -ne $_.gyro.joystick_mapping -or $null -ne $_.gyro.virtual_imu
    }).Count -gt 0
    $virtual = $virtual -or @($motions | Where-Object {
        $null -ne $_.joystick_mapping -or $_.laser_pointer.target -eq 'joystick' -or $null -ne $_.virtual_imu
    }).Count -gt 0
    return [pscustomobject]@{ Desktop = [bool]$desktop; Virtual = [bool]$virtual }
}

function Resolve-MapperV1VirtualOutputs($profile, [string]$requestedProfile) {
    $outputs = @($profile.virtual_outputs | Where-Object { $null -ne $_ })
    if (!$outputs.Count) {
        return [pscustomobject]@{ Primary = $requestedProfile; Outputs = @() }
    }
    if ($requestedProfile -and @($outputs | Where-Object { $_.profile_id -eq $requestedProfile }).Count -eq 0) {
        $available = ($outputs | ForEach-Object { "slot=$($_.slot):$($_.profile_id)" }) -join ', '
        throw "Selected virtual target $requestedProfile conflicts with Profile outputs: $available. Select a listed target or load a compatible Profile."
    }
    $primary = if ($requestedProfile) { $requestedProfile } else { [string]$outputs[0].profile_id }
    return [pscustomobject]@{ Primary = $primary; Outputs = $outputs }
}
