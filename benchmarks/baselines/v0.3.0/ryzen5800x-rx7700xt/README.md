# AGI Engine `v0.3.0` — execuções de referência (`ryzen5800x-rx7700xt`)

Não substituem nem reclassificam as baselines [v0.2.0](../../v0.2.0/ryzen5800x-rx7700xt/README.md),
[v0.2.1](../../v0.2.1/ryzen5800x-rx7700xt/README.md) e
[v0.2.2](../../v0.2.2/ryzen5800x-rx7700xt/README.md). Análise no
[encerramento v0.3.0](../../../../docs/releases/v0.3.0_CLOSURE_REPORT.md).

## Conteúdo

| Diretório / arquivo | Binário | Protocolo |
| --- | --- | --- |
| `before/` | `f349e3c` (implementação v0.2.2 + workloads v0.3), `build/v030-before` | 5 rodadas × Release/Profiling/Distribution, suíte padrão (`<perfil>_r<N>`) + cauda `--filter render. --samples 1000` (`tail_<perfil>_r<N>`). Ordem R/P/D nas rodadas ímpares, D/P/R nas pares |
| `after/` | `e7fbff1` (v0.3.0), configure limpo `build/v030-final` | Idêntico ao `before/` |
| `superseded-4951999/` | `4951999` | Primeira medição "after" e A/B, preservadas: revelaram `broadphase_128` +8% e `ccd_barrage_48` +5%, corrigidos em `e7fbff1` ([investigação](../../../../docs/releases/evidence/v0.3.0/ab-small-regressions.md)). Não usar como resultado final. Só os `summary.csv`, comparações e `run-order` foram mantidos (amostras brutas por processo removidas para não duplicar ~22 MB) |
| `ab-before/`, `ab-after/` | os mesmos dois binários Release | A/B intercalado: 5 rodadas, ordem before→after nas ímpares e after→before nas pares, suíte padrão |
| `*/run-order.txt`, `ab-run-order.txt` | — | Horário e código de saída de cada processo |
| `*/summary.csv` | — | Mediana das 5 medianas, mín./máx. das medianas, dispersão, P95/P99 sobre as amostras brutas agregadas, CV máximo, alocações, `storageBytes`, upload |
| `before_after.csv`, `ab_comparison.csv` | — | Mesmos IDs, delta percentual e razão |
| `summarize.cjs` | — | Gera os CSV acima: `node benchmarks/baselines/v0.3.0/ryzen5800x-rx7700xt/summarize.cjs` |
| `binaries.sha256`, `SHA256SUMS.txt` | — | Hash dos executáveis medidos e de JSON/CSV/script (forma CRLF) |

JSON `schemaVersion: 3`: acrescenta `storageBytes` (capacidade dos arrays do
contêiner) e, no "after", `uploadAllocationsPerFrame`/`transformBuildsPerFrame`.
Amostras CPU individuais em `cpuSamples`; GPU por passe em `gpuSamples`.

## Ambiente

Ryzen 7 5800X (8C/16T, 32 MB L3), 32 GB RAM, Radeon RX 7700 XT 12 GB,
Windows 10.0.26300, MSVC 19.44.35228 (BuildTools 14.44.35207), CMake 4.3.4,
`/O2 /Ob2` (Release/Distribution: `/DNDEBUG`; Profiling: `/Zi /Oy-`),
LTO/PGO OFF, `/fp:precise` (padrão), offscreen 1280×720, VSync OFF, Debug
Layer desligada (indisponível). Seed `2786984448`. Clocks, temperatura e driver
**não** coletados. Desktop interativo ativo (SignalRGB, Chrome, VS Code), sem
builds/testes simultâneos durante as execuções.

## Identidade e comparabilidade

- Todos os IDs existentes mantêm carga, seed, warmup e amostras. As chamadas de
  identidade passam por adaptadores `storage_api` que mudaram junto com a API;
  `scene.physics_sync_1024` usa `syncToSceneFull` para manter "copiar 1.024 poses".
- `scene.lookup_missing_*`: na v0.2.2 são IDs nunca emitidos (sem API de
  destruição); na v0.3.0 alternam gerações obsoletas (slot reutilizado) e índices
  fora do limite. A semântica é "consulta a entidade inexistente" nos dois casos.
- Novos sem contraparte "before": `scene.destroy_*`, `scene.churn_*` e toda a
  escala `524288` (a busca linear levaria ~1 s por amostra).
- Escalas grandes têm poucas amostras (10–20 por rodada); P95/P99 dessas linhas
  são de baixa confiança.
- `render.*`: o "after" calcula a matriz em `RenderPrep`, não dentro do passe de
  sombra; `cpuShadowRecordMeanUs` não é comparável entre versões.
