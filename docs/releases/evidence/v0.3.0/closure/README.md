# Evidências do fechamento da v0.3.0 (commit `9277781`)

Análise na seção 11 do [encerramento](../../../v0.3.0_CLOSURE_REPORT.md).
Benchmarks: [campanha de fechamento](../../../../../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/README.md).

| Arquivo | Conteúdo |
| --- | --- |
| [`validate.ps1`](validate.ps1) | Configure limpo, build e CTest nos quatro perfis, mais os dois gates D3D12 com o relatório completo do InfoQueue |
| `matrix-summary.txt` | Commit, `git status`, e por perfil: código de saída do build, contagem de warnings, CTest, gates D3D12 |
| `configure.txt`, `build-<perfil>.txt`, `test-<perfil>.txt` | Saída do CMake/MSBuild e do CTest |
| `gpu_validation_<perfil>.log` | `agi_gpu_validation_tests`: estado das camadas (`layer`, `infoQueue`, `gpuValidation`, adaptador) e, por cenário, erros, avisos e mensagens descartadas |
| `gpu_diagnostics_<perfil>.log` | `agi_gpu_failure_tests --require-diagnostics` |
| [`asan.ps1`](asan.ps1), `asan-summary.txt`, `asan-build-prof{OFF,ON}.txt`, `asan-test-prof{OFF,ON}.txt` | Release com `/fsanitize=address`, profiling OFF e ON |
| `profiler-stress.txt` | `agi_profiler_publication_tests` 50× em Release, Profiling e Debug |
| `mutants_m1_m2.txt` | Mutantes: espelho IA mantido após `Reset` da command list (M1) e termo fora da diagonal da TRS perturbado (M2). Saída dos testes e do Debug Layer; fontes restauradas em seguida |
| [`dense-iteration.md`](dense-iteration.md), [`dense-probe/`](dense-probe/dense_probe.cpp) | Investigação da iteração densa: séries, hipóteses testadas, laço gerado, efeito do stride. A sonda é um programa à parte, fora da suíte |
| [`find-by-name.md`](find-by-name.md) | Busca por nome em Distribution: A/B controlado e laço gerado |
| [`code-layout.md`](code-layout.md) | Efeito de alinhamento de código encontrado na primeira campanha: broadphase (corrigida) e laço de `lookup_missing` do harness (classificado), com desmontagem e endereços |
| [`image-equivalence.md`](image-equivalence.md) | Captura de 1.500 entidades: início da sessão × final |
| [`asm-notes.md`](asm-notes.md) | Trechos das listagens `/FAs` que sustentam a ADR 0006 |

A matriz, o ASan e o stress do profiler foram executados duas vezes: sobre
`0f20e6a` e, depois da correção da broadphase, sobre `9277781`. Os arquivos
aqui são os da segunda execução (commit na primeira linha de cada resumo). A
investigação de iteração densa, busca por nome, imagem e listagens usou
binários anteriores à correção da broadphase, que não toca esses caminhos.

Os logs foram normalizados para UTF-8. Caminhos absolutos da máquina de
medição aparecem neles como foram emitidos.
