$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root/tools/mapper-ui-profile.ps1"
. "$root/tools/mapper-ui-device-state.ps1"
function Field([string]$kind,[int]$usage,[int]$index,[int]$side=0){
 $page=if($kind -eq 'button'){9}else{1}
 ConvertFrom-MapperUiFieldRow "logical_field=test kind=$kind page=$page usage=$usage report=1 occurrence=0 collection=1:5:$side min=-32768 max=32767 null=0 index=$index channel=$index"
}
$fields=@((Field button 1 0),(Field axis 48 1),(Field axis 49 2),(Field axis 50 3),(Field hat 57 4))
$before=$fields|ConvertTo-Json -Depth 15 -Compress
foreach($driver in 'sdl-luna-hid','sdl-stadia-hid'){
 $named=@(Get-MapperUiInputFields $driver $fields)
 if(($named.semantic -join ',') -ne 'face_a,left_stick_x,left_stick_y,LT_analog,dpad_hat'){throw "$driver preset mismatch"}
 if($named[3].neutral -ne -32768){throw 'Trigger neutral lost'}
 for($i=0;$i -lt $fields.Count;$i++){
  foreach($property in 'usage_page','usage','report_id','occurrence','channel'){
   if($named[$i].$property -ne $fields[$i].$property){throw "Preset changed input identity $property"}
  }
 }
}
if(($fields|ConvertTo-Json -Depth 15 -Compress) -ne $before){throw 'Preset mutated raw descriptor fields'}
$raw=@(Get-MapperUiInputFields 'generic-hid' $fields)
if($raw[1].semantic -ne 'generic_axis_1'){throw 'Generic HID acquired a model preset'}
$other=@((Field axis 48 1));$other[0].report_id=2
if(@(Get-MapperUiInputFields 'sdl-luna-hid' $other)[0].semantic -ne 'generic_axis_1'){throw 'Mismatching report received a preset'}
foreach($driver in 'switch-pro-usb','switch-pro-bt'){
 $named=@(Get-MapperUiInputFields $driver @((Field axis 48 0),(Field axis 50 1)))
 if($named[0].semantic -ne 'left_stick_x' -or $named[1].semantic -ne 'ZL_axis'){throw 'Switch old profile names changed'}
}
$pair=@(Get-MapperUiInputFields 'joycon-pair' @((Field axis 48 0),(Field axis 49 1),(Field axis 48 2 1),(Field axis 49 3 1)))
if(($pair.semantic -join ',') -ne 'left_stick_x,left_stick_y,right_stick_x,right_stick_y'){throw 'Pair layout lost side identity'}
$right=@(Get-MapperUiInputFields 'switch2-usb' @((Field axis 48 0),(Field axis 49 1)))
if(($right.semantic -join ',') -ne 'right_stick_x,right_stick_y'){throw 'Switch 2 right member lost its stick side'}
$left=@(Get-MapperUiInputFields 'switch2-usb' @((Field axis 48 0),(Field axis 49 1),(Field hat 57 0)))
if(($left.semantic -join ',') -ne 'left_stick_x,left_stick_y,dpad_hat'){throw 'Switch 2 left member lost its stick side'}
$array=@(2,5 | ForEach-Object {ConvertFrom-MapperUiFieldRow "logical_field=test kind=button page=7 usage=$_ report=0 occurrence=0 collection=1:4:0 min=0 max=1 null=1 index=0 channel=$($_-1) array=1"})
if($array.Count -ne 2 -or $array[0].semantic -eq $array[1].semantic -or $array[1].usage -ne 5){throw 'Array selector controls were collapsed'}
Write-Output 'PASS default layouts preserve legacy names, raw fields and collection identity; generic HID stays generic'
