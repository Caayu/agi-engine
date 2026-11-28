# Asset Foundation & Nordic Living Village (`v0.5.1+`)

Estado: **implementada** e integrada à `main` (sem push, sem tag). Entrega a fundação mínima de importação de modelos 3D (`glTF 2.0 / GLB`), cache compartilhado de recursos de GPU (`AssetCache`), carregador declarativo de cenários (`SceneManifest`), *frustum culling* básico e o executável **`agi_village`** — um vilarejo medieval nórdico explorável em primeira e terceira pessoa (~150 × 150 m) construído inteiramente com modelos 3D reais.

Continuidade: [handoff v0.5.3](handoffs/v0.5.3.md) (correções do playtest: colisores, terreno, sombras, visão de colisores) e [handoff v0.5.2](handoffs/v0.5.2.md). Origem, autoria e licenças de todos os modelos e bibliotecas: [assets/LICENSES.md](../assets/LICENSES.md).

---

## 1. Importador glTF 2.0 / GLB e Cache de Recursos (`agi/assets/GltfAsset.hpp`)

### 1.1. Escolha e Justificativa de Bibliotecas (`engine/third_party/`)
Para evitar reinventar parsers de JSON, buffers binários e compressores de imagem, foram integradas duas bibliotecas single-header maduras e de licença permissiva:
- **`cgltf.h`** (*Johannes Kuhlmann*, **MIT License**): parser C99 padrão da indústria para `glTF 2.0` (`.gltf` e `.glb`), sem dependências externas. Suporta hierarquia de nós, transformações TRS e matrizes $4 \times 4$, buffers externos, *data URIs* base64 e leitura tipada de *accessors* (`POSITION`, `NORMAL`, `TEXCOORD_0`, `COLOR_0` e índices escalares).
- **`stb_image.h`** (*Sean Barrett*, **MIT / Public Domain**): decodificador single-header para texturas PNG/JPEG/BMP/TGA embarcadas em `bufferView` de arquivos `.glb` ou referenciadas externamente por arquivos `.gltf`, convertendo diretamente para pixels `RGBA8` (`0xAABBGGRR`) compatíveis com `Texture2D::createRGBA8`.

### 1.2. O que é Importado
- **Geometria:** posições (`POSITION`), normais (`NORMAL`, com geração automática de normais suaves caso ausentes), coordenadas de textura (`TEXCOORD_0`), cores por vértice (`COLOR_0`) e índices triangulares (`u32`), com cálculo automático do `AABB` local de cada primitiva.
- **Hierarquia e Transformações:** árvore completa de nós (`parentIndex`, `children`, `localTransform`), acumulação da matriz de modelo (`cgltf_node_transform_world` convertida para a convenção *row-major* com vetores-coluna de `agi::math::Mat4`) e decomposição TRS exata (`decomposeMatrixToTransform`).
- **Materiais e Texturas:** leitura de `pbrMetallicRoughness` (`baseColorFactor`, `metallicFactor`, `roughnessFactor`, `baseColorTexture` e `KHR_texture_transform`), mapeando rugosidade e metalicidade para `Material::specularStrength` e `Material::shininess` do pipeline forward existente. Apenas imagens efetivamente referenciadas como `baseColorTexture` são decodificadas e enviadas para a GPU, economizando VRAM e descritores SRV.

### 1.3. Reutilização de Recursos (`AssetCache`)
- `AssetCache` deduplica modelos CPU (`GltfModelData`), modelos GPU (`ModelAsset`) e texturas (`Texture2D`) por caminho canônico normalizado.
- Ao instanciar um mesmo modelo dezenas de vezes no cenário (ex.: 34 pinheiros, 15 barris, 12 caixas, 7 cabanas, 8 cercas), **nenhuma geometria ou textura é duplicada**: todas as entidades (`Entity`) compartilham os mesmos `std::shared_ptr<Mesh>` e `std::shared_ptr<Texture2D>`.
- No vilarejo completo: **34 modelos glTF/GLB únicos** produzem **61 malhas GPU** e **41 texturas GPU** compartilhadas entre **143 objetos instanciados** (**280 entidades renderizáveis**), consumindo apenas 42 dos 256 slots SRV disponíveis.

---

## 2. Carregador Declarativo de Cenários (`agi/assets/SceneManifest.hpp`)

O arquivo [`assets/village/nordic_village.scene`](../assets/village/nordic_village.scene) separa completamente os dados de conteúdo do código C++ num formato textual legível por linha:

