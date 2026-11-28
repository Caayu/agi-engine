# ADR 0005 — TRS direta e constantes por objeto compartilhadas entre passes

**Status:** aceita e implementada na v0.3.0 (`Transform.cpp`, `Renderer.cpp`).

## Contexto

`Transform::worldMatrix` fazia dois produtos 4×4 genéricos (`T * R * S`, 128
multiplicações e 96 somas, a maioria por zero) e `normalMatrix` recalculava a
matriz world e aplicava uma inversa 4×4 por cofatores (~200 operações e uma
divisão). `Renderer::renderScene` chamava os dois **por passe**: um caster de
sombra gerava 2 pares world/normal e 2 uploads de 256 B por frame, embora
`ShadowDepth.hlsl` e `LitForward.hlsl` declarem o mesmo `PerObjectCB` (b1).

## Decisão 1 — construção direta

Com vetores-coluna e armazenamento row-major (`mul(M, v)` no HLSL):

```
world[r][c]  = R[r][c] · s[c]                (r, c < 3)
world[r][3]  = t[r];   world[3] = (0, 0, 0, 1)
normal[r][c] = R[r][c] / s[c]                (= (R·S)^-T = R·S^-1)
normal[3][c] = -(Σk R[k][c] · t[k]) / s[c]   (linha de translação de inverse(world)^T)
normal[r][3] = 0;      normal[3][3] = 1
```

- **Exemplo:** `s = (2, 0.5, 1)`, `R = I`, `t = (3, 0, 0)` → `world` diagonal
  (2, 0.5, 1) com `t` na coluna 3; `normal` diagonal (0.5, 2, 1) e linha 3 =
  (−1.5, 0, 0). A normal de uma face com normal local (0, 1, 0) é escalada por 2
  e renormalizada no shader — o comportamento correto sob escala não uniforme.
- **Custo:** world = 9 multiplicações + rotação do quaternion (normalização:
  1 `sqrt` + 1 divisão). Normal = 3 recíprocos + 9 + 9 multiplicações. Contra
  ~2 × 64 multiplicações + inversa por cofatores antes.
- **Contrato preservado:** mesma rotação (`Quat::toMat4`, que normaliza e
  devolve identidade para `|q| ≤ 1e-6`), mesma ordem T·R·S, mesmo layout, mesmo
  limiar singular: identidade quando `|sx·sy·sz| < 1e-8` (o determinante da
  4×4 é o produto das escalas para rotação unitária). Perto do limiar (dentro de
  alguns ulps) as duas formulações podem classificar de forma diferente.
- **Exatidão:** cada termo extra do produto genérico é um zero exato para
  entradas finitas, logo `world` é **igual** (`==`) à referência, exceto pelo
  sinal de zero. Para `normal`, o erro fica ≤ 0,25× um limite derivado em float
  (4ε no bloco 3×3; 8ε × Σ|R·t|/|s| na linha de translação); a inversa por
  cofatores chegava a 32.000× esse limite no bloco 3×3 (cancelamento com
  translação grande e escala pequena). Entradas não finitas estão fora do
  contrato nos dois caminhos.
- **SIMD:** não introduzido. O assembly Release mostra o MSVC montando linhas com
  `mulss`/`shufps` e gravando 16 B por linha; uma variante com a rotação 3×3
  escrita inline (sem a chamada a `toMat4`) foi **medida mais lenta** e
  descartada ([evidência](../releases/evidence/v0.3.0/ab-trs.md)).
- A formulação antiga permanece como `referenceWorldMatrix`/`referenceNormalMatrix`
  apenas como oráculo de testes.

## Decisão 2 — uma construção e um upload por objeto por frame

Antes dos passes, o renderer percorre as entidades uma vez, calcula
world/normal com `worldAndNormalMatrices` (uma rotação), grava um
`PerObjectCB` na arena do frame e guarda o endereço GPU num vetor de scratch
(`Renderer::Impl::objectCb`, capacidade reaproveitada). Shadow e forward
apenas ligam esse endereço.

- **Lifetime:** a alocação pertence à arena do slot de frame atual, que só é
  reciclada depois do fence desse slot; os dois passes estão na mesma command
  list. O scratch CPU guarda só endereços e é reconstruído a cada
  `renderScene`, nunca lido entre frames — não há referência a vetores da
  `Scene` guardada entre mutações.
- **Alinhamento:** `allocateConstant` usa
  `D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT` (256 B); `PerObjectCBData`
  tem 160 B e é múltiplo de 16 (static_assert existente).
- **Frames em voo / reinit:** nada muda na arena nem nos fences; `shutdown()`
  recria o `Impl` e o scratch.
- **Falha de upload:** contabilizada como antes — um draw perdido por passe em
  que o objeto entraria (2 para caster de sombra, 1 caso contrário).
- **Separação por objeto/frame/passe:** dados por objeto (world, normal,
  material) num CB por frame; dados por frame (`PerFrameCB`) inalterados; nenhum
  dado por passe novo (a sombra usa `uLightViewProj` do CB de frame).

### Exemplo numérico (1.500 entidades, todas com sombra)

| Por frame | v0.2.2 | v0.3.0 |
| --- | ---: | ---: |
| Pares world/normal calculados | 3.000 | 1.500 |
| Alocações na arena (PerObject + PerFrame) | 3.001 | 1.501 |
| Bytes de upload | 768.256 | 384.256 |

## Consequências

- `RenderStats` ganhou `transformBuilds`, `objectConstantUploads` e
  `objectConstantBytes`; o harness grava `uploadAllocationsPerFrame` e
  `transformBuildsPerFrame` (schema 3).
- O tempo de preparação passa do escopo `ShadowPass` para um escopo
  `RenderPrep` adicional; o `cpuRecordUs` do passe de sombra deixa de incluir
  matemática. Comparações por passe entre versões devem considerar isso.
- Testes de arena que codificavam o upload duplicado foram atualizados
  (121 → 61 e 3 → 2 alocações) com comentário explícito.
- Não há culling, ordenação de estado, instancing nem GPU-driven: fora do
  escopo da v0.3 por decisão explícita.
