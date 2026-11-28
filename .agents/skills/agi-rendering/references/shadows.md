# Sombra direcional — como está e por quê

Estado do código na v0.5.3. Origem: `docs/handoffs/v0.5.3.md` e os comentários
de `engine/src/renderer/Renderer.cpp` e `shaders/LitForward.hlsl`.

## Projeção (`computeDirectionalShadowViewProj`)

- Caixa ortográfica de `light.shadowOrthoSize` de lado, vista de
  `shadowDistance` atrás do ponto de foco; profundidade até `shadowDistance × 2,2`.
- Os eixos da luz dependem só da direção. O centro do mapa segue o foco em
  passos de um texel (`shadowOrthoSize / resolução`), nos três eixos.
- A matriz de vista é escrita a partir das coordenadas já arredondadas, para
  nenhum erro de arredondamento da posição do olho voltar.
- Resolução 0 desliga o alinhamento (usado por teste).

Medição que fixou a causa: sem alinhamento, um ponto do mundo se desloca mais
de 0,4 texel dentro do seu texel enquanto o foco anda; com alinhamento, menos
de 0,02. O teste está em `tests/EngineTests.cpp`.

## Bias

Lado do emissor (PSO de sombra em `Renderer.cpp`): `DepthBias 1200`,
`SlopeScaledDepthBias 2,0`, `DepthBiasClamp 0,01`. O termo de inclinação cobre
o PCF 3×3.

Lado do receptor (`LitForward.hlsl`), tudo em metros derivados da matriz da luz:

- `texelWorld = 2 × uShadowTexelSize / |linha 0 de uLightViewProj|`
- deslocamento pela normal: 1 texel, até 3 em ângulo rasante
- profundidade comparada: `proj.z − 0,5 × texelWorld × depthPerMetre`

Antes era uma constante em unidades de profundidade da luz: 8 cm no Playground
e 25 cm no vilarejo, o que apagava a sombra junto à base e a de pernas e ripas finas.

## Borda do mapa

A sombra esmaece no último décimo do mapa (`fade`), em vez de terminar numa
linha que acompanha o jogador.

## O que continua limitado

- Um único mapa de 2048². No vilarejo (`sun ... 72.0 95.0` no `.scene`) o
  texel tem 3,5 cm: bordas serrilhadas de perto, nenhuma sombra além de ≈ 36 m
  do foco. Cascatas seriam o passo seguinte e **não estão implementadas**.
- O volume da luz é testado por emissor, independente da câmera: culling de
  emissores foi investigado na v0.5.3 e não era a causa de nada.
- Superfícies sobrepostas: praça e estrada ficam 4 cm acima do terreno, acima
  da precisão do depth buffer nas distâncias do vale.
- Estabilidade em movimento foi verificada pela causa (teste da projeção) e
  por capturas estáticas; não houve playtest humano.

## Capturas de referência

`docs/releases/evidence/v0.5.3/03_shadow_contact_stall_before_after.png` e
`04_shadow_contact_stool_before_after.png`.
