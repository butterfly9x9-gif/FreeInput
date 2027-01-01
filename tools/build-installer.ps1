#requires -Version 7.0
param([Parameter(Mandatory)][string]$Package,[Parameter(Mandatory)][string]$Destination,[Parameter(Mandatory)][string]$Compiler,[Parameter(Mandatory)][string]$ChineseMessages,[string]$Version='0.1')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$payload=(Resolve-Path -LiteralPath $Package).Path
$dest=[IO.Path]::GetFullPath($Destination)
if(Test-Path -LiteralPath $dest){throw 'Use a new installer destination'}
if($dest.StartsWith($payload+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Do not put installer output in the runtime payload'}
& "$root/tools/verify-release.ps1" -Package $payload
$manifest=Get-Content -LiteralPath "$payload/RELEASE.json" -Raw|ConvertFrom-Json
if($manifest.product -eq 'FreeInput.Orbit'){
 if($PSBoundParameters.ContainsKey('Version') -and $Version -ne $manifest.version){throw 'Installer version differs from Orbit payload'}
 $Version=$manifest.version
}
$compilerPath=(Resolve-Path -LiteralPath $Compiler).Path
if((Get-FileHash -LiteralPath $compilerPath).Hash -ne 'F02FA0E5F237B47D7ED1EDAE9B991866EC94FE02AF61EB6A73E94F92FE8E0604'){throw 'Use the pinned official Inno Setup 6.7.4 compiler'}
$chinese=(Resolve-Path -LiteralPath $ChineseMessages).Path
if((Get-FileHash -LiteralPath $chinese).Hash -ne '7D544B9BB1D142CFA11F2E5D3CC8ABE2E55F8E066C5124E3772675AA236E1278'){throw 'Chinese installer translation does not match the pinned upstream version'}
$releaseHash=(Get-FileHash -LiteralPath "$payload/RELEASE.json").Hash
. "$root/frontend/installer/InstallerFiles.ps1"
$id=Get-FreeInputInstallerBuildId -Manifest $manifest -ReleaseHash $releaseHash -Version $Version
New-FreeInputInstallerFiles -Root $root -Package $payload -Work "$dest/compiler-input" -Output $dest -Version $Version -BuildId $id -ChineseMessages $chinese
& $compilerPath '/Qp' "$dest/compiler-input/FreeInput.iss"
if($LASTEXITCODE){throw "Installer compiler failed: $LASTEXITCODE"}
$exe=Join-Path $dest "FreeInput-$id-Setup-x64.exe"
$hash=(Get-FileHash -LiteralPath $exe).Hash
"$hash  $([IO.Path]::GetFileName($exe))"|Set-Content -LiteralPath "$dest/SHA256SUMS.txt" -Encoding ascii
@{version=$Version;build=$id;runtime_release_sha256=$releaseHash;installer_sha256=$hash;code_signed=$false;drivers_installed_by_setup=$false}|ConvertTo-Json|Set-Content "$dest/INSTALLER.json" -Encoding utf8
Copy-Item -LiteralPath (Join-Path (Split-Path $compilerPath) 'license.txt') -Destination "$dest/Inno-Setup-LICENSE.txt"
Write-Output "INSTALLER_BUILT: $exe"
