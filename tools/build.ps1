#requires -Version 7.0
param(
 [string]$CMake='cmake', [string]$Dotnet='dotnet', [string]$Node='node',
 [string]$NpmCli='', [string]$BuildDirectory='build/v03',
 [string]$WebViewRuntime='', [switch]$SkipTests, [switch]$IncludeGameCalibration,
 [switch]$ResumeNativeBuild, [ValidateRange(1,8)][int]$TestParallelism=4
)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
Push-Location $root
try {
& "$root/tools/check-source-hygiene.ps1" -Root $root
if(!$NpmCli -and (Test-Path "$root/dependencies/npm/bin/npm-cli.js")){$NpmCli="$root/dependencies/npm/bin/npm-cli.js"}
if($NpmCli){$NpmCli=(Resolve-Path -LiteralPath $NpmCli).Path}
$dependencyLock=Get-Content -LiteralPath (Join-Path $root 'dependencies.lock.json') -Raw | ConvertFrom-Json
foreach($entry in $dependencyLock.files){
 if($entry.path -eq 'dependencies/WebView2/msedgewebview2.exe' -and !$WebViewRuntime){continue}
 $file=if($entry.path -eq 'dependencies/WebView2/msedgewebview2.exe'){Join-Path $WebViewRuntime 'msedgewebview2.exe'}else{Join-Path $root $entry.path}
 if(!(Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file).Hash -ne $entry.sha256){throw "Dependency integrity mismatch: $($entry.path)"}
}
$work=[IO.Path]::GetFullPath((Join-Path $root $BuildDirectory))
if(!$work.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Build directory must be inside this checkout'}
if(Test-Path -LiteralPath $work){
 if(!$ResumeNativeBuild){throw 'Use an empty build directory; the build never overlays an older delivery'}
 foreach($later in 'runtime','sdk','managed','bridge'){
  if(Test-Path -LiteralPath (Join-Path $work $later)){throw 'Resume is only allowed for an interrupted native build, before runtime staging'}
 }
 $caches=@(Get-ChildItem -LiteralPath $work -Directory | ForEach-Object {Join-Path $_.FullName 'CMakeCache.txt'} | Where-Object {Test-Path -LiteralPath $_})
 if(!$caches.Count){throw 'No native build cache to resume'}
 foreach($cache in $caches){
  $source=@(Get-Content -LiteralPath $cache | Where-Object {$_ -like 'CMAKE_HOME_DIRECTORY:INTERNAL=*'})
  if($source.Count -ne 1 -or [IO.Path]::GetFullPath($source[0].Substring($source[0].IndexOf('=')+1)) -ne $root){throw 'Native build cache belongs to another checkout'}
 }
 # Rebuild and rerun every test below; never reuse a previous passing result.
}else{
 if($ResumeNativeBuild){throw 'No interrupted native build exists'}
 New-Item -ItemType Directory -Path $work | Out-Null
}
$env:PATH=(Split-Path (Get-Command $Node).Source)+';'+$env:PATH
function Invoke-Checked([string]$Executable,[string[]]$Arguments){
 & $Executable @Arguments
 if($LASTEXITCODE){throw "$Executable failed with exit code $LASTEXITCODE"}
}
$ctest=Join-Path (Split-Path (Get-Command $CMake).Source) 'ctest.exe'
# Restore before any Node-based tests, including descriptor conversion tests.
Push-Location "$root/frontend/spike"
try {
 if($NpmCli){Invoke-Checked $Node @($NpmCli,'ci','--ignore-scripts','--no-audit','--no-fund')}
 else{Invoke-Checked 'npm.cmd' @('ci','--ignore-scripts','--no-audit','--no-fund')}
}finally{Pop-Location}
foreach($platform in 'portable','windows'){
 Invoke-Checked $CMake @('-S',$root,'-B',"$work/$platform",'-A','x64',"-DMAPPER_BUILD_WINDOWS_PLATFORM=$($platform -eq 'windows')",'-DMAPPER_TEST_SPACE_AIM=ON','-DMAPPER_TEST_BASIC_ADVANCED=ON')
 foreach($configuration in 'Debug','Release'){
  Invoke-Checked $CMake @('--build',"$work/$platform",'--config',$configuration,'--parallel','8')
  if(!$SkipTests){Invoke-Checked $ctest @('--test-dir',"$work/$platform",'-C',$configuration,'--parallel',"$TestParallelism",'--output-on-failure','--output-log',"$work/$platform-$configuration-tests.log")}
 }
}
$adapter=Join-Path $root 'src/platform/windows/output/hidmaestro_official'
$inputs=Join-Path $root 'third_party/hidmaestro203'
& "$adapter/build-local-sdk.ps1" -SourceZip "$inputs/HIDMaestro-v2.0.3-source.zip" -OfficialDll "$inputs/HIDMaestro.Core.dll" -BuildDirectory "$work/sdk" -Dotnet $Dotnet
$sdk="$work/sdk/bin/Release/net10.0-windows10.0.26100.0/HIDMaestro.Core.dll"
New-Item -ItemType Directory -Path "$work/managed" | Out-Null
Copy-Item "$adapter/OfficialBridge.csproj","$adapter/Bridge.cs","$adapter/MatchedReportEncoder.cs" "$work/managed"
Invoke-Checked $Dotnet @('publish',"$work/managed/OfficialBridge.csproj",'-r','win-x64','-c','Release',"-p:HIDMAESTRO_OFFICIAL_DLL=$sdk",'-o',"$work/bridge")
if(!$SkipTests){
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_touch_service.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-Bridge',"$work/bridge/OfficialBridge.dll")
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/frontend_adapter_response/test.csproj",'-c','Release')
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_raw_imu.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-Bridge',"$work/bridge/OfficialBridge.dll")
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/dse_controls/DseControlsTests.csproj",'-c','Release',"-p:HIDMAESTRO_OFFICIAL_DLL=$sdk")
}
if(!$SkipTests){
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_mouse_wheel.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_chord_modes.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe")
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/switch2_output/test.csproj",'-c','Release',"-p:HIDMAESTRO_OFFICIAL_DLL=$sdk")
 Invoke-Checked $Node @("$root/tests/frontend-switch2.mjs","$work/switch2-tests")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_output_conversion.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-Bridge',"$work/bridge/OfficialBridge.dll",'-Cases',"$work/switch2-tests/cases.json")
}
$stage="$work/runtime"
Invoke-Checked $CMake @('-S',"$root/frontend/launcher",'-B',"$work/launcher",'-A','x64')
Invoke-Checked $CMake @('--build',"$work/launcher",'--config','Release','--parallel','4')
if(!$SkipTests){Invoke-Checked $ctest @('--test-dir',"$work/launcher",'-C','Release','--output-on-failure')}
Invoke-Checked $Dotnet @('publish',"$root/frontend/host/Mapper.Frontend.csproj",'-c','Release','--self-contained','true','-p:RestoreLockedMode=true','-o',$stage)
Copy-Item -LiteralPath "$work/launcher/Release/FreeInput.exe" -Destination $stage
Invoke-Checked $Dotnet @('publish',"$root/frontend/output-setup/OutputSetup.csproj",'-c','Release','-r','win-x64','--self-contained','true',"-p:HIDMAESTRO_OFFICIAL_DLL=$sdk",'-o',"$stage/output-setup")
Push-Location "$root/frontend/spike"
try {
 Invoke-Checked $Node @('node_modules/typescript/bin/tsc','--noEmit')
 Invoke-Checked $Node @('node_modules/vite/bin/vite.js','build','--outDir',"$stage/web")
}finally{Pop-Location}
if(!$SkipTests){
 & "$root/tests/release_hygiene.ps1"
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_input_contract.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-Evidence',"$work/input-contract.json",'-DescriptorTool',"$work/windows/Release/input_editor_descriptors.exe")
 Invoke-Checked $Node @("$root/tests/frontend-input-presentation.mjs","$work/input-contract.json")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_camera_actions.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe")
 Invoke-Checked $Node @("$root/tests/frontend-stick-rings.mjs")
 Invoke-Checked $Node @("$root/tests/frontend-curve-intervals.mjs")
 Invoke-Checked $Node @("$root/tests/frontend-curve-backend.mjs","$work/windows/Release/curve_backend_probe.exe")
 Invoke-Checked $Node @("$root/tests/frontend-stick-axes.mjs","$work/windows/Release/curve_backend_probe.exe")
 Invoke-Checked $Node @("$root/tests/frontend-output-conversion.mjs","$work/output-conversion-tests")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_output_conversion.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-Bridge',"$work/bridge/OfficialBridge.dll",'-Cases',"$work/output-conversion-tests/cases.json")
 foreach($test in 'frontend-control-layouts','frontend-generic-controls','frontend-input-conversion','frontend-profile-loading','frontend-localization','frontend-monitor-recovery','frontend-environment-status','frontend-gyro-availability'){
  Invoke-Checked $Node @("$root/tests/$test.mjs")
 }
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_control_layouts.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-DescriptorTool',"$work/windows/Release/contract_app_controller_family_tests.exe")
 Invoke-Checked $Node @("$root/tests/frontend-autosave.mjs")
 Invoke-Checked $Node @("$root/tests/frontend-filter-modules.mjs","$work/filter-modules/cases.json")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_filter_modules.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe",'-Cases',"$work/filter-modules/cases.json")
 Invoke-Checked $Node @("$root/tests/frontend-autosave-workspace.mjs")
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/frontend_diagnostics/test.csproj",'-c','Release')
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/frontend_environment/test.csproj",'-c','Release')
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/session_start/test.csproj",'-c','Release')
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/desktop_deployment/test.csproj",'-c','Release')
 Invoke-Checked $Dotnet @('run','--project',"$root/tests/desktop_dialogs/test.csproj",'-c','Release','--',"$work/dialog-evidence")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_posture.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe")
 Invoke-Checked $Node @("$root/tests/frontend-game-calibration.mjs")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_game_calibration.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_stick_rings.ps1",'-App',"$work/windows/Release/mapper_pc_app.exe")
 Invoke-Checked $Node @("$root/tests/export-persona-targets.mjs","$work/persona-targets.json")
 Invoke-Checked 'powershell.exe' @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$root/tests/frontend_persona_targets.ps1",'-Catalog',"$work/persona-targets.json",'-App',"$work/windows/Release/mapper_pc_app.exe")
}
New-Item -ItemType Directory -Force "$stage/backend/build/v1-win/Release","$stage/backend/build/v1-bridge","$stage/backend/docs","$stage/backend/tools","$stage/licenses" | Out-Null
Copy-Item "$work/windows/Release/mapper_pc_app.exe" "$stage/backend/build/v1-win/Release"
Copy-Item "$work/bridge/OfficialBridge.dll" "$stage/backend/build/v1-bridge"
# The C++ application uses the release MSVC runtime. Include the matching
# redistributable files from this build's VS instance, never from an old package.
$vsLine=Get-Content "$work/windows/CMakeCache.txt" | Where-Object {$_ -like 'CMAKE_GENERATOR_INSTANCE:INTERNAL=*'}
$vs=$vsLine.Substring($vsLine.IndexOf('=')+1)
$redistVersion=(Get-Content "$vs/VC/Auxiliary/Build/Microsoft.VCRedistVersion.default.txt" -Raw).Trim()
$crt=@(Get-ChildItem "$vs/VC/Redist/MSVC/$redistVersion/x64" -Directory -Filter 'Microsoft.VC*.CRT')
if($crt.Count -ne 1){throw 'Cannot identify the MSVC x64 redistributable for this compiler'}
Copy-Item "$($crt[0].FullName)/*.dll" "$stage/backend/build/v1-win/Release"
Copy-Item "$($crt[0].FullName)/*.dll" $stage
Copy-Item "$root/docs/profile-catalog" "$stage/backend/docs" -Recurse
Copy-Item "$root/profiles" "$stage/backend" -Recurse
foreach($name in 'mapper-ui-profile','mapper-ui-default-layouts','mapper-ui-filter','mapper-ui-basic-advanced','mapper-ui-touch','mapper-ui-device-state','mapper-ui-input-model','mapper-ui-session','mapper-v1-output-routes'){
 Copy-Item "$root/tools/$name.ps1" "$stage/backend/tools"
}
New-Item -ItemType Directory "$stage/service" | Out-Null
foreach($name in 'adapter.ps1','profileCompiler.ps1','controlLayoutCompiler.ps1','stickRingCompiler.ps1','postureCompiler.ps1','filter-strength-families-v1.json','filter-strength-families-v2.json','filter-strength-families-v3.json','independentFilterCompiler.ps1'){
 Copy-Item "$root/frontend/service/$name" "$stage/service"
}
Copy-Item "$root/frontend/run-mapper-frontend.ps1","$root/frontend/Start-freeinput.cmd" $stage
Copy-Item "$inputs/LICENSE" "$stage/licenses/HIDMaestro.txt"
Copy-Item "$inputs/THIRD-PARTY-NOTICES.txt" "$stage/licenses/HIDMaestro-notices.txt"
Copy-Item "$root/frontend/spike/src/assets/gamepads/LICENSE.txt" "$stage/licenses/gamepads-CC0.txt"
Copy-Item "$root/frontend/spike/src/assets/mouse/LICENSE.txt" "$stage/licenses/mouse-MIT.txt"
Copy-Item "$root/LICENSE" "$stage/licenses/FreeInput-MIT.txt"
Copy-Item "$root/third_party/controller_protocols" "$stage/licenses/controller-protocols" -Recurse
 Copy-Item "$root/third_party/hidhide" "$stage/licenses/hidhide" -Recurse
Invoke-Checked $Node @("$root/tools/collect-web-notices.mjs","$stage/licenses/frontend")
& "$root/tools/collect-managed-notices.ps1" -Assets "$root/frontend/host/obj/project.assets.json" -Stage $stage
if($WebViewRuntime){
 $browser=(Resolve-Path -LiteralPath $WebViewRuntime).Path
 if(!(Test-Path -LiteralPath "$browser/msedgewebview2.exe")){throw 'Incomplete WebView2 fixed runtime'}
 New-Item -ItemType Directory "$stage/runtime" | Out-Null
 Copy-Item -LiteralPath $browser -Destination "$stage/runtime/WebView2" -Recurse
}
# Optional PC-only measurement executable; never a Core/runtime dependency.
if($IncludeGameCalibration){
 & "$root/tools/build-game-calibration.ps1" -Dotnet $Dotnet -Bridge "$work/bridge/OfficialBridge.dll" -Destination "$stage/plugins/game-calibration" -CrtDirectory $stage
}
# Pin the binaries built in THIS run; never import a historical executable/hash.
$appHash=(Get-FileHash "$stage/backend/build/v1-win/Release/mapper_pc_app.exe").Hash
$bridgeHash=(Get-FileHash "$stage/backend/build/v1-bridge/OfficialBridge.dll").Hash
$session="$stage/backend/tools/mapper-ui-session.ps1"
$script=[IO.File]::ReadAllText($session)
$script=$script -replace "MapperUiExpectedAppHash='[A-F0-9]+'","MapperUiExpectedAppHash='$appHash'"
$script=$script -replace "MapperUiExpectedBridgeHash='[A-F0-9]+'","MapperUiExpectedBridgeHash='$bridgeHash'"
[IO.File]::WriteAllText($session,$script,[Text.UTF8Encoding]::new($true))
& "$root/frontend/prepare-stage-scripts.ps1" -Stage $stage
$trusted=@(Get-ChildItem "$stage/backend","$stage/service","$stage/web","$stage/output-setup" -File -Recurse | ForEach-Object {@{path=[IO.Path]::GetRelativePath($stage,$_.FullName);sha256=(Get-FileHash $_.FullName).Hash}})
$head=git -C $root rev-parse HEAD
@{version=1;release='FreeInput 0.1';source_head=$head;trusted=$trusted}|ConvertTo-Json -Depth 8|Set-Content "$stage/INTEGRATION.json" -Encoding utf8
$files=@(Get-ChildItem $stage -File -Recurse | ForEach-Object {@{path=[IO.Path]::GetRelativePath($stage,$_.FullName);sha256=(Get-FileHash $_.FullName).Hash}})
@{version='0.1';source_head=$head;source_dirty=[bool](git -C $root status --porcelain);app=$appHash;bridge=$bridgeHash;files=$files}|ConvertTo-Json -Depth 8|Set-Content "$stage/RELEASE.json" -Encoding utf8
& "$root/tools/verify-release.ps1" -Package $stage
Write-Output "BUILT: $stage/FreeInput.exe"
}finally{Pop-Location}
