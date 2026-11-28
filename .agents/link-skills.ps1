# Liga os diretorios de skills de agentes que nao leem .agents/skills a fonte
# canonica, por juncao NTFS (nao exige administrador nem modo desenvolvedor,
# ao contrario de link simbolico). Hoje: .claude/skills para o Claude Code.
#
# Rode uma vez por clone e por worktree, da raiz do repositorio:
#   powershell -NoProfile -ExecutionPolicy Bypass -File .agents/link-skills.ps1
# Idempotente. -Remove desfaz a ligacao sem tocar na fonte.
#
# A juncao guarda caminho absoluto e esta no .gitignore: nao e versionada e
# precisa ser refeita se o repositorio mudar de pasta (basta rodar de novo).
param(
    [switch]$Remove
)

$ErrorActionPreference = 'Stop'

$root   = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$source = Join-Path $root '.agents\skills'
$links  = @(
    (Join-Path $root '.claude\skills')
)

if (-not (Test-Path $source)) { throw "Fonte canonica ausente: $source" }

function Get-JunctionTarget([string]$path) {
    $item = Get-Item -LiteralPath $path -Force
    if ($item.LinkType -ne 'Junction') { return $null }
    return ([string]@($item.Target)[0]).TrimEnd('\')
}

foreach ($link in $links) {
    $exists = Test-Path -LiteralPath $link
    $target = $null
    if ($exists) { $target = Get-JunctionTarget $link }

    if ($exists -and $null -eq $target) {
        throw "$link existe e nao e uma juncao. Mova o conteudo para .agents\skills e remova a pasta."
    }

    if ($Remove) {
        if ($exists) {
            # rmdir remove so a juncao; Remove-Item -Recurse poderia apagar a fonte.
            cmd /c rmdir "$link" | Out-Null
            Write-Output "removida  $link"
        }
        continue
    }

    if ($exists -and $target -ieq $source.TrimEnd('\')) {
        Write-Output "ok        $link -> $source"
        continue
    }
    if ($exists) {
        cmd /c rmdir "$link" | Out-Null
        Write-Output "refeita   $link (apontava para $target)"
    }

    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $link) | Out-Null
    New-Item -ItemType Junction -Path $link -Target $source | Out-Null
    Write-Output "criada    $link -> $source"
}