- **Ambiente e Iluminação:** `spawn`, `sun` (direção solar, cor, intensidade, tamanho ortográfico e alcance de sombras), `point_light` (luz da lareira interna do Longhouse), `ambient` (hemisfério céu/chão) e `fog` (neblina atmosférica linear).
- **Colisores (v0.5.3):** um arquétipo sem `archetype_box`/`archetype_sphere` recebe uma caixa ajustada aos limites do modelo, em qualquer escala — é o padrão para props. Colisores declarados ficam para o que uma caixa não representa e devem caber dentro do modelo; `agi_village_collision_tests` mede cada objeto contra o modelo real e os `terrain_*` contra a malha do terreno.
- **Arquétipos (`archetype`):** associam um identificador lógico (`longhouse`, `cottage_a`, `blacksmith`, `barrel`, `crate`, `pine_tall`, `runestone_altar`, etc.) a um caminho relativo `.glb` ou `.gltf`, escala de UV, cor de tingimento e **colisores simplificados compostos** (`archetype_box`, `archetype_sphere`) no espaço local do modelo.
- **Objetos (`object`):** posicionam, rotacionam (`yaw`, `pitch`, `roll` em graus) e escalam instâncias de qualquer arquétipo com papel físico `static`, `dynamic` ou `decor` e material físico (`wood`, `stone`, `metal`, `rubber`).
- **Substituição e Edição sem Recompilar:** alterar caminhos de modelos, adicionar objetos ou ajustar posições/rotações/escalas em `assets/village/nordic_village.scene` não requer recompilar a engine — basta pressionar `F5` ou `Backspace` dentro de `agi_village` para recarregar o cenário a quente do disco.

---

## 3. Cenário: Nordic Living Village (~150 × 150 m)

O vilarejo foi organizado como um assentamento medieval nórdico coerente num vale cercado por montanhas nevadas:

