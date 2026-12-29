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
 foreach($key in @($keys|Where-Object {($_ -like 'Pair:*' -or $_ -like 'Axes:*' -or $_ -like 'Bipolar:*')}|Select-Object -Unique)){
  if($key.StartsWith('Axes:') -or $key.StartsWith('Bipolar:')){
   $decoded=[Uri]::UnescapeDataString($key.Substring($key.IndexOf(':')+1))|ConvertFrom-Json
   $parts=@($decoded)
   if($parts.Count -lt 2 -or $parts.Count -gt 64){throw '组合来源数量无效'}
   $sources=@();$seen=@{};$slots=@{}
   foreach($part in $parts){
    $found=@($controls|Where-Object {$_.id -eq $part.id -and $_.kind -eq 'axis'})
    if($found.Count -ne 1 -or $seen.ContainsKey([string]$part.id) -or $part.direction -notin 'x','y','left','right','up','down'){throw '组合来源或方向无效'}
    $seen[[string]$part.id]=$true
    $directions=switch($part.direction){'x'{@('left','right')}'y'{@('up','down')}default{@($part.direction)}}
    foreach($direction in $directions){if($slots.ContainsKey($direction)){throw '组合方向重复'};$slots[$direction]=$true}
    $sources+=,@{semantic=$found[0].semantic;direction=$part.direction}
   }
   $semantic='layout_'+(++$index)+'_stick';$script:MapperSelectedSources[$key]=if($key.StartsWith('Bipolar:')){$semantic+'_x'}else{$semantic}
   if($key.StartsWith('Bipolar:') -and @($parts|Where-Object direction -notin 'x','left','right').Count){throw '双向轴只允许负向和正向来源'}
   $pairs+=,@{id=$semantic;x=$sources[0].semantic;y=$sources[1].semantic;sources=$sources}
   continue
  }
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
