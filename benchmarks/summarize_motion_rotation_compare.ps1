param(
    [string]$InputDirectory = 'build/results/agi-motion-m4a1',
    [string]$OutputDirectory = 'benchmarks/baselines/agi-motion-m4a1/ryzen-5800x-msvc-19.44'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if (Test-Path -LiteralPath $OutputDirectory) { throw "Refusing to overwrite $OutputDirectory" }
$culture = [Globalization.CultureInfo]::InvariantCulture
function Median([double[]]$values) {
    $s = @($values | Sort-Object)
    if ($s.Count % 2) { return [double]$s[[int][math]::Floor($s.Count/2)] }
    return ([double]$s[$s.Count/2-1]+[double]$s[$s.Count/2])/2.0
}
function P95([double[]]$values) {
    $s = @($values | Sort-Object)
    return [double]$s[[int][math]::Ceiling($s.Count*0.95)-1]
}
$rows = foreach ($joints in @(77,128)) { foreach ($density in @('sparse','dense')) {
    $result = [ordered]@{ joints=$joints; density=$density }
    foreach ($variant in @('p0','m4a1')) {
        $medians = [double[]]@()
        $tails = [double[]]@()
        $allocations = 0L
        for ($run = 1; $run -le 5; ++$run) {
            $file = Join-Path $InputDirectory "$variant-$run.csv"
            $samples = @(Import-Csv -LiteralPath $file | Where-Object {
                $_.joints -eq "$joints" -and $_.density -eq $density -and
                $_.characters -eq '1000' -and $_.operation -eq 'four'
            })
            if ($samples.Count -ne 120) { throw "Expected 120 samples in $file for $joints/$density" }
            $values = [double[]]@($samples | ForEach-Object {
                $allocations += [long]$_.hot_allocations
                [double]::Parse($_.us_per_character,$culture)
            })
            $medians += Median $values
            $tails += P95 $values
        }
        $result["${variant}_median_us"] = (Median $medians).ToString('F4',$culture)
        $result["${variant}_p95_us"] = (Median $tails).ToString('F4',$culture)
        $result["${variant}_min_run_us"] = ($medians | Measure-Object -Minimum).Minimum.ToString('F4',$culture)
        $result["${variant}_max_run_us"] = ($medians | Measure-Object -Maximum).Maximum.ToString('F4',$culture)
        $result["${variant}_allocations"] = $allocations
    }
    $ratio = [double]::Parse($result['m4a1_median_us'],$culture) /
             [double]::Parse($result['p0_median_us'],$culture)
    $result['ratio'] = $ratio.ToString('F3',$culture)
    [pscustomobject]$result
}}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$rows | Export-Csv -NoTypeInformation -Path (Join-Path $OutputDirectory 'comparison.csv')
Get-ChildItem -LiteralPath $InputDirectory -Filter '*.csv' | Where-Object {
    $_.Name -match '^(p0|m4a1)-[1-5](-meta)?\.csv$'
} | Copy-Item -Destination $OutputDirectory
Write-Output "summarized $($rows.Count) targeted cases, 5 A/B process pairs"
