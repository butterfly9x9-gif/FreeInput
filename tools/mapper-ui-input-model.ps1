# Presentation-only grouping over the existing logical mappings. No second configuration.
function Copy-MapperEditorValue($value) { return ($value | ConvertTo-Json -Depth 80 | ConvertFrom-Json) }
function Get-MapperInputGroups($configuration,$fields,[string]$sourceIdentity) {
    $known=@{};foreach($field in $fields){$known[[string]$field.semantic]=$field}
    foreach($stick in @('left_stick','right_stick')){
        if($known.ContainsKey($stick+'_x') -and $known.ContainsKey($stick+'_y')){$known[$stick]=[pscustomobject]@{semantic=$stick;source_kind='axis'}}
    }
    foreach($mapping in $configuration.mappings){
        if($mapping.input -match '^(touch|finger_)'){continue}
        if(!$known.ContainsKey([string]$mapping.input)){$known[[string]$mapping.input]=[pscustomobject]@{semantic=$mapping.input;source_kind='unavailable'}}
    }
    foreach($key in @($known.Keys|Sort-Object)){
        $field=$known[$key]
        if($field.source_kind -notin @('button','axis','hat','unavailable')){continue}
        $rows=@($configuration.mappings|Where-Object input -eq $key)
        [pscustomobject]@{key=($sourceIdentity+'|'+$key);semantic=$key;name=(Get-MapperUiInputName $key);kind=$field.source_kind;
            category=$(if($field.source_kind -eq 'axis'){'axis'}else{'button'});rows=$rows;available=$field.source_kind -ne 'unavailable'}
    }
}
function Get-MapperBehaviorLabel($mapping,$siblings) {
    $contract=@($siblings|Where-Object {$_.advanced.button})|Select-Object -First 1
    $action=if($mapping.advanced.button){[string]$mapping.advanced.button.action}else{'press'}
    $competes=@($siblings|Where-Object {$_.advanced.button.action -in @('tap','hold','double','chord')}).Count -gt 0
    $interruptible=if($mapping.advanced.button.PSObject.Properties['interruptible']){[bool]$mapping.advanced.button.interruptible}else{$contract.advanced.button.arbitration -eq 'exclusive'}
    if($action -eq 'press' -and $interruptible -and $competes){return '普通短按（释放后确认）'}
    return @{press='按下时';release='释放时';tap='短按';hold='长按';double='双击';chord='组合键'}[$action]
}
function Get-MapperEditorTargets([string]$type,[string]$semantic,[string]$kind,[string]$persona) {
    $stick=$semantic -in @('left_stick','right_stick');$trigger=Test-MapperUiTriggerSource $semantic
    if($type -eq 'gamepad'){
        if($persona -eq 'none'){return}
        $fields=@(Get-MapperUiPersonaFields $persona)
        if($stick){foreach($s in @('left_stick','right_stick')){if(@($fields|Where-Object semantic -eq ($s+'_x')).Count -and @($fields|Where-Object semantic -eq ($s+'_y')).Count){[pscustomobject]@{id=$s;label=(Get-MapperUiTargetName $s)}}};return}
        foreach($f in $fields){if(($kind -eq 'button' -and $f.target_kind -eq 'hid_button') -or ($kind -eq 'hat' -and $f.target_kind -eq 'hid_hat') -or ($kind -eq 'axis' -and $f.target_kind -eq 'hid_axis') -or ($trigger -and $f.target_kind -eq 'hid_button')){[pscustomobject]@{id=$f.semantic;label=(Get-MapperUiTargetName $f.semantic)}}}
    }elseif($type -eq 'keyboard'){
        if($stick){foreach($id in @('WASD','Arrows')){[pscustomobject]@{id=$id;label=$id}};return}
        if($kind -ne 'button' -and !$trigger){return}
        foreach($code in @((48..57)+(65..90)+(112..135)+@(8,9,13,16,17,18,19,20,27,32,33,34,35,36,37,38,39,40,44,45,46,91,92,93)+(96..111)+@(144,145,160,161,162,163,164,165,186,187,188,189,190,191,192,219,220,221,222))){
            $label=if(($code -ge 48 -and $code -le 57) -or ($code -ge 65 -and $code -le 90)){[string][char]$code}elseif($code -ge 112 -and $code -le 135){'F'+($code-111)}else{[string][Windows.Forms.Keys]$code}
            [pscustomobject]@{id=[string]$code;label=$label}
        }
    }elseif($type -eq 'mouse_button' -and ($kind -eq 'button' -or $trigger)){
        $labels=@('左键','右键','中键','侧键 1','侧键 2');for($i=0;$i -lt 5;$i++){[pscustomobject]@{id=[string]($i+1);label=$labels[$i]}}
    }elseif($type -eq 'mouse_motion' -and $kind -eq 'axis' -and !$trigger){
        foreach($id in $(if($stick){@('xy')}else{@('x','y')})){[pscustomobject]@{id=$id;label=('鼠标移动 '+$id.ToUpper())}}
    }
}
function Assert-MapperEditorChord($configuration,$mapping) {
    $b=$mapping.advanced.button
    if(!$b -or $b.action -ne 'chord'){return}
    if(!@($b.chord).Count){throw '组合键至少需要一个其他成员。'}
    if($b.arbitration -ne 'exclusive'){return}
    if($b.hold_ms -le $b.chord_ms){throw '互斥组合窗口必须短于长按时间。'}
    $set=@(@($mapping.input)+@($b.chord)|Sort-Object -Unique)
    foreach($other in @($configuration.mappings|Where-Object {$_.id -ne $mapping.id -and $_.advanced.button.action -eq 'chord' -and $_.advanced.button.arbitration -eq 'exclusive'})){
        $otherSet=@(@($other.input)+@($other.advanced.button.chord)|Sort-Object -Unique)
        if(@($set|Where-Object {$_ -in $otherSet}).Count -and ($set -join '|') -ne ($otherSet -join '|')){throw '互斥组合不能与另一组共享部分成员；完全相同的组合可输出到多个目标。'}
    }
}
function Set-MapperEditorMapping($configuration,$mapping) {
    Assert-MapperEditorChord $configuration $mapping
    # Materialize each existing Regular's legacy policy before updating the
    # shared timing contract. Editing Long must not rewrite Regular's policy.
    foreach($row in $configuration.mappings){
        if($row.input -eq $mapping.input -and $row.advanced.button.action -eq 'press' -and !$row.advanced.button.PSObject.Properties['interruptible']){
            $row.advanced.button|Add-Member -NotePropertyName interruptible -NotePropertyValue ([bool]($row.advanced.button.arbitration -eq 'exclusive'))
        }
    }
    $found=$false
    $configuration.mappings=@(foreach($row in $configuration.mappings){if($row.id -eq $mapping.id){$found=$true;$mapping}else{$row}})
    if(!$found){$configuration.mappings+=,$mapping}
    if($mapping.advanced.button){foreach($row in $configuration.mappings){
        if($row.input -eq $mapping.input -and $row.id -ne $mapping.id -and $row.advanced.button){foreach($key in @('arbitration','hold_ms','double_ms','chord_ms')){$row.advanced.button.$key=$mapping.advanced.button.$key}}
    }}
}

