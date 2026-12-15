$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$temporary = Join-Path $env:TEMP ('cybertrack-pcb-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporary | Out-Null
try {
  $binary = Join-Path $temporary 'power-diagnostic.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "-I$root/lib/pcb_motion/src" "$root/test/pcb_power_diagnostic_test.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'Power diagnostic compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'Power diagnostic safety test failed' }
  $binary = Join-Path $temporary 'motion.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "-I$root/lib/pcb_motion/src" "$root/test/pcb_motion_test.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB motion test compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB motion safety test failed' }
  $binary = Join-Path $temporary 'voice-drive.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "-I$root/lib/pcb_motion/src" "-I$root/lib/pcb_app/src" "-I$root/lib/voice_link/src" "$root/test/pcb_voice_drive_test.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'Voice drive test compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'Voice drive safety test failed' }
  $binary = Join-Path $temporary 'ble.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "-I$root/lib/pcb_ble/src" "$root/test/pcb_ble_test.cpp" "$root/lib/pcb_ble/src/PcbBleProtocol.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB BLE test compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB BLE parser/mailbox safety test failed' }
  $binary = Join-Path $temporary 'qr.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "$root/lib/pcb_camera/test_protocol.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'QR protocol test compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'QR protocol test failed' }
  $visionPython = Join-Path $root 'vision_service/.venv/Scripts/python.exe'
  if (Test-Path -LiteralPath $visionPython) {
    & $visionPython -m unittest discover -s "$root/vision_service/tests" -v
    if ($LASTEXITCODE -ne 0) { throw 'QR service tests failed' }
  } else { Write-Warning 'Vision Python environment missing: QR service tests NOT RUN. See vision_service/start.ps1.' }
  $python = Join-Path $root 'voice_service/.venv/Scripts/python.exe'
  if (Test-Path -LiteralPath $python) {
    & $python -m unittest discover -s "$root/voice_service" -p 'test_*.py' -v
    if ($LASTEXITCODE -ne 0) { throw 'Voice service tests failed' }
    & $python "$root/tools/test_pcb_coexist.py" -v
    if ($LASTEXITCODE -ne 0) { throw 'Voice/QR simultaneous protocol test failed' }
  } else { Write-Warning 'Voice Python environment missing: service tests NOT RUN. See setup_voice_service.ps1.' }
} finally {
  Remove-Item -LiteralPath $temporary -Recurse -Force
}
