# Evidências da v0.2.2

Logs originais, sem edição. Ambiente: Windows 10.0.26300, MSBuild 17.14.40,
MSVC 19.44.35228 (toolset 14.44.35207), SDK 10.0.26100.0, CMake 4.3.4,
Ryzen 7 5800X + Radeon RX 7700 XT. Comandos em [AGENTS.md](../../../../AGENTS.md)
e no [encerramento](../../v0.2.2_CLOSURE_REPORT.md).

| Arquivo | Origem |
| --- | --- |
| `build-<perfil>.txt`, `test-<perfil>.txt`, `matrix-summary.txt` | Configure **limpo** em `build/v022-final`, commit `e7704a8`; build serial `--parallel 1 -- /nr:false`, CTest `--timeout 90` |
| `asan-build-prof{OFF,ON}.txt`, `asan-test-prof{OFF,ON}.txt`, `asan-summary.txt` | Release com `/fsanitize=address /Zi /EHsc`, link `/INCREMENTAL:NO /DEBUG`, commit `e7704a8`. OFF = receita dos Quality Gates (hooks/profiler desligados); ON = profiler e hooks de alocação ativos sob ASan |
| `asan-stress.txt` | `agi_profiler_publication_tests` 50× na variante ASan ON |
| `profiler-stress.txt` | `agi_profiler_publication_tests` 200× em Release, Profiling e Debug (`build/v022`, código de `5fca9ea`; profiler inalterado desde então) |
| `asm-mathworkloads-Release.txt` | Listagem `/FAs` dos kernels `math.*_v2` (BENCH-01); `MathWorkloads.cpp` inalterado desde `8f35faa` |
| `gpu-diagnostics.txt` | `agi_gpu_failure_tests --require-diagnostics` (Debug, `e7704a8`) → 77, Debug Layer indisponível |
| `ab-render-submission/` | A/B intercalado que identificou e confirmou a correção da regressão de submissão |
| `summary-at-5fca9ea-pre-fix.csv`, `comparison-audit-at-5fca9ea-pre-fix.csv` | Resumo das 30 execuções feitas antes de `44b532a` (código com regressão). JSON/CSV brutos dessa execução não foram versionados |
| `codex-build-hardening/` | Logs do Codex em `build/hardening` no commit `8f35faa` (preservados; diretório reconfigurado, não limpo) |

A primeira tentativa de configure limpo (antes de `30dd20c`) falhou em Profiling
e Distribution com MSB8013; o log foi sobrescrito pela execução seguinte. A
causa está no commit `30dd20c` e no relatório de encerramento.