# One presentation contract shared by discovery, telemetry and draft compilation.
# IDs are stable UI slots; semantic/selector ownership remains in Input catalogs.
function Get-MapperDeviceControls([string]$driver,$actualFields=@()) {
 $known=@{cross='Cross';circle='Circle';square='Square';triangle='Triangle';face_a='Cross';face_b='Circle';face_x='Square';face_y='Triangle';create='View';share='View';view='View';minus='View';options='Menu';menu='Menu';plus='Menu';left_stick_click='L3';right_stick_click='R3';L1='L1';R1='R1';L2_analog='L2';R2_analog='R2';LT_analog='L2';RT_analog='R2';ZL_axis='L2';ZR_axis='R2';edge_extra_2='BackL';edge_extra_3='BackR';ps='PS';home='Home';capture='Capture';guide='Guide';mute='Mute';edge_extra_0='FnL';edge_extra_1='FnR'}
 $left=@('Down','Up','Right','Left','SL','SR','View','L3','L1','L2','Capture')
 $right=@('Square','Triangle','Cross','Circle','SL','SR','Menu','R3','R1','R2','Home')
 $all=@(Get-MapperUiInputFields $driver $actualFields)
 $fields=@($all | Where-Object { $_.source_kind -in 'button','axis','hat' -and !(Test-MapperUiTouchField $_) -and !($_.usage_page -eq 1 -and $_.usage -in 0x90,0x91,0x92,0x93 -and @($all|Where-Object source_kind -eq 'hat').Count) })
 $indices=@{button=0;axis=0;hat=0};$channels=@{}
 foreach($f in $fields){
  $channel=$indices[$f.source_kind];if($null -ne $f.channel){$channel=[int]$f.channel}
  $indices[$f.source_kind]++
  $channels[$f.semantic]=$channel
 }
 foreach($f in $fields){
  $id=if($known.ContainsKey($f.semantic)){$known[$f.semantic]}else{$f.semantic}
  if($driver -like 'switch-pro-*' -and $f.semantic -like 'face_*'){$id=@{face_b='Cross';face_a='Circle';face_y='Square';face_x='Triangle'}[$f.semantic]}
  if(($driver -eq 'native-state' -or $driver -like 'xbox*') -and $f.source_kind -eq 'button' -and $f.usage_page -eq 9 -and $f.usage -eq 11){$id='Guide'}
  if($driver -match '^switch-joycon-(left|right)-bt$' -and $f.semantic -match '^button_(\d+)$'){
   $buttonIndex=[int]$Matches[1]-1;$order=if($driver.Contains('-left-')){$left}else{$right};$id=$order[$buttonIndex]
  }
  if($driver -eq 'joycon-pair' -and $f.semantic -match '^(left|right)_button_(\d+)$'){
   $side=$Matches[1];$buttonIndex=[int]$Matches[2]-1;$order=if($side -eq 'left'){$left}else{$right};$id=$order[$buttonIndex]
   if($id -in 'SL','SR'){$id=$side+'_'+$id}
  }
  $label=$id
  $sony=$driver -like 'ps*';$switch=$driver -like 'switch*' -or $driver -eq 'joycon-pair'
  if($id -in 'Cross','Circle','Square','Triangle'){
   $label=if($sony){@{Cross='×';Circle='○';Square='□';Triangle='△'}[$id]}elseif($switch){@{Cross='B';Circle='A';Square='Y';Triangle='X'}[$id]}else{@{Cross='A';Circle='B';Square='X';Triangle='Y'}[$id]}
  }
  $named=if($sony){@{L1='L1';R1='R1';L2='L2';R2='R2';View='Share';Menu='Options';PS='PS';Mute='静音';BackL='左背键';BackR='右背键';FnL='左 Fn';FnR='右 Fn'}}elseif($switch){@{L1='L';R1='R';L2='ZL';R2='ZR';View='−';Menu='+';Capture='截图';Home='Home'}}else{@{L1='LB';R1='RB';L2='LT';R2='RT';Guide='Xbox'}}
  if($named.ContainsKey($id)){$label=$named[$id]}
  if($driver -in 'flydigi-hid','gamesir-enhanced-hid'){
   if($f.semantic -match '^button_(\d+)$'){$label='按键 '+$Matches[1]}
   elseif($f.semantic -match '^axis_(\d+)$'){$label='轴 '+$Matches[1]}
   elseif($f.semantic -eq 'wheel_x'){$label='滚轮 X'}
   elseif($f.semantic -eq 'wheel_y'){$label='滚轮 Y'}
   elseif($f.semantic -eq 'LT_digital'){$label='LT'}
   elseif($f.semantic -eq 'RT_digital'){$label='RT'}
   elseif($f.semantic -eq 'guide'){$label='Home'}
   elseif($f.semantic -eq 'back'){$label='Back'}
   elseif($f.semantic -eq 'start'){$label='Start'}
  }
  if($f.source_kind -eq 'hat'){
   # Left Joy-Con already exposes its four independent direction buttons.
   if($driver -eq 'switch-joycon-left-bt'){continue}
   foreach($i in 0..3){[pscustomobject]@{id=@('Up','Right','Down','Left')[$i];label=@('↑','→','↓','←')[$i];kind='digital';semantic=@('dpad_up','dpad_right','dpad_down','dpad_left')[$i];source='hat';channel=$channels[$f.semantic];mask=(1 -shl $i)}}
  }elseif($f.semantic -match '^(left|right)_stick_([xy])$'){
   if($Matches[2] -eq 'y'){continue};$side=$Matches[1];$y=$side+'_stick_y'
   if($channels.ContainsKey($y)){[pscustomobject]@{id=$(if($side -eq 'left'){'LS'}else{'RS'});label=$(if($side -eq 'left'){'L'}else{'R'});kind='stick';semantic=($side+'_stick');source='axis';channel=$channels[$f.semantic];channelY=$channels[$y]}}
  }else{
   $kind=if($f.source_kind -eq 'button'){'digital'}elseif(Test-MapperUiTriggerSource $f.semantic){'trigger'}else{'axis'}
   [pscustomobject]@{id=$id;label=$label;kind=$kind;semantic=$f.semantic;source=$f.source_kind;channel=$channels[$f.semantic]}
  }
 }
}
