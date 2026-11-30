param([switch]$Administrator)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'Mapper.Frontend.exe'
if($Administrator){Start-Process -FilePath $exe -Verb RunAs}
else {Start-Process -FilePath $exe}
