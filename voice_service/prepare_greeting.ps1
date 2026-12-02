$ErrorActionPreference = 'Stop'
$serviceRoot = $PSScriptRoot
$venvPython = Join-Path $serviceRoot '.venv\Scripts\python.exe'
$ffmpeg = (Get-Command ffmpeg -ErrorAction SilentlyContinue).Source

if (-not (Test-Path -LiteralPath $venvPython)) {
  & (Join-Path $serviceRoot 'setup_voice_service.ps1')
}
if (-not $ffmpeg) { throw 'FFmpeg was not found in PATH. Install FFmpeg, then rerun this script.' }
& $venvPython -m pip install -r (Join-Path $serviceRoot 'requirements-audio.txt')
& $venvPython (Join-Path $PSScriptRoot '..\tools\generate_greeting.py') --ffmpeg $ffmpeg
