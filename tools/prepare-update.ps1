#requires -Version 7.0
# Run only on a verified, complete release candidate, after final file signing.
param([Parameter(Mandatory)][string]$Candidate,
      [Parameter(Mandatory)][string]$NotesFile,
      [switch]$Publish,[string]$Target,[string]$Dotnet='dotnet',[string]$GitHubCli='gh')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/update-key.ps1"
$rc=(Resolve-Path -LiteralPath $Candidate).Path
$portable=Join-Path $rc 'portable'
$setup=Join-Path $rc 'setup'
$notes=[IO.File]::ReadAllText((Resolve-Path -LiteralPath $NotesFile)).Trim()
if(!$notes -or $notes.Length -gt 8192){throw 'Provide 1 to 8192 characters of plain text release notes'}
if($Publish -and $Target -notmatch '^[0-9a-f]{40}$'){throw 'Specify the exact published source commit with -Target'}
& "$PSScriptRoot/verify-release.ps1" -Package $portable
$manifest=Get-Content -LiteralPath "$portable/RELEASE.json" -Raw | ConvertFrom-Json
$source=& python -B "$PSScriptRoot/orbit-release.py" source "$rc/source"
if($LASTEXITCODE -or $source -cne $manifest.source_manifest_sha256){throw 'Release source mismatch'}
if([IO.File]::ReadAllText("$rc/source/frontend/updates/publisher.txt").Trim() -cne [IO.File]::ReadAllText($publicFile).Trim()){throw 'Candidate does not trust this signing key'}
$version=$manifest.version
if($version -notmatch '^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$' -or $null -eq $manifest.preview){throw 'Use a three-part version and current release tools'}
$tag="v$version"
if($manifest.preview){$tag+="-beta.$($manifest.preview)"}
$releaseHash=(Get-FileHash -LiteralPath "$portable/RELEASE.json").Hash.ToLowerInvariant()
$setupInfo=Get-Content -LiteralPath "$setup/INSTALLER.json" -Raw|ConvertFrom-Json
. "$PSScriptRoot/../frontend/installer/InstallerFiles.ps1"
$build=Get-FreeInputInstallerBuildId -Manifest $manifest -ReleaseHash $releaseHash
$installer=Get-Item -LiteralPath "$setup/FreeInput-$build-Setup-x64.exe"
if($setupInfo.build -ne $build -or $setupInfo.runtime_release_sha256 -ne $releaseHash -or
   $setupInfo.installer_sha256 -ne (Get-FileHash -LiteralPath $installer.FullName).Hash){throw 'Installer mismatch'}
function Get-UpdateAsset([IO.FileInfo]$file) {
    if($file.Length -gt 1GB -or $file.Length -eq 0){throw 'Unsupported asset size'}
    return @{name=$file.Name;size=$file.Length;sha256=(Get-FileHash -LiteralPath $file.FullName).Hash.ToLowerInvariant()}
}
$output=New-Item -ItemType Directory -Path "$rc/update-$(Get-Date -Format yyyyMMdd-HHmmss)"
$zipPath=Join-Path $output.FullName "FreeInput-$tag-win-x64.zip"
$zip=[IO.Compression.ZipFile]::Open($zipPath,'Create')
try{
    foreach($path in @($manifest.files.path)+@('RELEASE.json')){
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $portable $path),$path,'Optimal')|Out-Null
    }
}finally{$zip.Dispose()}
& "$PSScriptRoot/verify-release.ps1" -Package $portable
$installerName=if($manifest.preview){$installer.Name}else{"FreeInput-$version-Setup-x64.exe"}
$installer=Copy-Item -LiteralPath $installer.FullName -Destination (Join-Path $output.FullName $installerName) -PassThru
$metadata=@{schema=1;product='FreeInput.Orbit.win-x64';tag=$tag;notes=$notes;release=$releaseHash
    setup=Get-UpdateAsset $installer
    portable=Get-UpdateAsset (Get-Item -LiteralPath $zipPath)}
if($metadata.setup.sha256 -ne $setupInfo.installer_sha256 -or (Get-FileHash "$portable/RELEASE.json").Hash -ne $releaseHash){throw 'Candidate changed during packaging'}
$bytes=[Text.Encoding]::UTF8.GetBytes(($metadata|ConvertTo-Json -Depth 5 -Compress))
$key=Get-UpdateSigner
try{
    $signature=$key.SignData($bytes,[Security.Cryptography.HashAlgorithmName]::SHA256)
    if(!$key.VerifyData($bytes,$signature,[Security.Cryptography.HashAlgorithmName]::SHA256)){throw 'Signature check failed'}
}finally{$key.Dispose()}
$envelope=@{payload=[Convert]::ToBase64String($bytes);signature=[Convert]::ToBase64String($signature)}|ConvertTo-Json -Compress
if($envelope.Length -gt 65536){throw 'Manifest too large'}
$index=Join-Path $output.FullName 'FreeInput-update.json'
[IO.File]::WriteAllText($index,$envelope)
Copy-Item -LiteralPath "$setup/INSTALLER.json","$setup/Inno-Setup-LICENSE.txt" -Destination $output.FullName
Get-ChildItem -LiteralPath $output.FullName -File | Sort-Object Name | ForEach-Object {
    (Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant()+'  '+$_.Name
} | Set-Content -LiteralPath (Join-Path $output.FullName 'SHA256SUMS.txt') -Encoding ascii
& $Dotnet run --project "$PSScriptRoot/../tests/updates/Updates.Tests.csproj" -c Release -- --distribution $output.FullName $tag
if($LASTEXITCODE){throw 'Signed distribution did not pass the actual client verification and startup probe'}
if($Publish){
    $repo='SHUxBUTTERFLY/FreeInput'
    $assets=@(Get-ChildItem -LiteralPath $output.FullName -File|ForEach-Object FullName)
    & $GitHubCli release create $tag @assets --repo $repo --draft --target $Target --title "FreeInput $tag" --notes-file $NotesFile
    if($LASTEXITCODE){throw 'Draft upload failed. Check the draft before retrying.'}
    $flags=if($manifest.preview){@('--prerelease','--latest=false')}else{@('--latest')}
    & $GitHubCli release edit $tag --repo $repo --draft=false @flags
    if($LASTEXITCODE){throw 'Draft not published'}
}
Write-Output "UPDATE_READY $tag $output"
