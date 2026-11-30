param([Parameter(Mandatory)][string]$Executable,[Parameter(Mandatory)][string]$Trace,
      [Parameter(Mandatory)][string[]]$Profiles,[Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$null=New-Item -ItemType Directory -Force -Path $OutputDirectory
foreach($file in $Profiles){
    $path=(Resolve-Path -LiteralPath $file).Path
    $profile=Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
    $hash=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    $stem=([IO.Path]::GetFileNameWithoutExtension($path))+'-'+$hash.Substring(0,12)
    $destination=Join-Path $OutputDirectory ($stem+'.csv')
    $effective=@(& $Executable $path --inspect)
    if($LASTEXITCODE -ne 0){throw "Invalid formal replay Profile: $path"}
    # The complete formal Profile is parsed by production ProfileDocument, not a second parser.
    & $Executable $path $Trace $destination
    if($LASTEXITCODE -ne 0){throw "Replay failed: $path"}
    $binding=@($profile.basic_controls.bindings | Where-Object {$_.enabled -and $_.gyro})[0]
    $configText=(@($effective)+@('mode='+$binding.gyro.filter.mode,'peak_w='+$binding.gyro.filter.peak_w,'peak_stop='+$binding.gyro.filter.peak_stop)) -join "`n"
    $sha=[Security.Cryptography.SHA256]::Create()
    try{$configHash=([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($configText)))).Replace('-','')}finally{$sha.Dispose()}
    [ordered]@{config_sha256=$configHash;profile_sha256=$hash;trace_sha256=(Get-FileHash -LiteralPath $Trace).Hash;
        executable_sha256=(Get-FileHash -LiteralPath $Executable).Hash;
        effective_filter_parameters=$effective;profile=$profile;source_profile=$path;output=$destination;time_contract='measurement timestamp; source/segment reset; non-increasing time resets; no manufactured dt'} |
        ConvertTo-Json -Depth 64 | Set-Content -LiteralPath (Join-Path $OutputDirectory ($stem+'.manifest.json')) -Encoding UTF8
}
