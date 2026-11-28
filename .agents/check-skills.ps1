# Confere as Agent Skills de .agents/skills contra o repositorio:
#   1. metadados: SKILL.md com frontmatter, name igual a pasta, description
#      de uma linha com ate 1024 caracteres, corpo com ate 500 linhas;
#   2. caminhos: todo arquivo ou pasta citado entre crases, e todo link
#      relativo, existe;
#   3. simbolos: todo identificador de codigo citado entre crases (A::b,
#      camelCase, kConstante, AGI_MACRO, agi_alvo) aparece no codigo ou no CMake.
# Nao confere se a frase em volta e verdadeira: isso continua sendo leitura.
#
# Uso, da raiz do repositorio (PowerShell 5.1 ou 7):
#   powershell -NoProfile -ExecutionPolicy Bypass -File .agents/check-skills.ps1
# Saida 0: nada a corrigir. Saida 1: lista do que falhou.
$ErrorActionPreference = 'Stop'

$root      = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$skillsDir = Join-Path $root '.agents\skills'
$utf8      = New-Object System.Text.UTF8Encoding($false)
$problems  = New-Object System.Collections.Generic.List[string]

# Arquivos do repositorio (versionados ou novos nao ignorados), com barras normais.
Push-Location $root
try { $files = @(git ls-files --cached --others --exclude-standard) } finally { Pop-Location }
$fileSet = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
$nameSet = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
foreach ($f in $files) { [void]$fileSet.Add($f); [void]$nameSet.Add(($f -split '/')[-1]) }

# Texto de todo o codigo, para procurar simbolos.
$codeDirs = '^(engine|sandbox|tests|benchmarks/src|shaders)/|CMakeLists\.txt$|CMakePresets\.json$'
$codeExts = '\.(hpp|cpp|h|hlsl|txt|json|scene)$'
$corpus = New-Object System.Text.StringBuilder
foreach ($f in $files) {
    if ($f -match $codeDirs -and $f -match $codeExts -and $f -notmatch 'third_party/') {
        [void]$corpus.AppendLine([IO.File]::ReadAllText((Join-Path $root $f)))
    }
}
$code = $corpus.ToString()

function Test-RepoPath([string]$token, [string]$fromDir) {
    $t = $token.TrimEnd('/')
    if ($fileSet.Contains($t)) { return $true }
    if (Test-Path -LiteralPath (Join-Path $root $t)) { return $true }
    if ($fromDir -and (Test-Path -LiteralPath (Join-Path $fromDir $t))) { return $true }
    foreach ($f in $files) { if ($f.EndsWith('/' + $t, [StringComparison]::OrdinalIgnoreCase)) { return $true } }
    return $false
}

function Test-Symbol([string]$word) {
    return [regex]::IsMatch($code, '(?<![A-Za-z0-9_])' + [regex]::Escape($word) + '(?![A-Za-z0-9_])')
}

$pathExt   = '\.(hpp|cpp|h|hlsl|md|ps1|scene|glb|gltf|json|html|png)$'
$topDirs   = '^(engine|sandbox|tests|docs|assets|benchmarks|shaders|\.agents|\.gemini)(/|$)'
$skipToken = '[<>*\\ ]|X\.Y\.Z|NNNN|^build/|^https?:|^\.[a-z0-9]+$'   # o ultimo: so uma extensao (.scene)
$scoped    = '^~?[A-Za-z_]\w*(::~?[A-Za-z_]\w*)+$'
$identLike = '^(agi_[a-z0-9_]+|k[A-Z]\w+|AGI_[A-Z0-9_]+|[a-z][a-z0-9]*[A-Z]\w*|[A-Z][a-z0-9]+[A-Z]\w*)$'
# Nomes entre crases que parecem simbolos e nao sao do codigo da engine.
$notCode   = @('baseColorTexture', 'baseColorFactor', 'pbrMetallicRoughness', 'PowerShell', 'agi_tests_dist_strip')

