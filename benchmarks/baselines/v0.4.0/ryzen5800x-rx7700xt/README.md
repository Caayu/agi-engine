# AGI Engine `v0.4.0` — comparação consolidada (`ryzen5800x-rx7700xt`)

Comparação de fechamento da v0.4 (*Scalable Physics*). Não substitui as
baselines anteriores. Análise em [v0.4 — Scalable Physics](../../../../docs/V0_4_SCALABLE_PHYSICS.md),
seção F, e no [Performance Backlog](../../../../docs/PERFORMANCE_BACKLOG.md).

## Variantes (Release)

| Diretório | Binário | Commit | Papel |
| --- | --- | --- | --- |
| `before/` | `build/v040-before-bin` | `9277781` (código do fechamento v0.3.0) | Broadphase quadrática empacotada, raycast linear |
| `after/` | `build/v040-after-bin` | `d61094c` | v0.4: árvores AABB, consultas, `BroadphaseMode::Auto` |
| `control/` | o binário de `after/` outra vez | `d61094c` | **Controle negativo (A/A):** mesmo código, outros processos |

Hashes em `binaries.sha256`. Os workloads novos da v0.4 só existem em
`after/`/`control/` e trazem a própria referência no mesmo binário (laço
quadrático, raycast linear da v0.3, modo `BruteForce` no passo completo).

## Protocolo

- `run_campaign.ps1`: 5 rodadas, cada uma com `before`, `after`, `control`
  executando `agi_benchmarks --filter physics.` (warmup e amostras padrão de
  cada workload); ordem invertida nas rodadas pares (`run-order.txt`).
- Prioridade *High*, afinidade `0xFF00` (núcleos físicos 4–7), sem build,
  teste ou outro benchmark simultâneo; desktop em uso leve (carga de CPU ao
  fim de cada processo em `run-order.txt`). Sem contadores de hardware,
  frequência ou temperatura (sem privilégio de administrador).
- Hardware: AMD Ryzen 7 5800X, Radeon RX 7700 XT, Windows 11 (detalhes no
  bloco `environment` de cada JSON). MSVC, Release (`/O2`), sem LTO/PGO.
- `summarize.cjs` gera `summary.csv` (tudo), `comparison.csv` (workloads
  comuns a antes/depois, com o controle) e `reference.csv` (v0.4 contra a
  referência no mesmo binário). Estatística descritiva: mediana das medianas
  por processo, faixa das medianas por processo, P95/P99 sobre as amostras
  brutas agrupadas. Amostras brutas em `<variante>/*.json.gz`.
- Primeira execução (binário de `764f059`) descartada e refeita após corrigir
  as regressões que ela revelou em `physics.world_*` pequenos (ver seção F do
  documento da v0.4); os arquivos dela não foram mantidos. Nela o script não
  registrava o código de saída; corrigido (`$p.Handle`) para esta execução.

## Resultado (medianas, µs)

Ver `comparison.csv` e `reference.csv`. Destaques:

| Workload | Antes / referência | v0.4 | Razão |
| --- | ---: | ---: | ---: |
| `physics.broadphase_1024` (uniforme denso, v0.3) | 375,5 | 149,3 | 2,5× |
| `physics.broadphase_512` | 97,8 | 68,3 | 1,4× |
| `physics.broadphase_128` (`Auto` → laço quadrático) | 8,1 | 8,2 | 1,0× |
| `physics.broadphase_open_world_2048_v1` | 1.493 | 70,9 | 21× |
| `physics.broadphase_open_world_8192_v1` | 23.350 | 358,8 | 65× |
| `physics.broadphase_open_world_32768_v1` | 370.252 | 1.606 | 231× |
| `physics.broadphase_dense_cluster_4096_v1` (tudo se sobrepõe) | 5.991 | 2.944 | 2,0× |
| `physics.world_open_world_8192_v1` (passo completo) | 24.919 | 4.557 | 5,5× |
| `physics.world_open_world_32768_v1` | 1.129.195 | 37.664 | 30× |
| `physics.query_raycast_8192_x1000_v1` (1.000 raios) | 255.445 | 1.014 | 252× |
| `physics.query_overlap_sphere_8192_x1000_v1` | — | 1.620 | — |
| `physics.query_capsule_cast_8192_x1000_v1` | — | 1.405 | — |
| `physics.broadphase_stream_cells_8192_v1` (512 operações de proxy) | — | 150,7 (P95 1.785) | — |

Sem regressão de mediana > 5% em `physics.world_*` (`ccd_barrage_48` +0,7%,
`mixed_arena_160` +1,3%, `pyramid_stack_66` 0,0%) nem na narrowphase.
**Regressão registrada:** `physics.body_churn_*` +3,6% (128) a +31% (32.768)
na mediana; caudas do controle +8% a +49% em N ≥ 8.192 — custo do registro de
proxy por slot (backlog P9). Caudas altas isoladas de `after/` que o
`control/` não reproduz (ex.: `body_lookup_random_32768_v1`) são ruído de
processo. Decomposição por fase do passo completo (binário Profiling,
execução única do binário de `d61094c`, `profiling-world.log`): 8.192 corpos, árvores — broadphase
0,79 ms, narrowphase 0,71 ms, solver 2,87 ms; força bruta — 23,9 / 0,41 /
1,42 ms; 32.768 corpos, árvores — 6,9 / 5,5 / 20,8 ms; força bruta — 1.105 / 5,3 / 16,5 ms. O solver/narrowphase mais lentos no modo árvore são **hipótese de
cache** (o laço quadrático lê todos os corpos e os deixa quentes); não
medido com contadores. Os workloads `world_open_world_*` não são totalmente
estacionários: buffers pré-existentes (âncoras do NGS) ainda crescem durante
as amostras, igual nos dois modos.
