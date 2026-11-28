# v0.4.0 consolidated comparison (see README.md in this directory).
# Run from the repository root, with no build, test or other benchmark running:
#   powershell -NoProfile -ExecutionPolicy Bypass -File benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/run_campaign.ps1
#
# Variants (Release)
#   before   build/v040-before-bin   9277781  v0.3.0 closure code (quadratic broadphase, linear raycast)
#   after    build/v040-after-bin    HEAD     v0.4 trees + queries
#   control  the after binary again           negative control: same code, another process (A/A)
#
# Protocol: --filter physics. (every physics workload; the before binary has
# only the v0.3 ones, the v0.4 workloads carry their own same-binary
# quadratic/linear references). High priority, affinity 0xFF00 (physical
# cores 4-7), rounds interleaved with the variant order reversed on even rounds.
param(
    [int]    $Rounds = 5,
    [string] $Affinity = 'FF00'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path '.').Path
$out  = $PSScriptRoot
$bins = [ordered]@{
    before  = Join-Path $root 'build/v040-before-bin'
    after   = Join-Path $root 'build/v040-after-bin'
    control = Join-Path $root 'build/v040-after-bin'
}
foreach ($v in $bins.Keys) { New-Item -ItemType Directory -Force (Join-Path $out $v) | Out-Null }
$orderLog = Join-Path $out 'run-order.txt'
"campaign start $(Get-Date -Format o)  rounds=$Rounds affinity=0x$Affinity" | Add-Content $orderLog

for ($r = 1; $r -le $Rounds; $r++) {
    $variants = @($bins.Keys)
    if ($r % 2 -eq 0) { [array]::Reverse($variants) }
    foreach ($v in $variants) {
        $exe  = Join-Path $bins[$v] 'agi_benchmarks.exe'
        $json = Join-Path $out "$v/physics_release_r$r.json"
        $csv  = Join-Path $out "$v/physics_release_r$r.csv"
        $t0 = Get-Date
        $p = Start-Process -FilePath $exe -ArgumentList @('--filter', 'physics.', '--json', $json, '--csv', $csv) `
                           -WorkingDirectory $bins[$v] -PassThru -NoNewWindow -RedirectStandardOutput (Join-Path $out "$v/physics_release_r$r.log")
        $null = $p.Handle # keeps the handle so ExitCode is available after exit
        try {
            $p.PriorityClass     = 'High'
            $p.ProcessorAffinity = [IntPtr][Convert]::ToInt64($Affinity, 16)
        } catch { "warning: could not set priority/affinity for $v r$r" | Add-Content $orderLog }
        $p.WaitForExit()
        $cpu = (Get-CimInstance Win32_Processor | Measure-Object -Property LoadPercentage -Average).Average
        "round $r  $v  exit=$($p.ExitCode)  seconds=$([int]((Get-Date) - $t0).TotalSeconds)  cpuLoadAfter=$cpu%" | Add-Content $orderLog
    }
}
"campaign end $(Get-Date -Format o)" | Add-Content $orderLog
