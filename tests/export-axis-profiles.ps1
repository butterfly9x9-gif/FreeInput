param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$cases=@()
foreach($output in 'Xbox One','DualSense Edge','DualShock 4','Switch Pro'){
 foreach($source in 'LS','RS','LSX','LSY','RSX','RSY'){
  foreach($target in 'pad:left-stick-x','pad:left-stick-y','pad:right-stick-x','pad:right-stick-y'){
   $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
   $d.gyroEnabled=$false;$d.output=$output
   $d.buttons=[pscustomobject]@{$source=@([pscustomobject]@{id='axis-check';type='press';target=$target;ms=200;stickOutput=@{inner=10;outer=90;points=@(@{x=0;y=0},@{x=1;y=1})}})}
   $compiled=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
   $bindings=@($compiled.profile.basic_controls.bindings)
   if($bindings.Count -ne 1){throw "Expected exactly one axis binding: $source -> $target"}
   $b=$bindings[0];$single=$source.Length -eq 3
   $component=if($single){$source.Substring(2).ToLower()}else{$target.Substring($target.Length-1)}
   $expectedMode=if($single){'axial'}else{'radial'}
   if($b.stick_processing.component -ne $component -or $b.stick_processing.deadzone -ne $expectedMode){throw 'Wrong axis/deadzone compiled'}
   $usage=if($source.StartsWith('LS')){if($component -eq 'x'){48}else{49}}else{if($component -eq 'x'){51}else{52}}
   if($b.source.hid.usage -ne $usage){throw ("Wrong source HID component: $source to $target expected $usage; " + ($b|ConvertTo-Json -Depth 15 -Compress))}
   $name=($output+'-'+$source+'-'+$target) -replace '[^a-zA-Z0-9-]','_'
   $file=Join-Path $Destination ($name+'.json')
   [IO.File]::WriteAllText($file,($compiled.profile|ConvertTo-Json -Depth 80),[Text.UTF8Encoding]::new($false))
   $cases+=@{name=$name;file=$file;single=$single;component=$component;target=$b.target.hid}
  }
 }
}
foreach($target in 'pad:left-stick','key:A','mouse:flick'){
 $d.buttons=[pscustomobject]@{LSX=@([pscustomobject]@{id='invalid-axis';type='press';target=$target;ms=200})}
 $rejected=$false
 try{$null=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})}catch{if($_ -notmatch '单轴摇杆输入只能'){throw};$rejected=$true}
 if(!$rejected){throw "Invalid scalar output accepted: $target"}
}
[IO.File]::WriteAllText((Join-Path $Destination 'cases.json'),($cases|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
