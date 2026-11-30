param(
    [Parameter(Mandatory)][string]$SourceZip,
    [Parameter(Mandatory)][string]$OfficialDll,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Dotnet
)
$ErrorActionPreference = 'Stop'
$sourceHash = '92DAC735C2EA06B99146142F7EE0D9EC6B0AE64DC18863A41B6082660075021B'
$binaryHash = '3DF800C35DE6724508F02A56BC4243A0B4DA6D13355BDE20881DCCB56C932218'
if ((Get-FileHash -LiteralPath $SourceZip).Hash -ne $sourceHash -or
    (Get-FileHash -LiteralPath $OfficialDll).Hash -ne $binaryHash) {
    throw 'Expected the pinned upstream 2.0.3 source archive and unmodified release assembly.'
}
$stage = [IO.Path]::GetFullPath($BuildDirectory)
if (Test-Path -LiteralPath $stage) { throw "Use a fresh SDK build directory: $stage" }
[void][IO.Directory]::CreateDirectory($stage)
Expand-Archive -LiteralPath $SourceZip -DestinationPath $stage
$upstream = Join-Path $stage 'HIDMaestro-2.0.3'
$sources = Join-Path $upstream 'sdk/HIDMaestro.Core'
$patch = Join-Path $PSScriptRoot 'preopen-feedback.patch'
Push-Location $sources
try {
    & git apply --no-index --check --ignore-space-change $patch
    if ($LASTEXITCODE) { throw 'The feedback patch did not match the pinned SDK.' }
    & git apply --no-index --ignore-space-change $patch
    if ($LASTEXITCODE) { throw 'Failed to apply feedback patch.' }
} finally { Pop-Location }
# Use byte-identical upstream embedded drivers, profiles and tools. Never run
# the vendor driver-build, deployment or signing targets in this build.
$official = [Reflection.Assembly]::LoadFile((Resolve-Path -LiteralPath $OfficialDll).Path)
$names = @($official.GetManifestResourceNames() | Sort-Object)
$project = [xml]@'
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0-windows10.0.26100.0</TargetFramework>
    <AssemblyName>HIDMaestro.Core</AssemblyName>
    <RootNamespace>HIDMaestro</RootNamespace>
    <Version>2.0.3</Version>
    <KernelGenMode>catalog</KernelGenMode>
    <Nullable>enable</Nullable>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <EnableDefaultItems>false</EnableDefaultItems>
    <Deterministic>true</Deterministic>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="HIDMaestro-2.0.3/sdk/HIDMaestro.Core/**/*.cs"/>
    <KernelGenJson Include="HIDMaestro-2.0.3/profiles/**/*.json" Exclude="HIDMaestro-2.0.3/profiles/schema.json;HIDMaestro-2.0.3/profiles/scraped_descriptors.json;HIDMaestro-2.0.3/profiles/linux-kernel-fixed-descriptors.json"/>
  </ItemGroup>
  <Import Project="HIDMaestro-2.0.3/sdk/HIDMaestro.KernelGen/KernelGen.targets"/>
</Project>
'@
[void][IO.Directory]::CreateDirectory((Join-Path $stage 'payload'))
$digests = @{}
foreach ($name in $names) {
    $relative = 'payload/' + $digests.Count + '.bin'
    $stream = $official.GetManifestResourceStream($name)
    $destination = [IO.File]::Create((Join-Path $stage $relative))
    try { $stream.CopyTo($destination) } finally { $destination.Dispose(); $stream.Dispose() }
    $digests[$name] = (Get-FileHash -LiteralPath (Join-Path $stage $relative)).Hash
    $item = $project.CreateElement('EmbeddedResource')
    $item.SetAttribute('Include', $relative)
    $item.SetAttribute('LogicalName', $name)
    [void]$project.DocumentElement.SelectSingleNode('ItemGroup').AppendChild($item)
}
$projectFile = Join-Path $stage 'MapperLocalSdk.csproj'
$project.Save($projectFile)
& $Dotnet build $projectFile -c Release "-p:PathMap=$stage=/_/mapper-local-sdk"
if ($LASTEXITCODE) { throw 'Application-local SDK build failed.' }
$result = Join-Path $stage 'bin/Release/net10.0-windows10.0.26100.0/HIDMaestro.Core.dll'
$built = [Reflection.Assembly]::LoadFile($result)
if ($built.GetManifestResourceNames().Count -ne $names.Count) { throw 'SDK resource count changed.' }
foreach ($name in $names) {
    $stream = $built.GetManifestResourceStream($name)
    if (!$stream) { throw "Missing resource: $name" }
    try { $hash = (Get-FileHash -InputStream $stream).Hash } finally { $stream.Dispose() }
    if ($hash -ne $digests[$name]) { throw "SDK resource bytes changed: $name" }
}
Copy-Item -LiteralPath (Join-Path $upstream 'LICENSE') -Destination (Join-Path (Split-Path $result) 'HIDMaestro-LICENSE.txt')
Write-Host "Verified $($names.Count) upstream resources. App-local SDK: $result"
