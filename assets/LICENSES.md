# AGI Engine — Registro de Origem, Autoria e Licenças de Assets (`v0.5.1+`)

Todos os modelos 3D, texturas e bibliotecas de terceiros utilizados na fundação de assets e no cenário **Nordic Living Village** possuem licenças permissivas e compatíveis com uso comercial e redistribuição: **CC0 1.0 Universal**, **MIT** e, desde o First Playable (seção 6), **CC BY** com atribuição obrigatória (créditos na seção 6.3). Nenhum asset proprietário nem extraído de jogo foi utilizado.

---

## 1. Bibliotecas de Importação (`engine/third_party/`)

| Arquivo | Biblioteca | Autor | Licença | Origem | Justificativa Técnica |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `engine/third_party/cgltf.h` | **cgltf** (glTF 2.0 / GLB Parser) | Johannes Kuhlmann | **MIT License** | `https://github.com/jkuhlmann/cgltf` | Parser C99 single-header maduro, sem dependências externas, suporta `.gltf` e `.glb`, hierarquia de nós, matrizes/TRS e descompactação direta de accessors. |
| `engine/third_party/stb_image.h` | **stb_image** (Image Decoder) | Sean Barrett | **MIT / Public Domain (Unlicense)** | `https://github.com/nothings/stb` | Decodificador single-header para PNG/JPEG/BMP/TGA embarcado em `.glb` ou referenciado externamente por `.gltf`, convertendo diretamente para RGBA8. |

---

## 2. Modelos 3D Fotorealistas — Poly Haven (**CC0 1.0 Universal**)

