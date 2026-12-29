#requires -Version 7.0
param([string]$Root,[string]$Work,[string]$Dotnet)
$ErrorActionPreference='Stop'
$adapter=Join-Path $root 'src/platform/windows/output/hidmaestro_official'
$inputs=Join-Path $root 'third_party/hidmaestro203'
& "$adapter/build-local-sdk.ps1" -SourceZip "$inputs/HIDMaestro-v2.0.3-source.zip" -OfficialDll "$inputs/HIDMaestro.Core.dll" -BuildDirectory "$work/official-sdk" -Dotnet $Dotnet
$sdk="$work/official-sdk/bin/Release/net10.0-windows10.0.26100.0/HIDMaestro.Core.dll"
New-Item -ItemType Directory -Path "$work/managed" | Out-Null
Copy-Item "$adapter/OfficialBridge.csproj","$adapter/Bridge.cs","$adapter/SlotRelease.cs","$adapter/MatchedReportEncoder.cs","$Root/src/contracts/VirtualGyro.cs" "$work/managed"
$publish=@('publish',"$work/managed/OfficialBridge.csproj",'-r','win-x64','-c','Release',"-p:HIDMAESTRO_OFFICIAL_DLL=$sdk",'-o',"$work/bridge")
& $Dotnet @publish
if($LASTEXITCODE){throw 'OfficialBridge publish failed'}
