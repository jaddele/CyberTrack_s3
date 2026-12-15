param(
  [string]$BindAddress = '0.0.0.0',
  [switch]$DeepSeekComparison
)

$ErrorActionPreference = 'Stop'
$serviceRoot = $PSScriptRoot
$venvPython = Join-Path $serviceRoot '.venv\Scripts\python.exe'

if (-not (Test-Path -LiteralPath $venvPython)) {
  & (Join-Path $serviceRoot 'setup_voice_service.ps1')
}

$serviceArgs = @('--host', $BindAddress, '--port', '8765')
if ($DeepSeekComparison) { $serviceArgs += '--deepseek-comparison' }
& $venvPython (Join-Path $serviceRoot 'service.py') @serviceArgs
exit $LASTEXITCODE
