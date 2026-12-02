$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$temporary = Join-Path $env:TEMP ('cybertrack-pcb-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporary | Out-Null
try {
  $binary = Join-Path $temporary 'motion.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "-I$root/lib/pcb_motion/src" "$root/test/pcb_motion_test.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB motion test compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB motion safety test failed' }
  $binary = Join-Path $temporary 'ble.exe'
  & g++ -std=c++17 -Wall -Wextra -Werror "-I$root/lib/pcb_ble/src" "$root/test/pcb_ble_test.cpp" "$root/lib/pcb_ble/src/PcbBleProtocol.cpp" -o $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB BLE test compilation failed' }
  & $binary
  if ($LASTEXITCODE -ne 0) { throw 'PCB BLE parser/mailbox safety test failed' }
} finally {
  Remove-Item -LiteralPath $temporary -Recurse -Force
}
