# Confere que cada shader em shaders/*.hlsl tem o mesmo codigo que sua copia
# embutida em engine/src/renderer/BuiltinShaders.hpp. Linhas so de comentario,
# linhas vazias, fins de linha e espacos a direita sao ignorados (os .hlsl tem
# comentarios que a copia embutida nao tem). Nenhum teste da suite faz essa
# comparacao.
#
# Uso, da raiz do repositorio (PowerShell 5.1 ou 7):
#   powershell -NoProfile -ExecutionPolicy Bypass -File .agents/skills/agi-rendering/scripts/check-shader-parity.ps1
# Saida 0: mesmo codigo. Saida 1: diferenca ou arquivo ausente.
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..\..')).Path
)

$ErrorActionPreference = 'Stop'

$pairs = @(
    @{ Symbol = 'kShadowDepthHlsl'; File = 'shaders\ShadowDepth.hlsl' },
    @{ Symbol = 'kLitForwardHlsl';  File = 'shaders\LitForward.hlsl' }
)

$headerPath = Join-Path $RepoRoot 'engine\src\renderer\BuiltinShaders.hpp'
if (-not (Test-Path $headerPath)) {
    Write-Output "AUSENTE: $headerPath"
    exit 1
}
$header = [IO.File]::ReadAllText($headerPath)

function Get-CodeLines([string]$text) {
    $lines = ($text -replace "`r`n", "`n") -split "`n"
    return @($lines | ForEach-Object { $_.TrimEnd() } | Where-Object { $_ -ne '' -and $_ -notmatch '^\s*//' })
}

$failed = $false
foreach ($pair in $pairs) {
    $pattern = [regex]::Escape($pair.Symbol) + '\s*=\s*R"HLSL\((?<body>[\s\S]*?)\)HLSL"'
    $match = [regex]::Match($header, $pattern)
    $filePath = Join-Path $RepoRoot $pair.File
    if (-not $match.Success) {
        Write-Output "AUSENTE: $($pair.Symbol) em BuiltinShaders.hpp"
        $failed = $true
        continue
    }
    if (-not (Test-Path $filePath)) {
        Write-Output "AUSENTE: $($pair.File)"
        $failed = $true
        continue
    }

    $a = Get-CodeLines ([IO.File]::ReadAllText($filePath))
    $b = Get-CodeLines $match.Groups['body'].Value
    $line = 0
    while ($line -lt $a.Length -and $line -lt $b.Length -and $a[$line] -ceq $b[$line]) { $line++ }
    if ($line -eq $a.Length -and $line -eq $b.Length) {
        Write-Output "OK        $($pair.File) == $($pair.Symbol) ($($a.Length) linhas de codigo)"
        continue
    }

    $failed = $true
    Write-Output "DIFERENTE $($pair.File) != $($pair.Symbol) (linha de codigo $($line + 1), sem contar comentarios)"
    if ($line -lt $a.Length) { Write-Output "  arquivo : $($a[$line])" }
    if ($line -lt $b.Length) { Write-Output "  embutido: $($b[$line])" }
}

if ($failed) { exit 1 }
exit 0
