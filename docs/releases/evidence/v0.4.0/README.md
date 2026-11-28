# Evidências — v0.4 Scalable Physics

Código validado: `d61094c`. Sem relatório de encerramento formal; resumo no
[handoff](../../../handoffs/v0.4.0.md).

| Verificação | Resultado | Fonte |
| --- | --- | --- |
| Build Debug/Release/Profiling/Distribution (`build/v040`, VS 2022, x64) | 0 warnings nos quatro perfis | logs em `build/v040-<perfil>-build.log` (não versionados) |
| CTest por perfil | 11/11 em cada perfil, nenhum pulado | `build/v040-<perfil>-ctest.log` (não versionados) |
| Golden hashes v0.2.2 | Bit a bit iguais nos quatro perfis | `agi_golden_physics_tests` |
| AddressSanitizer (Release, profiling OFF, benchmarks OFF) | Build ok, CTest 10/10, 0 relatórios, 3 repetições dos testes de física sem falha | `asan-summary.txt`, `asan-test.txt`, `asan-build.txt`; script `asan.ps1` |
| Instrumentação ASan efetiva | `CMAKE_CXX_FLAGS=/fsanitize=address` no cache; executáveis importam `clang_rt.asan_dynamic` | verificado em `build/v040-asan` |
| Benchmarks | Campanha Release antes × depois × controle A/A | [`benchmarks/baselines/v0.4.0/`](../../../../benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md) |

O log de build do ASan usa verbosidade mínima do MSBuild e não mostra as
linhas de comando; por isso a confirmação da flag foi feita no cache e no
executável. ASan não prova ausência de races, leaks ou UB numérico; o
profiling ON sob ASan (coberto na v0.3) não foi repetido porque esta
milestone não mudou o profiler nem os hooks de alocação.
