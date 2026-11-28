# Equivalência de imagem v0.2.2 × v0.3.0 (D05 + D06)

Ferramenta: [RenderCaptureTool.cpp](RenderCaptureTool.cpp) (fora da suíte; compilada
temporariamente nas duas árvores — v0.2.2 no worktree `f349e3c`, v0.3.0 com
`AGI_V030=1`). Cena com o layout de `render.offscreen_frame_1500_entities`
(1.280×720, sombras ligadas), mas com **escala não uniforme** por entidade para
exercitar a matriz normal. Um frame, leitura RGBA8 do backbuffer, Release,
RX 7700 XT, mesma sessão.

| Comparação | Pixels diferentes | Δ máx. por canal |
| --- | ---: | ---: |
| v0.2.2 × v0.3.0 | 7 de 921.600 (0,0008%) | 1/255 |
| v0.3.0 × v0.3.0 (2ª execução) | 0 | 0 |

Contagens idênticas nas duas versões: 1.500 draws forward, 1.500 shadow,
120.000 triângulos forward. Tolerância definida: Δ ≤ 1/255 em ≤ 0,01% dos
pixels. A diferença é compatível com o arredondamento da matriz normal (a
versão v0.3 tem erro menor; ver [ab-trs.md](../ab-trs.md)); a causa pixel a
pixel não foi rastreada. Imagens binárias não foram versionadas.
