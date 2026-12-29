param([Parameter(Mandatory)][string]$App,[Parameter(Mandatory)][string]$Cases)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$count=0
foreach($case in (Get-Content -LiteralPath $Cases -Raw|ConvertFrom-Json)) {
 foreach($module in 'simple','quaternion') {
  $draft=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
  $draft.gyro.module=$module;$draft.routes.$module='mouse:move'
  $draft.filterTuning|Add-Member modules $case.modules -Force
  $r=Compile $draft ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
  if($r.logical.gyro.filter_parameter_version -ne 6){throw 'Independent module schema lost'}
  $parameters=$r.logical.gyro.filter_parameters
  $expectedCap=if($null -ne $case.expectedCorrection){$case.expectedCorrection}else{$case.modules.shared.correction_limit}
  if([Math]::Abs($parameters.correction_limit-$expectedCap) -gt 1e-10){throw 'Automatic correction limit differs from frontend policy'}
  if($parameters.sample_count -ne $case.modules.shared.sample_count){throw 'Shared sample count changed'}
  if($case.modules.wdp.version -eq 2){
   $reference=if($case.modules.schema -eq 1){$case.modules.shared.sample_reference}else{$case.modules.wdp.v2.values.sample_reference}
   $threshold=if($case.modules.schema -eq 1){.7}else{$case.modules.wdp.v2.values.direction_threshold}
   if([Math]::Abs($parameters.sample_reference-$reference*[Math]::PI/180) -gt 1e-10){throw 'WDP reference conversion failed'}
   if($parameters.direction_threshold -ne $threshold){throw 'D threshold lost'}
  }
  if($case.modules.peak.version -eq 2){
   $minimum=if($case.modules.schema -eq 1){$case.modules.shared.sample_reference}else{$case.modules.peak.v2.values.peak_min}
   if([Math]::Abs($parameters.peak_min-$minimum*[Math]::PI/180) -gt 1e-10){throw 'Peak minimum conversion failed'}
  }
  foreach($kind in 'wdp','peak'){
   if($case.modules.$kind.version -ne 1){continue}
   $keys=if($kind -eq 'wdp'){@('observation_window','reference_speed','event_window','reverse_time','minimum_angle','base_tau','mix_low','mix_high','rise_tau','strength_limit')}else{@('peak_tau','brake_history','confirm','peak_min','peak_limit')}
   foreach($key in $keys){
    $spec=Get-MapperFilterParameterSpecs 6 | Where-Object Name -eq $key
    $expected=[double]$case.modules.$kind.v1.values.$key/[double]$spec.DisplayScale
    if([Math]::Abs($parameters.$key-$expected) -gt 1e-10){throw "V1 linked parameter lost: $kind/$key"}
   }
  }
  $file=Join-Path $env:TEMP ('filter-modules-'+[guid]::NewGuid().ToString('N')+'.json')
  try {
   $r.profile|ConvertTo-Json -Depth 80|Set-Content -LiteralPath $file -Encoding UTF8
   & $App --check-profile $file
   if($LASTEXITCODE){throw 'Native parser rejected independent filter modules'}
  }finally{Remove-Item -LiteralPath $file}
  ++$count
 }
}
# Reject malformed sample clocks before producing a runtime profile.
$draft.filterTuning.modules.shared.sample_count=8.5
$rejected=$false
try{Compile $draft ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})|Out-Null}catch{$rejected=$true}
if(!$rejected){throw 'Compiler accepted fractional sample window'}
"FILTER_MODULES_NATIVE_CASES=$count"

# Retired settings bypassing frontend migration must fail explicitly.
$draft.filterTuning.modules.shared.sample_count=128
$draft.filterTuning.modules.wdp.version=2
$rejected=$false
try{Compile $draft ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})|Out-Null}catch{if($_.Exception.Message -match '旧版滤波已停用'){$rejected=$true}else{throw}}
if(!$rejected){throw 'Compiler accepted retired algorithm without migration'}
