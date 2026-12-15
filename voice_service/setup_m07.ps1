$ErrorActionPreference = 'Stop'
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $python)) {
  & (Join-Path $PSScriptRoot 'setup_voice_service.ps1')
}
& $python -m pip install --only-binary=:all: 'sherpa-onnx==2.0.4' -r (Join-Path $PSScriptRoot 'requirements.txt')
if ($LASTEXITCODE -ne 0) { throw 'Could not install M07 dependencies' }
& $python (Join-Path $PSScriptRoot 'setup_m07.py')
if ($LASTEXITCODE -ne 0) { throw 'M07 model verification failed' }