Origem: [Poly Haven](https://polyhaven.com/models) — Licença: [CC0 1.0 Universal (Public Domain Dedication)](https://polyhaven.com/license).

| Diretório em `assets/village/polyhaven/` | Modelo | Autoria Registrada (Poly Haven) | Licença | Uso no Vilarejo |
| :--- | :--- | :--- | :--- | :--- |
| `wine_barrel_01/` | `wine_barrel_01_1k.gltf` + `.bin` + `wine_barrel_01_diff_1k.jpg` | **James Ray Cock** | **CC0 1.0** | Barris de madeira estáticos e dinâmicos (empurráveis pelo jogador) na praça, forja, mercado e interior do Longhouse. |
| `wooden_crate_01/` | `wooden_crate_01_1k.gltf` + `.bin` + `wooden_crate_01_diff_1k.jpg` | **James Ray Cock** | **CC0 1.0** | Caixas de carga de madeira estáticas e dinâmicas (empurráveis) ao longo da estrada, armazéns e mercado. |
| `wooden_table_02/` | `wooden_table_02_1k.gltf` + `.bin` + `wooden_table_02_diff_1k.jpg` | **Serhii Khromov** | **CC0 1.0** | Mesas rústicas de madeira no salão interno do Longhouse e nas áreas externas das cabanas. |
| `wooden_stool_01/` | `wooden_stool_01_1k.gltf` + `.bin` + `wooden_stool_01_diff_1k.jpg` | **Kuutti Siitonen** | **CC0 1.0** | Banquetas de madeira ao redor das mesas e da lareira do Longhouse (incluindo banquetas dinâmicas). |
| `wooden_bucket_01/` | `wooden_bucket_01_1k.gltf` + `.bin` + `wooden_bucket_01_diff_1k.jpg` | **James Ray Cock** | **CC0 1.0** | Baldes cotidianos de madeira junto ao poço central, forja e cabanas. |
| `wooden_bowl_01/` | `wooden_bowl_01_1k.gltf` + `.bin` + `wooden_bowl_01_diff_1k.jpg` | **Oliver Harries** | **CC0 1.0** | Tigelas e utensílios domésticos sobre as mesas do salão do Longhouse e bancas da praça. |
| `stone_fire_pit/` | `stone_fire_pit_1k.gltf` + `.bin` + `stone_fire_pit_diff_1k.jpg` | **Sebastian Platen** | **CC0 1.0** | Fogueiras de pedra na praça central, no acampamento e na lareira interna do Longhouse. |

---

## 3. Modelos 3D Modulares — Kenney.nl (**CC0 1.0 Universal**)

Origem: [Kenney Game Assets](https://kenney.nl/assets) (*Fantasy Town Kit*, *Nature Kit*, *Castle Kit*, *Pirate Kit*) via espelhos GitHub (`shorepine/kenney`, `Hidencod/tge-assets`) — Licença: [CC0 1.0 Universal (Public Domain)](https://creativecommons.org/publicdomain/zero/1.0/).

| Arquivo em `assets/village/kenney/` | Pacote Original | Autoria | Licença | Uso no Vilarejo |
| :--- | :--- | :--- | :--- | :--- |
| `Textures/colormap.png` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Atlas de textura compartilhado pelas peças do Fantasy Town Kit. |
| `cart.glb` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Carroças de madeira na estrada sul e ao lado do mercado. |
| `fence.glb`, `fence-gate.glb` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Cercas e portões de madeira delimitando lotes, hortas e a estrada do vilarejo. |
| `stall-red.glb`, `stall-green.glb`, `stall-bench.glb` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Bancas de mercado e bancos na praça central do vilarejo. |
| `lantern.glb`, `banner-red.glb` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Postes de lanterna e estandartes junto à praça e entrada do Longhouse. |
| `windmill.glb`, `fountain-round.glb` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Moinho na colina oeste e estrutura ornamental de pedra. |
| `rock-large.glb`, `rock-small.glb`, `rock-wide.glb` | Fantasy Town Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Formações rochosas secundárias ao redor das encostas. |
| `tree-pinetalla-detailed.glb`, `tree-pinedefaulta.glb`, `chest.glb`, `bridge-straight.glb` | Nature / Pirate / Castle Kit | **Kenney Vleugels (Kenney.nl)** | **CC0 1.0** | Modelos suplementares CC0 disponíveis no diretório para substituição imediata via `.scene`. |

---

## 4. Modelos 3D Arquitetônicos e Naturais Nórdicos — AGI Engine (**CC0 1.0 Universal**)

Gerados deterministicamente no formato padrão **glTF 2.0 Binário (`.glb`)** com texturas PNG embarcadas por `VillageAssetBuilder` em `assets/village/models/` para fornecer arquitetura medieval nórdica coesa (incluindo interior acessível), vegetação boreal, rochas graníticas, santuário rúnico e relevo do vale:

| Arquivo em `assets/village/models/` | Autoria | Licença | Descrição |
| :--- | :--- | :--- | :--- |
| `nordic_longhouse.glb` | **AGI Engine Project** | **CC0 1.0** | Salão comunal nórdico (*Jarl's Longhouse*, 14 × 9 × 6,8 m) com interior totalmente acessível pela porta sul, piso de tábuas, 4 pilares internos, caibros, lareira central e cumeeira esculpida. |
| `nordic_cottage_a.glb`, `nordic_cottage_b.glb` | **AGI Engine Project** | **CC0 1.0** | Casas medievais nórdicas de madeira e pedra com chaminé, vigas aparentes e telhado inclinado de ripas. |
| `nordic_blacksmith.glb` | **AGI Engine Project** | **CC0 1.0** | Forja de ferreiro coberta com fornalha de pedra, chaminé, bigorna e alpendre acessível. |
| `nordic_watchtower.glb` | **AGI Engine Project** | **CC0 1.0** | Torre de vigia nórdica (11,2 m de altura) guardando a estrada sul do vilarejo. |
| `nordic_well.glb` | **AGI Engine Project** | **CC0 1.0** | Poço de pedra central com cobertura de madeira na praça do vilarejo. |
| `nordic_pine_tall.glb`, `nordic_pine_medium.glb` | **AGI Engine Project** | **CC0 1.0** | Pinheiros boreais em múltiplas camadas com texturas de casca e agulhas. |
| `nordic_boulder.glb` | **AGI Engine Project** | **CC0 1.0** | Matacões de granito nórdico com musgo. |
| `nordic_runestone_altar.glb`, `nordic_runestone_pillar.glb` | **AGI Engine Project** | **CC0 1.0** | Altar arcano e monolitos rúnicos esculpidos no Círculo Sagrado Leste (área preparada para futuras interações mágicas da *Arcana*). |
| `nordic_terrain.glb`, `nordic_mountains.glb`, `nordic_plaza.glb`, `nordic_road_segment.glb` | **AGI Engine Project** | **CC0 1.0** | Malha de terreno do vale (180 × 180 m com variação real de altura), anel de montanhas nevadas ao fundo e calçamento da praça/estradas. |

---

## 5. First Playable — Living Village (2026-11-30): Poly Haven, retexturização e kit

Baixados pela API pública do Poly Haven (`api.polyhaven.com`, sem login) em 2026-11-30; licença de todos: [CC0 1.0](https://polyhaven.com/license). Autoria conforme a página de cada asset. Os modelos foram convertidos offline (Blender 5.3, importador e exportador glTF do próprio Blender) para GLB só com a cor base, o único mapa que o motor lê; os de vegetação e mobília com muitos triângulos foram dizimados. Scripts e como refazer: [tools/art/README.md](../tools/art/README.md).

### Modelos (`assets/village/ph/`)

| Arquivo | Origem | Autoria | Licença | Transformação |
| :-- | :-- | :-- | :-- | :-- |
| `ph/fern_a.glb` | [Fern 02](https://polyhaven.com/a/fern_02) (fern_02_b) | Rob Tuytel, Rico Cilliers | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/fern_b.glb` | [Fern 02](https://polyhaven.com/a/fern_02) (fern_02_c) | Rob Tuytel, Rico Cilliers | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/shrub_a.glb` | [Shrub 02](https://polyhaven.com/a/shrub_02) (shrub_02_a) | Rico Cilliers | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/shrub_b.glb` | [Shrub 02](https://polyhaven.com/a/shrub_02) (shrub_02_b) | Rico Cilliers | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/shrub_c.glb` | [Shrub 02](https://polyhaven.com/a/shrub_02) (shrub_02_c) | Rico Cilliers | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/shrub_d.glb` | [Shrub 02](https://polyhaven.com/a/shrub_02) (shrub_02_d) | Rico Cilliers | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/grass_clump_a.glb` | [Grass Medium 02](https://polyhaven.com/a/grass_medium_02) (grass_medium_02_d) | Rico Cilliers | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/grass_clump_b.glb` | [Grass Medium 02](https://polyhaven.com/a/grass_medium_02) (grass_medium_02_e) | Rico Cilliers | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/rock_moss_02.glb` | [Rock Moss Set 01](https://polyhaven.com/a/rock_moss_set_01) (rock_moss_set_01_rock02) | Kless Gyzen | CC0 1.0 | até 1500 triângulos, cor base 1024 px |
| `ph/rock_moss_03.glb` | [Rock Moss Set 01](https://polyhaven.com/a/rock_moss_set_01) (rock_moss_set_01_rock03) | Kless Gyzen | CC0 1.0 | até 1500 triângulos, cor base 1024 px |
| `ph/rock_moss_05.glb` | [Rock Moss Set 01](https://polyhaven.com/a/rock_moss_set_01) (rock_moss_set_01_rock05) | Kless Gyzen | CC0 1.0 | até 1500 triângulos, cor base 1024 px |
| `ph/rock_moss_07.glb` | [Rock Moss Set 02](https://polyhaven.com/a/rock_moss_set_02) (rock_moss_set_02_rock07) | Kless Gyzen | CC0 1.0 | até 1200 triângulos, cor base 1024 px |
| `ph/rock_moss_09.glb` | [Rock Moss Set 02](https://polyhaven.com/a/rock_moss_set_02) (rock_moss_set_02_rock09) | Kless Gyzen | CC0 1.0 | até 1200 triângulos, cor base 1024 px |
| `ph/rock_moss_11.glb` | [Rock Moss Set 02](https://polyhaven.com/a/rock_moss_set_02) (rock_moss_set_02_rock11) | Kless Gyzen | CC0 1.0 | até 1200 triângulos, cor base 1024 px |
| `ph/stump_a.glb` | [Tree Stump 01](https://polyhaven.com/a/tree_stump_01) | Rob Tuytel | CC0 1.0 | até 2000 triângulos, cor base 1024 px |
| `ph/stump_b.glb` | [Tree Stump 02](https://polyhaven.com/a/tree_stump_02) | Rob Tuytel | CC0 1.0 | até 2000 triângulos, cor base 1024 px |
| `ph/fallen_log.glb` | [Dead Tree Trunk](https://polyhaven.com/a/dead_tree_trunk) | Rob Tuytel | CC0 1.0 | até 2000 triângulos, cor base 1024 px |
| `ph/dry_branches.glb` | [Dry Branches Medium 01](https://polyhaven.com/a/dry_branches_medium_01) | Rico Cilliers | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/nettle.glb` | [Nettle Plant](https://polyhaven.com/a/nettle_plant) (nettle_plant_tall_a_LOD0) | Rob Tuytel, Rico Cilliers | CC0 1.0 | até 2000 triângulos, cor base 512 px |
| `ph/barrel_a.glb` | [Barrel_01](https://polyhaven.com/a/Barrel_01) | Jorge Camacho | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/barrel_c.glb` | [Barrel 03](https://polyhaven.com/a/barrel_03) | Serhii Khromov | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/barrel_d.glb` | [Wooden Barrels 01](https://polyhaven.com/a/wooden_barrels_01) (wooden_barrels_01_barrel01) | James Ray Cock | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/crate.glb` | [Wooden Crate 02](https://polyhaven.com/a/wooden_crate_02) | James Ray Cock, Jurita Burger | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/bowl.glb` | [Wooden Bowl 02](https://polyhaven.com/a/wooden_bowl_02) | Kuutti Siitonen | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/cutting_board.glb` | [Wooden Cutting Board](https://polyhaven.com/a/wooden_cutting_board) | Kuutti Siitonen | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/plate.glb` | [Carved Wooden Plate](https://polyhaven.com/a/carved_wooden_plate) | Jan Martens | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/jug.glb` | [Jug 01](https://polyhaven.com/a/jug_01) | Kuutti Siitonen | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/metal_jug.glb` | [Metal Jug](https://polyhaven.com/a/metal_jug) | Anzor Lezhava | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/goblets.glb` | [Brass Goblets](https://polyhaven.com/a/brass_goblets) | Tina | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/pot.glb` | [Brass Pot 01](https://polyhaven.com/a/brass_pot_01) | Rico Cilliers | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/candleholder.glb` | [Brass Candleholders](https://polyhaven.com/a/brass_candleholders) (brass_candleholder_02) | Tina | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/candlestick.glb` | [Wooden Candlestick](https://polyhaven.com/a/wooden_candlestick) | Josh Dean | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/chandelier.glb` | [Lantern Chandelier 01](https://polyhaven.com/a/lantern_chandelier_01) | Kirill Sannikov | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/table_round.glb` | [Round Wooden Table 01](https://polyhaven.com/a/round_wooden_table_01) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 1024 px |
| `ph/table_small.glb` | [Small Wooden Table 01](https://polyhaven.com/a/small_wooden_table_01) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/chair.glb` | [Wooden Chair 01](https://polyhaven.com/a/WoodenChair_01) | Jake Mobley | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/stool.glb` | [Wooden Stool 02](https://polyhaven.com/a/wooden_stool_02) | Kuutti Siitonen | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/stool_folding.glb` | [Folding Wooden Stool](https://polyhaven.com/a/folding_wooden_stool) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/bench.glb` | [Painted Wooden Bench](https://polyhaven.com/a/painted_wooden_bench) | Kirill Sannikov | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/stool_painted.glb` | [Painted Wooden Stool](https://polyhaven.com/a/painted_wooden_stool) | Kirill Sannikov | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/shelves_painted.glb` | [Painted Wooden Shelves](https://polyhaven.com/a/painted_wooden_shelves) | Kirill Sannikov | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/cabinet.glb` | [Painted Wooden Cabinet](https://polyhaven.com/a/painted_wooden_cabinet) | Kirill Sannikov | CC0 1.0 | até 4000 triângulos, cor base 1024 px |
| `ph/chest.glb` | [Treasure Chest](https://polyhaven.com/a/treasure_chest) | Rico Cilliers | CC0 1.0 | até 5000 triângulos, cor base 1024 px |
| `ph/spinning_wheel.glb` | [Spinning Wheel 01](https://polyhaven.com/a/spinning_wheel_01) | Sofia Pahaoja | CC0 1.0 | até 6000 triângulos, cor base 512 px |
| `ph/basket_a.glb` | [Wicker Basket 01](https://polyhaven.com/a/wicker_basket_01) | Kuutti Siitonen | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/basket_b.glb` | [Wicker Basket 02](https://polyhaven.com/a/wicker_basket_02) | Kuutti Siitonen | CC0 1.0 | até 3000 triângulos, cor base 512 px |
| `ph/cheese_box.glb` | [CheeseBox_01](https://polyhaven.com/a/CheeseBox_01) | Gabriel Radić | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/broom.glb` | [Wooden Broom](https://polyhaven.com/a/wooden_broom) | Balen | CC0 1.0 | até 2000 triângulos, cor base 512 px |
| `ph/ladder.glb` | [Wooden Ladder](https://polyhaven.com/a/wooden_ladder) | Miroslav Turura | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/bull_skull.glb` | [Bull Head](https://polyhaven.com/a/bull_head) | Tina | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/ceramic_pot.glb` | [Ceramic Pot](https://polyhaven.com/a/ceramic_pot) | Aron Łyczek | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/vase.glb` | [Antique Ceramic Vase 01](https://polyhaven.com/a/antique_ceramic_vase_01) | James Ray Cock | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/planter.glb` | [Planter Box 01](https://polyhaven.com/a/planter_box_01) | James Ray Cock | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/axe.glb` | [Wooden Axe](https://polyhaven.com/a/wooden_axe) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/axe_b.glb` | [Wooden Axe 02](https://polyhaven.com/a/wooden_axe_02) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/hatchet.glb` | [Hatchet](https://polyhaven.com/a/hatchet) | James Ray Cock, Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/sledgehammer.glb` | [Sledgehammer 01](https://polyhaven.com/a/sledgehammer_01) | Dylan Guzman | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/hammer.glb` | [Cross Pein Hammer](https://polyhaven.com/a/cross_pein_hammer) | Tics | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/mallet.glb` | [Wooden Hammer 01](https://polyhaven.com/a/wooden_hammer_01) | James Ray Cock | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/handsaw.glb` | [Handsaw Wood](https://polyhaven.com/a/handsaw_wood) | Konrad Szałankiewicz | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/spade.glb` | [Rusted Spade 01](https://polyhaven.com/a/rusted_spade_01) | Blemonade | CC0 1.0 | até 2000 triângulos, cor base 512 px |
| `ph/shield.glb` | [Kite Shield](https://polyhaven.com/a/kite_shield) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/mace.glb` | [Ornate Medieval Mace](https://polyhaven.com/a/ornate_medieval_mace) | Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/war_hammer.glb` | [Ornate War Hammer](https://polyhaven.com/a/ornate_war_hammer) | James Ray Cock, Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/estoc.glb` | [Antique Estoc](https://polyhaven.com/a/antique_estoc) | James Ray Cock, Ulan Cabanilla | CC0 1.0 | até 4000 triângulos, cor base 512 px |
| `ph/lens.glb` | [Magnifying Glass 01](https://polyhaven.com/a/magnifying_glass_01) | Nazar Borodavka | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/apple.glb` | [Food Apple 01](https://polyhaven.com/a/food_apple_01) | Oliver Harries | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/onion.glb` | [Yellow Onion](https://polyhaven.com/a/yellow_onion) | Kuutti Siitonen | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/turnip.glb` | [Sweet Potato](https://polyhaven.com/a/sweet_potato) | Jan Martens | CC0 1.0 | até 4000 triângulos, cor base 256 px |
| `ph/pears.glb` | [Pears Asian 01](https://polyhaven.com/a/food_pears_asian_01) | Amal Kumar | CC0 1.0 | até 2000 triângulos, cor base 256 px |

### Texturas (`assets/village/art/tex/`)

| Arquivo | Origem | Autoria | Licença |
| :-- | :-- | :-- | :-- |
| `art/tex/aerial_rocks_02_diff_1k.jpg` | [Aerial Rocks 02](https://polyhaven.com/a/aerial_rocks_02) | Rob Tuytel | CC0 1.0 |
| `art/tex/brown_leather_albedo_1k.jpg` | [Brown Leather](https://polyhaven.com/a/brown_leather) | Rob Tuytel | CC0 1.0 |
| `art/tex/castle_wall_slates_diff_1k.jpg` | [Castle Wall Slates](https://polyhaven.com/a/castle_wall_slates) | Rob Tuytel | CC0 1.0 |
| `art/tex/cobblestone_floor_08_diff_1k.jpg` | [Cobblestone Floor 08](https://polyhaven.com/a/cobblestone_floor_08) | Rob Tuytel | CC0 1.0 |
| `art/tex/dark_planks_diff_1k.jpg` | [Dark Planks](https://polyhaven.com/a/dark_planks) | Rob Tuytel | CC0 1.0 |
| `art/tex/grass_ground_diff_1k.jpg` | [Grass Ground](https://polyhaven.com/a/grass_ground) | Charlotte Baglioni | CC0 1.0 |
| `art/tex/grass_path_2_diff_1k.jpg` | [Grass Path 2](https://polyhaven.com/a/grass_path_2) | Rob Tuytel | CC0 1.0 |
| `art/tex/medieval_wood_diff_1k.jpg` | [Medieval Wood](https://polyhaven.com/a/medieval_wood) | Rob Tuytel | CC0 1.0 |
| `art/tex/mossy_stone_wall_diff_1k.jpg` | [Mossy Stone Wall](https://polyhaven.com/a/mossy_stone_wall) | Amal Kumar | CC0 1.0 |
| `art/tex/old_stone_wall_diff_1k.jpg` | [Old Stone Wall](https://polyhaven.com/a/old_stone_wall) | Charlotte Baglioni | CC0 1.0 |
| `art/tex/old_wooden_floor_02_diff_1k.jpg` | [Old Wooden Floor 02](https://polyhaven.com/a/old_wooden_floor_02) | Charlotte Baglioni, Jenelle van Heerden | CC0 1.0 |
| `art/tex/pine_bark_diff_1k.jpg` | [Pine Bark](https://polyhaven.com/a/pine_bark) | Dimitrios Savva | CC0 1.0 |
| `art/tex/reed_roof_03_diff_1k.jpg` | [Reed Roof 03](https://polyhaven.com/a/reed_roof_03) | Rob Tuytel | CC0 1.0 |
| `art/tex/reed_roof_04_diff_1k.jpg` | [Reed Roof 04](https://polyhaven.com/a/reed_roof_04) | Rob Tuytel | CC0 1.0 |
| `art/tex/roof_planks_diff_1k.jpg` | [Roof Planks](https://polyhaven.com/a/roof_planks) | Rob Tuytel | CC0 1.0 |
| `art/tex/roof_slates_02_diff_1k.jpg` | [Roof Slates 02](https://polyhaven.com/a/roof_slates_02) | Rob Tuytel | CC0 1.0 |
| `art/tex/rough_wood_diff_1k.jpg` | [Rough Wood](https://polyhaven.com/a/rough_wood) | Rob Tuytel | CC0 1.0 |
| `art/tex/rustic_stone_wall_diff_1k.jpg` | [Rustic Stone Wall](https://polyhaven.com/a/rustic_stone_wall) | Dimitrios Savva | CC0 1.0 |
| `art/tex/thatch_roof_angled_diff_1k.jpg` | [Thatch Roof Angled](https://polyhaven.com/a/thatch_roof_angled) | Rob Tuytel, Dimitrios Savva | CC0 1.0 |
| `art/tex/weathered_brown_planks_diff_1k.jpg` | [Weathered Brown Planks](https://polyhaven.com/a/weathered_brown_planks) | Dimitrios Savva, Rico Cilliers | CC0 1.0 |
| `art/tex/weathered_planks_diff_1k.jpg` | [Weathered Planks](https://polyhaven.com/a/weathered_planks) | Dario Barresi, Dimitrios Savva | CC0 1.0 |
| `art/tex/wood_planks_dirt_diff_1k.jpg` | [Wood Planks Dirt](https://polyhaven.com/a/wood_planks_dirt) | Rob Tuytel | CC0 1.0 |

Derivadas (geradas pelos scripts de `tools/art/` a partir das acima; as dos itens estão na linha de `items.py` abaixo): `awning_green.jpg`, `awning_red.jpg`, `banner_red.jpg`, `fir_branch_card.png`, `flame_card.png`, `herb_bundle.jpg`, `sack_hessian2.jpg`, `sail_hessian.jpg`, `wooden_lantern_01_wooden_lantern_01_diff.jpg`, `wooden_lantern_01_wooden_lantern_01_glass_diff-wooden_lantern_01_glass_opacity.jpg`

### Obras derivadas do projeto (CC0 1.0, AGI Engine Project)

| Arquivo | O que é |
| :-- | :-- |
| `art/longhouse.gltf`, `cottage_a`, `cottage_b`, `blacksmith`, `well`, `watchtower`, `mill_tower`, `plaza`, `road`, `terrain`, `mountains`, `boulder` | Os mesmos triângulos de `models/nordic_*.glb` (seção 4) com materiais trocados pelas fotografias acima e UV em metros (projeção em caixa); o terreno ganha variação de cor por vértice. Os colisores do `.scene` não mudaram. |
| `art/rock_large.gltf`, `art/rock_wide.gltf` | Geometria das rochas da Kenney (seção 3, CC0) com a textura `aerial_rocks_02`. |
| `art/fir_tall.gltf`, `fir_medium`, `fir_young` | Coníferas de jogo: tronco com a casca `pine_bark` (o trecho de baixo é exatamente o cone colisor do `.scene`) e galhos em cartões com recorte alfa. O cartão `tex/fir_branch_card.png` é uma renderização lateral (Workbench, só albedo) do modelo [Fir Sapling](https://polyhaven.com/a/fir_sapling) (Rob Tuytel, Rico Cilliers, CC0). |
| `art/stall_a`, `stall_b`, `fence_rail`, `fence_gate_rail`, `lantern_post`, `cart`, `banner`, `mill_sails`, `woodpile`, `grindstone`, `trough`, `counter`, `sacks`, `herb_rack`, `fire` | Peças montadas de primitivas no Blender com as texturas acima; tecidos tingidos (`awning_*`, `banner_red`, `sail_hessian`, `sack_hessian2`, `herb_bundle`) a partir de [Rough Linen](https://polyhaven.com/a/rough_linen) e [Hessian 230](https://polyhaven.com/a/hessian_230) (colormass, Rico Cilliers). `lantern_post` inclui o modelo [Wooden Lantern 01](https://polyhaven.com/a/wooden_lantern_01). `tex/flame_card.png` é procedural. |
| `art/sword.gltf` (a espada na mão) e `art/item_*.gltf` (os 20 itens do chão) | Feitos por `tools/art/items.py` no Blender: espada de lâmina lenticular com sulco, guarda curva, empunhadura de couro enrolado e pomo em roda, nas medidas de `combat::BladeShape`; espadas, elmo de nasal, gorro de couro, peitoral, gibão, manto dobrado, manoplas, botas, quatro frascos de vidro com rolha e lacre, pão, lingotes, bolsa e bigorna, cada um deitado como repousaria. `item_axe` e `item_mace` são `ph/axe.glb` e `ph/mace.glb` (acima) deitados; `item_dagger` é [Ornate Medieval Dagger](https://polyhaven.com/a/ornate_medieval_dagger) (Sofia Pahaoja, CC0), dizimado a 2500 triângulos, com sua cor base `tex/ornate_medieval_dagger_diff_1k.jpg`. Texturas derivadas: metais `steel`, `old_steel`, `iron`, `fitting`, `bronze`, `ingot`, `anvil_face` (luz e sombra de [Rusty Metal 02](https://polyhaven.com/a/rusty_metal_02), Rob Tuytel, CC0, recoloridas); couros `dark_leather`, `grip_leather` (Brown Leather tingido); tecidos `undyed_linen`, `twine`, `cloak_blue`, `cloak_trim`, `crumb` (Rough Linen tingido); procedurais `bread_crust`, `cork`, `item_potion_*_glass`. |

---

## 6. First Playable — os habitantes (`assets/village/people/`)

Os cinco habitantes do vilarejo (`npc_*.glb`) e as oito pessoas do pátio social (`yard_*.glb`, desde a segunda iteração do First Playable; antes eram caixas): humanos estáticos em pose natural, preparados offline por `tools/art/mh_build.py`, script do projeto que lê só **dados**: nenhum código do MakeHuman ou do MPFB foi executado nem é distribuído. Cada GLB junta corpo, olhos, sobrancelhas, cílios, cabelo, roupas e, quando há, um adereço modelado no Blender. As roupas foram ajustadas ao corpo pelos dados `.mhclo`, posadas por esqueleto (cinemática direta, pesos lineares) e congeladas numa malha estática. **Alterações sobre os originais:** encaixe e pose, cores tingidas e, nas peças marcadas com \*, o tecido estampado substituído por uma fotografia CC0 do Poly Haven (Rough Linen, Caban, Poly Wool Herringbone, Wool Boucle, Knitted Fleece, Brown Leather, Fabric Leather 01), mantendo o recorte alfa original.

### 6.1 Base (CC0 1.0)

| Dado | Origem | Licença |
| :-- | :-- | :-- |
| Malha base, alvos de forma (macrodetails), esqueleto `game_engine` e pesos | [makehumancommunity/mpfb2](https://github.com/makehumancommunity/mpfb2) v2.0.18, pasta `src/mpfb/data` (`LICENSE.ASSETS.md`) | CC0 1.0 |
| Olhos `low-poly` e materiais, `eyebrow001`, `eyelashes01`, cabelos `short01`, `short02`, `short03`, `short04`, `bob02`, `ponytail01`, `braid01`; peles `young_caucasian_female`, `young_caucasian_female2`, `young_caucasian_male`, `middleage_caucasian_female`, `middleage_caucasian_male`, `old_caucasian_female` | [MakeHuman system assets](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html) ("explicitly released as CC0 in september 2020", no próprio arquivo) | CC0 1.0 |

### 6.2 Peças por personagem

| NPC | Pele | Roupas e corpo | Licenças |
| :-- | :-- | :-- | :-- |
| Eirik (ferreiro) | `jartur69_middleage_slavic_male_with_genitals_and_beard` (jartur69, pacote [skins02](https://static.makehumancommunity.org/assets/assetpacks/skins02.html)) | `toigo_wool_pants`\* (MargaretToigo/MRT, pants01), `elvs_male_boho_top1` (Elvaerwyn, shirts02), `toigo_ankle_boots_male` (MRT, shoes01), `elvs_scruffy_beard1` (Elvaerwyn, bodyparts06) | CC0; **CC BY** (Elvaerwyn) |
| Ragnhild (estalajadeira) | `onlytheghosts_middle_aged_eurasian_female` (OnlyTheGhosts, skins01) | `elvs_ruffle_sleeve_peasant_blouse_1`\* (Elvaerwyn, shirts03), `toigo_bodice-style_top`\* (MRT, shirts01), `toigo_long_full_skirt`\* (MRT, skirts01), `toigo_ankle_boots_female` (MRT, shoes01) | CC0; **CC BY** (Elvaerwyn) |
| Torvald (guarda) | `toigo_light_skin_male_freckles` (MargaretToigo, skins02) | `rehmanpolanski_viking_pants`, `_tunic`, `_boots` (Rehman Polanski, suits02), `rehmanpolanski_beard_viking` (Rehman Polanski, bodyparts05); lança modelada no projeto | CC0 |
| Solveig (herbalista) | `onlytheghosts_old_eurasian_female` (OnlyTheGhosts, skins01) | `janexx_old_female_sweater`\* (janexx, shirts02), `toigo_long_full_skirt`\*, `toigo_ankle_boots_female` (MRT) | CC0; **CC BY** (janexx) |
| Halvard (estudioso) | `onlytheghosts_old_eurasian_male` (OnlyTheGhosts, skins02) | `donitz_monk_robe` (Donitz, suits02), `toigo_ankle_boots_male` (MRT), `culturalibre_faun_beard` (culturalibre, bodyparts05); livro modelado no projeto | CC0 |
| Pátio social: Ingrid (guarda), Ulf (fora da lei) | `young_caucasian_female`, `middleage_caucasian_male` (sistema) | `rehmanpolanski_viking_pants`, `_tunic`\*, `_boots`; Ulf com `elvs_scruffy_beard1`; lança de Ingrid modelada no projeto | CC0; **CC BY** (Elvaerwyn, Ulf) |
| Pátio social: Leif (aldeão), Bjorn (ferreiro) | `young_caucasian_male` (sistema), `jartur69_old_slavic_male_with_genitals_and_beard` (jartur69, skins02) | `toigo_wool_pants`\*, `elvs_male_boho_top1`\*, `toigo_ankle_boots_male`; Bjorn com `rehmanpolanski_beard_viking` | CC0; **CC BY** (Elvaerwyn) |
| Pátio social: Astrid, Sigrid, Tove (aldeãs) | `onlytheghosts_young_eurasian_female` (OnlyTheGhosts, skins01), `middleage_caucasian_female`, `young_caucasian_female2` (sistema) | `elvs_ruffle_sleeve_peasant_blouse_1`\*, `toigo_bodice-style_top`\* (Astrid), `toigo_long_full_skirt`\*, `toigo_ankle_boots_female` | CC0; **CC BY** (Elvaerwyn) |
| Pátio social: Hilda (aldeã ferida) | `old_caucasian_female` (sistema) | `janexx_old_female_sweater`\*, `toigo_long_full_skirt`\*, `toigo_ankle_boots_female` | CC0; **CC BY** (janexx) |

Todos os pacotes: [MakeHuman Community — Asset Packs](https://static.makehumancommunity.org/assets/assetpacks.html), baixados em 2026-11-30. O `janexx_old_female_sweater` traz "CC0, author unknown" no arquivo e "CC-BY, janexx" no pacote: tratado como CC BY, com crédito. Itens cujo arquivo diz "AGPL3 (see also ... license exception)" (cabeçalho padrão do MakeClothes) embora o pacote os declare CC0 ou CC-BY foram **evitados**, para não deixar licença ambígua.

### 6.3 Créditos obrigatórios (CC BY)

Devem acompanhar o jogo (tela ou arquivo de créditos da distribuição):

- "Male boho top 1", "Scruffy beard 1" e "Ruffle sleeve peasant blouse 1" por **Elvaerwyn**, via MakeHuman Community asset repository, licença CC BY. Alterados: ajustados a outro corpo, posados, tingidos; a blusa com o tecido substituído.
- "Old female sweater" por **janexx**, via MakeHuman Community asset repository, licença CC BY. Alterado: ajustado, posado, tecido substituído e tingido.

Pendência: confirmar a versão exata da CC BY declarada pelo repositório de assets do MakeHuman (os pacotes dizem apenas "CC-BY").

## 7. The Northern Valley (2026-11-30/12-01): o mundo do jogo (`assets/valley/`)

Tudo aqui é CC0 1.0 ou obra derivada do projeto sobre fontes CC0. Nenhum asset de
jogo comercial, nenhuma licença NC/ND, nenhum CC BY novo. Ferramentas que produziram
cada arquivo: [`tools/valley`](../tools/valley/README.md).

### 7.1 Poly Haven (CC0 1.0, <https://polyhaven.com/license>), baixados por `tools/art/fetch.js`

| Asset | Autoria | Onde entra |
| --- | --- | --- |
| [Leafy Grass](https://polyhaven.com/a/leafy_grass) | Charlotte Baglioni | prado e turfa (`tex/ground_*.jpg`, `gen/bldtex/turf.jpg`) |
| [Forest Leaves 04](https://polyhaven.com/a/forest_leaves_04) | Rob Tuytel | chão de agulhas (`tex/ground_near.jpg`) |
| [Stony Dirt Path](https://polyhaven.com/a/stony_dirt_path) | eye-candy.xyz | trilhas (`tex/ground_near.jpg`) |
| [Mossy Rock](https://polyhaven.com/a/mossy_rock) | Rob Tuytel | rocha com líquen (`tex/ground_near.jpg`) |
| [Mud Forest](https://polyhaven.com/a/mud_forest) | eye-candy.xyz | chão de floresta distante (`tex/ground_far.jpg`) |
| [Lichen Rock](https://polyhaven.com/a/lichen_rock) | Rico Cilliers | montanhas e pedras eretas (`tex/ground_far.jpg`, `gen/bldtex/granite.jpg`) |
| [Snow 02](https://polyhaven.com/a/snow_02) | Rob Tuytel | neve dos picos (`tex/ground_far.jpg`) |
| [Rough Wood](https://polyhaven.com/a/rough_wood) | Rob Tuytel | toras, varas (`gen/bldtex/log*.jpg`, `pole.jpg`) |
| [Weathered Planks](https://polyhaven.com/a/weathered_planks) | Dario Barresi, Dimitrios Savva | tábuas, portas, empenas (`gen/bldtex/plank*.jpg`) |
| [Weathered Brown Planks](https://polyhaven.com/a/weathered_brown_planks) | Dimitrios Savva, Rico Cilliers | soalho da taverna (`gen/bldtex/floor.jpg`) |
| [Mossy Stone Wall](https://polyhaven.com/a/mossy_stone_wall) | Amal Kumar | fundações (`gen/bldtex/stone.jpg`) |
| [Old Stone Wall](https://polyhaven.com/a/old_stone_wall) | Charlotte Baglioni | forja, chaminés, fuligem (`gen/bldtex/stone_dry.jpg`, `soot.jpg`) |
| [Dark Planks](https://polyhaven.com/a/dark_planks) | Rob Tuytel | molduras (`gen/bldtex/dark.jpg`) |
| [Pine Bark](https://polyhaven.com/a/pine_bark) | Dimitrios Savva | toras da fogueira (`gen/bldtex/bark.jpg`, `char.jpg`) |
| [Fir Tree 01](https://polyhaven.com/a/fir_tree_01) | Rob Tuytel, Rico Cilliers | as três vistas `tex/tree_fir_*.png` (render do modelo) |
| [Pine Tree 01](https://polyhaven.com/a/pine_tree_01) | Rob Tuytel, Rico Cilliers | `tex/tree_pine_*.png` (render do modelo) |
| [Fern 02](https://polyhaven.com/a/fern_02), [Nettle Plant](https://polyhaven.com/a/nettle_plant), [Shrub 02](https://polyhaven.com/a/shrub_02), [Shrub 04](https://polyhaven.com/a/shrub_04) | Rob Tuytel, Rico Cilliers | fileira de baixo de `tex/plants.png` (render) |
| [Kloppenheim 06 (Pure Sky)](https://polyhaven.com/a/kloppenheim_06_puresky) | Greg Zaal (original), Jarod Guest (céu) | `tex/sky.jpg` (metade de cima do panorama tonemapped; um avião apagado por `sky_cleanup.py`) |
| [Wooden Table 01](https://polyhaven.com/a/WoodenTable_01) | Ethan Place | `props/table_long.glb` |
| [Wooden Table 03](https://polyhaven.com/a/WoodenTable_03) | Gabriel Radić | `props/table_work.glb` |
| [Round Wooden Table 02](https://polyhaven.com/a/round_wooden_table_02) | Ulan Cabanilla | `props/table_round_small.glb` |
| [Wooden Bucket 02](https://polyhaven.com/a/wooden_bucket_02) | James Ray Cock | `props/bucket.glb` |
| [Lantern 01](https://polyhaven.com/a/Lantern_01) | Rajil Jose Macatangay | `props/lantern.glb` |
| [Wooden Spoon](https://polyhaven.com/a/wooden_spoon) | Ronnie Barter | `props/spoon.glb` |
| [Barrel 02](https://polyhaven.com/a/Barrel_02) | Jorge Camacho | `props/barrel_b.glb` |

Os `props/*.glb` foram convertidos no First Playable por `tools/art/ph_convert.py`
(só cor base, dizimados). O vale também usa os modelos de `assets/village/ph`, `art` e
`people` (seções 5 e 6), pelo mesmo caminho relativo.

### 7.2 Sons — OpenGameArt.org (CC0 1.0), convertidos por `tools/valley/valley_sounds.py`

| Arquivo | Fonte | Autoria |
| --- | --- | --- |
| `sound/forest.wav` | [Forest Ambience](https://opengameart.org/content/forest-ambience) | TinyWorlds |
| `sound/meadow.wav` | [Birds and Wind - Ambient](https://opengameart.org/content/birds-and-wind-ambient-birds-wind-and-synth) (só a versão ambiente) | Spring |
| `sound/wind.wav` | [Windy ambient noise](https://opengameart.org/content/windy-ambient-noise) | Some Weirdo |
| `sound/hearth.wav`, `sound/forge.wav` | [Fireplace Sound loop](https://opengameart.org/content/fireplace-sound-loop) | PagDev |
| `sound/lake.wav` | [Water Waves](https://opengameart.org/content/water-waves) (de freesound.org/people/transitking, CC0) | transitking |
| `sound/step_earth_*.wav`, `sound/step_stone_*.wav` | [Fantozzi's Footsteps (Grass/Sand & Stone)](https://opengameart.org/content/fantozzis-footsteps-grasssand-stone) (de freesound.org/people/Fantozzi, CC0) | Fantozzi |

A licença de cada página foi conferida em 2026-11-30 (campo *License(s): CC0*).

### 7.3 Obras derivadas do projeto (CC0 1.0, AGI Engine Project)

Geradas pelos scripts de `tools/valley` sobre as fontes acima: o relevo e a sua malha
(`terrain.f32`, `gen/ground_*`, `gen/far_*`), os atlas de chão, as vistas das coníferas
(densificadas e graduadas), a grama desenhada (`plants.png`, fileira de cima), as chamas e
as runas (`flame.png`, `runes.png`: traços originais, não letras de nenhum alfabeto real),
todas as construções e peças `gen/bld_*` (taverna, casas, ferraria, depósito, celeiro, casa
de barcos, pedras eretas, cerca skigard, cais, varal de peixe, fogueira), o céu em cúpula, o
lago, os blocos de floresta e de plantas.
