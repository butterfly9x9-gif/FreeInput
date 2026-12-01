#requires -Version 7.0
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$dest=[IO.Path]::GetFullPath($Destination)
if((Test-Path -LiteralPath $dest) -or $dest -eq $root -or $dest.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Export requires a new directory outside the source tree'}
$files=@{
 'LICENSE'='LICENSE'; 'sdk/hid/CMakeLists.txt'='CMakeLists.txt'; 'sdk/hid/README.md'='README.md';
 'sdk/hid/README.zh-CN.md'='README.zh-CN.md';
 'sdk/examples/standard_hid.cpp'='examples/standard_hid.cpp';
 'tests/owner_input_tests.cpp'='tests/owner_input_tests.cpp';
 'docs/CONTROLLER_FAMILIES.md'='docs/CONTROLLER_FAMILIES.md'
}
foreach($dir in 'src/input','src/contracts','third_party/controller_protocols'){
 foreach($file in Get-ChildItem -LiteralPath (Join-Path $root $dir) -File -Recurse){
  if($file.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Linked files are not exportable'}
  $relative=[IO.Path]::GetRelativePath($root,$file.FullName).Replace('\','/')
  $files[$relative]=$relative
 }
}
$manifest=@()
foreach($source in $files.Keys | Sort-Object){
 $target=Join-Path $dest $files[$source]
 New-Item -ItemType Directory -Force -Path (Split-Path $target)|Out-Null
 Copy-Item -LiteralPath (Join-Path $root $source) -Destination $target
 $hash=(Get-FileHash -LiteralPath (Join-Path $root $source)).Hash
 if((Get-FileHash -LiteralPath $target).Hash -ne $hash){throw 'Export hash mismatch'}
 $manifest+=@{path=$files[$source];sha256=$hash}
}
@('/build/','/out/','/.vs/','/SOURCE-MANIFEST.json','CMakeUserPresets.json')|Set-Content -LiteralPath (Join-Path $dest '.gitignore') -Encoding utf8
'* text=auto'|Set-Content -LiteralPath (Join-Path $dest '.gitattributes') -Encoding utf8
@{version=1;component='hid-translator';files=$manifest}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $dest 'SOURCE-MANIFEST.json') -Encoding utf8
Write-Output "HID_EXPORT_PASS files=$($manifest.Count) destination=$dest"
