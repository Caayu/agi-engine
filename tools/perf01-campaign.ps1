param([string]$Output='build/perf01/campaign', [int]$Pairs=5, [int]$Seconds=8, [switch]$Pilot, [int]$SkipCaptures=0, [switch]$PhysicsOnly)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
Set-Location $root
$out=[IO.Path]::GetFullPath((Join-Path $root $Output))
if (Test-Path $out) { throw "Campaign directory exists; choose a new output: $out" }
New-Item -ItemType Directory $out | Out-Null
$exe=Join-Path $root 'build/dev-profiling/sandbox/agi_village.exe'
$bench=Join-Path $root 'build/dev-profiling/benchmarks/agi_benchmarks.exe'
$manifest=[ordered]@{
    started=(Get-Date).ToString('o'); commit=(& git rev-parse HEAD); diff=(& git diff --stat)
    executable=(Get-FileHash $exe -Algorithm SHA256).Hash; benchmark=(Get-FileHash $bench -Algorithm SHA256).Hash
    pairs=$Pairs; seconds=$Seconds; warmupSeconds=2; priority='High'; affinity='0xFFFF'
    skipCaptures=$SkipCaptures
    physicsOnly=[bool]$PhysicsOnly
    power=(& powercfg /getactivescheme); profile='Profiling'; vsync=$false; fpsCap=0
    notes='Windowed, real dt, no FG, no RT/upscaler, current raster quality; no clock/temperature control'
}
$manifest | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 (Join-Path $out 'manifest.json')
& git diff --binary | Set-Content -Encoding utf8 (Join-Path $out 'source.diff')
$script:captureIndex=0
function Invoke-Capture([string]$name,[string]$program,[string[]]$arguments) {
    ++$script:captureIndex
    if ($script:captureIndex -le $SkipCaptures) { return }
    $busy=@(Get-Process -ErrorAction SilentlyContinue | Where-Object {$_.ProcessName -match '^(cl|link|ninja|MSBuild|agi_.*)$'})
    if ($busy.Count) { throw "Build/test/game active; campaign stopped before $name : $($busy.ProcessName -join ',')" }
    $start=Get-Date
    $before=@(Get-Process | Select-Object Id,ProcessName,CPU,WorkingSet64)
    $quoted=($arguments | ForEach-Object { '"'+$_+'"' }) -join ' '
    $p=Start-Process -FilePath $program -ArgumentList $quoted -WorkingDirectory $root -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $out "$name.log") -RedirectStandardError (Join-Path $out "$name.stderr.log")
    $null=$p.Handle
    $p.PriorityClass='High'; $p.ProcessorAffinity=[IntPtr]65535
    $p.WaitForExit()
    $code=$p.ExitCode
    [ordered]@{name=$name;arguments=$arguments;start=$start.ToString('o');end=(Get-Date).ToString('o');exit=$code;
        before=$before;after=@(Get-Process | Select-Object Id,ProcessName,CPU,WorkingSet64)} |
        ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 (Join-Path $out "$name.processes.json")
    if ($code -ne 0) { throw "$name failed ($code); see log" }
    Write-Output "$name OK"
}
$resolutions=@(@(1920,1080),@(2560,1440))
$scenarios=if ($PhysicsOnly) { @('physics') } else { @('walk','magic','menus') }
if ($Pilot) { $resolutions=,@(1920,1080); $Pairs=1 }
for ($round=1;$round -le $Pairs;++$round) {
    $variants=if ($round%2) { @('A','AA') } else { @('AA','A') }
    foreach ($res in $resolutions) {
        foreach ($scenario in $scenarios) {
            foreach ($variant in $variants) {
                $name="$scenario-$($res[0])-$variant-$round"
                Invoke-Capture $name $exe @('--no-vsync','--resolution',"$($res[0])","$($res[1])",'--perf-csv',(Join-Path $out $name),'--perf-scenario',$scenario,'--perf-seconds',"$Seconds")
            }
        }
    }
}
if (!$Pilot) {
    foreach ($scenario in $scenarios) {
        $name="$scenario-3840-sample-1"
        Invoke-Capture $name $exe @('--no-vsync','--resolution','3840','2160','--perf-csv',(Join-Path $out $name),'--perf-scenario',$scenario,'--perf-seconds',"$Seconds",'--screenshot',(Join-Path $out "$name.bmp"))
    }
    for ($round=1;!$PhysicsOnly -and $round -le 5;++$round) {
        $variants=if ($round%2) { @('off','on','control') } else { @('control','on','off') }
        foreach ($variant in $variants) {
            $filter=if ($variant -eq 'control') { 'off' } else { $variant }
            $name="profiler-$variant-$round"
            Invoke-Capture $name $bench @('--filter',"profiler.scopes_1k_1w_${filter}_v1",'--warmup','100','--samples','1000','--json',(Join-Path $out "$name.json"),'--csv',(Join-Path $out "$name.csv"))
        }
    }
}
Get-ChildItem $out -File | Where-Object Name -ne 'sha256.csv' | Get-FileHash -Algorithm SHA256 | Select-Object Hash,Path |
    Export-Csv -NoTypeInformation -Encoding utf8 (Join-Path $out 'sha256.csv')
