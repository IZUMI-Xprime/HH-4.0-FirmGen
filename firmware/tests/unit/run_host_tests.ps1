# Execute portable production modules; requires host GCC or Clang and ESP-IDF cJSON.
$ErrorActionPreference = 'Stop'
$compiler = Get-Command gcc -ErrorAction SilentlyContinue
$compilerPath = if ($compiler) { $compiler.Source } else { $null }
if (-not $compilerPath) {
    $fallbackGcc = 'C:\Program Files\CodeBlocks\MinGW\bin\gcc.exe'
    if (Test-Path $fallbackGcc) { $compilerPath = $fallbackGcc }
}
if (-not $compilerPath) {
    $clang = Get-Command clang -ErrorAction SilentlyContinue
    if ($clang) { $compilerPath = $clang.Source }
}
if (-not $compilerPath) { throw 'Install host GCC or Clang' }
$idf = $env:IDF_PATH
if (-not $idf) {
    $defaultIdf = 'E:\FIRMGEN\Prerequisites\06_ESP-IDF\esp-idf-release-v5.5'
    if (Test-Path $defaultIdf) { $idf = $defaultIdf }
}
if (-not $idf) { throw 'Set IDF_PATH to the installed ESP-IDF directory' }
$json = Join-Path $idf 'components/json/cJSON'
$cases = @(
    @{ Name='ndjson_frame'; Sources=@('firmware/modules/ndjson_frame.c') },
    @{ Name='hand_gesture'; Sources=@('firmware/modules/hand_gesture.c') },
    @{ Name='hand_core'; Sources=@('firmware/modules/hand_core.c','firmware/modules/hand_motion.c') },
    @{ Name='hand_protocol'; Sources=@('firmware/modules/hand_protocol.c','firmware/modules/hand_core.c','firmware/modules/hand_motion.c','firmware/modules/hand_poses.c','firmware/modules/hand_gesture.c',"$json/cJSON.c") }
)
$platformBinary = Join-Path $env:TEMP 'test_hand_tcp.exe'
& $compilerPath -std=c11 -Wall -Wextra -Werror -Ifirmware/tests/mocks -Ifirmware/modules -Ifirmware/configs -Ifirmware/platforms/esp32 firmware/tests/unit/test_hand_tcp.c firmware/platforms/esp32/hand_tcp.c firmware/modules/reply_queue.c firmware/modules/ndjson_frame.c -o $platformBinary
if ($LASTEXITCODE -ne 0) { throw 'Platform TCP compile failed' }
& $platformBinary
if ($LASTEXITCODE -ne 0) { throw 'Platform TCP tests failed' }
foreach ($case in $cases) {
    $binary = Join-Path $env:TEMP ("test_" + $case.Name + '.exe')
    $arguments = @('-std=c11','-Wall','-Wextra','-Werror','-Ifirmware/modules','-Ifirmware/configs',"-I$json",("firmware/tests/unit/test_" + $case.Name + '.c')) + $case.Sources + @('-lm','-o',$binary)
    & $compilerPath @arguments
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $($case.Name)" }
    & $binary
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $($case.Name)" }
}
