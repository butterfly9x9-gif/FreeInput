# Stable UI selection is independent from each discovery process and ListBox.
function New-MapperUiDeviceState {
    return [pscustomobject]@{Records=@{};SelectedKey=$null;Missing=@{};LastError=$null}
}
function ConvertFrom-MapperUiDeviceRow([string]$row) {
    if($row -notmatch '^logical_(?:device|pair)=(\S+) ' -or $row -notmatch ' selectable=1 '){return $null}
    $id=([regex]::Match($row,'^logical_(?:device|pair)=(\S+)')).Groups[1].Value
    $physical=([regex]::Match($row,' physical_device=(\S+)')).Groups[1].Value
    $driver=([regex]::Match($row,' driver=(\S+)')).Groups[1].Value
    $subdevice=([regex]::Match($row,' subdevice=(\S+)')).Groups[1].Value
    if(!$id -or !$physical -or !$driver -or !$subdevice){return $null}
    $key="$physical|$driver|$subdevice"
    return [pscustomobject]@{Key=$key;Id=$id;PhysicalId=$physical;Driver=$driver;Subdevice=$subdevice;Raw=$row;Online=$true;AccelRejected=$false;Display=$row;Fields=@()}
}
function ConvertFrom-MapperUiFieldRow([string]$row) {
    if($row -notmatch '^logical_field=(\S+) kind=(button|axis|hat|sensor) page=(\d+) usage=(\d+) report=(\d+) occurrence=(\d+) collection=([\d:/]+) min=(-?\d+) max=(-?\d+) null=([01]) index=(\d+)(?: channel=(\d+))?(?: semantic=([A-Za-z0-9_]+))?(?: array=(1))?$'){return $null}
    $parts=$Matches
    $path=@()
    foreach($node in $parts[7].Split('/')){
        $items=$node.Split(':')
        if($items.Count -ne 3){return $null}
        $path+=@{usage_page=[int]$items[0];usage=[int]$items[1];instance=[int]$items[2]}
    }
    $minimum=[long]$parts[8];$maximum=[long]$parts[9]
    if($path.Count -eq 0 -or $minimum -ge $maximum){return $null}
    $kind=$parts[2];$index=[int]$parts[11]
    $neutral=if($kind -eq 'button'){0}elseif($kind -eq 'hat'){$null}else{($minimum+$maximum)/2}
    $semantic="generic_${kind}_$index"
    if($parts[13]){$semantic=$parts[13]}
    if($parts[14]){$semantic="generic_${kind}_${index}_usage_$($parts[3])_$($parts[4])"}
    if($semantic -in @('ZL_axis','ZR_axis','LT_analog','RT_analog')){$neutral=$minimum}
    if($kind -eq 'sensor'){
        $semantic=@{0x453='accel_x';0x454='accel_y';0x455='accel_z';0x457='gyro_x';0x458='gyro_y';0x459='gyro_z'}[[int]$parts[4]]
        if([int]$parts[3] -ne 0x20 -or !$semantic){return $null}
    }
    return [pscustomobject]@{device_id=$parts[1];channel=$(if($parts[12] -ne $null){[int]$parts[12]}else{$null});semantic=$semantic;source_kind=$kind;
        usage_page=[int]$parts[3];usage=[int]$parts[4];report_id=[int]$parts[5];
        occurrence=[int]$parts[6];collection_path=$path;logical_range=@($minimum,$maximum);
        neutral=$neutral;has_null=$parts[10] -eq '1';profile_bindable_as_basic_mapping_source=$true}
}
function Update-MapperUiDeviceState($state,[string[]]$rows,[bool]$success) {
    if(!$success){$state.LastError='Discovery failed';return}
    $state.LastError=$null
    $seen=@{}
    foreach($row in $rows){
        $device=ConvertFrom-MapperUiDeviceRow $row
        if(!$device){continue}
        if($seen.ContainsKey($device.Key)){continue}
        $seen[$device.Key]=$true
        if($state.Records.ContainsKey($device.Key)){
            $record=$state.Records[$device.Key]
            $record.Id=$device.Id;$record.Raw=$device.Raw;$record.Online=$true;$record.Display=$device.Raw;$record.Fields=@()
        }else{$state.Records[$device.Key]=$device}
        $state.Missing[$device.Key]=0
    }
    foreach($row in $rows){
        $field=ConvertFrom-MapperUiFieldRow $row
        if(!$field){continue}
        $matches=@($state.Records.Values | Where-Object {$_.Id -eq $field.device_id -and $seen.ContainsKey($_.Key)})
        if($matches.Count -eq 1){$matches[0].Fields+=,$field}
    }
    foreach($key in @($state.Records.Keys)){
        if($seen.ContainsKey($key)){continue}
        $state.Missing[$key]=[int]$state.Missing[$key]+1
        if($state.Missing[$key] -ge 3){
            $record=$state.Records[$key]
            $record.AccelRejected=$false;$record.Online=$false
            $record.Display="DISCONNECTED | $($record.Raw)"
        }
    }
}
function Get-MapperUiSelectedDevice($state) {
    if(!$state.SelectedKey -or !$state.Records.ContainsKey($state.SelectedKey)){return $null}
    return $state.Records[$state.SelectedKey]
}
function Get-MapperUiCapabilityState($device,[string]$name) {
    if(!$device -or !$device.Online){return 'unavailable'}
    if($name -eq 'accel' -and $device.PSObject.Properties['AccelRejected'] -and $device.AccelRejected){return 'invalid'}
    $row=[string]$device.Raw
    if($row -match '(?:^| )capabilities=UNKNOWN(?: |$)'){return 'unknown'}
    if($name -in @('gyro','accel','touch_contacts') -and
       $row -match '(?:^| )extension_capabilities=INIT_REQUIRED(?: |$)'){return 'unknown'}
    if($row -match "(?:^| )$([regex]::Escape($name))=(\d+)(?: |$)"){
        $count=[int]$Matches[1]
        if($name -eq 'accel' -and $row -match '(?:^| )accel_data=PLACEHOLDER(?: |$)'){return 'placeholder'}
        if($count -gt 0){return 'declared'}
        return 'unsupported'
    }
    return 'unknown'
}
