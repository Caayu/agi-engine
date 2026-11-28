# D3D12 Debug Layer, InfoQueue e GPU-Based Validation — v0.3.0

Data: 2026-11-28. Máquina: RX 7700 XT (não WARP), Windows 10.0.26100.9818.
*Graphics Tools* instalado pelo usuário: `C:\Windows\System32\d3d12SDKLayers.dll`
10.0.26100.9818, mesma build de `D3D12Core.dll`.

## Execuções

| Teste | Perfis | Resultado |
| --- | --- | --- |
| `agi_gpu_diagnostics` (`agi_gpu_failure_tests --require-diagnostics`) | Debug/Release/Profiling/Distribution | `layer=1 infoQueue=1 gpuValidation=1`; 12 injeções de falha + falhas de upload + teardown + reinit + fila de perfis GPU; `errors == 0` após cada shutdown; **aprovado** |
| `agi_gpu_validation` (novo, [GpuValidationTests.cpp](../../../../../tests/GpuValidationTests.cpp)) | 4 perfis | 8 cenários, `errors=0 discarded=0` em todos (logs `gpu_validation_<perfil>.log`); **aprovado** |
| CTest completo com os layers disponíveis | 4 perfis | 10/10, nenhum pulado ([ctest_summary.txt](ctest_summary.txt)) |

Cenários do `agi_gpu_validation` (debug layer + GPU-based validation +
timestamps GPU ligados): (1) 300 entidades, sombra + forward com `PerObjectCB`
compartilhado, 12 frames ciclando os slots em voo, readback; (2) arena de upload
de 2 KiB crescendo em páginas encadeadas e reutilizando-as; (3) arena limitada a
1 KiB com draws descartados (nenhum CBV inválido ligado); (4) destruição de
entidades e liberação de mesh/textura durante a gravação, seguida de mais frames;
(5) resize entre frames e readback; (6) shutdown/reinit do renderer e reinit do
device. O contador `discarded` (mensagens perdidas pelo limite da InfoQueue)
é exigido 0 para que nenhum erro fique escondido.

Áreas cobertas: lifetime (liberação diferida por fence, destruição durante
gravação, reinit), resource states (transições da shadow map e do backbuffer,
readback), descriptors (tabelas SRV de albedo/sombra, fallback branco),
upload buffers (CBV raiz por objeto em páginas da arena, crescimento e limite),
fences (ciclo de 2 frames em voo, `waitIdle`, drenagem de teardown).

## Mensagens

Única mensagem não-INFO observada: `WARNING #820` —
`ClearRenderTargetView` sem valor de clear otimizado na criação do recurso
(dica de performance; a cor de clear varia por frame). Nenhum ERROR/CORRUPTION.

## O gate detecta falhas reais (mutação)

Remover temporariamente a barreira `DEPTH_WRITE → PIXEL_SHADER_RESOURCE` em
`ShadowMap::endPass` fez o mesmo teste falhar com 321 erros
(`ERROR #1358: GPU-BASED VALIDATION: Draw, Incompatible texture barrier layout`)
— [mutant_no_shadow_barrier.txt](mutant_no_shadow_barrier.txt). Fonte restaurada,
recompilada e reexecutada com 0 erros.

## Separação de performance

Os benchmarks não ligam debug layer nem GBV (`gpuValidation: false` no JSON).
Nenhuma medição de desempenho foi feita com validação. A mudança desta etapa
(`diagnostics()` com `warnings`/`discarded` e `diagnosticMessages()`) não é
chamada por nenhum caminho medido; os binários medidos continuam sendo os de `e7fbff1`.

## Limites

GBV valida o que foi executado: os 8 cenários e os testes de falha. Não prova
ausência de erros em caminhos não exercitados (ex.: janela com swap chain real,
DRED, device removal real). PIX/RGP não foram usados.
