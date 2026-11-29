# Fluxo de desenvolvimento: build, testes e contexto

Como compilar e validar no dia a dia sem desperdício. A política de quanto
validar por tipo de mudança está em
[`agi-testing`](../.agents/skills/agi-testing/SKILL.md#quanto-validar); os gates
de fechamento continuam em [Quality Gates](QUALITY_GATES.md). Medições e
motivos: [relatório de 2026-11-29](audits/2026-11-29-build-and-context-efficiency.md).

## Presets

Ninja + MSVC, uma configuração por diretório persistente `build/<preset>`
(`CMakePresets.json`). Precisam do ambiente MSVC x64: `tools/agi.ps1` entra
nele sozinho (Developer PowerShell também serve).

| Preset | Configuração | Para quê |
| --- | --- | --- |
| `dev` | Release, profiling ON | Dia a dia: compilar o alvo tocado e rodar os testes da área |
| `dev-debug` | Debug | Contrato, física, input (degrau de risco acima) |
| `dev-profiling` | Profiling | Matriz de fechamento |
| `dev-distribution` | Distribution | Matriz de fechamento |
| `asan` | Release + `/fsanitize=address /Zi`, profiling OFF, sem benchmarks | Memória, ownership, lifetime; mesma receita de `QUALITY_GATES.md` |
| `asan-profiling` | `asan` com profiler e hooks ON | Quando o profiler ou os hooks de alocação mudaram |
| `bench` | Profiling, diretório próprio | Benchmarks: o build diário nunca reescreve o binário medido |

Os presets antigos (`msvc-x64`, LTO, PGO e os build/test presets `debug`,
`release`, `profiling`, `distribution`) continuam iguais. LTO e PGO seguem
disponíveis só neles, fora do fluxo diário.

Build presets usam 12 jobs; test presets, 8 processos. Testes que abrem janela
ou device D3D12 têm o `RESOURCE_LOCK desktop` e nunca rodam juntos entre si.
Labels de CTest: `fast`, `physics`, `village`, `gpu`, `ui`.

**Um diretório por worktree.** `build/<preset>` fica dentro do worktree; dois
worktrees nunca compartilham diretório de build. Não crie `build/v0xy` por
milestone: o diretório do preset é reaproveitado e compila só o que mudou.
Para guardar binários "antes" de uma comparação, copie os executáveis (ou use
um worktree no commit base), não um diretório de build novo.

## Ciclo diário

```powershell
# 1. Compilar só o alvo afetado e rodar só o teste dele (o primeiro uso configura).
.\tools\agi.ps1 -Target agi_rpg_core_tests -Test '^agi_rpg_core_tests$'

# 2. Vários alvos e um grupo de testes.
.\tools\agi.ps1 -Target agi_village,agi_inventory_village_tests -Label village

# 3. Suíte inteira do preset (build de tudo + ctest paralelo).
.\tools\agi.ps1 -Test '*'

# 4. ASan incremental, só o que importa para a mudança.
.\tools\agi.ps1 -Preset asan -Target agi_inventory_tests -Test '^agi_inventory_tests$'
```

A saída é compacta: duração, código de saída, passos compilados, erros e
avisos distintos (máximo `-MaxLines`), resumo do CTest com os testes falhos e o
caminho do log completo em `build/<preset>/logs/`. Abra o log só quando o
resumo não bastar, e leia o trecho do erro, não o arquivo inteiro.

Sem o script (ambiente MSVC já ativo):

```powershell
cmake --preset dev
cmake --build --preset dev --target agi_village
ctest --preset dev -R agi_ui_tests
```

Alvos úteis: `agi_engine` (só a biblioteca), `agi_village`, `agi_playground`,
`agi_arcana_game` (o jogo do vilarejo sem janela), qualquer `agi_*_tests`.
Construir um teste compila só a engine e o que ele liga; não constrói os
outros executáveis nem os benchmarks.

## Fechamento e release

A matriz completa continua obrigatória onde `QUALITY_GATES.md` e `agi-delivery`
pedem: Debug, Release, Profiling e Distribution com a suíte inteira, ASan com
profiling OFF (e ON se o profiler mudou), gates de GPU. Com os presets:

```powershell
foreach ($p in 'dev', 'dev-debug', 'dev-profiling', 'dev-distribution', 'asan') {
    .\tools\agi.ps1 -Preset $p -Test '*'
    if ($LASTEXITCODE -ne 0) { throw "Falhou: $p" }
}
```

A receita multi-config do Visual Studio (`cmake --build build/audit --config X
--parallel 1 -- /nr:false`) continua válida e agora compila os arquivos de cada
projeto em paralelo (`/MP`). Não combine `/MP` com `--parallel N > 1` do MSBuild:
seriam até N × 16 compiladores.

## Contexto e tokens

Regras permanentes para agentes em `AGENTS.md` (seção *Eficiência de contexto*).
O script é a forma padrão de cumprir a principal delas: log completo em disco,
resumo no contexto.
