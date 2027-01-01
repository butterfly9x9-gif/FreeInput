function Get-FreeInputInstallerBuildId {
 param([Parameter(Mandatory)]$Manifest,[Parameter(Mandatory)][string]$ReleaseHash,[string]$Version=$Manifest.version)
 if($ReleaseHash -notmatch '^[0-9a-f]{64}$'){throw 'Invalid runtime release hash'}
 $suffix=if($Manifest.product -eq 'FreeInput.Orbit' -and $Manifest.preview -eq 0){'-'}else{'-preview-'}
 return $Version+$suffix+$ReleaseHash.Substring(0,12).ToLowerInvariant()
}

function New-FreeInputInstallerFiles {
 param([string]$Root,[string]$Package,[string]$Work,[string]$Output,[string]$Version,[string]$BuildId,[string]$ChineseMessages,[switch]$Fixture,[switch]$FixtureFailure)
 if($Version -notmatch '^\d+\.\d+(?:\.\d+)?$' -or $BuildId -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,94}[A-Za-z0-9]$' -or $BuildId.Contains('..')){throw 'Invalid installer version'}
 New-Item -ItemType Directory -Force -Path $Work,$Output | Out-Null
 $release=Get-Content -LiteralPath (Join-Path $Package 'RELEASE.json') -Raw|ConvertFrom-Json
 $releaseHash=(Get-FileHash -LiteralPath (Join-Path $Package 'RELEASE.json')).Hash
 $values=[ordered]@{ProductVersion=$Version;BuildId=$BuildId;ProductIcon="$Root/frontend/shared/Freeinput.ico";InstallerOutput=$Output;LicensePath="$Root/LICENSE";InstallInfo="$Root/frontend/installer/INSTALL-INFO.txt";ChineseMessages=$ChineseMessages;ReleaseHash=$releaseHash}
 if($release.product -eq 'FreeInput.Orbit'){
  $values.InstallInfo="$Root/frontend/installer/ORBIT-INFO.txt"
  $values.ProductIcon="$Root/frontend/Orbit/Shell/FreeInput.ico"
 }
 $defines=@($values.GetEnumerator()|ForEach-Object {'#define '+$_.Key+' "'+$_.Value+'"'})
 if($Fixture){$defines+='#define InstallerTest'}
 $defines|Set-Content -LiteralPath "$Work/payload.iss" -Encoding utf8BOM
 $files=@($release.files)+@([pscustomobject]@{path='RELEASE.json';sha256=$releaseHash})
 $lines=@()
 foreach($file in $files){
  $relative=$file.path.Replace('/','\')
  if($relative.StartsWith('\') -or $relative -match '(^|\\)\.\.(\\|$)|[{}:"\r\n]' -or $file.sha256 -notmatch '^[A-Fa-f0-9]{64}$'){throw 'Unsafe payload entry'}
  $dest='versions\'+$BuildId+'\'+$relative
  $source=(Join-Path $Package $relative)
  $expected=$file.sha256
  if($FixtureFailure -and $relative -eq 'RELEASE.json'){$expected='0'*64}
  $lines+='Source: "'+$source+'"; DestDir: "{app}\'+(Split-Path $dest)+'"; Flags: ignoreversion; Hash: "'+$file.sha256+'"; AfterInstall: VerifyInstalledFile('''+$dest.Replace("'","''")+''', '''+$expected+''')'
 }
 # Install the stable launcher only after all version payload files have passed.
 $launcher=Join-Path $Package 'FreeInput.exe'
 $launcherHash=(Get-FileHash -LiteralPath $launcher).Hash
 $lines+='Source: "'+$launcher+'"; DestDir: "{app}"; Flags: ignoreversion; Hash: "'+$launcherHash+'"; Check: Verified; AfterInstall: VerifyInstalledFile(''FreeInput.exe'', '''+$launcherHash+''')'
 $lines|Set-Content -LiteralPath "$Work/files.iss" -Encoding utf8BOM
 Copy-Item -LiteralPath "$Root/frontend/installer/FreeInput.iss" -Destination "$Work/FreeInput.iss"
}
