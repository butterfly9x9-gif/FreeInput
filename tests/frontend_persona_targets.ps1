param([Parameter(Mandatory)][string]$Catalog,[string]$App='build/v03/runtime/backend/build/v1-win/Release/mapper_pc_app.exe',[string]$Backend='')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if(!$Backend){$Backend=$root}
$compilerRoot=if(Test-Path "$Backend/backend/tools/mapper-ui-profile.ps1"){"$Backend/backend"}else{$Backend}
. "$compilerRoot/tools/mapper-ui-profile.ps1"
$tokens=$null;$errors=$null
$adapter=if(Test-Path "$Backend/service/profileCompiler.ps1"){"$Backend/service/profileCompiler.ps1"}else{"$root/frontend/service/profileCompiler.ps1"}
$ast=[Management.Automation.Language.Parser]::ParseFile($adapter,[ref]$tokens,[ref]$errors)
. $adapter
if($errors.Count){throw $errors[0]}
$device=[pscustomobject]@{Driver='ps5-wired-dualsense-edge';Fields=@()}
$count=0
foreach($persona in (Get-Content $Catalog -Raw -Encoding UTF8|ConvertFrom-Json)){
 foreach($target in $persona.targets){
  $draft=[pscustomobject]@{name='All displayed targets';output=$persona.output;counts360=1000;buttons=[pscustomobject]@{};exclusive=[pscustomobject]@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;stick=[pscustomobject]@{inner=8;outer=98;points=@(@{x=0;y=0},@{x=1;y=1})}}
  $source=if($target.kind -eq 'stick'){'LS'}elseif($target.kind -eq 'trigger'){'L2'}else{'Cross'}
  $draft.buttons|Add-Member $source @([pscustomobject]@{id='target-check';target=$target.id;type='press';ms=200})
  try{$result=Compile $draft $device}catch{throw "$($persona.output) $($target.id): $_"}
  $bindings=@($result.profile.basic_controls.bindings)
  if(!$bindings.Count){throw "No binding for $($target.id)"}
  # Test known report identities, not just parser acceptance.
  if($persona.output -eq 'DualSense Edge'){
   $expected=@{'pad:view'=9;'pad:menu'=10;'pad:ls'=11;'pad:rs'=12;'pad:system'=13;'pad:touch'=14;'pad:mute'=15}
   if($expected.ContainsKey($target.id) -and ($bindings[0].target.hid.usage_page -ne 9 -or $bindings[0].target.hid.usage -ne $expected[$target.id])){throw "Wrong DSE field: $($target.id)"}
   $vendor=@{'pad:fn-left'=1;'pad:fn-right'=2;'pad:back-left'=3;'pad:back-right'=4}
   if($vendor.ContainsKey($target.id) -and ($bindings[0].target.hid.usage_page -ne 65280 -or $bindings[0].target.hid.usage -ne 33 -or $bindings[0].target.hid.occurrence -ne $vendor[$target.id])){throw "Wrong DSE vendor field: $($target.id)"}
  }
  if($persona.output -eq 'Switch 2'){
   $expected=@{'pad:south'=1;'pad:east'=2;'pad:west'=3;'pad:north'=4;'pad:rb'=5;'pad:rt'=6;'pad:menu'=7;'pad:rs'=8;'pad:down'=9;'pad:right'=10;'pad:left'=11;'pad:up'=12;'pad:lb'=13;'pad:lt'=14;'pad:view'=15;'pad:ls'=16;'pad:system'=17;'pad:capture'=18;'pad:back-right'=19;'pad:back-left'=20;'pad:c'=21}
   if($expected.ContainsKey($target.id) -and ($bindings[0].target.kind -ne 'hid_button' -or $bindings[0].target.hid.usage -ne $expected[$target.id] -or $bindings[0].target.hid.report_id -ne 9)){throw 'Wrong Switch 2 field'}
  }
  $temp=[IO.Path]::GetTempFileName()
  try{$result.profile|ConvertTo-Json -Depth 70|Set-Content $temp -Encoding UTF8
   & $(if([IO.Path]::IsPathRooted($App)){$App}else{Join-Path $root $App}) --check-profile $temp | Out-Null
   if($LASTEXITCODE){throw "Parser rejected $($persona.output) $($target.id)"}
  }finally{Remove-Item -LiteralPath $temp}
  $count++
 }
 Write-Output "PASS $($persona.output): $(@($persona.targets).Count) displayed targets"
}
Write-Output "ALL_DISPLAYED_TARGETS_PASS $count"
