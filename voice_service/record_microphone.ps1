param(
  [int]$Seconds = 10,
  [string]$ComputerAddress = '127.0.0.1',
  [int]$Port = 8765
)

$ErrorActionPreference = 'Stop'
$serviceRoot = $PSScriptRoot
$venvPython = Join-Path $serviceRoot '.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $venvPython)) {
  throw 'Run voice_service\setup_voice_service.ps1 before recording.'
}

& $venvPython (Join-Path $serviceRoot 'record_microphone.py') --host $ComputerAddress --port $Port --seconds $Seconds
if ($LASTEXITCODE -ne 0) {
  throw 'Microphone capture failed; check the service window/log and car connection.'
}
