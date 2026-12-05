param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$BackendRoot)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$app="$BackendRoot/build/v1-win/Release/mapper_pc_app.exe"
function Discover {
 # The application host owns the passive-topology discovery cache. Standalone
 # adapter calls still discover once; UI polling/compilation reuse the catalog.
 if($null -ne $q.deviceRows){$rows=@($q.deviceRows)}
 else{$rows=@(& $app --list-devices --authorize-input-read);if($LASTEXITCODE){throw 'DEVICE_ENUMERATION_FAILED'}}
 $s=New-MapperUiDeviceState;Update-MapperUiDeviceState $s $rows $true
 foreach($d in @($s.Records.Values)){
 # A receiver's model is only known after the selected session initializes.
 # Consume its real translated declaration, never a family-wide guessed layout.
 if($d.Driver -in @('flydigi-hid','gamesir-enhanced-hid') -and $q.observedInputFields){
   $entry=$q.observedInputFields.PSObject.Properties[$d.Key]
   if($entry){
     $d.Fields=@(foreach($row in $entry.Value){$field=ConvertFrom-MapperUiFieldRow ([string]$row);if($field){$field.device_id=$d.Id;$field}})
     $gyro=@($d.Fields|Where-Object semantic -eq 'gyro_x').Count -gt 0
     $accel=@($d.Fields|Where-Object semantic -eq 'accel_x').Count -gt 0
     $d.Raw=($d.Raw -replace ' capabilities=\S+',' capabilities=RUNTIME_DECLARED')+" gyro=$([int]$gyro) accel=$([int]$accel) "
   }
 }
 $controls=@(Get-MapperDeviceControls $d.Driver @($d.Fields))
 $fields=@(Get-MapperUiSourceFields $d.Driver @($d.Fields))
 $clutch=@($fields | Where-Object {$_.source_kind -in 'button','axis'} | ForEach-Object {
 [pscustomobject]@{id=$_.semantic;label=$_.semantic;kind=$_.source_kind;unipolar=(Test-MapperUiTriggerSource $_.semantic)}
 })
 $d|Add-Member ClutchControls $clutch
 $d|Add-Member Controls $controls
 }
 return @($s.Records.Values)
}
. "$PSScriptRoot/profileCompiler.ps1"

try{
 . "$BackendRoot/tools/mapper-ui-profile.ps1"
. "$BackendRoot/tools/mapper-ui-device-state.ps1"
. "$BackendRoot/tools/mapper-ui-input-model.ps1"
. "$BackendRoot/tools/mapper-ui-session.ps1"
$q=Get-Content -LiteralPath $RequestPath -Raw -Encoding UTF8|ConvertFrom-Json
 if($q.method -eq 'health'){$result=@{protocol=1;adapter='ready'}}
 elseif($q.method -eq 'devices'){$result=@(Discover)}
 elseif($q.method -eq 'preview'){
 $device=@(Discover|Where-Object Key -CEQ $q.deviceKey);if($device.Count -eq 0){$result=@{offline=$true}}elseif($device.Count -ne 1){throw 'DEVICE_SELECTION_AMBIGUOUS'}else{$result=@{Id=$device[0].Id;InputArguments=@(Get-MapperUiInputArguments $device[0].Id $device[0].Raw)}}
 }elseif($q.method -eq 'compile'){
 $device=@(Discover|Where-Object Key -CEQ $q.deviceKey);if($device.Count -ne 1){throw 'DEVICE_OFFLINE_OR_AMBIGUOUS'}
 if($device[0].Driver -eq 'flydigi-hid' -and !$device[0].Fields.Count){throw '请等待所选飞智手柄完成输入初始化，再保存配置。'}
 $result=Compile $q.draft $device[0]
 }elseif($q.method -eq 'plan'){
 $device=@(Discover|Where-Object Key -CEQ $q.deviceKey);if($device.Count -ne 1){throw 'DEVICE_OFFLINE_OR_AMBIGUOUS'}
 $profile=Get-Content -LiteralPath $q.profilePath -Raw -Encoding UTF8|ConvertFrom-Json
 $outputs=@($profile.virtual_outputs | Where-Object {$null -ne $_})
 $persona=if($outputs.Count){$outputs[0].profile_id}else{''}
 $result=New-MapperUiSessionPlan $profile $q.profilePath $device[0].Id $device[0].Driver $persona ([bool]$q.feedback) $true "$BackendRoot/build/v1-bridge/OfficialBridge.dll" "$BackendRoot/profiles/hidmaestro203-source-follow" $device[0].Raw @($device)
 }else{throw 'METHOD_NOT_ALLOWED'}
 @{ok=$true;result=$result}|ConvertTo-Json -Depth 70 -Compress
}catch{ @{ok=$false;error=$_.Exception.Message;location=$_.ScriptStackTrace}|ConvertTo-Json -Depth 5 -Compress;exit 1}
