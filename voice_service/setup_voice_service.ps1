$ErrorActionPreference = 'Stop'
$serviceRoot = $PSScriptRoot
$venvPython = Join-Path $serviceRoot '.venv\Scripts\python.exe'

if (-not (Test-Path -LiteralPath $venvPython)) {
  $platformIOPython = 'C:\Users\Pointer\.platformio\penv\Scripts\python.exe'
  if (Get-Command py -ErrorAction SilentlyContinue) {
    & py -3.11 -m venv (Join-Path $serviceRoot '.venv')
  } elseif (Test-Path -LiteralPath $platformIOPython) {
    # Reuse only its Python 3.11 executable to create an isolated venv;
    # all service packages are installed into voice_service\.venv.
    & $platformIOPython -m venv (Join-Path $serviceRoot '.venv')
  } else {
    throw 'Python 3.11 was not found. Install Python 3.11, then rerun this script.'
  }
}

& $venvPython -m pip install --upgrade pip
& $venvPython -m pip install -r (Join-Path $serviceRoot 'requirements.txt')
Write-Host 'Voice service environment is ready. First launch downloads the Whisper small model.'
