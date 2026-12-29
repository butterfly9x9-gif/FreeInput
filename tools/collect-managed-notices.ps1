#requires -Version 7.0
param([Parameter(Mandatory)][string]$Assets,[Parameter(Mandatory)][string]$Stage,[string]$RuntimeName='Mapper.Frontend')
$ErrorActionPreference='Stop'
$assetsData=Get-Content -LiteralPath $Assets -Raw|ConvertFrom-Json -AsHashtable
$roots=@($assetsData.packageFolders.Keys)
$packages=@{}
foreach($entry in $assetsData.libraries.GetEnumerator()){
 if($entry.Value.type -eq 'package'){$packages[$entry.Key.ToLowerInvariant()]=$entry.Value.path}
}
$config=Get-Content -LiteralPath (Join-Path $Stage "$RuntimeName.runtimeconfig.json") -Raw|ConvertFrom-Json
foreach($framework in $config.runtimeOptions.includedFrameworks){
 $name=([string]$framework.name).ToLowerInvariant()+'.runtime.win-x64'
 $packages["$name/$($framework.version)"]="$name/$($framework.version)"
}
$inventory=@()
foreach($key in $packages.Keys | Sort-Object){
 $directory=@($roots|ForEach-Object {Join-Path $_ $packages[$key]}|Where-Object {Test-Path -LiteralPath $_ -PathType Container})|Select-Object -First 1
 if(!$directory){throw "Package source not found for notices: $key"}
 $notices=@(Get-ChildItem -LiteralPath $directory -File | Where-Object Name -Match '^(LICEN[SC]E|NOTICE|THIRD-PARTY-NOTICES)(\.|$)')
 if(!$notices.Count){throw "Missing package notice, requires review: $key"}
 $target=Join-Path $Stage ('licenses/managed/'+$key.Replace('/','@'))
 New-Item -ItemType Directory -Force -Path $target|Out-Null
 foreach($notice in $notices){Copy-Item -LiteralPath $notice.FullName -Destination $target}
 $inventory+=@{package=$key;notices=@($notices.Name)}
}
$inventory|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $Stage 'licenses/managed/inventory.json') -Encoding utf8
Write-Output "MANAGED_NOTICES_PASS packages=$($inventory.Count)"
