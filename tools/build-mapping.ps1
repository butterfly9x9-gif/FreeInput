#requires -Version 7.0
param([string]$CMake='cmake',[string]$Dotnet='dotnet',
      [string]$BuildDirectory='build/mapping',[switch]$SkipTests,
      [string]$GameInputDirectory,[string]$OcrRuntime,[string]$ProductVersion,[switch]$WithoutOcr,[switch]$WithoutSurfaceCompatibility)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$work=[IO.Path]::GetFullPath($BuildDirectory,$root)
if(!$work.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){
 throw 'Build directory must be inside this checkout'
}
if(Test-Path -LiteralPath $work){throw 'Use a fresh build directory for mapping delivery'}
function Invoke-Checked([string]$Executable,[string[]]$Arguments){
 & $Executable @Arguments
 if($LASTEXITCODE){throw "$Executable failed with exit code $LASTEXITCODE"}
}
Push-Location $root
try{
 $ctest=Join-Path (Split-Path (Get-Command $CMake).Source) 'ctest.exe'
 $core="$work/Release"
 if($WithoutOcr -and $OcrRuntime){throw 'Choose either -OcrRuntime or -WithoutOcr'}
 if(!$WithoutOcr -and !$OcrRuntime){
  & "$root/frontend/Orbit/Capture/prepare.ps1" -BuildDirectory "$work/ocr"
  $OcrRuntime="$work/ocr/Release/ocr-runtime.json"
 }
 if($OcrRuntime){$ocr=Get-Content -LiteralPath $OcrRuntime -Raw | ConvertFrom-Json}
 if(!$SkipTests){
  Invoke-Checked python @('-B','tools/check-architecture.py')
  Invoke-Checked node @('tests/orbit-touch-regions.mjs')
 }
 $configure=@('-S',$root,'-B',$work,'-A','x64','-DMAPPER_BUILD_WINDOWS_PLATFORM=ON')
 if($GameInputDirectory){$configure+="-DFETCHCONTENT_SOURCE_DIR_GAMEINPUT_SDK=$((Resolve-Path -LiteralPath $GameInputDirectory).Path)"}
 if(!$SkipTests){$configure+=@('-DMAPPER_TEST_BASIC_ADVANCED=ON',"-DFI_TEST_DOTNET=$((Get-Command $Dotnet).Source)")}
 Invoke-Checked $CMake $configure
 $build=@('--build',$work,'--config','Release','--parallel','6')
 if($SkipTests){
  $build+=@('--target','freeinput_mapping','freeinput_runtime')
 }
 Invoke-Checked $CMake $build
 . "$PSScriptRoot/build-official-bridge.ps1" -Root $root -Work $work -Dotnet $Dotnet
 Copy-Item -LiteralPath "$work/bridge/OfficialBridge.dll" -Destination $core
 if(!$SkipTests){
  Invoke-Checked $ctest @('--test-dir',$work,'-C','Release','--output-on-failure','--no-tests=error')
  Invoke-Checked $Dotnet @('run','--project','tests/BehaviorMapping','-c','Release')
  Invoke-Checked $Dotnet @('run','--project','tests/MappingRuntime','-c','Release',"-p:BehaviorCoreDirectory=$core")
  Invoke-Checked $Dotnet @('run','--project','tests/SurfaceCompatibility','-c','Release',"-p:BehaviorCoreDirectory=$core")
 }
 $desktop=@('publish','frontend/Orbit/Orbit.csproj','-c','Release',"-p:BehaviorCoreDirectory=$core",
     '-o',"$work/standalone")
 if($ProductVersion){$desktop+="-p:Version=$ProductVersion"}
 Invoke-Checked $Dotnet $desktop
 Invoke-Checked $Dotnet @('publish','frontend/output-setup/OutputSetup.csproj','-c','Release','-r','win-x64',
     '--self-contained','true',"-p:HIDMAESTRO_OFFICIAL_DLL=$sdk",'-o',"$work/standalone/output-setup")
 # Use the selected Visual Studio installation's redistributable x64 desktop CRT.
 $vs=(Select-String -LiteralPath "$work/CMakeCache.txt" '^CMAKE_GENERATOR_INSTANCE:INTERNAL=(.+)$').Matches.Groups[1].Value
 $crt=Get-Item "$vs/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT" | Sort-Object { [version]$_.Parent.Parent.Name } -Descending | Select-Object -First 1
 if(!$crt){throw 'Missing x64 Visual C++ redistributable libraries'}
 Copy-Item "$($crt.FullName)/*.dll" -Destination "$work/standalone"
 $check=@('-B','tools/check-mapping-package.py',"$work/standalone")
 if($WithoutOcr){$check+='--without-ocr'}
 else{
  $runtime="$work/standalone/Capture/Runtime"
  Invoke-Checked $ocr.python @('-I','-S','-B','frontend/Orbit/Capture/bundle.py',$ocr.packages,$runtime)
  Copy-Item "$($crt.FullName)/*.dll" -Destination $runtime
 }
 Invoke-Checked python $check
 if(!$SkipTests){
  if(!$WithoutOcr){Invoke-Checked python @('-B','tests/Orbit/ocr-package.py',"$work/standalone")}
  Invoke-Checked python @('-B','tests/live/catalog.py',"$work/standalone")
 }
 New-Item -ItemType Directory -Force "$work/standalone/licenses" | Out-Null
 Copy-Item "$inputs/LICENSE","$inputs/THIRD-PARTY-NOTICES.txt" "$work/standalone/licenses"
 Write-Output "Mapping build: $work/standalone/FreeInput.Orbit.exe"
}finally{Pop-Location}
