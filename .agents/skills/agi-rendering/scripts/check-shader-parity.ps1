# Confere que cada shader em shaders/*.hlsl tem o mesmo codigo que sua copia
# embutida (engine/src/renderer/BuiltinShaders.hpp; o passe de UI, em
# engine/src/renderer/UiShader.hpp). Linhas so de comentario,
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

# Tag: o delimitador do literal bruto que guarda a copia (R"TAG( ... )TAG").
$builtin = 'engine\src\renderer\BuiltinShaders.hpp'
$pairs = @(
    @{ Symbol = 'kShadowDepthHlsl'; File = 'shaders\ShadowDepth.hlsl'; Header = $builtin; Tag = 'HLSL' },
    @{ Symbol = 'kLitForwardHlsl';  File = 'shaders\LitForward.hlsl';  Header = $builtin; Tag = 'HLSL' },
    @{ Symbol = 'kUiShader';        File = 'shaders\Ui.hlsl';          Header = 'engine\src\renderer\UiShader.hpp'; Tag = 'UI' }
)

function Get-CodeLines([string]$text) {
    $lines = ($text -replace "`r`n", "`n") -split "`n"
    return @($lines | ForEach-Object { $_.TrimEnd() } | Where-Object { $_ -ne '' -and $_ -notmatch '^\s*//' })
}

$failed = $false
foreach ($pair in $pairs) {
    $headerPath = Join-Path $RepoRoot $pair.Header
    if (-not (Test-Path $headerPath)) {
        Write-Output "AUSENTE: $($pair.Header)"
        $failed = $true
        continue
    }
    $header = [IO.File]::ReadAllText($headerPath)
    $pattern = [regex]::Escape($pair.Symbol) + '(\[\])?\s*=\s*R"' + $pair.Tag + '\((?<body>[\s\S]*?)\)' + $pair.Tag + '"'
    $match = [regex]::Match($header, $pattern)
    $filePath = Join-Path $RepoRoot $pair.File
    if (-not $match.Success) {
        Write-Output "AUSENTE: $($pair.Symbol) em $($pair.Header)"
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
