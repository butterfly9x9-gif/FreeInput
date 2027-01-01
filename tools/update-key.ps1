#requires -Version 7.0
# Run once on the publisher's machine. No private material enters the source tree.
param([switch]$Initialize,[string]$ExportBackup,[string]$ImportBackup)
$ErrorActionPreference='Stop'
$publicFile=Join-Path $PSScriptRoot '../frontend/updates/publisher.txt'
$keyFile=Join-Path $HOME '.freeinput-signing/updates-v1.dpapi'
function Get-UpdateSigner {
    $signer=[Security.Cryptography.ECDsa]::Create()
    $secret=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($keyFile),$null,'CurrentUser')
    try { $read=0; $signer.ImportPkcs8PrivateKey($secret,[ref]$read) }
    finally { [array]::Clear($secret) }
    if([Convert]::ToBase64String($signer.ExportSubjectPublicKeyInfo()) -cne [IO.File]::ReadAllText($publicFile).Trim()){throw 'Publisher key mismatch'}
    return $signer
}
function Save-UpdateSigner($signer) {
    $secret=$signer.ExportPkcs8PrivateKey()
    try { $encrypted=[Security.Cryptography.ProtectedData]::Protect($secret,$null,'CurrentUser') }
    finally { [array]::Clear($secret) }
    [IO.Directory]::CreateDirectory((Split-Path $keyFile))|Out-Null
    $f=[IO.File]::Open($keyFile,'CreateNew')
    try { $f.Write($encrypted) } finally { $f.Dispose() }
}
if($Initialize){
    if((Test-Path $keyFile) -or (Test-Path $publicFile)){throw 'Do not replace an existing publisher key'}
    $key=[Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
    Save-UpdateSigner $key
    [IO.File]::WriteAllText($publicFile,[Convert]::ToBase64String($key.ExportSubjectPublicKeyInfo())+"`n")
    $key.Dispose()
    (Get-UpdateSigner).Dispose()
    Write-Output 'Publisher public key pinned. Back up the private key separately with -ExportBackup.'
}
if($ExportBackup -or $ImportBackup){
    $path=[IO.Path]::GetFullPath(($ExportBackup ? $ExportBackup : $ImportBackup))
    if($path.StartsWith((Split-Path $PSScriptRoot)+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Store key backups outside the checkout'}
    $password=Read-Host 'Backup passphrase (at least 16 characters)' -AsSecureString
    if($password.Length -lt 16){throw 'Passphrase too short'}
    $pass=[Net.NetworkCredential]::new('',$password).Password
    try {
        if($ExportBackup){
            $key=Get-UpdateSigner
            $pbe=[Security.Cryptography.PbeParameters]::new('Aes256Cbc',[Security.Cryptography.HashAlgorithmName]::SHA256,600000)
            $f=[IO.File]::Open($path,'CreateNew')
            try { $f.Write($key.ExportEncryptedPkcs8PrivateKey($pass,$pbe)) } finally { $f.Dispose() }
        }else{
            $key=[Security.Cryptography.ECDsa]::Create()
            $read=0; $key.ImportEncryptedPkcs8PrivateKey($pass,[IO.File]::ReadAllBytes($path),[ref]$read)
            if([Convert]::ToBase64String($key.ExportSubjectPublicKeyInfo()) -cne [IO.File]::ReadAllText($publicFile).Trim()){throw 'Wrong publisher'}
            Save-UpdateSigner $key
        }
    }finally{ $pass=$null; $password.Dispose(); if($key){$key.Dispose()} }
}
