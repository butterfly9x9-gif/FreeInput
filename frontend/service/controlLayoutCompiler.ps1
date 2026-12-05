# Composite controls resolve to the selected descriptor, not preset labels or
# mutable global UI state. The resulting Profile contains ordinary HID selectors.
function Register-MapperLayoutPairs($draft,$device,$config) {
 $controls=@(foreach($c in @(Get-MapperDeviceControls $device.Driver @($device.Fields))){
  if($c.kind -eq 'stick'){
   foreach($axis in 'X','Y'){[pscustomobject]@{id=$c.id+$axis;kind='axis';semantic=$c.semantic+'_'+$axis.ToLowerInvariant()}}
  }elseif($c.source -eq 'axis'){[pscustomobject]@{id=$c.id;kind='axis';semantic=$c.semantic}}else{$c}
 })
 $keys=@($draft.buttons.PSObject.Properties.Name)+@($draft.stickDirections.PSObject.Properties.Name)+@($draft.stickRings.PSObject.Properties.Name)
 $pairs=@();$index=0
 foreach($key in @($keys|Where-Object {$_ -like 'Pair:*'}|Select-Object -Unique)){
  $parts=$key.Split(':')
  if($parts.Count -ne 3){throw '组合摇杆标识无效'}
  $x=[Uri]::UnescapeDataString($parts[1]);$y=[Uri]::UnescapeDataString($parts[2])
  $xc=@($controls|Where-Object {$_.id -eq $x -and $_.kind -eq 'axis'})
  $yc=@($controls|Where-Object {$_.id -eq $y -and $_.kind -eq 'axis'})
  if($x -eq $y -or $xc.Count -ne 1 -or $yc.Count -ne 1){throw '组合摇杆的两个原始轴不可用，请重新选择输入'}
  $semantic='layout_'+(++$index)+'_stick'
  $script:MapperSelectedSources[$key]=$semantic
  $pairs+=,@{id=$semantic;x=$xc[0].semantic;y=$yc[0].semantic}
 }
 $config|Add-Member -NotePropertyName input_axis_pairs -NotePropertyValue $pairs -Force
}
