$ErrorActionPreference = 'Stop'

$projectRoot = Split-Path -Parent $PSScriptRoot
$buildDirectory = Join-Path $projectRoot '.pio\unit-tests'
$compiler = (Get-Command g++ -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path $buildDirectory | Out-Null

$motionTest = Join-Path $buildDirectory 'motion_control_test.exe'
& $compiler -std=c++11 -Wall -Wextra -Werror `
  -I (Join-Path $projectRoot 'lib\motion_control\src') `
  (Join-Path $PSScriptRoot 'motion_control_test.cpp') `
  (Join-Path $projectRoot 'lib\motion_control\src\MotionController.cpp') `
  -o $motionTest
if ($LASTEXITCODE -ne 0) { throw 'Motion controller test compilation failed.' }
& $motionTest
if ($LASTEXITCODE -ne 0) { throw 'Motion controller tests failed.' }
Write-Host 'Motion controller tests passed.'

$parserTest = Join-Path $buildDirectory 'ble_command_parser_test.exe'
& $compiler -std=c++11 -Wall -Wextra -Werror `
  -I (Join-Path $projectRoot 'lib\motion_control\src') `
  -I (Join-Path $projectRoot 'lib\ble_remote\src') `
  (Join-Path $PSScriptRoot 'ble_command_parser_test.cpp') `
  (Join-Path $projectRoot 'lib\ble_remote\src\BleCommandParser.cpp') `
  -o $parserTest
if ($LASTEXITCODE -ne 0) { throw 'BLE command parser test compilation failed.' }
& $parserTest
if ($LASTEXITCODE -ne 0) { throw 'BLE command parser tests failed.' }
Write-Host 'BLE command parser tests passed.'
