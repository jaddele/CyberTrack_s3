$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$compiler = (Get-Command g++ -ErrorAction Stop).Source
$testPython = Join-Path $projectRoot 'voice_service\.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $testPython)) {
  throw 'Project voice_service\.venv is missing. Run voice_service\setup_voice_service.ps1 first.'
}
$temporaryRoot = Join-Path $env:TEMP 'cybertrack-native-tests'
New-Item -ItemType Directory -Path $temporaryRoot -Force | Out-Null

try {
  $motionTest = Join-Path $temporaryRoot 'motion_output_test.exe'
  & $compiler '-std=c++17' '-Wall' '-Wextra' '-Werror' `
    "-I$(Join-Path $projectRoot 'lib\motion_control\src')" `
    (Join-Path $projectRoot 'test\motion_output_test.cpp') `
    (Join-Path $projectRoot 'lib\motion_control\src\MotionOutput.cpp') `
    '-o' $motionTest
  if ($LASTEXITCODE -ne 0) { throw 'Motion mapping test compilation failed.' }
  & $motionTest
  if ($LASTEXITCODE -ne 0) { throw 'Motion mapping test failed.' }

  $sequenceTest = Join-Path $temporaryRoot 'bringup_sequence_test.exe'
  & $compiler '-std=c++17' '-Wall' '-Wextra' '-Werror' `
    "-I$(Join-Path $projectRoot 'lib\bringup_sequence\src')" `
    (Join-Path $projectRoot 'test\bringup_sequence_test.cpp') `
    (Join-Path $projectRoot 'lib\bringup_sequence\src\BringupSequence.cpp') `
    '-o' $sequenceTest
  if ($LASTEXITCODE -ne 0) { throw 'Bring-up sequence test compilation failed.' }
  & $sequenceTest
  if ($LASTEXITCODE -ne 0) { throw 'Bring-up sequence test failed.' }

  & $testPython '-m' 'unittest' 'discover' '-s' (Join-Path $projectRoot 'voice_service') `
    '-p' 'test_*.py' '-v'
  if ($LASTEXITCODE -ne 0) { throw 'Voice service tests failed.' }
  Write-Host 'Native motion, sequence, and voice protocol tests passed.'
} finally {
  Remove-Item -LiteralPath $temporaryRoot -Recurse -Force -ErrorAction SilentlyContinue
}
