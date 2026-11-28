# Equivalência de imagem: início da sessão de fechamento × resultado final

Ferramenta: [`RenderCaptureTool.cpp`](../render-capture/RenderCaptureTool.cpp)
(a mesma da evidência v0.2.2 × v0.3.0), compilada duas vezes com as mesmas
flags (`/O2 /Ob2 /DNDEBUG /MD`, `AGI_V030=1`):

| Executável | Cabeçalhos | Biblioteca do engine |
| --- | --- | --- |
| `cap_s0.exe` | worktree temporário em `035e0f7` | `agi_engine.lib` Release compilada desse worktree |
| `cap_final.exe` | árvore de trabalho com as mudanças do fechamento | `agi_engine.lib` Release de `build/v030-close` |

Cena: layout de `render.offscreen_frame_1500_entities` (1.280 × 720, sombras
ligadas, 1 esfera a cada 5 entidades, duas texturas alternadas) com **escala não
uniforme** por entidade. Um frame, leitura RGBA8 do backbuffer, RX 7700 XT,
mesma sessão. O worktree temporário foi removido depois.

| Comparação | Pixels diferentes | Δ máx. por canal |
| --- | ---: | ---: |
| início × início (2ª execução) | 0 de 921.600 | 0 |
| final × final (2ª execução) | 0 de 921.600 | 0 |
| **início × final** | **0 de 921.600** | **0** |

Contagens idênticas nas quatro execuções: 1.500 draws forward, 1.500 de sombra,
120.000 triângulos. A imagem não é vazia (416 cores distintas numa amostragem
de 1 a cada 1.024 pixels).

O resultado é o esperado: a TRS em SSE2 produz os mesmos bits que a escalar
(teste `testTrsSimdBitIdenticalToScalar`), os bytes de `PerObjectCB` gravados na
arena são os mesmos, e o filtro de estado só deixa de reenviar bindings que já
estavam em vigor. Complementa o teste da suíte que compara a mesma cena em duas
ordens de desenho (`testRendererSkipsRedundantBindings`). Imagens binárias não
foram versionadas.
