#requires -Version 7.0
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot
$stage=Join-Path $repo ('build/encoding-regression-'+[guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path "$stage/service","$stage/backend/tools"
$scriptPath=Join-Path $stage 'backend/tools/encoding-fixture.ps1'
# Deliberately reproduce a BOM-less localized script, regardless of machine codepage.
[IO.File]::WriteAllText($scriptPath,"throw '映射会话需要授权隐藏所选实体来源。'",[Text.UTF8Encoding]::new($false))
[IO.File]::WriteAllText((Join-Path $stage 'service/adapter.ps1'),"param(`$RequestPath,`$BackendRoot)`n'{`"ok`":true,`"result`":{`"adapter`":`"ready`"}}'",[Text.UTF8Encoding]::new($true))
$rejected=$false
try{& "$repo/frontend/verify-stage.ps1" -Stage $stage}catch{if($_ -notmatch 'UTF8_BOM_REQUIRED'){throw};$rejected=$true}
if(!$rejected){throw 'BOM-less script was accepted'}
& "$repo/frontend/prepare-stage-scripts.ps1" -Stage $stage
Write-Output 'PASS: final-stage gate rejects BOM-less localized scripts and accepts explicit normalization'