1. **Estrada Sul e Entrada do Vilarejo (`y = 0,0 m`):** estrada pavimentada ladeada por cercas de madeira (`kenney/fence.glb`), carroças (`kenney/cart.glb`), barris e caixas (`polyhaven/wine_barrel_01`, `wooden_crate_01`) e vigiada pela **Torre de Vigia Nórdica** (`nordic_watchtower.glb`, 11,2 m de altura).
2. **Praça Central e Mercado (`y = 0,0 m`):** calçamento de pedra centralizado no **Poço do Vilarejo** (`nordic_well.glb`) e na **Fogueira Comunal** (`polyhaven/stone_fire_pit`), cercada por bancos, banquetas, postes de lanterna, bancas de mercado (`kenney/stall-red.glb`, `stall-green.glb`) e objetos dinâmicos empurráveis pelo jogador.
3. **Bairro Residencial e Forja do Ferreiro (`y = 0,0 m`):** seis cabanas nórdicas de madeira e pedra com chaminés (`nordic_cottage_a.glb`, `nordic_cottage_b.glb`), pátios cercados com portões, mesas externas e a **Forja do Ferreiro** (`nordic_blacksmith.glb`) com fornalha acesa, chaminé e bigorna sob alpendre acessível.
4. **Terraço Norte e Salão Comunal com Interior Acessível (*Jarl's Great Longhouse*, `y = +2,0 m`):** ligado à praça por uma rampa de pedra (`z = 16 .. 30 m`, inclinação de 8,1°). O jogador caminha pelo alpendre e atravessa a porta sul aberta (2,2 m de largura) para explorar o **interior completo do Longhouse**: piso de tábuas (`y = 2,20 m`), 4 pilares internos, caibros do telhado, lareira central iluminada por `PointLight` quente, mesas de banquete (`polyhaven/wooden_table_02`) com tigelas (`polyhaven/wooden_bowl_01`), banquetas (`polyhaven/wooden_stool_01`), barris, baldes e baú.
5. **Colina Leste — Círculo Rúnico Sagrado (*Arcana Sanctuary*, `y = +2,4 m`):** ligada à praça pela rampa leste (`x = 20 .. 34 m`). Contém o **Altar Rúnico Central** (`nordic_runestone_altar.glb`) cercado por **6 Monolitos Rúnicos** (`nordic_runestone_pillar.glb`) e objetos dinâmicos dispostos especificamente para os futuros testes de telecinese, gravidade local e impulsos mágicos da frente *Arcana*.
6. **Colina Oeste — Moinho e Mirante (`y = +2,0 m`):** ligada pela rampa oeste (`x = -20 .. -32 m`), abrigando o moinho de vento (torre `nordic_mill_tower.glb` com as pás `kenney/windmill.glb` no eixo), carroça e vista panorâmica do vale.
7. **Floresta Boreal, Rochas e Montanhas:** mais de 34 pinheiros (`nordic_pine_tall.glb`, `nordic_pine_medium.glb`), matacões de granito (`nordic_boulder.glb`, `kenney/rock-large.glb`, `rock-wide.glb`), terreno contínuo com variação real de altura (`nordic_terrain.glb`) e anel de montanhas nevadas ao fundo (`nordic_mountains.glb`).

---

## 4. Como Compilar, Executar e Validar

```powershell
cmake -S . -B build/village -G "Visual Studio 17 2022" -A x64
cmake --build build/village --config Release --parallel 1 -- /nr:false
ctest --test-dir build/village -C Release --output-on-failure --timeout 180

# Executar o vilarejo interativo em primeira pessoa (padrão):
.\build\village\sandbox\Release\agi_village.exe
```

### Opções de Linha de Comando (`agi_village.exe`)
- `--scene caminho/arquivo.scene`: carrega um arquivo de cenário alternativo.
- `--third-person`: inicia com câmera em terceira pessoa (padrão: primeira pessoa; tecla `V` alterna a qualquer momento).
- `--no-vsync`: desativa VSync.
- `--collision-debug`: inicia com a visão de colisores (`F3`) ligada.
- `--reload-check N`: recarrega o cenário N vezes ao iniciar e confere entidades, corpos e recursos GPU.
- `--smoke-frames N --screenshot saida.bmp`: executa um passeio roteirizado pelo vilarejo por `N` quadros, grava captura real do backbuffer D3D12 e encerra.
- `--smoke-frames N --pose X Y Z YAW PITCH --screenshot saida.bmp`: captura uma vista estacionária na pose informada.

### Controles Principais no Vilarejo
| Entrada | Ação |
| :--- | :--- |
| `W A S D` / Analógico Esq | Caminhar pelo vilarejo |
| Mouse / Analógico Dir | Olhar (1ª e 3ª pessoa) |
| `Espaço` / `A` | Pular |
| `Shift` / `LS` | Correr |
| `Ctrl` / `C` / `B` | Agachar |
| `V` / `Y` | Alternar câmera: **1ª pessoa ↔ 3ª pessoa** |
| `E` / botão `X` do controle | Empurrar objeto dinâmico mirado (barril, caixa, banqueta, balde); arremessa o objeto seguro por telecinese |
| `1`, `2`, `3` | Criar novo modelo 3D dinâmico (barril, caixa ou banqueta) no ponto mirado |
| Botões do mouse, `Tab`, `Z`, `X`, `F`, `H`, `0` | **Espada e Arcana (v0.6):** ver [v0.6 — Arcana & Combat](V0_6_ARCANA_AND_COMBAT.md). Até a v0.5.3 os cliques empurravam e criavam barris |
| `6`, `7`, `8`, `9` | Teleporte rápido: **6** Portão Sul · **7** Praça Central · **8** Interior do Longhouse · **9** Círculo Rúnico Arcana |
| `F5` / `Backspace` | **Recarregar `nordic_village.scene` do disco a quente** |
| `F1` | Alternar painel HUD (métricas compactas → controles completos → oculto) |
| `F2` | Alternar *frustum culling* ligado/desligado |
| `F3` | **Visão de colisores**: estáticos, dinâmicos, compostos, cápsula; o painel nomeia o colisor na mira e o que bloqueou o personagem |
| `F4` / `F6` | VSync / limite de FPS |
| `G`, `L` | Alternar gravidade do mundo (normal/lunar/zero) e aplicar impulso externo ao personagem (o impulso era `F` até a v0.5.3) |
| `Esc` | Liberar cursor do mouse (`Esc` novamente encerra) |

---

## 5. Capturas Reais da Engine (`docs/releases/evidence/village/`)

- [`01_south_road_entrance.png`](releases/evidence/village/01_south_road_entrance.png) — Vista em 1ª pessoa da Estrada Sul olhando para a Praça Central, o Terraço Norte do Longhouse e as montanhas ao fundo.
- [`02_central_square_market.png`](releases/evidence/village/02_central_square_market.png) — Vista em 1ª pessoa da Praça Central com fogueira de pedra, poço, bancas de mercado, barris, caixas e cabanas nórdicas.
- [`03_longhouse_interior.png`](releases/evidence/village/03_longhouse_interior.png) — Vista em 1ª pessoa dentro do interior acessível do *Jarl's Great Longhouse*, iluminado pela lareira central, com mesas de banquete, tigelas, banquetas, barris, balde e baú.
- [`04_arcane_runestone_sanctuary.png`](releases/evidence/village/04_arcane_runestone_sanctuary.png) — Vista em 1ª pessoa do Círculo Rúnico Sagrado na Colina Leste, preparado para futuras interações mágicas da *Arcana*.
- [`05_west_overlook_third_person.png`](releases/evidence/village/05_west_overlook_third_person.png) — Vista em 3ª pessoa a partir do mirante da Colina Oeste sobre todo o vilarejo.
