param([string]$BuildDirectory = "$PSScriptRoot/../../../build/orbit-devices")
$ErrorActionPreference = 'Stop'
$target = Join-Path $BuildDirectory 'ocr-eval'
$release = Join-Path $BuildDirectory 'Release'
New-Item -ItemType Directory -Force -Path $release | Out-Null
if (!(Test-Path -LiteralPath "$target/rapidocr_onnxruntime-1.2.3.dist-info")) {
    python -m pip install --only-binary=:all: --no-compile --no-deps --target "$target" -r "$PSScriptRoot/requirements.txt"
    if ($LASTEXITCODE) {throw 'OCR installation failed'}
}
$runtime = python -c 'import sys;print(sys.executable)'
if ($LASTEXITCODE) {throw 'Python is unavailable'}
# Build input only. Never copy this file into a distribution.
@{python=$runtime; packages=(Resolve-Path $target).Path} | ConvertTo-Json | Set-Content -LiteralPath "$release/ocr-runtime.json" -Encoding UTF8
