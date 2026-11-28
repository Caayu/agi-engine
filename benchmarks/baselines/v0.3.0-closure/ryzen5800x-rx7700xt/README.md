# AGI Engine `v0.3.0` — campanha de fechamento (`ryzen5800x-rx7700xt`)

Não substitui nem reclassifica as baselines anteriores, inclusive
[v0.3.0](../../v0.3.0/ryzen5800x-rx7700xt/README.md) (medida em `e7fbff1`, antes
do fechamento). Análise no
[encerramento v0.3.0](../../../../docs/releases/v0.3.0_CLOSURE_REPORT.md), seção 11.

## Variantes

| Diretório | Binário | Commit | Papel |
| --- | --- | --- | --- |
| `v022/` | `build/v030-before-bin` | `f349e3c` | Implementação v0.2.2 com os workloads da v0.3 (os mesmos executáveis do `before/` da baseline v0.3.0) |
| `s0/` | `build/v030-close-bin/s0` | `035e0f7` | v0.3.0 no início da sessão de fechamento |
| `control/` | os executáveis de `s0/` outra vez | `035e0f7` | **Controle negativo (A/A):** mesmo código, outro processo. Mede quanto duas amostras do mesmo binário diferem neste ambiente |
| `final/` | `build/v030-closure-bin` (configure limpo `build/v030-closure`) | `9277781` | v0.3.0 após o fechamento |

Hashes dos executáveis em `binaries.sha256`.

**Primeira execução, substituída.** A campanha foi executada antes sobre
`0f20e6a` e revelou `physics.broadphase_*` 6% a 14% mais lento por
alinhamento de código (instruções idênticas, função deslocada 32 bytes), além
do mesmo efeito no laço de `scene.lookup_missing_*` do harness
([investigação](../../../../docs/releases/evidence/v0.3.0/closure/code-layout.md)).
A broadphase foi corrigida em `f3aa9d7` e a campanha inteira foi repetida
com o binário de `9277781`. Os resumos da primeira execução ficam em
`superseded-0f20e6a/` (`summary.csv`, `comparison.csv`,
`control_noise.csv`, `run-order.txt`, `binaries.sha256`); as
amostras brutas dela não foram mantidas. Não usar como resultado final.

## Protocolos

Nome do arquivo: `<protocolo>_<perfil>_r<rodada>.json.gz`. **A campanha foi
planejada com 7 rodadas e interrompida por instrução do responsável durante a
5ª: há 4 rodadas completas (248 processos, 0 falhas); os 2 arquivos da rodada
parcial foram descartados** (registro em `run-order.txt`). Quatro processos por
variante ficam abaixo das 5 repetições dos Quality Gates; a primeira execução
(7 rodadas, `superseded-0f20e6a/`) cobre o critério para o código que não mudou
entre os dois commits.

| Arquivo | Linha de comando | Variantes × perfis | Processos por variante |
| --- | --- | --- | ---: |
| `suite_*` | sem argumentos (warmup e amostras de cada workload) | Release: todas; Profiling: `s0`, `final`; Distribution: `v022`, `s0`, `final` | 4 |
| `tailrender_*` | `--filter render. --samples 1000` | `s0`, `control`, `final` × 3 perfis | 4 |
| `tailcpu-<grupo>_*` | `--filter <grupo> --samples 1000`, grupos `math.`, `physics.narrowphase`, `physics.world`, `scene.find_entity`, `scene.physics_sync_1024` | `s0`, `control`, `final` × Release, Distribution (`v022`: só `scene.find_entity`) | 4 |
| `dense32768_*` | `--filter scene.iterate_dense_32768 --warmup 128 --samples 1000` | `v022`, `s0`, `final` × Release, Distribution | 4 |
| `dense131072_*` | `--filter scene.iterate_dense_131072 --warmup 32 --samples 200` | idem | 4 |

