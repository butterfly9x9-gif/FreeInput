param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$cases=@()
foreach($kind in 'stick','gyro'){
 $modes=if($kind -eq 'gyro'){@('straight','bent','junction','smooth','moved','plateau')}else{@('straight','bent','smooth','moved')}
 foreach($mode in $modes){
  $routes=if($kind -eq 'stick'){@('stick|pad:left-stick','stick|mouse:move')}else{@('simple|mouse:move','simple|pad:right-stick','quaternion|mouse:move','quaternion|pad:right-stick','quaternion|imu:virtual')}
  foreach($route in $routes){
   $module,$target=$route.Split('|')
   $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
   $mx=if($mode -eq 'moved'){.65}else{.4};$my=.2
   $bend=if($mode -eq 'straight'){0}else{50};$smooth=$mode -in 'smooth','junction'
   $points=@(@{x=0;y=0;bend=$bend},@{x=$mx;y=$my;bend=-$bend;smooth=$smooth},@{x=1;y=1})
   if($kind -eq 'stick'){
    $d.gyroEnabled=$false
    $d.buttons=[pscustomobject]@{LS=@([pscustomobject]@{id='curve-check';type='press';target=$target;ms=200;stickOutput=@{inner=0;outer=100;points=$points}})}
   }else{
    $d.gyro.module=$module;$d.gyro.$module.sensitivity=1;$d.routes.$module=$target;$a=$d.aim.$module
    $a.curve='Linear';$a.accelMin=20;$a.accelMax=200;$a.accelGain=3
    $a.deadH=0;$a.deadV=0;$a.endH=0;$a.endV=0;$a.responseH=1;$a.responseV=1;$a.gainV=1;$a.shape='Circular'
    $a|Add-Member accelPoint @($mx,$my) -Force
    $a|Add-Member accelBends @($bend,(-$bend)) -Force
    $a|Add-Member accelSmooth $smooth -Force
    $a|Add-Member accelBoundarySmooth ($mode -in 'smooth','plateau') -Force
    if($mode -eq 'plateau'){$a.PSObject.Properties.Remove('accelPoint');$a.PSObject.Properties.Remove('accelBends')}
   }
   $compiled=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
   $name=($kind+'-'+$module+'-'+$target+'-'+$mode) -replace '[^a-zA-Z0-9-]','_'
   $file=Join-Path $Destination ($name+'.json')
   [IO.File]::WriteAllText($file,($compiled.profile|ConvertTo-Json -Depth 80),[Text.UTF8Encoding]::new($false))
   $cases+=@{name=$name;kind=$kind;mode=$mode;points=$points;aim=$(if($kind -eq 'gyro'){$a}else{$null});file=$file}
  }
 }
}
[IO.File]::WriteAllText((Join-Path $Destination 'cases.json'),($cases|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
