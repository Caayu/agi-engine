param(
    [int]$Samples = 120,
    [int]$WarmupMs = 25,
    [int]$Runs = 5,
    [string]$OutputDirectory = 'build/results/agi-motion-m4a1'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$before = Join-Path $root 'build/results/agi-motion-m4a1/p0-filtered.exe'
$after = Join-Path $root 'build/dev/benchmarks/agi_motion_baseline.exe'
if (-not (Test-Path -LiteralPath $before) -or -not (Test-Path -LiteralPath $after)) {
    throw 'Build both the filtered P0 and M4A.1 benchmark binaries first.'
}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
for ($run = 1; $run -le $Runs; ++$run) {
    $order = if ($run % 2) { @('p0','m4a1') } else { @('m4a1','p0') }
    foreach ($variant in $order) {
        $exe = if ($variant -eq 'p0') { $before } else { $after }
        $csv = Join-Path $OutputDirectory "$variant-$run.csv"
        $meta = Join-Path $OutputDirectory "$variant-$run-meta.csv"
        $stdout = Join-Path $OutputDirectory "$variant-$run-out.txt"
        $stderr = Join-Path $OutputDirectory "$variant-$run-err.txt"
        $arguments = @('--samples',"$Samples",'--warmup-ms',"$WarmupMs",'--run',"$run",
                       '--only-characters','1000','--only-operation','four',
                       '--csv',$csv,'--meta',$meta)
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WindowStyle Hidden `
            -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
        $process.PriorityClass = [Diagnostics.ProcessPriorityClass]::High
        $process.ProcessorAffinity = [IntPtr]4
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) {
            throw "$variant run $run exited $($process.ExitCode): $(Get-Content -LiteralPath $stderr -Raw)"
        }
        Write-Output "$variant run ${run}: $((Get-Content -LiteralPath $stdout -Raw).Trim())"
    }
}
