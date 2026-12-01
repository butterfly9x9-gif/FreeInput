#requires -Version 7.0
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$dest=[IO.Path]::GetFullPath($Destination)
$userDirectory=Split-Path ([Environment]::GetFolderPath('UserProfile')) -Leaf
$privatePathPattern='(?i)[A-Z]:[/\\]+Users[/\\]+'+[regex]::Escape($userDirectory)+'\b'
if(Test-Path -LiteralPath $dest){throw 'Source export requires a new directory'}
if($dest.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or $dest -eq $root){throw 'Public source export must be outside the working checkout'}
# Explicit roots: no .git history, agent workspace, build, downloaded toolchain,
# private data, historical prototypes or paused experimental plugin.
$roots=@('src','frontend','tests','tools','profiles','docs','third_party','sdk')
$files=@('AGENTS.md','README.md','README.zh-CN.md','LICENSE','CMakeLists.txt','dependencies.lock.json','.gitignore','.gitattributes' | Where-Object {Test-Path -LiteralPath (Join-Path $root $_)})
foreach($folder in $roots){
 $files+=@(Get-ChildItem -LiteralPath (Join-Path $root $folder) -File -Recurse -Force |
  Where-Object {$_.FullName -notmatch '[/\\](node_modules|bin|obj|dist|__pycache__|\.git|evidence|personal|local-archive)[/\\]'} |
  ForEach-Object {[IO.Path]::GetRelativePath($root,$_.FullName).Replace('\','/')})
}
$files=@($files | Where-Object {$_ -notin @('tools/build-game-calibration.ps1','tools/update-game-calibration.ps1')} | Sort-Object -Unique)
$manifest=@()
foreach($relative in $files){
 $source=Join-Path $root $relative
 $file=Get-Item -LiteralPath $source
 if($file.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Linked source requires review: $relative"}
 if($relative -match '(session-[^/\\]+\.log|adapter-invalid-|frames-[^/\\]+\.jsonl|workspace-preferences\.json)'){throw "Private artifact: $relative"}
 if($file.Extension -in @('.md','.txt','.json','.jsonl','.csv','.log','.ps1','.cpp','.h','.cs','.tsx','.ts','.py','.mjs','.html','.cmake')){
  $content=[IO.File]::ReadAllText($source)
  if($content -match $privatePathPattern -or $content -match '(?i)(?:wxid_[a-z0-9_]+|[A-Z]:[/\\]+save[/\\]+wechat)'){throw "Personal data requires review: $relative"}
 }
 $target=Join-Path $dest $relative
 New-Item -ItemType Directory -Force -Path (Split-Path $target)|Out-Null
 Copy-Item -LiteralPath $source -Destination $target
 $hash=(Get-FileHash -LiteralPath $source).Hash
 if((Get-FileHash -LiteralPath $target).Hash -ne $hash){throw "Source export mismatch: $relative"}
 $manifest+=@{path=$relative.Replace('\','/');sha256=$hash}
}
@{version=1;files=$manifest;includes_git_history=$false}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $dest 'SOURCE-MANIFEST.json') -Encoding utf8
Write-Output "SOURCE_EXPORT_PASS files=$($manifest.Count) destination=$dest"
