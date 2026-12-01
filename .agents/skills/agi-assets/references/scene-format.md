# Formato `.scene` (SceneManifest)

Lido de `engine/src/assets/SceneManifest.cpp` na v0.5.3. Texto, uma diretiva
por linha, campos separados por espaço, `#` inicia comentário. Ângulos em
graus, distâncias em metros. Caminhos de modelo são relativos ao diretório do
arquivo `.scene`. Em caso de dúvida, o parser vence este resumo.

## Ambiente

| Diretiva | Campos |
| --- | --- |
| `spawn` | `x y z` e, opcionais, `yaw pitch` |
| `sun` | direção `dx dy dz`, cor `r g b`, `intensidade`, `shadowOrthoSize`, `shadowDistance` |
| `point_light` | posição `x y z`, cor `r g b`, `intensidade`, `alcance` |
| `ambient` | céu `r g b`, chão `r g b`, `intensidade` |
| `fog` | cor `r g b`, `início`, `fim` |

`shadowOrthoSize` define o texel da sombra (lado ÷ 2048): 72 m dão 3,5 cm.
Há uma luz direcional e uma luz pontual por cena.

## Arquétipos

| Diretiva | Campos | Efeito |
| --- | --- | --- |
| `archetype` | `id caminho` | Liga um nome lógico a um `.glb` ou `.gltf` |
| `archetype_tint` | `id r g b a` | Cor multiplicada |
| `archetype_uv_scale` | `id u v` | Escala de UV |
| `archetype_shadow` | `id 0\|1` | Se as instâncias projetam sombra |
| `archetype_box` | `id ox oy oz hx hy hz` e, opcionais, `yaw pitch roll` | Caixa no espaço local do modelo (deslocamento e meias-extensões) |
| `archetype_sphere` | `id ox oy oz raio` | Esfera no espaço local do modelo |
| `archetype_hull` | `id x y z x y z ...` (4 pontos ou mais) | Casco convexo dos pontos, no espaço do modelo (v0.6.7C-R1): o sótão sob um telhado |
| `archetype_cone` | `id y0 y1 r0 r1 fatias` e, opcionais, `cx cz` | Tronco de cone em torno da vertical, um vértice a cada 360/fatias graus a partir de +Z, como os cones do construtor de modelos; 3 a 16 fatias; raio 0 é uma ponta |
| `archetype_model_hull` | `id` e, opcional, `8` | O casco do próprio modelo (até 32 vértices); com `8`, um casco por octante em torno do meio do modelo, para pedras com reentrâncias. Só para objetos estáticos quando em 8 partes |

Sem `archetype_box` nem `archetype_sphere`, o arquétipo recebe **uma caixa
ajustada aos limites do modelo**, em qualquer escala. É o padrão para props.

## Objetos e colisores avulsos

| Diretiva | Campos |
| --- | --- |
| `object` | `nome arquétipo papel x y z yaw pitch roll sx sy sz` e, opcional, `material` |
| `collider_box` | `nome papel x y z hx hy hz` e, opcionais, `yaw pitch roll` e `material` |
| `collider_sphere` | `nome papel x y z raio` e, opcional, `material` |

- **Papel:** `static`, `dynamic` ou `decor` (`decor` não vale para colisor avulso).
- **Material:** `wood`, `stone`, `metal`, `rubber`, `ice`, `flesh` (os dois
  últimos desde a v0.6.2). O material define atrito e densidade **e a
  substância** do corpo (`Substance`): é dele, não do modelo, que o Elements lê
  se a coisa queima, conduz ou derrete (skill `agi-elements`).
- **Água (v0.6.2):** `water nome x y z raio profundidade_mm condutividade` e,
  opcional, `temperatura` em °C. Uma poça no chão; abaixo de zero, uma camada
  de gelo. Não cria corpo nem entidade: quem tem um `ElementWorld` a coloca
  (`ArcanaGame::bind`), e o gelo vira corpo no primeiro tick.
- **Rotação:** `yaw` em torno de Y, `pitch` em torno de X, `roll` em torno de Z.
  As rampas do terreno mostram o uso: a rampa norte inclina por `pitch`, as
  rampas leste e oeste por `roll`.
- A posição de um objeto é a da origem do modelo. Nos modelos do vilarejo a
  origem fica na base, com exceções (peças modulares da Kenney têm a origem na
  borda do ladrilho): confira com `--report` em vez de supor.

## O que cada papel cria

| Papel | Entidades visuais | Corpos físicos |
| --- | --- | --- |
| `static` | sim | um corpo estático por colisor do arquétipo, ou a caixa ajustada |
| `dynamic` | sim, ligadas ao corpo por `DynamicVisualLink` | **um** corpo dinâmico: o primeiro colisor do arquétipo, ou a caixa ajustada |
| `decor` | sim | nenhum |

## Convenções do vilarejo

- Colisores avulsos do chão se chamam `terrain_*` e são os mesmos sólidos de
  `sampleVillageTerrainHeight`: `h = max(0, norte(z), leste(x), oeste(x))`.
  Bordas se chamam `boundary_*`.
- Objetos dinâmicos nascem ≈ 2 cm acima da superfície e assentam; pilhas usam
  a altura medida do modelo de baixo.
- Nomes de objeto são únicos e descritivos (`sq_dyn_crate_3`,
  `arcane_runestone_1`): os testes de rota citam bloqueios por esses nomes.
- Teleportes do executável: `6` portão sul, `7` praça, `8` interior do
  Longhouse, `9` círculo rúnico (x = 46, y = 2,4, z = 0).

## Exemplo mínimo

```text
spawn 0.0 0.05 -24.0 0.0 3.0
sun 0.42 -0.76 0.49  1.00 0.94 0.84  1.35  72.0 95.0

archetype barrel   polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf
archetype longhouse models/nordic_longhouse.glb
archetype_box longhouse  0.00 0.10 0.00   7.00 0.10 4.50

collider_box terrain_valley_floor static  0.0 -0.50 0.0   76.0 0.50 76.0   0 0 0 stone
object jarl_longhouse longhouse static   0.0 2.0 42.0   0 0 0   1.0 1.0 1.0 stone
object sq_dyn_barrel_1 barrel dynamic   -5.2 0.02 2.4   0 0 0   1.0 1.0 1.0 wood
```
