param([string]$App,[string]$Evidence='',[string]$DescriptorTool='')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root/tools/mapper-ui-profile.ps1"
. "$root/tools/mapper-ui-device-state.ps1"
. "$root/frontend/service/profileCompiler.ps1"
$drivers=@('native-state','xbox-bluetooth-hid','xbox360-wired-usb','xbox360-wireless-receiver','xbox-gip-wired-usb','ps4-hid','ps5-wired-dualsense','ps5-bluetooth-dualsense','ps5-wired-dualsense-edge','ps5-bluetooth-dualsense-edge','switch-pro-usb','switch-pro-bt','switch-joycon-left-bt','switch-joycon-right-bt')
$descriptors=@()
if($DescriptorTool){$descriptors=@(& $DescriptorTool|ForEach-Object {ConvertFrom-MapperUiFieldRow $_});if($LASTEXITCODE){throw 'Production descriptor exporter failed'}}
$results=@();$total=0
$temp=Join-Path ([IO.Path]::GetTempPath()) ('freeinput-input-contract-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $temp|Out-Null
foreach($driver in $drivers){
 $catalog=@(Get-MapperUiCatalogInputFields $driver)
 $actual=@();$channels=@{button=0;axis=0;hat=0}
 foreach($f in $catalog){
  if(Test-MapperUiTouchField $f){continue}
  $copy=$f.PSObject.Copy()
  if($channels.ContainsKey($f.source_kind)){$copy|Add-Member channel $channels[$f.source_kind];$channels[$f.source_kind]++}
  $copy.semantic='generic_'+$actual.Count;$actual+=,$copy
 }
 if($DescriptorTool){$actual=@($descriptors|Where-Object device_id -eq $driver);if(!$actual.Count){throw "No production descriptor: $driver"}}
 $controls=@(Get-MapperDeviceControls $driver $actual)
 if(@($controls|Group-Object id|Where-Object Count -gt 1).Count){throw "Duplicate control: $driver"}
 $expected=if($driver -like '*joycon*'){12}elseif($driver -like '*dualsense-edge'){24}elseif($driver -like 'ps5-*'){20}elseif($driver -eq 'ps4-hid'){19}elseif($driver -like 'switch-pro-*'){20}else{18}
 if($DescriptorTool -and $driver -in 'xbox-bluetooth-hid','xbox-gip-wired-usb'){$expected++}
 if($controls.Count -ne $expected){throw "$driver controls=$($controls.Count), expected=$expected"}
 if($driver -eq 'ps4-hid'){
  foreach($entry in @{L1=4;R1=5;View=6;Menu=7;L3=8;R3=9;PS=10}.GetEnumerator()){
   if(@($controls|Where-Object id -eq $entry.Key)[0].channel -ne $entry.Value){throw 'DS4 channel mismatch'}
  }
 }
 if($driver -eq 'switch-joycon-right-bt' -and @($controls|Where-Object id -eq 'RS')[0].channel -ne 0){throw 'Right Joy-Con local axis channel must be zero'}
 $buttons=[ordered]@{}
 foreach($c in $controls){$buttons[$c.id]=@(@{id=('bind-'+$total++);type='press';ms=200;target=$(if($c.kind -eq 'stick'){'pad:left-stick'}elseif($c.kind -eq 'trigger'){'pad:lt'}else{'pad:south'})})}
 $draft=[pscustomobject]@{name=$driver;output='Xbox One';counts360=1000;buttons=[pscustomobject]$buttons;exclusive=@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;stick=@{inner=8;outer=98;points=@(@{x=0;y=0},@{x=1;y=1})}}
 $device=[pscustomobject]@{Driver=$driver;Fields=$actual}
 $result=Compile $draft $device
 if(@($result.logical.mappings).Count -ne $controls.Count){throw 'Dropped input mapping'}
 $file=Join-Path $temp ($driver+'.json');$result.profile|ConvertTo-Json -Depth 80|Set-Content -Encoding UTF8 $file
 if($App){& $App --check-profile $file | Out-Null;if($LASTEXITCODE){throw "Parser failed: $driver"}}
 $results+=@{driver=$driver;controls=$controls}
}
$row='logical_field=test kind=axis page=1 usage=48 report=1 occurrence=0 collection=1:5:0 min=-32768 max=32767 null=0 index=11 channel=0 semantic=right_stick_x'
$field=ConvertFrom-MapperUiFieldRow $row
if($field.channel -ne 0 -or $field.semantic -ne 'right_stick_x'){throw 'Descriptor channel listing lost identity'}
if($Evidence){$results|ConvertTo-Json -Depth 30|Set-Content -Encoding UTF8 $Evidence}
Write-Output "PASS $($drivers.Count) input families, $total mappings; descriptor identity and telemetry channels"