$skills = @(Get-ChildItem -LiteralPath $skillsDir -Directory | Sort-Object Name)
foreach ($skill in $skills) {
    $skillFile = Join-Path $skill.FullName 'SKILL.md'
    if (-not (Test-Path -LiteralPath $skillFile)) { $problems.Add("$($skill.Name): falta SKILL.md"); continue }
    $lines = [IO.File]::ReadAllLines($skillFile, $utf8)
    $close = [Array]::IndexOf($lines, '---', 1)
    if ($lines[0] -ne '---' -or $close -lt 2) { $problems.Add("$($skill.Name): frontmatter YAML ausente ou nao fechado"); continue }
    $meta = @{}
    foreach ($l in $lines[1..($close - 1)]) {
        if ($l -match '^([a-z_-]+):\s*(.*)$') { $meta[$Matches[1]] = $Matches[2].Trim().Trim('"') }
    }
    if ($meta['name'] -cne $skill.Name) { $problems.Add("$($skill.Name): name '$($meta['name'])' difere da pasta") }
    if ($skill.Name -cnotmatch '^[a-z0-9]+(-[a-z0-9]+)*$' -or $skill.Name.Length -gt 64) { $problems.Add("$($skill.Name): nome invalido") }
    $desc = [string]$meta['description']
    if ($desc.Length -lt 40) { $problems.Add("$($skill.Name): description ausente, curta ou em mais de uma linha") }
    if ($desc.Length -gt 1024) { $problems.Add("$($skill.Name): description com $($desc.Length) caracteres (maximo 1024)") }
    if ($lines.Length - $close -gt 500) { $problems.Add("$($skill.Name): SKILL.md com mais de 500 linhas") }
    Write-Output ("{0,-26} {1,4} linhas, descricao {2,4} caracteres" -f $skill.Name, $lines.Length, $desc.Length)
}

$docs = @(Get-ChildItem -LiteralPath (Join-Path $root '.agents') -Recurse -File -Filter *.md)
$checkedPaths = 0; $checkedSymbols = 0
foreach ($doc in $docs) {
    $rel  = $doc.FullName.Substring($root.Length + 1) -replace '\\', '/'
    $text = [IO.File]::ReadAllText($doc.FullName, $utf8)
    $text = [regex]::Replace($text, '(?s)```.*?```', '')   # blocos de exemplo nao sao referencias

    foreach ($m in [regex]::Matches($text, '\]\(([^)#\s]+)(#[^)]*)?\)')) {
        $target = $m.Groups[1].Value
        if ($target -match '^https?:') { continue }
        $checkedPaths++
        if (-not (Test-Path -LiteralPath (Join-Path $doc.DirectoryName $target))) { $problems.Add("${rel}: link quebrado ($target)") }
    }

    foreach ($m in [regex]::Matches($text, '`([^`\r\n]+)`')) {
        $token = $m.Groups[1].Value.Trim().TrimEnd('.', ',', ';', ':')
        if ($token -match $skipToken) { continue }
        $bare = $token -replace '\(\)$', ''

        if ($bare -match $topDirs -or $bare -match $pathExt -or $bare -eq 'CMakeLists.txt') {
            $checkedPaths++
            if (-not (Test-RepoPath $bare $doc.DirectoryName)) { $problems.Add("${rel}: caminho inexistente ($token)") }
        } elseif ($bare -match $scoped) {
            foreach ($part in ($bare -split '::')) {
                $checkedSymbols++
                if (-not (Test-Symbol $part.TrimStart('~'))) { $problems.Add("${rel}: simbolo nao encontrado ($part em $token)") }
            }
        } elseif ($bare -cmatch $identLike -and $notCode -notcontains $bare) {
            $checkedSymbols++
            if (-not (Test-Symbol $bare)) { $problems.Add("${rel}: simbolo nao encontrado ($token)") }
        }
    }
}

Write-Output "$($skills.Count) skills, $($docs.Count) documentos, $checkedPaths caminhos e $checkedSymbols simbolos conferidos"
if ($problems.Count -gt 0) {
    $problems | Sort-Object -Unique | ForEach-Object { Write-Output "FALHA  $_" }
    exit 1
}
Write-Output 'OK'
exit 0
