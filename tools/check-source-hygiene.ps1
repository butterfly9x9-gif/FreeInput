#requires -Version 7.0
param([string]$Root=(Join-Path $PSScriptRoot '..'))
$ErrorActionPreference='Stop'
$rootPath=(Resolve-Path -LiteralPath $Root).Path
foreach($forbidden in 'prototypes','evidence','personal','local-archive','docs/status','docs/workstreams','docs/design','stub.lib','stub.exp'){
 if(Test-Path -LiteralPath (Join-Path $rootPath $forbidden)){throw "Local/historical content returned to source tree: $forbidden"}
}
$files=@()
foreach($directory in 'src','frontend','tests','tools','profiles','docs','sdk'){
 $files+=@(Get-ChildItem -LiteralPath (Join-Path $rootPath $directory) -File -Recurse |
  Where-Object {$_.FullName -notmatch '[/\\](node_modules|bin|obj|dist|__pycache__)[/\\]'})
}
foreach($file in $files){
 if($file.Name -match '^(frames-.*\.jsonl|session-.*\.log|adapter-invalid-|workspace-preferences\.json)'){throw "Personal artifact: $($file.FullName)"}
 if($file.Extension -eq '.ps1'){
  $bytes=[IO.File]::ReadAllBytes($file.FullName)
  $text=[Text.UTF8Encoding]::new($false,$true).GetString($bytes)
  $bom=$bytes.Length -ge 3 -and $bytes[0] -eq 239 -and $bytes[1] -eq 187 -and $bytes[2] -eq 191
  if($text -match '[^\x00-\x7F]' -and !$bom){throw "Localized PowerShell requires UTF-8 BOM: $($file.FullName)"}
 }
}
Write-Output "SOURCE_HYGIENE_PASS files=$($files.Count)"
