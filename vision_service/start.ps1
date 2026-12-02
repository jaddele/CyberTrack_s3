param(
  [string]$BindAddress = '0.0.0.0',
  [ValidateRange(1, 65535)][int]$Port = 8766,
  [string]$Python311 = '',
  [switch]$SetupOnly
)
$ErrorActionPreference = 'Stop'
$serviceRoot = $PSScriptRoot
$venvPython = Join-Path $serviceRoot '.venv\Scripts\python.exe'

function Assert-Python311([string]$Executable) {
  $version = & $Executable -c 'import sys; print("%d.%d" % sys.version_info[:2])'
  if ($LASTEXITCODE -ne 0 -or $version -ne '3.11') {
    throw 'The QR service requires Python 3.11. Pass -Python311 with its python.exe path.'
  }
}

if (-not (Test-Path -LiteralPath $venvPython)) {
  $basePython = $Python311
  if (-not $basePython) {
    $launcher = Get-Command py -ErrorAction SilentlyContinue
    if ($launcher) {
      $basePython = & $launcher.Source -3.11 -c 'import sys; print(sys.executable)'
      if ($LASTEXITCODE -ne 0) { $basePython = '' }
    }
  }
  if (-not $basePython) {
    $command = Get-Command python -ErrorAction SilentlyContinue
    if ($command) { $basePython = $command.Source }
  }
  if (-not $basePython) { throw 'Install Python 3.11 or pass -Python311 with its python.exe path.' }
  Assert-Python311 $basePython
  & $basePython -m venv (Join-Path $serviceRoot '.venv')
  if ($LASTEXITCODE -ne 0) { throw 'Could not create the independent QR environment.' }
}
Assert-Python311 $venvPython
& $venvPython -m pip install --disable-pip-version-check -r (Join-Path $serviceRoot 'requirements.txt')
if ($LASTEXITCODE -ne 0) { throw 'QR dependency installation failed.' }
if ($SetupOnly) { exit 0 }
& $venvPython (Join-Path $serviceRoot 'service.py') --host $BindAddress --port $Port
exit $LASTEXITCODE
