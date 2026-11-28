# Execuções da auditoria — 2026-11-27

Evidência de diagnóstico, **não nova baseline oficial de release**. Versão
declarada 0.2.1, parent `1904cc4`, working tree com correções locais descritas na
[auditoria](../../../docs/audits/2026-11-27-engineering-audit.md). Sem commit criado.
`source-manifest.json` registra hashes dos inputs de build; `SHA256SUMS.txt`
registra os relatórios JSON/CSV. Preservar estes artefatos em revisões futuras.

`release_before.json/csv`: execução anterior às correções. `release_r1`…`r5`,
`profiling_r1`…`r5` e `distribution_r1`…`r5`: cinco suítes completas por perfil
após correções. Cada suíte tem 21 workloads e status `ok` em todos os casos.
JSON/CSV são exportações originais do harness com **estatísticas agregadas**,
não arrays de amostras individuais. Todos os outliers foram mantidos.

Comando por execução (PowerShell):

```powershell
.\build\audit\benchmarks\Profiling\agi_benchmarks.exe `
  --json benchmarks/audits/2026-11-27/profiling_r1.json `
  --csv benchmarks/audits/2026-11-27/profiling_r1.csv
```

Ordem: rodadas ímpares Release/Profiling/Distribution, pares
Distribution/Profiling/Release. Seed, warmup e amostras padrão do harness
preservados; nenhuma alteração em `benchmarks/src/main.cpp`. Sem build/teste
concorrente; edição documental e SO/desktop continuaram ativos. Isso compara
perfis atuais, **não** constitui AB/BA de duas versões recompiladas.

Hardware: Ryzen 7 5800X (8C/16T), 32692 MB RAM, Radeon RX 7700 XT
(12080 MB dedicados, WARP=false). Windows 10.0.26300, MSVC 194435228,
SDK 10.0.26100.0. LTO/PGO OFF, offscreen 1280×720. QPC 10 MHz, GPU timestamps
100 MHz. Driver, clocks de execução, temperaturas e potência não foram capturados.

O manifest lista também hashes dos três binários. `summary.csv` resume mediana
das cinco medianas e intervalo observado por workload/perfil; não é intervalo
de confiança. Não retirar causalidade ou FPS de jogo desses dados. Em especial,
DCE parcial, evolução dos contatos e seleção incompleta de frames GPU ainda
limitam conclusões; consulte a [metodologia](../../../docs/BENCHMARK_METHODOLOGY.md).
