# v0.3.0 closure campaign (see README.md in this directory).
# Run from the repository root, with no build or test running:
#   powershell -NoProfile -ExecutionPolicy Bypass -File benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/run_campaign.ps1
#
# Variants
#   v022     build/v030-before-bin      f349e3c  v0.2.2 implementation + v0.3 workloads
#   s0       build/v030-close-bin/s0    035e0f7  v0.3.0 as it stood when the closure session started
#   control  the s0 binaries again               negative control: unchanged code (A/A)
#   final    build/v030-closure-bin     HEAD     v0.3.0 after the closure session
#
# Control of the environment available without administrator rights: every
# process runs with High priority class and affinity mask 0xFF00 (physical
# cores 4-7, both SMT threads), GPU-based validation and debug layer off.
# Rounds are interleaved; variant and profile order are reversed on even rounds.
param(
    [int]    $Rounds = 7,
    [int]    $StartRound = 1,          # > 1 resumes an interrupted campaign (appends to run-order.txt)
    [int]    $V022Rounds = 5,
    [string] $Affinity = 'FF00',
    [string] $FinalBin = 'build/v030-closure-bin'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path '.').Path
$out  = $PSScriptRoot
$bins = @{
    v022    = Join-Path $root 'build/v030-before-bin'
    s0      = Join-Path $root 'build/v030-close-bin/s0'
    control = Join-Path $root 'build/v030-close-bin/s0'
    final   = Join-Path $root $FinalBin
}
$profiles = 'Release', 'Profiling', 'Distribution'
# Which variants run the default suite in each profile.
$suiteVariants = @{
    Release      = 'v022', 's0', 'control', 'final'
    Profiling    = 's0', 'final'
    Distribution = 'v022', 's0', 'final'
}
$tailVariants    = 's0', 'control', 'final'           # 1000-sample protocols
$cpuTailProfiles = 'Release', 'Distribution'
$cpuTailFilters  = 'math.', 'physics.narrowphase', 'physics.world', 'scene.find_entity', 'scene.physics_sync_1024'
$denseVariants   = 'v022', 's0', 'final'              # stationary protocol on the _v1 workload IDs
$denseProfiles   = 'Release', 'Distribution'

$log = Join-Path $out 'run-order.txt'
function Note([string] $text) { Add-Content -Encoding utf8 -Path $log -Value $text }
function CpuLoad { [int](Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime }

function Run([string] $variant, [string] $profile, [string] $kind, [int] $round, [string] $extraArgs) {
    $exe = Join-Path $bins[$variant] "$profile/agi_benchmarks.exe"
    if (-not (Test-Path $exe)) { throw "missing binary: $exe" }
    $dir = Join-Path $out $variant
    New-Item -ItemType Directory -Force $dir | Out-Null
    $json  = Join-Path $dir ("{0}_{1}_r{2}.json" -f $kind, $profile.ToLower(), $round)
    $start = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    cmd /c "start /wait /b /high /affinity $Affinity `"`" `"$exe`" $extraArgs --json `"$json`" > nul 2>&1"
    $code = $LASTEXITCODE
    $end  = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    Note ("r{0} {1,-12} {2,-8} {3,-28} start={4} end={5} exit={6}" -f $round, $profile, $variant, $kind, $start, $end, $code)
    if ($code -ne 0) { Write-Warning "exit $code : $variant $profile $kind r$round" }
}

if ($StartRound -le 1) {
    Set-Content -Encoding utf8 -Path $log -Value ("# v0.3.0 closure campaign, HEAD {0}, started {1}" -f (git rev-parse HEAD), (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ'))
} else {
    Note ("# resumed at round $StartRound, {0}" -f (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ'))
}
Note ("# priority=High affinity=0x$Affinity rounds=$Rounds v022Rounds=$V022Rounds")
Note ("# power plan: " + ((powercfg /getactivescheme) -join ' '))
Note ("# top processes by CPU time at start: " + ((Get-Process | Sort-Object CPU -Descending | Select-Object -First 12 | ForEach-Object { $_.Name }) -join ', '))

for ($r = $StartRound; $r -le $Rounds; $r++) {
    $even = ($r % 2 -eq 0)
    $profileOrder = @($profiles); if ($even) { [array]::Reverse($profileOrder) }
    Note ("# round $r total CPU load before: $(CpuLoad)%")
    foreach ($p in $profileOrder) {
        $order = @('v022', 's0', 'control', 'final'); if ($even) { [array]::Reverse($order) }
        foreach ($v in $order) {
            if ($suiteVariants[$p] -contains $v -and ($v -ne 'v022' -or $r -le $V022Rounds)) {
                Run $v $p 'suite' $r ''
            }
            if ($tailVariants -contains $v) {
                Run $v $p 'tailrender' $r '--filter render. --samples 1000'
                if ($cpuTailProfiles -contains $p) {
                    foreach ($f in $cpuTailFilters) {
                        Run $v $p ("tailcpu-" + $f.Trim('.').Replace('.', '-')) $r "--filter $f --samples 1000"
                    }
                }
            }
            if ($denseVariants -contains $v -and $denseProfiles -contains $p) {
                Run $v $p 'dense32768' $r '--filter scene.iterate_dense_32768 --warmup 128 --samples 1000'
                Run $v $p 'dense131072' $r '--filter scene.iterate_dense_131072 --warmup 32 --samples 200'
                if ($v -eq 'v022') { Run $v $p 'tailcpu-scene-find_entity' $r '--filter scene.find_entity --samples 1000' }
            }
        }
    }
}
Note ("# finished {0}, total CPU load after: {1}%" -f (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ'), (CpuLoad))

# Hashes of the measured executables.
$lines = foreach ($v in 'v022', 's0', 'final') {
    foreach ($p in $profiles) {
        $exe = Join-Path $bins[$v] "$p/agi_benchmarks.exe"
        if (Test-Path $exe) { "{0}  {1}/{2}/agi_benchmarks.exe" -f (Get-FileHash $exe -Algorithm SHA256).Hash.ToLower(), $v, $p }
    }
}
Set-Content -Encoding ascii -Path (Join-Path $out 'binaries.sha256') -Value $lines
"campaign finished; failures: " + (Select-String -Path $log -Pattern 'exit=[^0]' | Measure-Object).Count
