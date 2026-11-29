<#
.SYNOPSIS
  Build and test the AGI Engine with a Ninja preset and print only a compact summary.

.DESCRIPTION
  Enters the MSVC x64 developer environment (once per shell), configures the
  preset when its build directory has no build.ninja, builds the requested
  targets, optionally runs CTest, and keeps the full output in
  build/<preset>/logs/. The console gets: duration, exit code, the first errors,
  distinct warnings, the CTest summary and failed tests, and the log paths.

.EXAMPLE
  .\tools\agi.ps1 -Target agi_rpg_core_tests -Test agi_rpg_core_tests
  .\tools\agi.ps1 -Preset asan -Target agi_inventory_tests -Test '^agi_inventory_tests$'
  .\tools\agi.ps1 -Preset debug -Test '*'
  .\tools\agi.ps1 -Preset dev -Label village
#>
param(
    # dev | debug | profiling | distribution | asan | asan-profiling | bench (CMakePresets.json)
    [string]$Preset = 'dev',
    # Ninja targets to build; empty builds everything the preset configures.
    [string[]]$Target = @(),
    # CTest -R regular expression; '*' runs the whole suite; empty runs nothing.
    [string]$Test = '',
    # CTest -L label (fast, physics, village, gpu, ui); combines with -Test.
    [string]$Label = '',
    # Build jobs (0 = the preset's value) and CTest jobs (0 = the preset's value).
    [int]$Jobs = 0,
    [int]$TestJobs = 0,
    # Re-run the CMake configure step even if build.ninja exists.
    [switch]$Configure,
    # Skip the build (run tests on what is already built).
    [switch]$NoBuild,
    # Print this many error lines at most.
    [int]$MaxLines = 25
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

function Enter-AgiDevShell {
    if ((Get-Command cl.exe -ErrorAction SilentlyContinue) -and $env:VCToolsInstallDir) { return }
    $installer = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
    $vswhere = Join-Path $installer 'vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found: install Visual Studio 2022 with C++ x64 tools" }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio installation with the C++ x64 tools' }
    if ($env:PATH -notlike "*$installer*") { $env:PATH = "$installer;$env:PATH" }
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
    if (-not (Get-Command ninja.exe -ErrorAction SilentlyContinue)) {
        $bundled = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
        if (Test-Path $bundled) { $env:PATH = "$bundled;$env:PATH" }
    }
}

# Runs a native command with all output in $log; returns exit code and seconds.
function Invoke-Logged([string]$exe, [string[]]$arguments, [string]$log) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $quoted = ($arguments | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
    $p = Start-Process -FilePath $exe -ArgumentList $quoted -NoNewWindow -PassThru `
        -RedirectStandardOutput $log -RedirectStandardError "$log.stderr"
    $null = $p.Handle   # keeps the exit code readable after the process ends
    $p.WaitForExit()
    $code = $p.ExitCode
    $sw.Stop()
    if ((Test-Path "$log.stderr") -and (Get-Item "$log.stderr").Length -gt 0) {
        Add-Content -Path $log -Value (Get-Content "$log.stderr")
    }
    Remove-Item "$log.stderr" -ErrorAction SilentlyContinue
    return @{ Code = $code; Seconds = [math]::Round($sw.Elapsed.TotalSeconds, 1) }
}

Enter-AgiDevShell

$buildDir = Join-Path $root "build\$Preset"
$logDir = Join-Path $buildDir 'logs'
New-Item -ItemType Directory -Force $logDir | Out-Null
$failed = $false

if ($Configure -or -not (Test-Path (Join-Path $buildDir 'build.ninja'))) {
    $log = Join-Path $logDir 'configure.log'
    $r = Invoke-Logged 'cmake' @('--preset', $Preset) $log
    "configure  $($r.Seconds)s exit=$($r.Code)  log: $log"
    if ($r.Code -ne 0) {
        Get-Content $log | Select-String -Pattern 'Error|error' | Select-Object -First $MaxLines | ForEach-Object { "  $_" }
        exit $r.Code
    }
}

if (-not $NoBuild) {
    $log = Join-Path $logDir 'build.log'
    $buildArgs = @('--build', '--preset', $Preset)
    if ($Target.Count -gt 0) { $buildArgs += @('--target') + $Target }
    if ($Jobs -gt 0) { $buildArgs += @('--parallel', "$Jobs") }
    $r = Invoke-Logged 'cmake' $buildArgs $log
    $lines = Get-Content $log
    $steps = ($lines | Select-String -Pattern '^\[\d+/\d+\]' | Measure-Object).Count
    $noWork = [bool]($lines | Select-String -SimpleMatch 'ninja: no work to do')
    $what = if ($Target.Count) { $Target -join ',' } else { 'all' }
    $state = if ($noWork) { 'up to date' } else { "$steps steps" }
    "build      $($r.Seconds)s exit=$($r.Code)  $what ($state)  log: $log"
    $errors = $lines | Select-String -Pattern ': (fatal )?error [A-Z]+\d+|: error:|FAILED: |LNK\d{4}' |
        ForEach-Object { $_.Line.Trim() } | Select-Object -Unique
    $warnings = $lines | Select-String -Pattern ': warning [A-Z]+\d+' |
        ForEach-Object { $_.Line.Trim() } | Select-Object -Unique
    if ($warnings) {
        "  warnings: $(@($warnings).Count) distinct"
        $warnings | Select-Object -First 10 | ForEach-Object { "  $_" }
    }
    if ($r.Code -ne 0) {
        $errors | Select-Object -First $MaxLines | ForEach-Object { "  $_" }
        exit $r.Code
    }
}

if ($Test -or $Label) {
    $log = Join-Path $logDir 'ctest.log'
    $testArgs = @('--preset', $Preset)
    if ($Test -and $Test -ne '*') { $testArgs += @('-R', $Test) }
    if ($Label) { $testArgs += @('-L', $Label) }
    if ($TestJobs -gt 0) { $testArgs += @('-j', "$TestJobs") }
    $r = Invoke-Logged 'ctest' $testArgs $log
    $lines = Get-Content $log
    $summary = $lines | Select-String -Pattern 'tests passed|Total Test time' | ForEach-Object { $_.Line.Trim() }
    "ctest      $($r.Seconds)s exit=$($r.Code)  $($summary -join ' | ')  log: $log"
    $lines | Select-String -Pattern '\*\*\*(Failed|Timeout|Exception)|Not Run|\(Failed\)|\[FAIL\]|Skipped|\*\*\*Skipped' |
        ForEach-Object { $_.Line.Trim() } | Select-Object -Unique -First $MaxLines | ForEach-Object { "  $_" }
    if ($r.Code -ne 0) { $failed = $true }
}

if ($failed) { exit 1 }
