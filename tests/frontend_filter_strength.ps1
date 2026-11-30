param([Parameter(Mandatory)][string]$App)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
. "$PSScriptRoot/../frontend/service/profileCompiler.ps1"
$table=Get-Content "$PSScriptRoot/../frontend/service/filter-strength-families-v2.json" -Raw|ConvertFrom-Json
$count=0
foreach($family in 'original','window','joint'){foreach($kind in 'wdp','combined','peak'){foreach($level in 3,20,100){foreach($module in 'simple','quaternion'){
 $d=(Get-Content "$PSScriptRoot/fixtures-imu-unit-request.json" -Raw -Encoding UTF8|ConvertFrom-Json).draft
 $d.gyro.module=$module;$d.routes.$module='mouse:move'
 $d.gyro.filter=@{wdp='WDP';combined='WDP + Peak Stop（实验）';peak='Peak Stop（实验）'}[$kind]
 $group=$d.filterTuning.$kind;$group.custom=$false;$group.advanced=$false;$group.level=$level
 $group|Add-Member curveVersion 2 -Force;$group|Add-Member curveFamily $family -Force;$group.values=$table.families.$family.$kind[$level]
 $r=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 if($r.logical.gyro.filter_parameter_version -ne 5){throw 'New filter version lost'}
 foreach($spec in Get-MapperFilterParameterSpecs 5){if($null -ne $group.values.($spec.Name)){
  $expected=[double]$group.values.($spec.Name)/[double]$spec.DisplayScale
  if([math]::Abs($r.logical.gyro.filter_parameters.($spec.Name)-$expected) -gt 1e-9){throw ('Parameter mismatch '+$spec.Name)}
 }}
 $path=Join-Path $env:TEMP ('filter-v2-'+[guid]::NewGuid().ToString('N')+'.json')
 try{$r.profile|ConvertTo-Json -Depth 70|Set-Content $path -Encoding UTF8;& $App --check-profile $path|Out-Null;if($LASTEXITCODE){throw 'Native v5 profile rejected'}}finally{Remove-Item -LiteralPath $path}
 $group.advanced=$true;$advanced=Compile $d ([pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()})
 if(($r.profile.basic_controls|ConvertTo-Json -Depth 70 -Compress) -ne ($advanced.profile.basic_controls|ConvertTo-Json -Depth 70 -Compress)){throw 'Opening advanced changed parameters'}
 ++$count
}}}}
"FILTER_V2_SERVICE_NATIVE_ADVANCED_CASES=$count"
