#requires -Version 7.0
# Build from an audited snapshot, including new files absent from the last Git commit.
param([Parameter(Mandatory)][string]$Destination,
      [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+(?:\.\d+)?$')][string]$Version,
      [string]$CMake='cmake',[string]$Dotnet='dotnet',
      [string]$GameInputDirectory,[string]$OcrRuntime,
      [string]$Compiler,[string]$ChineseMessages,[ValidateRange(0,999999999)][int]$Preview=0)
$ErrorActionPreference='Stop'
if([bool]$Compiler -ne [bool]$ChineseMessages){throw 'Provide both Inno Setup and its Chinese translation'}
if($env:FREEINPUT_TEST_CONTROLLER -eq '1'){throw 'Hardware test mode must be off for a release build'}
$dest=[IO.Path]::GetFullPath($Destination)
if(Test-Path -LiteralPath $dest){throw 'Choose a new output directory outside the repository'}
$source=Join-Path $dest 'source'
$tree=Join-Path $dest 'work'
$CMake=(Get-Command $CMake).Source
$Dotnet=(Get-Command $Dotnet).Source
$ctest=Join-Path (Split-Path $CMake) 'ctest.exe'
if($GameInputDirectory){$GameInputDirectory=(Resolve-Path -LiteralPath $GameInputDirectory).Path}
if($OcrRuntime){$OcrRuntime=(Resolve-Path -LiteralPath $OcrRuntime).Path}
if($Compiler){
 $Compiler=(Resolve-Path -LiteralPath $Compiler).Path
 $ChineseMessages=(Resolve-Path -LiteralPath $ChineseMessages).Path
}
function Invoke-ReleaseTool([string]$Tool,[string[]]$Arguments){
 & $Tool @Arguments
 if($LASTEXITCODE){throw "$Tool failed with exit code $LASTEXITCODE"}
}
& "$PSScriptRoot/export-source.ps1" -Destination $source
$identity=Invoke-ReleaseTool python @('-B',"$source/tools/orbit-release.py",'source',$source)
if($identity -notmatch '^[0-9a-f]{64}$'){throw 'Invalid source digest'}
Copy-Item -LiteralPath $source -Destination $tree -Recurse
Push-Location $tree
try{
 $check=Invoke-ReleaseTool python @('-B','tools/orbit-release.py','source','.')
 if($check -ne $identity){throw 'Source changed before compilation'}
 Invoke-ReleaseTool python @('-B','tests/orbit-release.py')
 & ./tools/build-mapping.ps1 -CMake $CMake -Dotnet $Dotnet -BuildDirectory 'build/rc' -ProductVersion $Version -GameInputDirectory $GameInputDirectory -OcrRuntime $OcrRuntime
 $work="$tree/build/rc"
 $package="$work/standalone"
 $launcher="$work/launcher"
 Invoke-ReleaseTool $CMake @('-S','frontend/launcher','-B',$launcher,'-A','x64','-DFI_ORBIT_LAUNCHER=ON',"-DFI_PRODUCT_VERSION=$Version")
 Invoke-ReleaseTool $CMake @('--build',$launcher,'--config','Release','--parallel','4')
 if((Get-Item "$launcher/Release/FreeInput.exe").VersionInfo.ProductVersion -cne $Version){throw 'Launcher version differs from release'}
 Invoke-ReleaseTool $ctest @('--test-dir',$launcher,'-C','Release','--output-on-failure','--no-tests=error')
 Copy-Item -LiteralPath "$launcher/Release/FreeInput.exe" -Destination $package
 Copy-Item -LiteralPath LICENSE -Destination "$package/licenses/FreeInput-MIT.txt"
 Copy-Item -LiteralPath third_party/controller_protocols -Destination "$package/licenses/controller-protocols" -Recurse
 Copy-Item -LiteralPath third_party/hidhide -Destination "$package/licenses/hidhide" -Recurse
 & ./tools/collect-managed-notices.ps1 -Assets frontend/Orbit/obj/project.assets.json -Stage $package -RuntimeName FreeInput.Orbit
 Invoke-ReleaseTool python @('-B','tools/stage-orbit-docs.py',$package)
 $dll="$package/freeinput_mapping.dll"
 $replay="$work/sdk/mapping/Release/freeinput_replay.exe"
 Invoke-ReleaseTool node @('tests/Orbit/drafts.cjs')
 Invoke-ReleaseTool node @('tests/Orbit/preset-entry.cjs',"$package/Web",$dll)
 foreach($test in 'updates','startup-check','mapping-chip','touch-focus','operation-layers','layer-conditions','custom-shaping','gyro-gravity'){Invoke-ReleaseTool node @("tests/Orbit/$test.cjs","$package/Web")}
 $diagnostics=New-Item -ItemType Directory "$dest/tests"
 $startupFixture=$env:FREEINPUT_TEST_STARTUP
 try{
  $env:FREEINPUT_TEST_STARTUP='1'
  $desktop=Start-Process -FilePath "$package/FreeInput.Orbit.exe" -WindowStyle Hidden -ArgumentList "--version mapping --self-test --diagnostics `"$diagnostics/desktop.json`"" -PassThru
 }finally{$env:FREEINPUT_TEST_STARTUP=$startupFixture}
 if(!$desktop.WaitForExit(180000)){throw 'Desktop self-test timed out'}
 if($desktop.ExitCode -or !(Get-Content -LiteralPath "$diagnostics/desktop.json" -Raw|ConvertFrom-Json).success){throw 'Desktop self-test failed'}
 $mixed=Get-ChildItem -Path "$diagnostics/mapping-run-*/mixed-orbit.json" -File
 if(@($mixed).Count -ne 1){throw 'Missing mixed workspace'}
 Invoke-ReleaseTool python @('-B','sdk/mapping/tests/boundaries.py',$dll,$replay,'--editor',$mixed.FullName)
 Invoke-ReleaseTool python @('-B','sdk/mapping/tests/workspace.py',$dll)
 Invoke-ReleaseTool python @('-B','sdk/mapping/tests/orbit_review.py',$dll,$replay)
 Invoke-ReleaseTool python @('-B','sdk/mapping/tests/custom_filters.py',$dll)
 Invoke-ReleaseTool python @('-B','sdk/mapping/tests/execution.py',$dll,$replay)
 Invoke-ReleaseTool $Dotnet @('run','--project','tests/updates/Updates.Tests.csproj','-c','Release','--',$mixed.FullName)
 Invoke-ReleaseTool python @('-B','tools/orbit-release.py','seal',$package,$Version,$identity,"$Preview")
 & ./tools/verify-release.ps1 -Package $package
 if($Compiler){
  & ./tests/installer-lifecycle.ps1 -Compiler $Compiler -ChineseMessages $ChineseMessages -Launcher "$package/FreeInput.exe" -FixtureHost "$launcher/Release/launcher_fixture.exe" -Work "$dest/tests/lifecycle"
  & ./tools/build-installer.ps1 -Package $package -Compiler $Compiler -ChineseMessages $ChineseMessages -Destination "$dest/setup"
 }
 Copy-Item -LiteralPath $package -Destination "$dest/portable" -Recurse
 & ./tools/verify-release.ps1 -Package "$dest/portable"
 Write-Output "ORBIT_CANDIDATE_READY $dest"
}finally{Pop-Location}
