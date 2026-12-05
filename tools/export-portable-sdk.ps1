#requires -Version 7.0
param([Parameter(Mandatory)][string]$Destination,[switch]$SpatialOnly)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$destinationPath=[IO.Path]::GetFullPath($Destination)
if(Test-Path -LiteralPath $destinationPath){throw 'Export requires a new directory; never overwrite another project'}
if($destinationPath -eq $root){throw 'Export cannot replace source'}
$files=@('LICENSE','docs/SPATIAL_AIM.md','sdk/CMakeLists.txt','sdk/README.md','sdk/examples/spatial_aim.cpp',
 'src/contracts/motion_types.h','src/core/gyro/quaternion_motion/math.h',
 'src/core/gyro/quaternion_motion/gravity_ray_aim.h','src/core/gyro/quaternion_motion/space_aim.h',
 'src/core/gyro/quaternion_motion/axis_space_aim.h','src/core/gyro/quaternion_motion/axis_ray_aim.h',
 'src/core/gyro/quaternion_motion/axis_projection.h')
if(!$SpatialOnly){
 $files+='sdk/examples/standard_hid.cpp'
 $files+='sdk/examples/translator_session.cpp'
 foreach($dir in 'src/input','src/contracts','third_party/controller_protocols'){
  $files+=@(Get-ChildItem -LiteralPath (Join-Path $root $dir) -File -Recurse | ForEach-Object {[IO.Path]::GetRelativePath($root,$_.FullName)})
 }
 $files=@($files | Where-Object { $_.Replace('\','/') -ne 'src/input/sample_timeline.h' })
}
$manifest=@()
foreach($relative in $files | Sort-Object -Unique){
 $source=Join-Path $root $relative
 $target=Join-Path $destinationPath $relative
 New-Item -ItemType Directory -Force -Path (Split-Path $target)|Out-Null
 Copy-Item -LiteralPath $source -Destination $target
 $hash=(Get-FileHash -LiteralPath $source).Hash
 if((Get-FileHash -LiteralPath $target).Hash -ne $hash){throw "Export mismatch: $relative"}
 $manifest+=@{path=$relative.Replace('\','/');sha256=$hash}
}
@{version=1;spatial_only=[bool]$SpatialOnly;files=$manifest}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $destinationPath 'SOURCE-MANIFEST.json') -Encoding utf8
Write-Output "PORTABLE_EXPORT_PASS files=$($manifest.Count) spatial_only=$SpatialOnly destination=$destinationPath"
