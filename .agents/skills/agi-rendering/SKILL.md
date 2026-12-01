---
name: agi-rendering
description: "Renderer Direct3D 12 da AGI Engine: Renderer (passes ShadowDepth e LitForward), GraphicsDevice, shaders HLSL e a cópia embutida BuiltinShaders.hpp, sombra direcional, frustum culling, arena de upload por frame, descriptor heaps, fences e lifetime de recursos GPU, Mesh, Texture2D, ShadowMap, RenderStats e diagnósticos (Debug Layer, validação GPU, injeção de falhas). Use ao alterar ou depurar engine/src/renderer ou shaders/, ao investigar sombra piscando ou descolada, draws descartados, device removed, erro da Debug Layer ou custo de submissão. Importação de modelos e texturas glTF fica em agi-assets."
---

# AGI — renderização (D3D12)

Caminhos relativos à raiz do repositório. O contrato de estados, fences e
lifetime do backend está em `docs/GPU_LIFETIME.md`: leia-o antes de tocar em
`GraphicsDevice` ou em qualquer recurso GPU. Aqui fica o que orienta a mudança.

## Escopo

`engine/include/agi/renderer/`, `engine/src/renderer/`, `shaders/`. O que existe
hoje é um forward de dois passes com uma luz direcional sombreada, uma luz
pontual, ambiente hemisférico, neblina linear e, no próprio `LitForward`, tone
mapping ACES com correção de gama por `pow` 2,2. Desde o Northern Valley
(`docs/V0_7_1_NORTHERN_VALLEY.md`): `Material::Shading` (Lit, Unlit, Sky, Splat em atlas
2×2 com borda de wrap, Foliage com normais autorais nos dois lados), vento por vértice
(alfa da cor × 20 m; o mesmo nos dois shaders), névoa de altura com dispersão para o sol,
até `kMaxExtraPointLights` = 8 luzes extras (as mais próximas da câmera, sem sombra) e até 4
zonas de ambiente (`EnvironmentSettings::AmbientZone`). `PerFrameCB` ocupa 3 slots de 256 B,
`PerObjectCBData` 176 B. **Não existem:** cascatas de
sombra, instancing, ordenação de draws, render graph, bindless, PBR completo.
Texto e 2D não são do `Renderer`: desde a v0.6.3.1 há um passe próprio,
`GpuPassId::UiPass`, de `ui::Renderer` (`engine/src/renderer/UiRenderer.cpp`),
submetido depois de `renderScene` e antes de `endFrame`; ele é da skill
`agi-ui`. Não os descreva como disponíveis e não os introduza sem
requisito (`AGENTS.md`). Isso é o estado do código hoje, não uma decisão contra
o que o roadmap e as ADRs aprovaram.

## O frame, na ordem real

`Renderer::renderScene(device, scene, shadowFocusPoint)` em
`engine/src/renderer/Renderer.cpp`, com o frame já aberto por `beginFrame`:

1. `PerFrameCB` (câmera, luzes, neblina, matriz da luz) na arena de upload do frame.
2. Por entidade visível com malha: teste de frustum (se ligado) contra câmera e
   luz, e um `PerObjectCB` de 160 B construído **uma vez** e compartilhado pelos
   dois passes (ADR 0005). Falha de alocação conta em `RenderStats::droppedDraws`.
3. Passe de sombra: depth-only, mapa de 2048², só entidades com `castsShadow`.
4. Passe forward: `LitForward`, PCF 3×3; geometria e albedo só são reenviados
   quando mudam (ADR 0006).

`kFrameCount = 2` frames em voo; a arena de cada slot só é reciclada depois da
fence daquele slot.

## Invariantes

- **Dois shaders, mesmo código.** `shaders/*.hlsl` (carregado quando há
  `shaderDirectory`) e as strings de `engine/src/renderer/BuiltinShaders.hpp`
  (fallback embutido) precisam ter o mesmo código; hoje só comentários diferem.
  O mesmo vale para `shaders/Ui.hlsl` e `kUiShader` em
  `engine/src/renderer/UiShader.hpp` (o passe de UI só usa a cópia embutida).
  Nenhum teste confere isso: rode `scripts/check-shader-parity.ps1` desta skill
  depois de editar qualquer um dos dois.
- **Layout de constantes:** `PerObjectCBData` tem `static_assert` de 160 B;
  mudar o `cbuffer` exige mudar a struct, os dois shaders e a cópia embutida juntos.
  Matrizes são `row_major` e multiplicadas como `mul(M, v)`.
- **Recurso GPU só morre depois da fence.** Destruição entra em fila diferida;
  `GetCompletedValue() == UINT64_MAX` é device removal, nunca "fence concluída".
- **Falha fechada:** `beginFrame`, `endFrame`, `waitIdle`, `resize`, upload e
  readback devolvem falha e o estado vai para `Failed`. Não engula `HRESULT` nem
  converta falha de upload em sucesso.
- **Guarda de geração no hot path:** compare o ID de geração do device, não
  `weak_ptr::lock()` por draw (custou +78% na submissão de 2.000 entidades).
