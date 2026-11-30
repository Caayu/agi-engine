param(
    [string]$InputDirectory = 'build/results/agi-motion-baseline',
    [string]$OutputDirectory = 'benchmarks/baselines/agi-motion-m3/ryzen-5800x-msvc-19.44'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$culture = [Globalization.CultureInfo]::InvariantCulture
function Number([string]$text) { [double]::Parse($text, $culture) }
function Median([double[]]$values) {
    $sorted = @($values | Sort-Object)
    $n = $sorted.Count
    if ($n -eq 0) { throw 'Empty data series' }
    if ($n % 2) { return [double]$sorted[[int][math]::Floor($n/2)] }
    return ([double]$sorted[$n/2-1] + [double]$sorted[$n/2]) / 2.0
}
function P95([double[]]$values) {
    $sorted = @($values | Sort-Object)
    return [double]$sorted[[int][math]::Ceiling(0.95*$sorted.Count)-1]
}
if (Test-Path -LiteralPath $OutputDirectory) {
    throw "Refusing to overwrite an existing baseline: $OutputDirectory"
}
$rawFiles = @(Get-ChildItem -LiteralPath $InputDirectory -Filter 'raw-*.csv' | Sort-Object Name)
$metaFiles = @(Get-ChildItem -LiteralPath $InputDirectory -Filter 'meta-*.csv' | Sort-Object Name)
if ($rawFiles.Count -ne 5 -or $metaFiles.Count -ne 5) { throw 'Expected five raw and five meta files' }
$raw = @($rawFiles | ForEach-Object { Import-Csv -LiteralPath $_.FullName })
$meta = @($metaFiles | ForEach-Object { Import-Csv -LiteralPath $_.FullName })
if ($raw.Count -ne 24000 -or $meta.Count -ne 80) { throw 'Unexpected sample count' }
$summary = foreach ($group in ($raw | Group-Object joints,characters,density,operation)) {
    $runs = @($group.Group | Group-Object run)
    if ($runs.Count -ne 5) { throw "Missing process for $($group.Name)" }
    $medians = [double[]]@()
    $tails = [double[]]@()
    foreach ($run in $runs) {
        if ($run.Count -ne 60) { throw "Missing samples for $($group.Name)" }
        $values = [double[]]@($run.Group | ForEach-Object { Number $_.us_per_character })
        $medians += Median $values
        $tails += P95 $values
    }
    $first = $group.Group[0]
    [pscustomobject]@{
        joints = [int]$first.joints
        characters = [int]$first.characters
        density = $first.density
        operation = $first.operation
        median_us = (Median $medians).ToString('F4',$culture)
        p95_us = (Median $tails).ToString('F4',$culture)
        min_run_median_us = ($medians | Measure-Object -Minimum).Minimum.ToString('F4',$culture)
        max_run_median_us = ($medians | Measure-Object -Maximum).Maximum.ToString('F4',$culture)
        hot_allocations = [long](($group.Group | Measure-Object -Property hot_allocations -Sum).Sum)
        distinct_checksums = @($group.Group | Select-Object -ExpandProperty checksum -Unique).Count
    }
}
$memory = foreach ($group in ($meta | Group-Object joints,characters,density)) {
    if ($group.Count -ne 5) { throw "Missing prep process for $($group.Name)" }
    $first = $group.Group[0]
    [pscustomobject]@{
        joints = [int]$first.joints
        characters = [int]$first.characters
        density = $first.density
        preparation_median_ms = (Median ([double[]]@($group.Group | ForEach-Object { Number $_.preparation_ms }))).ToString('F4',$culture)
        shared_bytes = [long]$first.shared_bytes
        per_instance_bytes = [long]$first.per_instance_bytes
        total_bytes = [long]$first.total_bytes
    }
}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$summary | Sort-Object joints,characters,density,operation | Export-Csv -NoTypeInformation -Path (Join-Path $OutputDirectory 'summary.csv')
$memory | Sort-Object joints,characters,density | Export-Csv -NoTypeInformation -Path (Join-Path $OutputDirectory 'memory.csv')
$rawFiles + $metaFiles | Copy-Item -Destination $OutputDirectory
Write-Output "summarized $($summary.Count) cases and $($memory.Count) memory rows; allocation sum $(($summary | Measure-Object -Property hot_allocations -Sum).Sum)"
