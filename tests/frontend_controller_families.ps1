param([Parameter(Mandatory)][string]$App,[Parameter(Mandatory)][string]$DescriptorTool)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root/tools/mapper-ui-profile.ps1"
. "$root/tools/mapper-ui-device-state.ps1"
. "$root/frontend/service/profileCompiler.ps1"
$fields=@(& $DescriptorTool --descriptors | ForEach-Object {ConvertFrom-MapperUiFieldRow $_})
if($LASTEXITCODE -or !$fields.Count){throw 'Descriptor export failed'}
$temp=Join-Path ([IO.Path]::GetTempPath()) ('freeinput-controller-family-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $temp|Out-Null
$total=0
try{
 foreach($model in 0,19,80,84,85,128,130,149,1000,1001){
  $driver=if($model -ge 1000){'gamesir-enhanced-hid'}else{'flydigi-hid'}
  $actual=@($fields|Where-Object device_id -eq ([string]$model))
  $controls=@(Get-MapperDeviceControls $driver $actual)
  if(!$controls.Count -or @($controls|Group-Object id|Where-Object Count -gt 1).Count){throw "Ambiguous control identities $model"}
  $buttons=[ordered]@{}
  foreach($c in $controls){
   $target=if($c.kind -eq 'stick'){'pad:left-stick'}elseif($c.kind -eq 'trigger'){'pad:lt'}elseif($c.kind -eq 'axis'){'pad:right-stick-x'}else{'key:Q'}
   $buttons[$c.id]=@(@{id=('binding-'+$total++);type='press';ms=200;target=$target})
  }
  $draft=[pscustomobject]@{name="family-$model";output='Xbox One';counts360=1000;buttons=[pscustomobject]$buttons;exclusive=@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;stick=@{inner=8;outer=98;points=@(@{x=0;y=0},@{x=1;y=1})}}
  $compiled=Compile $draft ([pscustomobject]@{Driver=$driver;Fields=$actual})
  if($compiled.logical.mappings.Count -ne $controls.Count){throw "Dropped controls $model"}
  $file=Join-Path $temp "$model.json";$compiled.profile|ConvertTo-Json -Depth 80|Set-Content $file -Encoding UTF8
  & $App --check-profile $file|Out-Null;if($LASTEXITCODE){throw "Production parser rejected model $model"}
  if($model -eq 19){
   foreach($key in @((1..23 | ForEach-Object {'button_'+$_})+(1..6 | ForEach-Object {'axis_'+$_}))){if($key -notin $controls.semantic){throw "Legacy receiver lost a channel $key"}}
  }
  if($model -in 0,19 -and @($actual|Where-Object source_kind -eq 'sensor').Count){throw 'Unknown-scale air motion mislabeled as IMU'}
 }
 Write-Output "PASS 10 controller declarations, $total UI mappings -> production Profile parser; generic receiver needs no model selector"
}finally{
 foreach($f in Get-ChildItem -LiteralPath $temp -File){Remove-Item -LiteralPath $f.FullName}
 Remove-Item -LiteralPath $temp
}
