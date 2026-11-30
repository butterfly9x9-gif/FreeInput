$ErrorActionPreference='Stop'
$started=Get-Date
$sid=[Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$roots=@((Join-Path $env:LOCALAPPDATA 'freeinput'),(Join-Path ([IO.Path]::GetTempPath()) "freeinput\$sid"),(Join-Path $PSScriptRoot "freeinput-data\$sid"))
$report=$null
foreach($candidate in @($PSScriptRoot)+$roots){
 try {
  $dir=Join-Path $candidate ('startup-report-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
  New-Item -ItemType Directory -Path $dir -Force | Out-Null
  'freeinput startup diagnostics' | Set-Content -LiteralPath (Join-Path $dir 'launcher.txt')
  $report=$dir;break
 } catch {Write-Host $_.Exception.Message}
}
if(!$report){Write-Host 'No writable report location. Please screenshot this window.';Read-Host 'Enter';exit 1}
try {
 $identity=[Security.Principal.WindowsIdentity]::GetCurrent()
 $principal=New-Object Security.Principal.WindowsPrincipal($identity)
 "Account=$($identity.Name); SID=$sid; Elevated=$($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)); LocalAppData=$env:LOCALAPPDATA; AppData=$env:APPDATA; TEMP=$env:TEMP" | Add-Content -LiteralPath (Join-Path $report 'launcher.txt')
 $p=Start-Process -FilePath (Join-Path $PSScriptRoot 'Mapper.Frontend.exe') -ArgumentList '--startup-diagnostic' -WorkingDirectory $PSScriptRoot -PassThru -Wait
 "ExitCode=$($p.ExitCode)" | Add-Content -LiteralPath (Join-Path $report 'launcher.txt')
} catch { $_ | Out-String | Add-Content -LiteralPath (Join-Path $report 'launcher.txt') }
$i=0
foreach($base in $roots){
 $i++
 Get-ChildItem -LiteralPath (Join-Path $base 'Diagnostics') -Filter 'startup-*.log' -ErrorAction SilentlyContinue | Where-Object {$_.LastWriteTime -ge $started} | ForEach-Object {Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $report ("$i-"+$_.Name))}
}
$browserRoots=@((Join-Path $env:LOCALAPPDATA 'MapperProductUX21'))+@($roots | ForEach-Object {Join-Path $_ 'Browser'})
foreach($base in $browserRoots){
 Get-ChildItem -LiteralPath $base -Directory -ErrorAction SilentlyContinue | Where-Object {$_.CreationTime -ge $started} | ForEach-Object {
  $log=Join-Path $_.FullName 'browser-startup.log'
  if(Test-Path -LiteralPath $log){Copy-Item -LiteralPath $log -Destination (Join-Path $report ($_.Name+'-browser.log'))}
 }
}
try {Compress-Archive -LiteralPath $report -DestinationPath ($report+'.zip');Write-Host ('Report: '+$report+'.zip')}
catch {Write-Host ('Report folder: '+$report);Write-Host $_.Exception.Message}
Read-Host 'Press Enter to close'
