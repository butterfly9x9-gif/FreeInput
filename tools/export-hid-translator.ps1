#requires -Version 7.0
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$dest=[IO.Path]::GetFullPath($Destination)
if((Test-Path -LiteralPath $dest) -or $dest -eq $root -or $dest.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Export requires a new directory outside the source tree'}
$files=@{
 'LICENSE'='LICENSE'; 'sdk/hid/CMakeLists.txt'='CMakeLists.txt'; 'sdk/hid/README.md'='README.md';
 'sdk/hid/README.zh-CN.md'='README.zh-CN.md';
 'sdk/examples/translator_session.cpp'='examples/translator_session.cpp';
 'sdk/hid/implementation/CMakeLists.txt'='sdk/hid/implementation/CMakeLists.txt';
 'src/input/freehid.cmake'='src/input/freehid.cmake';
 'docs/CONTROLLER_FAMILIES.md'='docs/CONTROLLER_FAMILIES.md'
}
# Include the translator's exact translation units and their local include
# closure. Adding a consumer module under src/input no longer exports it.
$pending=[Collections.Generic.Queue[string]]::new()
$build=Get-Content -LiteralPath (Join-Path $root 'src/input/freehid.cmake') -Raw
foreach($match in [regex]::Matches($build,'\$\{CMAKE_CURRENT_LIST_DIR\}/([\w/]+\.cpp)')){
 $pending.Enqueue('src/input/'+$match.Groups[1].Value)
}
$pending.Enqueue('src/input/translator.h')
while($pending.Count){
 $relative=$pending.Dequeue()
 if($files.ContainsKey($relative)){continue}
 if($relative -match '^src/(app|core|output|platform|timing)/' -or $relative -match '^src/input/(generic_hid|hid_report_decoder|standard_input_session|input_description|sample_timeline|native_state|logical_devices|joycon_pair)'){
  throw "Non-translator dependency in FreeHid export: $relative"
 }
 $file=Get-Item -LiteralPath (Join-Path $root $relative)
 if($file.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Linked files are not exportable'}
 $files[$relative]=$relative
 foreach($include in [regex]::Matches((Get-Content -LiteralPath $file.FullName -Raw),'(?m)^\s*#\s*include\s*"([^"]+)"')){
  $name=$include.Groups[1].Value
  if($name.StartsWith("pico/")){continue} # Optional external Pico SDK, not a bundled dependency.
  $path=Join-Path (Split-Path $file.FullName) $name
  if(!(Test-Path -LiteralPath $path)){$path=Join-Path (Join-Path $root 'src') $name}
  if(!(Test-Path -LiteralPath $path)){throw "Unresolved translation include: $name"}
  $resolved=[IO.Path]::GetFullPath($path)
  if(!$resolved.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Include escaped source root'}
  $pending.Enqueue([IO.Path]::GetRelativePath($root,$resolved).Replace('\','/'))
 }
}
# Preserve protocol provenance/licensing alongside exactly the compiled code.
foreach($dir in 'third_party/controller_protocols'){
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
 $original=Join-Path $root $source
 if($source -like 'sdk/hid/README*.md'){
  # The exported README lives at the component root, alongside its copies of
  # LICENSE, docs and third_party. Its example moves from sdk/examples.
  $body=[IO.File]::ReadAllText($original).Replace('](../../','](').Replace('](../examples/','](examples/')
  $bytes=[Text.Encoding]::UTF8.GetBytes($body)
  $hash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
  [IO.File]::WriteAllBytes($target,$bytes)
 }else{
  Copy-Item -LiteralPath $original -Destination $target
  $hash=(Get-FileHash -LiteralPath $original).Hash
 }
 if((Get-FileHash -LiteralPath $target).Hash -ne $hash){throw 'Export hash mismatch'}
 $manifest+=@{path=$files[$source];sha256=$hash}
}
@('/build/','/out/','/.vs/','/SOURCE-MANIFEST.json','CMakeUserPresets.json')|Set-Content -LiteralPath (Join-Path $dest '.gitignore') -Encoding utf8
'* text=auto'|Set-Content -LiteralPath (Join-Path $dest '.gitattributes') -Encoding utf8
@{version=1;component='hid-translator';files=$manifest}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $dest 'SOURCE-MANIFEST.json') -Encoding utf8
Write-Output "HID_EXPORT_PASS files=$($manifest.Count) destination=$dest"
