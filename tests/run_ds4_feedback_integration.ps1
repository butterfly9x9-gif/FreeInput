param(
    [Parameter(Mandatory)][string]$App,
    [Parameter(Mandatory)][string]$Bridge,
    [Parameter(Mandatory)][string]$Profile,
    [Parameter(Mandatory)][string]$Device,
    [Parameter(Mandatory)][string]$Probe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [int]$ExternalWindowSeconds=0
)
$ErrorActionPreference='Stop'
[IO.Directory]::CreateDirectory($EvidenceDirectory)|Out-Null
$stdout=Join-Path $EvidenceDirectory 'app.stdout.txt'
$stderr=Join-Path $EvidenceDirectory 'app.stderr.txt'
$summary=Join-Path $EvidenceDirectory 'probe.txt'
$arguments=@('--serve','--authorize-input-read','--authorize-input-initialization',
    '--profile',$Profile,'--device',$Device,
    '--hidmaestro203-profile','0:dualshock-4-v2','--hidmaestro203-bridge',$Bridge,
    '--authorize-hidmaestro-output','--authorize-hidmaestro203-maintenance',
    '--feedback-selected','--hidhide-selected')
$psi=[Diagnostics.ProcessStartInfo]::new()
$psi.FileName=[IO.Path]::GetFullPath($App)
$psi.UseShellExecute=$false
$psi.RedirectStandardInput=$true
$psi.RedirectStandardOutput=$true
$psi.RedirectStandardError=$true
function Quote-ProcessArgument([string]$value){
    if($value -notmatch '[\s"]'){return $value}
    return '"'+($value -replace '(\\*)"','$1$1\"' -replace '(\\+)$','$1$1')+'"'
}
$psi.Arguments=($arguments | ForEach-Object {Quote-ProcessArgument ([string]$_)}) -join ' '
$psi.Environment['MAPPER_FEEDBACK_DIAG']='1'
$process=[Diagnostics.Process]::new();$process.StartInfo=$psi
try {
    if(!$process.Start()){throw 'Failed to start Mapper App'}
    $outTask=$process.StandardOutput.ReadToEndAsync()
    $errTask=$process.StandardError.ReadToEndAsync()
    $ready=$false
    for($attempt=0;$attempt-lt 40 -and !$process.HasExited;$attempt++){
        Start-Sleep -Milliseconds 500
        $savedPreference=$ErrorActionPreference;$ErrorActionPreference='Continue'
        & $Probe 0 0 0 2>$null | Out-Null
        $probeExit=$LASTEXITCODE;$ErrorActionPreference=$savedPreference
        if(!$probeExit){$ready=$true;break}
    }
    if(!$ready){throw 'Mapper did not reach RUNNING_FEEDBACK_SUBSCRIBED'}
    if($ExternalWindowSeconds -gt 0){
        Set-Content -LiteralPath (Join-Path $EvidenceDirectory 'ready.txt') -Value ([DateTimeOffset]::Now.ToString('O')) -Encoding ASCII
        Start-Sleep -Seconds $ExternalWindowSeconds
    } else {
        $runs=@(@(180,0,600,'left'),@(0,180,600,'right'),@(180,180,600,'both'))
        foreach($run in $runs){
            $text=& $Probe $run[0] $run[1] $run[2] 2>&1
            Add-Content -LiteralPath $summary -Value ("{0}: {1}" -f $run[3],($text -join ' '))
            if($LASTEXITCODE){throw "DS4 feedback probe failed for $($run[3])"}
            Start-Sleep -Milliseconds 300
        }
    }
    $process.StandardInput.WriteLine('Q');$process.StandardInput.Flush()
    if(!$process.WaitForExit(15000)){throw 'Mapper did not stop after Q'}
    $process.WaitForExit()
    [IO.File]::WriteAllText($stdout,$outTask.Result,[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText($stderr,$errTask.Result,[Text.UTF8Encoding]::new($false))
    if($process.ExitCode){throw "Mapper exited with $($process.ExitCode)"}
} finally {
    if(!$process.HasExited){
        try{$process.StandardInput.WriteLine('Q');$process.StandardInput.Flush()}catch{}
        if(!$process.WaitForExit(5000)){$process.Kill($true)}
    }
    if($outTask -and $outTask.IsCompleted -and !(Test-Path -LiteralPath $stdout)){
        [IO.File]::WriteAllText($stdout,$outTask.Result,[Text.UTF8Encoding]::new($false))
    }
    if($errTask -and $errTask.IsCompleted -and !(Test-Path -LiteralPath $stderr)){
        [IO.File]::WriteAllText($stderr,$errTask.Result,[Text.UTF8Encoding]::new($false))
    }
    $process.Dispose()
}
Get-FileHash -LiteralPath $App,$Bridge,$Profile,$Probe | Format-Table -AutoSize | Out-String | Add-Content -LiteralPath $summary
Get-Content -LiteralPath $summary
