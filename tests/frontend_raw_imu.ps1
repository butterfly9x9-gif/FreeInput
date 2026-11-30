param([Parameter(Mandatory)][string]$App,[Parameter(Mandatory)][string]$Bridge)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
foreach($driver in 'ps4-hid','ps5-wired-dualsense-edge','ps5-bluetooth-dualsense-edge') {
 foreach($output in 'Switch Pro','DualSense Edge','DualShock 4','Switch 2') {
  $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
  $d.output=$output;$d.aim.quaternion.imuMode='直接穿透'
  $r=Compile $d ([pscustomobject]@{Driver=$driver;Fields=@()})
  if(@($r.profile.basic_controls.raw_imu).Count -ne 1 -or @($r.profile.basic_controls.quaternion_motions|Where-Object {$_}).Count){throw 'Raw source compiled as a synthesized attitude'}
  $persona=switch($output){'Switch Pro'{'switch-pro'} 'Switch 2'{'switch2-pro-controller-composite'} 'DualSense Edge'{'dualsense-edge'} 'DualShock 4'{'dualshock-4-v2'}}
  $file=Join-Path $env:TEMP ('freeinput-raw-check-'+[guid]::NewGuid().ToString('N')+'.json')
  try {
   $r.profile|ConvertTo-Json -Depth 70|Set-Content -LiteralPath $file -Encoding UTF8
   & $App --check-profile $file | Out-Null
   if($LASTEXITCODE){throw 'Native raw profile rejected'}
   $result=& $App --check-hidmaestro203-targets $file $persona $Bridge
   if($LASTEXITCODE){throw ($result -join "`n")}
   "PASS $driver -> $output raw profile and actual output descriptor"
  }finally{Remove-Item -LiteralPath $file}
 }
}