- **Ordem contrabalanceada:** rodadas ímpares `v022 → s0 → control → final` e
  perfis R → P → D; rodadas pares invertem as duas ordens. Dentro de cada
  rodada, cada variante executa todos os seus protocolos antes da próxima.
- **Controle do ambiente** (o que é possível sem privilégio de administrador):
  classe de prioridade *High*, afinidade `0xFF00` (núcleos físicos 4–7, as duas
  threads SMT), plano de energia "Alto desempenho", sem build ou teste
  simultâneo, Debug Layer e GPU-based validation desligados. O desktop
  continuou em uso interativo (lista de processos e carga total de CPU por
  rodada em `run-order.txt`). **Não coletados:** frequência por núcleo,
  temperatura, potência, interrupções/preempções (ETW/WPR e uProf exigem
  administrador; nenhum sensor configurado).
- Os protocolos `dense*` aplicam o protocolo estacionário aos IDs `_v1`, que
  existem nas três versões; os IDs `_v2` (mesmo laço, warmup e amostras
  embutidos) só existem em `final/`.
- Os workloads novos (`scene.iterate_dense_*_v2`,
  `math.transform_world_and_normal_combined_1k_v1`) não têm contraparte em
  `v022/` nem em `s0/`.

## Arquivos

| Arquivo | Conteúdo |
| --- | --- |
| `*/…json.gz` | Saída bruta do harness por processo (gzip sem perda, `schemaVersion` 3 em `v022`/`s0`/`control`, 4 em `final`), com todas as amostras (`cpuSamples`, `gpuSamples`) |
| `run-order.txt` | Início, fim e código de saída de cada processo; carga de CPU por rodada |
| `summary.csv` | Por variante/protocolo/perfil/workload: mediana das medianas, faixa e dispersão das medianas por processo, P95/P99 sobre as amostras agregadas, mediana dos P95 e dos P99 por processo (≥ 200 amostras), IQR, CV máximo, alocações, memória do contêiner, upload, draws, bindings, GPU |
| `comparison.csv` | `final` contra `s0`, `control` e `v022`: acelerações, deltas de mediana e de cauda, e flags de triagem |
| `control_noise.csv` | `control` contra `s0`: diferença entre duas amostras do mesmo binário |
| `run_campaign.ps1`, `summarize.cjs` | Execução e sumário reproduzíveis (`node …/summarize.cjs`; `--pack` comprime os JSON) |
| `SHA256SUMS.txt` | Hash dos dados (`.json.gz`, CSV em CRLF, `run-order.txt`, `binaries.sha256`); scripts e este README não entram |

Flags de `comparison.csv` (limiares de triagem dos
[Quality Gates](../../../../docs/QUALITY_GATES.md), lidos contra o controle):
`MEDIAN>5%`, `MEDIAN>CONTROL` (também > 5% acima do controle), `SEPARATED`
(toda mediana por processo de `final` acima de toda mediana de `s0`),
`TAIL>10%` (P95 ou P99 agregado > 10% acima de `s0`), `TAIL>CONTROL` (também
> 10% acima do controle), `RUNTAIL>10%` (protocolos de 1.000 amostras: mediana
dos P95 ou P99 **por processo** > 10% acima de `s0` e do controle; não se
deixa levar por um único processo perturbado). Uma flag é pedido de
investigação, não veredito. O controle A/A não enxerga efeitos de alinhamento
de código (é o mesmo binário): diferença de mediana estável exige comparar a
desmontagem.

## Ambiente

Ryzen 7 5800X (8C/16T, L2 512 KiB por núcleo, L3 32 MiB), 32 GB RAM, Radeon
RX 7700 XT 12 GB, Windows 10.0.26300, MSVC 19.44.35228 (BuildTools
14.44.35207), `/O2 /Ob2` (Release/Distribution: `/DNDEBUG`; Profiling:
`/Zi /Oy-`), `/fp:precise`, sem `/arch`, LTO/PGO OFF, offscreen 1280×720, VSync
OFF. Seed `2786984448`.
