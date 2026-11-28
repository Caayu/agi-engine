# v0.3.0 closure: AddressSanitizer, Release, profiling OFF and ON (docs/QUALITY_GATES.md).
# Run from the repository root; needs the VS 2022 x64 toolchain (vcvars64 puts the
# ASan runtime DLL on PATH). Writes its logs next to this file.
param([string] $VcVars = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat')
$ev = $PSScriptRoot
$summary = "$ev/asan-summary.txt"
"commit $((git rev-parse HEAD).Trim())" | Out-File -Encoding utf8 $summary
foreach ($mode in 'OFF', 'ON') {
    $dir = "build/v030-closure-asan-$mode"
    if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
    $configure = "cmake -S . -B $dir -G `"Visual Studio 17 2022`" -A x64 -DAGI_ENABLE_PROFILING=$mode `"-DCMAKE_CXX_FLAGS=/fsanitize=address /Zi /EHsc`" `"-DCMAKE_EXE_LINKER_FLAGS=/INCREMENTAL:NO /DEBUG`""
    $build     = "cmake --build $dir --config Release --parallel 1 -- /nr:false /v:m"
    $test      = "ctest --test-dir $dir -C Release --output-on-failure --timeout 300"
    cmd /c "call `"$VcVars`" >nul 2>&1 && $configure > `"$ev\asan-build-prof$mode.txt`" 2>&1 && $build >> `"$ev\asan-build-prof$mode.txt`" 2>&1"
    $buildExit = $LASTEXITCODE
    cmd /c "call `"$VcVars`" >nul 2>&1 && $test > `"$ev\asan-test-prof$mode.txt`" 2>&1"
    $testExit = $LASTEXITCODE
    # Stress the paths this closure changed under ASan.
    $stress = 0
    $bin = $dir.Replace('/', '\') + '\tests\Release' # cmd needs backslashes in the executable path
    foreach ($i in 1..5) {
        cmd /c "call `"$VcVars`" >nul 2>&1 && $bin\agi_data_foundation_tests.exe > nul 2>&1 && $bin\agi_golden_physics_tests.exe > nul 2>&1"
        if ($LASTEXITCODE -ne 0) { $stress++ }
    }
    $reports = (Select-String -Path "$ev/asan-test-prof$mode.txt" -Pattern 'AddressSanitizer' | Measure-Object).Count
    $line    = (Select-String -Path "$ev/asan-test-prof$mode.txt" -Pattern 'tests passed|tests failed' | Select-Object -Last 1).Line
    $rt      = (Select-String -Path "$ev/asan-build-prof$mode.txt" -Pattern 'fsanitize' | Measure-Object).Count
    "profiling=$mode build=$buildExit ctest=$testExit asan_reports=$reports stress_failures_of_5=$stress | $line" | Out-File -Encoding utf8 -Append $summary
}
Get-Content $summary
# cmd redirection writes the console code page; normalise to UTF-8 without BOM.
foreach ($f in Get-ChildItem $ev -File -Filter 'asan-*.txt') {
    $text = Get-Content $f.FullName
    [IO.File]::WriteAllLines($f.FullName, [string[]]$text, (New-Object Text.UTF8Encoding $false))
}
