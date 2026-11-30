#requires -Version 7.0
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot
$package=Join-Path ([IO.Path]::GetTempPath()) ('freeinput-release-check-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $package|Out-Null
$required=@('FreeInput.exe','Start-freeinput.cmd','Mapper.Frontend.exe','output-setup/FreeInput.OutputSetup.exe','output-setup/HIDMaestro.Core.dll','service/profileCompiler.ps1','service/controlLayoutCompiler.ps1','service/stickRingCompiler.ps1','service/postureCompiler.ps1','backend/build/v1-win/Release/mapper_pc_app.exe','backend/build/v1-bridge/OfficialBridge.dll','web/index.html','web/assets/main.js','licenses/FreeInput-MIT.txt','licenses/controller-protocols/SDL-zlib.txt','licenses/frontend/inventory.json')
foreach($name in $required){$path=Join-Path $package $name;New-Item -ItemType Directory -Force -Path (Split-Path $path)|Out-Null;Set-Content -LiteralPath $path -Value 'synthetic packaging fixture'}
function Manifest {
 @{source_head='synthetic';trusted=@()}|ConvertTo-Json|Set-Content "$package/INTEGRATION.json"
 $files=@(Get-ChildItem $package -File -Recurse|Where-Object Name -ne 'RELEASE.json'|ForEach-Object {@{path=[IO.Path]::GetRelativePath($package,$_.FullName);sha256=(Get-FileHash $_.FullName).Hash}})
 @{version='0.3-test';source_head='synthetic';files=$files;app=(Get-FileHash "$package/backend/build/v1-win/Release/mapper_pc_app.exe").Hash;bridge=(Get-FileHash "$package/backend/build/v1-bridge/OfficialBridge.dll").Hash}|ConvertTo-Json -Depth 5|Set-Content "$package/RELEASE.json"
}
function ExpectFailure([string]$pattern){
 try{& "$repo/tools/verify-release.ps1" -Package $package}catch{if($_ -match $pattern){return};throw}
 throw "Verifier failed to reject: $pattern"
}
Manifest
& "$repo/tools/verify-release.ps1" -Package $package
Set-Content "$package/unlisted.txt" 'unexpected'
ExpectFailure 'Unregistered package file'
Remove-Item -LiteralPath "$package/unlisted.txt"
New-Item -ItemType Directory "$package/evidence"|Out-Null
Set-Content "$package/evidence/private.txt" 'synthetic personal artifact'
Manifest
ExpectFailure 'Local-only content'
Remove-Item -LiteralPath "$package/evidence/private.txt"
Remove-Item -LiteralPath "$package/service/controlLayoutCompiler.ps1"
Manifest
ExpectFailure 'Missing runtime component'
Write-Output 'RELEASE_HYGIENE_PASS: unexpected files, recorded private artifacts and missing layout compiler rejected'
