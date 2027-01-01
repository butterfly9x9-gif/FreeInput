#requires -Version 7.0
param([Parameter(Mandatory)][string]$Compiler,[Parameter(Mandatory)][string]$ChineseMessages,[Parameter(Mandatory)][string]$Launcher,[Parameter(Mandatory)][string]$FixtureHost,[Parameter(Mandatory)][string]$Work)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot
$workRoot=[IO.Path]::GetFullPath($Work)
if(Test-Path -LiteralPath $workRoot){throw 'Use an empty fixture work directory'}
if(Test-Path 'HKCU:/Software/Microsoft/Windows/CurrentVersion/Uninstall/FreeInput-Installer-Fixture_is1'){throw 'Existing fixture installation must be reviewed before testing'}
New-Item -ItemType Directory -Path $workRoot | Out-Null
$install=Join-Path $workRoot 'installed'
$sentinel=Join-Path $workRoot 'user-data/Profiles/fixture.json'
New-Item -ItemType Directory -Path (Split-Path $sentinel)|Out-Null
Set-Content -LiteralPath $sentinel 'synthetic user configuration'
$sentinelHash=(Get-FileHash -LiteralPath $sentinel).Hash
. "$repo/frontend/installer/InstallerFiles.ps1"
$sample=[pscustomobject]@{product='FreeInput.Orbit';version='1.2.3';preview=0}
if((Get-FreeInputInstallerBuildId $sample ('AB'*32)) -cne '1.2.3-abababababab'){throw 'Stable build ID mismatch'}
$sample.preview=1
if((Get-FreeInputInstallerBuildId $sample ('AB'*32)) -cne '1.2.3-preview-abababababab'){throw 'Preview build ID mismatch'}
function Check([bool]$ok,[string]$message){if(!$ok){throw $message};Write-Output "PASS $message"}
function FixtureEntry([string]$version){
 if($version -eq 'fixture-v1'){return 'Mapper.Frontend.exe'}
 return 'FreeInput.Orbit.exe'
}
function BuildFixture([string]$version,[switch]$Fail){
 $payload=Join-Path $workRoot "payload-$version"
 New-Item -ItemType Directory -Path $payload|Out-Null
 Copy-Item -LiteralPath $Launcher -Destination "$payload/FreeInput.exe"
 Copy-Item -LiteralPath $FixtureHost -Destination "$payload/$(FixtureEntry $version)"
 Set-Content -LiteralPath "$payload/payload.txt" -Value $version
 $files=@(Get-ChildItem -LiteralPath $payload -File|ForEach-Object {@{path=$_.Name;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}})
 @{files=$files}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath "$payload/RELEASE.json"
 New-FreeInputInstallerFiles -Root $repo -Package $payload -Work "$workRoot/compiler-$version" -Output "$workRoot/setups" -Version '0.1' -BuildId $version -ChineseMessages $ChineseMessages -Fixture -FixtureFailure:$Fail
 & $Compiler '/Q' "$workRoot/compiler-$version/FreeInput.iss" *> "$workRoot/compile-$version.log"
 if($LASTEXITCODE){throw "Fixture compile failed; see compile-$version.log"}
 return "$workRoot/setups/FreeInput-$version-Setup-x64.exe"
}
function Install([string]$exe,[string]$label,[int]$Update=0){
 $p=Start-Process -FilePath $exe -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART',"/FIUPDATE=$Update",('/DIR="'+$install+'"'),('/GROUP="FreeInput Installer Fixture"'),('/LOG="'+$workRoot+'/install-'+$label+'.log"')) -PassThru -Wait -WindowStyle Hidden
 return $p.ExitCode
}
function Pointer([string]$key){$line=Get-Content -LiteralPath "$install/versions.ini"|Where-Object {$_ -like "$key=*"};if($line){return $line.Substring($key.Length+1)};return ''}
function Launch([string]$option,[string]$expected){
 $result=Join-Path $workRoot ('launch-'+[guid]::NewGuid().ToString('N')+'.txt')
 $env:FREEINPUT_FIXTURE_RESULT=$result
 $p=Start-Process -FilePath "$install/FreeInput.exe" -ArgumentList $option -PassThru -WindowStyle Hidden
 if(!$p.WaitForExit(10000)){throw 'Launcher stalled'}
 for($i=0;$i -lt 100 -and !(Test-Path -LiteralPath $result);$i++){Start-Sleep -Milliseconds 20}
 Check (Test-Path -LiteralPath $result) 'actual GUI launcher started fixture host without a shell'
 $actual=[Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($result))
 Check ($actual -eq "$install\versions\$expected\$(FixtureEntry $expected)".Replace('/','\')) "launcher selected $expected"
 Remove-Item Env:FREEINPUT_FIXTURE_RESULT
}
$one=BuildFixture 'fixture-v1'
$two=BuildFixture 'fixture-v2'
$three=BuildFixture 'fixture-v3'
$bad=BuildFixture 'fixture-failed' -Fail
Check ((Install $one 'v1') -eq 0) 'first install'
Check ((Pointer 'Current') -eq 'fixture-v1') 'initial version pointer'
Launch '--standard' 'fixture-v1'
$oldHash=(Get-FileHash -LiteralPath "$install/versions/fixture-v1/Mapper.Frontend.exe").Hash
Check ((Install $bad 'failed') -ne 0) 'injected integrity failure rejected'
Check ((Pointer 'Current') -eq 'fixture-v1') 'failed install preserves current pointer'
Check ((Get-FileHash -LiteralPath "$install/versions/fixture-v1/Mapper.Frontend.exe").Hash -eq $oldHash) 'failed install preserves old executable'
Check ((Install $two 'v2') -eq 0) 'upgrade install'
Check ((Pointer 'Current') -eq 'fixture-v2' -and (Pointer 'Previous') -eq 'fixture-v1') 'upgrade retains previous version pointer'
Launch '--standard' 'fixture-v2'
Launch '--previous-standard' 'fixture-v1'
Check ((Install $two 'repair') -eq 0) 'same-version repair'
Check ((Pointer 'Previous') -eq 'fixture-v1') 'repair retains previous pointer'
# The fixture host returns nonzero without its output path. Simulate a broken
# new runtime after file verification, before the installer activates it.
Check ((Install $three 'probe-failed' 1) -ne 0) 'failed runtime probe blocks update'
Check ((Pointer 'Current') -eq 'fixture-v2' -and (Pointer 'Previous') -eq 'fixture-v1') 'probe failure preserves both pointers'
$env:FREEINPUT_FIXTURE_RESULT="$workRoot/probe-result.txt"
try { Check ((Install $three 'v3' 1) -eq 0) 'Orbit to Orbit update with runtime probe' }
finally { Remove-Item Env:FREEINPUT_FIXTURE_RESULT }
Check (Test-Path "$workRoot/probe-result.txt") 'installer probed the new runtime'
Check ((Pointer 'Current') -eq 'fixture-v3' -and (Pointer 'Previous') -eq 'fixture-v2') 'Orbit upgrade retains Orbit pointer'
# An old shortcut may survive upgrades. Check that this installer actually wrote it.
Check (Select-String -LiteralPath "$workRoot/install-v3.log" -SimpleMatch 'FreeInput（启动上一版本）.lnk' -Quiet) 'Orbit upgrade creates previous version shortcut'
Launch '--standard' 'fixture-v3'
Launch '--previous-standard' 'fixture-v2'
$guard=[Threading.Mutex]::new($false,'Local\FreeInput.InstallerFixture.Running')
try{
 Check ((Install $one 'blocked') -ne 0) 'running application blocks installation without killing it'
 $p=Start-Process -FilePath "$install/unins000.exe" -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART' -PassThru -Wait -WindowStyle Hidden
 Check ($p.ExitCode -ne 0 -and (Test-Path -LiteralPath "$install/FreeInput.exe")) 'running application blocks uninstall without killing it'
}finally{$guard.Dispose()}
Set-Content -LiteralPath "$install/personal-note.txt" 'synthetic unowned file'
$uninstaller=Join-Path $install 'unins000.exe'
$p=Start-Process -FilePath $uninstaller -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART',('/LOG="'+$workRoot+'/uninstall.log"')) -PassThru -Wait -WindowStyle Hidden
Check ($p.ExitCode -eq 0) 'uninstall completes'
Check (!(Test-Path -LiteralPath "$install/FreeInput.exe")) 'uninstall removes launcher'
foreach($version in 'fixture-v1','fixture-v2','fixture-v3'){
 Check (!(Test-Path -LiteralPath "$install/versions/$version/$(FixtureEntry $version)")) "uninstall removes $version"
}
Check ((Get-FileHash -LiteralPath $sentinel).Hash -eq $sentinelHash) 'user data preserved'
Check (Test-Path -LiteralPath "$install/personal-note.txt") 'unowned file preserved; no wildcard uninstall'
Check (!(Test-Path 'HKCU:/Software/Microsoft/Windows/CurrentVersion/Uninstall/FreeInput-Installer-Fixture_is1')) 'fixture uninstall registration removed'
Write-Output 'INSTALLER_LIFECYCLE_PASS'
