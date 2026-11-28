# AGI Engine `v0.2.2` — execuções de referência (`ryzen5800x-rx7700xt`)

Medições do commit `e7704a8` (branch `codex/v0.2.2-hardening`), binários de um
configure **limpo** em `build/v022-final`. Não substituem nem reclassificam as
baselines [v0.2.0](../../v0.2.0/ryzen5800x-rx7700xt/README.md) e
[v0.2.1](../../v0.2.1/ryzen5800x-rx7700xt/README.md). Análise e limites no
[encerramento v0.2.2](../../../../docs/releases/v0.2.2_CLOSURE_REPORT.md).

## Artefatos

| Arquivo | Conteúdo |
| --- | --- |
| `<perfil>_r<N>.json/.csv` | Suíte completa, parâmetros padrão do harness (seed `2786984448`, warmup e amostras padrão por workload), N = 1…5 |
| `tail_<perfil>_r<N>.json/.csv` | Protocolo de cauda: `--filter render. --samples 1000` (warmup padrão), N = 1…5 |
| `run-order.txt` | Ordem e horário de cada processo: R/P/D nas rodadas ímpares, D/P/R nas pares; suíte e cauda por perfil |
| `binaries.sha256` | Hash dos três `agi_benchmarks.exe` medidos |
| `summary.csv` | Mediana das cinco medianas, mín./máx. das medianas, P95/P99, CV, alocações e contagem GPU por workload/perfil/protocolo |
| `comparison_audit.csv` | Mesmos IDs da [auditoria](../../../audits/2026-11-27/README.md) (mediana das medianas) |
| `summarize.cjs` | Gera os dois CSV acima: `node benchmarks/baselines/v0.2.2/ryzen5800x-rx7700xt/summarize.cjs` |
| `SHA256SUMS.txt` | SHA-256 de JSON/CSV/script deste diretório (exceto README e metadados), calculado sobre a cópia de trabalho com CRLF (`core.autocrlf=true`), como nas baselines anteriores |

JSON `schemaVersion: 2` contém **amostras individuais** CPU (`cpuSamples`) e
GPU por pass (`gpuSamples`, com o ID da submissão), contagens esperadas/
coletadas/ausentes e `observabilityChecksum`. Todos os 30 processos terminaram
com código 0: o harness retorna falha se qualquer workload não for `ok`,
incluindo amostra GPU ausente ou descartada. Nenhum outlier foi removido.

## Ambiente

Ryzen 7 5800X (8C/16T, 32.692 MB), Radeon RX 7700 XT (12.080 MB, WARP=false),
Windows 10.0.26300, MSVC 19.44.35228, SDK 10.0.26100.0, CMake 4.3.4, LTO/PGO OFF,
offscreen 1280×720, VSync OFF, `gpuValidation: false`, Debug Layer desligada.
QPC 10 MHz, timestamp GPU 100 MHz. Clocks, temperaturas, potência e versão do
driver **não** foram coletados. Desktop interativo ativo (navegador, IDE e
software de iluminação RGB com uso de CPU acumulado alto); sem builds/testes
simultâneos durante as execuções. Horário: 2026-11-28T01:23–01:24Z.

## Identidade e comparabilidade dos workloads

- `math.*_1k_v2` substituem `math.*_1k`: saídas completas gravadas por TU opaca e
  hasheadas fora do intervalo cronometrado. **Não comparar** com os IDs antigos.
- `profiler.scopes_1k_{1,2,4,8}w_{on,off}_v1` são novos. Em Distribution os
  scopes são removidos na compilação, então `on` ≡ `off` por construção.
- Demais IDs mantêm carga, seed, warmup e amostras. O harness agora abre/fecha
  um epoch do profiler por amostra **fora** do intervalo cronometrado.
- GPU (`render.offscreen_*`): fila completa por ID; 500/400 (padrão) e
  5000/5000 (cauda) amostras esperadas = coletadas, 0 ausentes, por perfil com
  timestamps ativos (Release, Profiling). Médias GPU da v0.2.1 vinham só do
  último frame concluído e não são a mesma estatística.

## Limitação principal: caudas desta sessão

As amostras lentas aparecem em blocos consecutivos em todos os perfis,
inclusive Distribution. Um controle com o código pré-Codex (`b36e2a9`), medido
logo antes na mesma máquina, mostrou a mesma inflação de P95/P99
([A/B](../../../../docs/releases/evidence/v0.2.2/ab-render-submission/README.md)).
P95/P99 desta sessão refletem interferência do ambiente e **não** servem para
aprovar gate de cauda nem para comparar versões. Medianas foram estáveis entre
as rodadas, exceto rodadas isoladas (ex.: Release r3 em `render.*`).
