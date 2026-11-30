$ErrorActionPreference = 'Stop'
$assets = Join-Path $PSScriptRoot 'spike/src/assets'
$record = Get-Content (Join-Path $assets 'provenance.json') -Raw | ConvertFrom-Json
$expected = @('dualsense-edge','dualsense','dualshock-4','joy-con-2','joy-con','switch-pro','xbox-elite-2','xbox-one','xbox-series')
$actual = @(Get-ChildItem (Join-Path $assets 'gamepads') -Filter '*.svg' | ForEach-Object BaseName)
if (@(Compare-Object $expected $actual).Count) { throw 'The nine gamepad assets do not match the catalogue.' }
foreach ($file in $record.files) {
    $path = Join-Path $assets $file.file
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $file.sha256) { throw "Asset checksum changed: $($file.file)" }
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Ignore
    $settings.XmlResolver = $null
    $reader = [Xml.XmlReader]::Create($path, $settings)
    try { $xml = [Xml.XmlDocument]::new(); $xml.XmlResolver = $null; $xml.Load($reader) } finally { $reader.Dispose() }
    if ($xml.DocumentElement.LocalName -ne 'svg' -or !$xml.DocumentElement.GetAttribute('viewBox')) { throw "Invalid SVG: $path" }
    if ($xml.SelectNodes('//*[local-name()="script" or local-name()="foreignObject" or local-name()="iframe" or local-name()="image"]').Count) { throw "Active or linked content: $path" }
    foreach ($attr in $xml.SelectNodes('//@*')) {
        if ($attr.LocalName -match '^on' -or $attr.LocalName -eq 'href') { throw "Active or external attribute: $path" }
    }
}
[xml]$mouse = Get-Content (Join-Path $assets 'mouse/mouse-02.svg') -Raw
[xml]$original = Get-Content (Join-Path $assets 'mouse/mouse-02.upstream.svg') -Raw
$paths = [string]::Join('|', @($mouse.SelectNodes('//*[local-name()="path"]') | ForEach-Object { $_.d }))
$originalPaths = [string]::Join('|', @($original.SelectNodes('//*[local-name()="path"]') | ForEach-Object { $_.d }))
if ($paths -cne $originalPaths) { throw 'Mouse geometry differs from the downloaded artwork.' }
foreach ($license in @('gamepads/LICENSE.txt','mouse/LICENSE.txt')) {
    if (!(Test-Path (Join-Path $assets $license))) { throw "Missing license: $license" }
}
Write-Output "PASS: nine gamepads, $($record.files.Count) SVG checksums, inert SVG content, unchanged mouse paths, bundled licenses."
