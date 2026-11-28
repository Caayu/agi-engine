# ADR 0006 — Caminho dos dados nos hot paths: linhas SSE2 na TRS, defaults constantes, estado redundante e predicados sem cadeia de desvios

**Status:** aceita e implementada no fechamento da v0.3.0 (`Transform.hpp`,
`Contact.hpp`, `Narrowphase.cpp`, `PhysicsWorld.cpp`, `Mesh.cpp`, `Renderer.cpp`,
`D3D12Internal.hpp`). Complementa a [ADR 0005](0005-direct-trs-and-per-frame-object-constants.md);
a formulação matemática da TRS e o upload único por objeto continuam os de lá.

## Contexto

Três metas experimentais da v0.3.0 não foram atingidas ou ficaram no limite:
TRS world + normal (35,8 µs por 1.000, meta 18), narrowphase OBB (209,8 µs por
500 pares, meta 180) e submissão de render (391,6 µs por 2.000 entidades, meta
350). O encerramento atribuía a TRS às duas normalizações e às divisões.

A listagem de assembly do kernel do benchmark (`MathWorkloads.asm`, `/FAs`) e a
de `Narrowphase.cpp` mostraram outra coisa, comum aos três casos:

| Local | O que o MSVC gerava |
| --- | --- |
| `worldMatrix()` / `normalMatrix()` | rotação devolvida em memória (`Rotation3`, `Mat4`) com `movss` de 4 B, relida em seguida com `movups` de 16 B |
| `collide()` | `ContactManifold{}` temporário na pilha (350 B: `call memset` + stores de 4/8 B) copiado para a saída em blocos de 16 B |
| `addPoint()` | `ContactPoint{}` temporário (68 B) com o mesmo padrão, por ponto de contato |

Uma leitura de 16 B que cobre vários stores menores ainda não retirados não
pode ser atendida por store-to-load forwarding; a leitura espera os stores
chegarem ao cache. **O que foi medido** é o efeito das correções abaixo e a
ausência de ganho da alternativa que mantinha o padrão; **não há contadores de
hardware** (uProf/ETW indisponíveis sem privilégio de administrador), portanto
"falha de forwarding" é a explicação consistente com o assembly e com as
medições, não uma contagem direta de eventos.

No renderer, cada draw enviava topologia, vertex buffer e index buffer, e cada
draw do forward enviava a tabela de albedo, mesmo quando iguais aos do draw
anterior; `PerObjectCB` era montado na pilha e copiado para a arena.

## Decisão 1 — TRS em linhas SSE2 com stores de 16 B

`Transform.hpp` calcula as três linhas `(R[r][0], R[r][1], R[r][2], t[r])` em
registradores e grava cada linha de saída com um `movups`.

- **Mesma aritmética.** Cada lane avalia a árvore de expressões do código
  escalar, na mesma ordem: `len = sqrt(((xx + yy) + zz) + ww)`, `inv = 1/len`,
  `q·inv`, os nove produtos de `Quat::toMat4`, `1 − 2·(a + b)`, `2·(a ± b)`,
  depois `· s[c]` ou `· (1/s[c])`. `x + x` é `2·x` exato; `a·b = b·a`; não há
  FMA nem estimativa de recíproco; `/fp:precise` e a ausência de `/arch:AVX2`
  não mudaram. Resultado **bit a bit idêntico** ao código escalar da v0.3.0
  (teste `testTrsSimdBitIdenticalToScalar`: 200.000 transformações aleatórias
  e 200.000 combinações de ±0, denormais, valores que estouram, ±inf e NaN).
- **Casos degenerados preservados:** quaternion com `|q| ≤ 1e-6` vira
  identidade; `|sx·sy·sz| < 1e-8` devolve matriz normal identidade; NaN no
  comprimento ou no determinante compara falso e se propaga, como antes. A
  lane 3 das linhas vem só dos escalares de translação (`t·1` é exato) e é
  zerada por máscara na matriz normal, de modo que nunca carrega valor derivado
  de uma lane sem uso.
