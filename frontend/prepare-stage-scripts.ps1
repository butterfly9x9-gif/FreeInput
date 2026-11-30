#requires -Version 7.0
param([Parameter(Mandatory)][string]$Stage)
$ErrorActionPreference='Stop'
$stagePath=(Resolve-Path -LiteralPath $Stage).Path
$buildRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../build'))+[IO.Path]::DirectorySeparatorChar
if(!$stagePath.StartsWith($buildRoot,[StringComparison]::OrdinalIgnoreCase)){throw 'Only isolated repository build stages may be normalized'}
# Windows PowerShell 5.1 reads BOM-less scripts as the system ANSI code page.
# Run this after all script copies/edits and before generating trusted hashes.
$utf8=[Text.UTF8Encoding]::new($true,$true)
$files=@(Get-ChildItem -LiteralPath $stagePath -File -Filter '*.ps1')
foreach($folder in 'service','backend/tools'){$files+=@(Get-ChildItem -LiteralPath (Join-Path $stagePath $folder) -File -Filter '*.ps1' -Recurse)}
foreach($file in $files){$text=[IO.File]::ReadAllText($file.FullName,[Text.UTF8Encoding]::new($false,$true));[IO.File]::WriteAllText($file.FullName,$text,$utf8)}
& (Join-Path $PSScriptRoot 'verify-stage.ps1') -Stage $stagePath
