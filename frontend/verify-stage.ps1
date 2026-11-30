#requires -Version 7.0
param([Parameter(Mandatory)][string]$Stage)
$ErrorActionPreference='Stop'
$stagePath=(Resolve-Path -LiteralPath $Stage).Path
$engine=Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
$probe=@'
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$stage=$env:FREEINPUT_STAGE_CHECK_ROOT
$files=@(Get-ChildItem -LiteralPath $stage -File -Filter '*.ps1')
foreach($folder in 'service','backend/tools'){$files+=@(Get-ChildItem -LiteralPath (Join-Path $stage $folder) -File -Filter '*.ps1' -Recurse)}
foreach($file in $files){
 $bytes=[IO.File]::ReadAllBytes($file.FullName)
 $hasBom=$bytes.Length -ge 3 -and $bytes[0] -eq 239 -and $bytes[1] -eq 187 -and $bytes[2] -eq 191
 if(!$hasBom -and @($bytes|Where-Object {$_ -gt 127}).Count){throw ('UTF8_BOM_REQUIRED: '+$file.FullName)}
 $tokens=$null;$errors=$null
 $null=[Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$tokens,[ref]$errors)
 if($errors.Count){throw ($file.FullName+': '+($errors.Message -join '; '))}
}
Write-Output ('PARSED_SCRIPTS='+$files.Count)
'@
function Run-Probe([string[]]$Arguments){
 $info=[Diagnostics.ProcessStartInfo]::new($engine)
 $info.UseShellExecute=$false;$info.CreateNoWindow=$true
 $info.RedirectStandardOutput=$true;$info.RedirectStandardError=$true
 $info.StandardOutputEncoding=[Text.UTF8Encoding]::new($false,$true)
 $info.StandardErrorEncoding=[Text.UTF8Encoding]::new($false,$true)
 $info.Environment['FREEINPUT_STAGE_CHECK_ROOT']=$stagePath
 foreach($argument in $Arguments){$info.ArgumentList.Add($argument)}
 $p=[Diagnostics.Process]::Start($info)
 try{$out=$p.StandardOutput.ReadToEndAsync();$err=$p.StandardError.ReadToEndAsync();$p.WaitForExit();if($p.ExitCode -ne 0){throw "Windows PowerShell probe failed ($($p.ExitCode)): $($err.Result) $($out.Result)"};if($err.Result.Trim()){throw $err.Result};return $out.Result}finally{$p.Dispose()}
}
$encoded=[Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($probe))
Run-Probe @('-NoProfile','-NonInteractive','-ExecutionPolicy','Bypass','-EncodedCommand',$encoded)
$request=Join-Path ([IO.Path]::GetTempPath()) ('freeinput-stage-health-'+[guid]::NewGuid().ToString('N')+'.json')
try{
 [IO.File]::WriteAllText($request,'{"method":"health"}',[Text.UTF8Encoding]::new($false))
 $raw=Run-Probe @('-NoProfile','-NonInteractive','-ExecutionPolicy','Bypass','-File',(Join-Path $stagePath 'service/adapter.ps1'),'-RequestPath',$request,'-BackendRoot',(Join-Path $stagePath 'backend'))
 $result=$raw|ConvertFrom-Json
 if(!$result.ok -or $result.result.adapter -ne 'ready'){throw "Invalid adapter health response: $raw"}
 Write-Output 'ADAPTER_HEALTH=ready (Windows PowerShell full entry point; no devices opened)'
}finally{if(Test-Path -LiteralPath $request){Remove-Item -LiteralPath $request}}