- **Escala uniforme / ortonormal:** não há caminho especializado. Um `divps`
  calcula os três recíprocos ao custo de um; um desvio para escala uniforme
  economizaria nada e acrescentaria um branch dependente de dado.
- **Saída só de escrita**, linhas 0..3 em ordem crescente de endereço: o
  destino pode ser memória de upload write-combined. A sobrecarga
  `worldAndNormalMatrices(f32[4][4], f32[4][4])` atende destinos que não são
  objetos `Mat4`.
- **SSE2 é a linha de base de todo alvo x64**; não há caminho escalar
  alternativo a manter. AVX2/FMA não foram avaliados: mudariam o arredondamento
  (FMA) e exigem nova matriz de validação.

| Variante (A/B intercalado, Release, núcleo fixado, 5 processos) | world + normal ×1.000 | world ×1.000 |
| --- | ---: | ---: |
| v0.3.0 (escalar, fora de linha) | 34,8 µs | 13,6 µs |
| A — mesmo código escalar, inline no cabeçalho | 32,8 µs (−6%) | 14,6 µs (+7%) |
| **B — linhas SSE2** | **16,3 µs (−53%)** | **6,6 µs (−51%)** |

A variante A isola a hipótese: tirar a chamada sem mudar o tamanho dos stores
não ajuda. O custo restante de B (≈ 6,6 ns por matriz world) é dominado pela cadeia
`sqrt → div → mul` da normalização do quaternion no início de cada iteração.
Normalizar em lote antes de montar as matrizes reduziria isso, mas exige uma
API de lote que nenhum consumidor usa hoje; fica como oportunidade.

## Decisão 2 — defaults constantes para manifold e ponto de contato

`detail::kDefaultContactManifold` e `detail::kDefaultContactPoint` são
`inline constexpr` em dados somente leitura. `collide()` copia o primeiro para
a saída; `addPoint()` copia o segundo para o slot e escreve posição e
penetração. O conteúdo final de cada campo é o mesmo de antes (golden hashes
inalterados). Um campo novo em qualquer das structs é coberto pela cópia, sem
lista manual de campos.

## Decisão 3 — SAT e clipping sem trabalho repetido, bit a bit iguais

- O código anterior negava o eixo quando `dot(d, eixo) < 0` e só então
  projetava. A negação é exata, as projeções usam valor absoluto e
  `|dot(d, −n)| = |dot(d, n)|`; o eixo é usado como está e só o eixo vencedor é
  orientado. Sai um branch dependente de dado e um produto escalar por eixo.
- `dot(uA[i], uB[j])` é necessário nos testes de face das duas caixas; os
  produtos comutam e são somados na mesma ordem x, y, z, então uma avaliação
  serve às duas.
- A guarda de costura reutiliza as penetrações de face.
- No clipping, a distância de cada vértice é calculada uma vez (o `dB` de uma
  aresta é o `dA` da seguinte) e o índice circular usa comparação em vez de
  divisão de 64 bits.
- Os early-outs por eixo foram mantidos na mesma granularidade: pares separados
  continuam saindo no primeiro eixo separador.

| Etapa (A/B intercalado, Release, núcleo fixado) | OBB ×500 | esfera–esfera ×500 | esfera–OBB ×500 |
| --- | ---: | ---: | ---: |
| v0.3.0 | 208,0 µs | 33,0 µs | 52,5 µs |
| + clipping | 201,9 µs | 32,9 µs | 52,6 µs |
| + SAT | 189,6 µs | 33,1 µs | 52,8 µs |
| **+ defaults constantes** | **175,6 µs (−15,6%)** | **24,1 µs (−27%)** | **47,4 µs (−10%)** |

**Rejeitado por medição:** `Mat3::fromQuat` direto (sem `Mat4` temporário).
Ganho de 0,7% no OBB e, no mesmo binário, +5% a +12% em
`physics.broadphase_*` e +2% a +4% em dois steps de mundo. Revertido por não
ter ganho próprio. A piora da broadphase tem a assinatura do efeito de
alinhamento descrito na Decisão 6 (o laço da broadphase não usa
`Mat3::fromQuat` no par a par); a causa naquele binário não foi isolada.