- **Limites fixos:** 1024 SRVs (256 até a v0.6.7D), 8 RTVs, 8 DSVs (`D3D12Internal.hpp`).
  **Recorte alfa** (First Playable): `Material::alphaCutout` troca para PSOs de dupla
  face com `clip()` no forward (`PSMainCutout`) e na sombra (`PSCutout`); o laço só
  troca de PSO quando o material muda. Estourar um limite é falha explícita, não corrupção.
- Wrappers (`Mesh`, `Texture2D`, `ShadowMap`, `Renderer`) não sobrevivem a um
  reinício do device: recrie-os.

## Sombras: o que foi aprendido na v0.5.3

Detalhe e números em [references/shadows.md](references/shadows.md).

- A projeção da luz anda em **texels inteiros**
  (`computeDirectionalShadowViewProj`); seguir o foco exatamente faz as bordas
  rastejarem a cada passo do jogador.
- Bias em **unidades de mundo**, derivado do texel: constante em unidades da
  luz valia 8 cm numa cena e 25 cm em outra e descolava a sombra da base.
- A sombra esmaece no último décimo do mapa em vez de cortar numa linha.
- Limite atual: um mapa só, 2048² sobre o `shadowOrthoSize` da cena (72 m no
  vilarejo, texel de 3,5 cm). Serrilhado de perto e nada além de ≈ 36 m é
  esperado, não defeito.

## Erros conhecidos

- Editar `LitForward.hlsl` e esquecer `BuiltinShaders.hpp` (ou o contrário):
  o executável com janela e o teste headless passam a desenhar coisas diferentes.
- Ajustar bias "no olho" numa cena: quebra a outra. Pense em texels e metros.
- Concluir "a sombra é fixa na origem": não é; `renderScene` recebe
  `shadowFocusPoint`, cujo padrão é zero. Quem chama precisa passar o foco.
- Comparar performance com Debug Layer ou validação GPU ligadas.
- Tratar `agi_gpu_validation`/`agi_gpu_diagnostics` pulados (código 77) como
  aprovação: pulado é gate aberto.
- Culling vem **desligado** por padrão (`setFrustumCullingEnabled`); contagem de
  draws só é comparável com a mesma configuração.

## Performance

- Uma construção de constantes e um upload por objeto por frame; nenhum bind
  redundante. `RenderStats` (`transformBuilds`, `objectConstantUploads`,
  `geometryBinds`, `textureBinds`, `culledDraws`) é o que prova isso.
- Sem alocação de heap por frame em regime estacionário.
- Referência do vilarejo: 77 a 101 draws andando, ≈ 550 com a visão de
  colisores (smoke da v0.5.3, culling ligado, naquele cenário; muda com o conteúdo). Malhas de um cenário sobem juntas (`Mesh::uploadBatch`: um buffer
  compartilhado por lote, liberado por fence pela última malha); texturas ainda
  sobem uma a uma com `waitForGpuIdle`. Isso e a ausência
  de ordenação/instancing são itens abertos (P18, P19 em
  `docs/PERFORMANCE_BACKLOG.md`), não regressões.
- Medir: `render.submission_cpu_*` e `render.offscreen_frame_*` em
  `agi_benchmarks`, sempre offscreen (`agi-performance`).

## Validação

Proporcional ao risco (tabela em `agi-testing`); para mudança no renderer ou em shader:

1. `scripts/check-shader-parity.ps1` se algum shader mudou.
2. `agi_gpu_validation` (Debug Layer + validação GPU sobre 8 cenários do
   renderer), `agi_gpu_failure_tests`, `agi_gpu_diagnostics`, `agi_engine_tests`
   (inclui a estabilidade da projeção da sombra), `agi_asset_scene_tests` (culling).
3. Captura real: `agi_playground` ou `agi_village` com
   `--smoke-frames N --pose X Y Z YAW PITCH --screenshot arq.bmp`, antes e
   depois na mesma pose. Olhe a imagem; não a descreva sem ter aberto.
4. Mudança visual em movimento (cintilação, rastejo) só se confirma com uma
   pessoa jogando. Diga isso no relato.

## Pronto quando

- shaders externos e embutidos com o mesmo código (script com saída 0); build sem warnings;
- gates de GPU executados (não pulados) com 0 ERROR/CORRUPTION;
- captura antes/depois anexada à evidência quando o resultado é visual;
- limites e o que não foi validado em movimento estão escritos.

## Referências

- `engine/include/agi/renderer/Renderer.hpp`, `GraphicsDevice.hpp`, `Mesh.hpp`, `ShadowMap.hpp`
- `engine/src/renderer/Renderer.cpp`, `D3D12Internal.hpp`, `BuiltinShaders.hpp`
- `shaders/LitForward.hlsl`, `shaders/ShadowDepth.hlsl`
- `docs/GPU_LIFETIME.md`, `docs/adr/0005-direct-trs-and-per-frame-object-constants.md`, `docs/adr/0006-store-forwarding-and-redundant-state.md`
- `tests/GpuValidationTests.cpp`, `tests/GpuFailureTests.cpp`
