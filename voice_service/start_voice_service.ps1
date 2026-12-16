param(
  [string]$BindAddress = '0.0.0.0',
  [switch]$DeepSeekComparison,
  [switch]$DeepSeekDrive,
  [switch]$Dialogue,
  [switch]$StreamReply,
  [string]$CarIp,
  [switch]$SubtitlesOnly,
  [ValidateSet('whisper','paraformer','xiaozhi')]
  [string]$Asr = 'whisper'
)

$ErrorActionPreference = 'Stop'
$serviceRoot = $PSScriptRoot
$venvPython = Join-Path $serviceRoot '.venv\Scripts\python.exe'

if (-not (Test-Path -LiteralPath $venvPython)) {
  & (Join-Path $serviceRoot 'setup_voice_service.ps1')
}

$serviceArgs = @('--host', $BindAddress, '--port', '8765')
if ($DeepSeekComparison) { $serviceArgs += '--deepseek-comparison' }
if ($StreamReply -and -not $Dialogue) { throw '-StreamReply requires -Dialogue' }
if ($Dialogue) { $serviceArgs += '--dialogue' }
if ($StreamReply) { $serviceArgs += '--stream-reply' }
if ($DeepSeekDrive -or $Dialogue) {
  if (-not $CarIp) { throw 'M08 needs -CarIp <car IPv4>' }
  if (-not $PSBoundParameters.ContainsKey('Asr')) { $Asr = 'paraformer' }
  $serviceArgs += @('--deepseek-drive', '--car-ip', $CarIp)
}
if ($SubtitlesOnly) { $serviceArgs += '--subtitles-only' }
$serviceArgs += @('--asr', $Asr.ToLowerInvariant())
& $venvPython (Join-Path $serviceRoot 'service.py') @serviceArgs
exit $LASTEXITCODE