## Decisão 4 — estado já ligado não é reenviado

- `GraphicsDevice::Impl::frameGeometry` espelha topologia, vertex buffer view e
  index buffer view gravados na command list do frame. `Mesh::draw` chama
  `bindTriangleGeometry`, que envia só o que difere. As views são comparadas
  **por valor** (endereço GPU, tamanho, stride/formato), não por ponteiro do
  dono, então um mesh recarregado no mesmo endereço de heap não é confundido.
- `ID3D12GraphicsCommandList::Reset()` limpa todo o estado; `beginFrame()`
  limpa o espelho no mesmo ponto. **Invariante:** toda chamada `IASet*` na
  command list do frame passa por `bindTriangleGeometry`. Hoje só `Mesh::draw`
  chama essas funções. A command list de upload é outra e não usa o espelho.
- O forward guarda em variável local a tabela de albedo ligada ao parâmetro 2
  e só a reenvia quando muda. A root signature é definida na mesma command
  list antes do passe, então o valor inicial "nada ligado" está correto.
- `RenderStats` ganhou `geometryBinds` e `textureBinds`; o harness grava
  `geometryBindsPerFrame` e `textureBindsPerFrame` (schema 4).
- Não há ordenação de draws: a ordem continua a do array denso. Na cena do
  benchmark (1 esfera a cada 5 entidades, textura alternada a cada entidade)
  4.000 draws precisam de 1.600 bindings de geometria e a tabela de albedo é
  enviada em todos os 2.000 draws do forward — nenhum ganho de textura ali.

## Decisão 5 — `PerObjectCB` construído no lugar

A arena devolve o ponteiro mapeado; `PerObjectCBData` (floats simples, sem
inicializadores, `is_trivially_default_constructible`) é criado ali por
placement new e preenchido pelos stores de linha da TRS e pelos campos de
material, em ordem crescente, sem leitura. Some a cópia de 160 B a partir da
pilha. Contagem de alocações, bytes de upload, alinhamento de 256 B, lifetime
da arena e contabilidade de draws perdidos não mudam. `transformBuilds` passa
a contar só os pares efetivamente calculados (uma alocação que falha não
calcula matriz).

| A/B intercalado, Release, 5 processos | v0.3.0 | Decisões 1 + 4 + 5 |
| --- | ---: | ---: |
| `render.submission_cpu_2000_entities` | 412 µs | 283 µs (−31%) |
| `render.offscreen_frame_1500_entities` (CPU) | 330 µs | 254 µs (−23%) |
| GPU do frame de 1.500 | 170,2 µs | 165,2 µs |

Imagem: 0 de 921.600 pixels diferentes entre o início da sessão e o resultado
final na cena de captura de 1.500 entidades com escala não uniforme; mesmas
contagens de draws e triângulos.

## Decisão 6 — teste de AABB da broadphase sem cadeia de desvios

A primeira campanha de fechamento mostrou `physics.broadphase_128/512/1024`
14%, 6,6% e 5,7% mais lentos no binário de `0f20e6a`, nos três perfis, acima
do controle A/A, sem mudança em `PhysicsWorld.cpp`. A desmontagem de
`computeBroadphasePairs` é idêntica nos dois executáveis; a função ficou 32
bytes adiante em relação às linhas de 64 B (laço interno em +16 antes, +48
depois). O laço testava cada par com o curto-circuito de `AABB::overlaps`
(até seis desvios condicionais dependentes de dado) e sua velocidade dependia
dessa posição ([evidência](../releases/evidence/v0.3.0/closure/code-layout.md)).

O predicado passou a duas comparações empacotadas e um desvio raramente tomado:

```
lo = (B.min.x, B.min.y, B.min.z, B.max.x)      bytes 0..15 do AABB
hi = (B.min.z, B.max.x, B.max.y, B.max.z)      bytes 8..23 do AABB
sobrepõe  <=>  lo <= (A.max.x, A.max.y, A.max.z, ·) nas lanes 0..2
           e   (·, A.min.x, A.min.y, A.min.z) <= hi nas lanes 1..3
```

- **Mesmo predicado:** `a >= b` e `b <= a` coincidem para toda entrada,
  inclusive NaN (ambos falsos); as lanes sem uso são mascaradas. As duas vistas
  de 16 B ficam dentro dos 24 B do AABB (`static_assert` de tamanho e offset),
  lidas por `memcpy`.
- **Mesmos pares, mesma ordem.** O filtro de massa (`hasFiniteMass`) passou
  para depois do teste de sobreposição; os dois filtros são puros, então o
  conjunto e a ordem não mudam, e os registros de corpo (240 B) só são lidos
  para pares que se sobrepõem. Trajetórias golden inalteradas;
  `testBroadphaseMatchesScalarOracle` compara com a definição escalar em 48
  mundos aleatórios, com esferas exatamente tangentes e posições NaN/±inf.
- **Não é uma broadphase nova:** continua O(N²), todos os pares i < j. É a
  referência que a v0.4 usará como oráculo.

| A/B intercalado, Release, núcleo fixado, 5 processos | Início da sessão | `0f20e6a` | Decisão 6 |
| --- | ---: | ---: | ---: |
| `physics.broadphase_128` | 11,2 µs | 12,9 µs | **8,3 µs** |
| `physics.broadphase_512` | 340,2 µs | 361,6 µs | **99,6 µs** |
| `physics.broadphase_1024` | 1.419,1 µs | 1.501,9 µs | **388,2 µs** |
| `physics.world_mixed_arena_160` | 72,6 µs | 74,0 µs | **63,5 µs** |
| `physics.world_ccd_barrage_48` | 23,8 µs | 24,7 µs | **21,1 µs** |

Custo por par: ≈ 2,7 ns → ≈ 0,74 ns. A maior parte do tempo antigo era a
cadeia de desvios, não as comparações.

## Alternativas não adotadas

| Alternativa | Motivo |
| --- | --- |
| Lista compacta de draws (endereço do CB, mesh, textura) para os passes não relerem `Entity` | Metas atingidas sem ela; 2.000 entidades × 144 B cabem no L2. Reavaliar quando houver culling/ordenação |
| Ordenar draws por mesh/material | Muda a ordem de desenho e pede política de ordenação; fora do escopo da v0.3 |
| Uma alocação de arena por frame para todos os objetos | Mudaria crescimento por página, limite e contabilidade de overflow por ~10 ciclos por objeto |
| TRS em lote (normalização separada) | Sem consumidor; ver Decisão 1 |
| `combineMaterials` só para pares que colidem | Altera o conteúdo do manifold em caso de não colisão; fora do critério "mesma semântica" |

## Consequências

- `Transform.hpp` inclui `<emmintrin.h>`; a TRS direta passou de `Transform.cpp`
  para o cabeçalho (inline). `Transform.cpp` mantém só as funções de referência.
- A regra prática para hot paths neste compilador: não construir agregados
  temporários com muitos campos pequenos para copiá-los em seguida; escrever no
  destino, ou copiar de dados constantes. E em laços O(N²), preferir um
  predicado calculado de uma vez a uma cadeia de desvios dependentes de dado:
  além de mais lenta, a cadeia torna o laço sensível ao alinhamento do código.
- `PhysicsWorld.cpp` também inclui `<emmintrin.h>`.
- Testes: bit a bit da TRS; pares da broadphase contra a definição escalar;
  contagens e imagem do filtro de estado; mutantes
  (espelho não limpo no `Reset`; termo fora da diagonal perturbado) detectados
  por 12 asserções e por 1.019 erros `#219` do Debug Layer.
- Golden hashes da física inalterados nos quatro perfis.
