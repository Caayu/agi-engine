# v0.3.0 closure: clean configure, four profiles, CTest and the D3D12 gates.
# Run from the repository root in PowerShell. Writes its logs next to this file.
#   powershell -File docs/releases/evidence/v0.3.0/closure/validate.ps1 [-BuildDir build/v030-closure]
param([string] $BuildDir = 'build/v030-closure')
$ErrorActionPreference = 'Continue'
$ev = $PSScriptRoot
$commit = (git rev-parse HEAD).Trim()
"commit $commit" | Out-File -Encoding utf8 "$ev/matrix-summary.txt"
(git status --short) | Out-File -Encoding utf8 -Append "$ev/matrix-summary.txt"

if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
cmake -S . -B $BuildDir -G "Visual Studio 17 2022" -A x64 *> "$ev/configure.txt"
"configure exit $LASTEXITCODE" | Out-File -Encoding utf8 -Append "$ev/matrix-summary.txt"

foreach ($cfg in 'Debug', 'Release', 'Profiling', 'Distribution') {
    cmake --build $BuildDir --config $cfg --parallel 1 -- /nr:false /v:m *> "$ev/build-$cfg.txt"
    $buildExit = $LASTEXITCODE
    $warnings  = (Select-String -Path "$ev/build-$cfg.txt" -Pattern ': warning ' | Measure-Object).Count
    ctest --test-dir $BuildDir -C $cfg --output-on-failure --timeout 180 *> "$ev/test-$cfg.txt"
    $testExit = $LASTEXITCODE
    # D3D12 gates with their full InfoQueue report (the CTest log only keeps pass/fail).
    & "$BuildDir/tests/$cfg/agi_gpu_validation_tests.exe" *> "$ev/gpu_validation_$cfg.log"
    $gbvExit = $LASTEXITCODE
    & "$BuildDir/tests/$cfg/agi_gpu_failure_tests.exe" --require-diagnostics *> "$ev/gpu_diagnostics_$cfg.log"
    $diagExit = $LASTEXITCODE
    $line = (Select-String -Path "$ev/test-$cfg.txt" -Pattern 'tests passed|tests failed' | Select-Object -Last 1).Line
    "$cfg build=$buildExit warnings=$warnings ctest=$testExit gpu_validation=$gbvExit gpu_diagnostics=$diagExit | $line" |
        Out-File -Encoding utf8 -Append "$ev/matrix-summary.txt"
    if ($cfg -ne 'Debug') {
        New-Item -ItemType Directory -Force "$BuildDir-bin/$cfg" | Out-Null
        Copy-Item "$BuildDir/benchmarks/$cfg/agi_benchmarks.exe" "$BuildDir-bin/$cfg/" -Force
    }
}
Get-Content "$ev/matrix-summary.txt"
# Windows PowerShell writes redirected output as UTF-16; keep the evidence as UTF-8.
foreach ($f in Get-ChildItem $ev -File | Where-Object { $_.Extension -in '.txt', '.log' }) {
    $text = Get-Content $f.FullName
    [IO.File]::WriteAllLines($f.FullName, [string[]]$text, (New-Object Text.UTF8Encoding $false))
}
