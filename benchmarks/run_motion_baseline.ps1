param(
    [int]$Samples = 60,
    [int]$WarmupMs = 25,
    [int]$Runs = 5,
    [int]$StartRun = 1,
    [string]$OutputDirectory = 'build/results/agi-motion-baseline'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$exe = Join-Path $root 'build/dev/benchmarks/agi_motion_baseline.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Build agi_motion_baseline first: $exe" }
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null

for ($run = $StartRun; $run -lt $StartRun + $Runs; ++$run) {
    $csv = Join-Path $OutputDirectory "raw-$run.csv"
    $meta = Join-Path $OutputDirectory "meta-$run.csv"
    $stdout = Join-Path $OutputDirectory "stdout-$run.txt"
    $stderr = Join-Path $OutputDirectory "stderr-$run.txt"
    $arguments = @('--samples', "$Samples", '--warmup-ms', "$WarmupMs",
                   '--run', "$run", '--csv', $csv, '--meta', $meta)
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -WindowStyle Hidden `
        -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    try {
        $process.PriorityClass = [Diagnostics.ProcessPriorityClass]::High
        $process.ProcessorAffinity = [IntPtr]4 # one logical CPU, same for every run
    } catch {
        Write-Output "run ${run}: affinity/priority unavailable ($($_.Exception.Message))"
    }
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) {
        throw "run $run exited $($process.ExitCode): $(Get-Content -LiteralPath $stderr -Raw)"
    }
    $line = (Get-Content -LiteralPath $stdout -Raw).Trim()
    Write-Output "run ${run}: $line"
}
