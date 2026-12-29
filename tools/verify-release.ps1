param([Parameter(Mandatory)][string]$Package)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Package).Path
$release=Get-Content -LiteralPath (Join-Path $root 'RELEASE.json') -Raw|ConvertFrom-Json
if($release.product -ceq 'FreeInput.Orbit'){
 & python -B "$PSScriptRoot/orbit-release.py" verify $root
 if($LASTEXITCODE){throw 'Orbit release integrity check failed'}
 return
}
$trust=Get-Content -LiteralPath (Join-Path $root 'INTEGRATION.json') -Raw|ConvertFrom-Json
if($release.version -notin @('0.1','0.3-test') -or $release.source_head -ne $trust.source_head){throw 'Release/source identity mismatch'}
foreach($entry in @($release.files)+@($trust.trusted)){
 $path=[IO.Path]::GetFullPath((Join-Path $root $entry.path))
 if(!$path.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Manifest path escapes package'}
 if(!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-FileHash -LiteralPath $path).Hash -ne $entry.sha256){throw "Integrity mismatch: $($entry.path)"}
}
foreach($required in 'FreeInput.exe','Start-freeinput.cmd','Mapper.Frontend.exe','output-setup/FreeInput.OutputSetup.exe','output-setup/HIDMaestro.Core.dll','service/profileCompiler.ps1','service/controlLayoutCompiler.ps1','service/stickRingCompiler.ps1','service/postureCompiler.ps1','backend/build/v1-win/Release/mapper_pc_app.exe','backend/build/v1-bridge/OfficialBridge.dll','web/index.html','licenses/FreeInput-MIT.txt','licenses/controller-protocols/SDL-zlib.txt','licenses/frontend/inventory.json'){
 if(!(Test-Path -LiteralPath (Join-Path $root $required))){throw "Missing runtime component: $required"}
}
# A valid checksum list must not hide additional files copied into the package.
$registered=@{}
if(@(Get-ChildItem -LiteralPath $root -Recurse -Force | Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint}).Count){throw 'Package contains a filesystem link; publish actual files only'}
foreach($entry in $release.files){
 $name=([string]$entry.path).Replace('\','/')
 if($registered.ContainsKey($name)){throw "Duplicate manifest entry: $name"}
 $registered[$name]=$true
}
foreach($file in Get-ChildItem -LiteralPath $root -File -Recurse -Force){
 $relative=$file.FullName.Substring($root.Length+1).Replace('\','/')
 if($relative -ne 'RELEASE.json' -and !$registered.ContainsKey($relative)){throw "Unregistered package file: $relative"}
 if($relative -match '(^|/)(\.git|node_modules|prototypes|evidence|personal|local-archive|GameCalibrations)(/|$)' -or
    $relative -match '(^|/)(session-[^/]+\.log|adapter-invalid-[^/]+|workspace-preferences\.json|frames-[^/]+\.jsonl|(?:compiled|plan)-[0-9a-f]{32}\.profile\.json)$'){
  throw "Local-only content in package: $relative"
 }
}
if(@(Get-ChildItem "$root/web/assets" -File|Where-Object Name -match 'review.*test|integration-test').Count){throw 'Verification scripts included in production frontend'}
if((Get-FileHash "$root/backend/build/v1-win/Release/mapper_pc_app.exe").Hash -ne $release.app -or (Get-FileHash "$root/backend/build/v1-bridge/OfficialBridge.dll").Hash -ne $release.bridge){throw 'Runtime binary identity mismatch'}
Write-Output "RELEASE_INTEGRITY_PASS files=$($release.files.Count) trusted=$($trust.trusted.Count) source=$($release.source_head) source_dirty=$($release.source_dirty)"
