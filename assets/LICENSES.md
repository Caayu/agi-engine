# AGI Engine — Registro de Origem, Autoria e Licenças de Assets (`v0.5.1+`)

Todos os modelos 3D, texturas e bibliotecas de terceiros utilizados na fundação de assets e no cenário **Nordic Living Village** possuem licenças permissivas e compatíveis com uso comercial (**CC0 1.0 Universal** ou **MIT**). Nenhum asset proprietário foi utilizado.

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

## AGI Motion — personagens rigados e animações (`assets/characters/`)

Numeração deixada de fora de propósito: as seções 5 e 6 pertencem à branch do First Playable, ainda não integrada.

| Arquivo | Origem | Autoria | Licença | Uso e alterações |
| :-- | :-- | :-- | :-- | :-- |
| `cesium_man.glb` | [Khronos glTF-Sample-Assets, CesiumMan](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/CesiumMan) (GLB, baixado em 2026-11-30) | © 2017 Cesium | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode); o logotipo Cesium é marca da Cesium, não coberta pela CC BY | Fixture de importação e skinning (19 juntas, textura, um clipe de caminhada). Sem alterações. Crédito obrigatório: "Cesium Man © 2017 Cesium, CC BY 4.0". Não é personagem do jogo. |
| `rigged_figure.glb` | [Khronos glTF-Sample-Assets, RiggedFigure](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/RiggedFigure) (GLB, baixado em 2026-11-30; idêntico, byte a byte, ao candidato deixado sem commit pelo Codex na worktree `build/worktrees/agi-motion`) | © 2017 Cesium | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode) | Fixture de importação (19 juntas, sem textura). Sem alterações. Crédito obrigatório: "Rigged Figure © 2017 Cesium, CC BY 4.0". |
| `villager.glb` | Montado offline por `tools/art/mh_skinned.py` com o manifesto `tools/art/motion_clips.json` (ver [README_motion](../tools/art/README_motion.md)) a partir dos dados abaixo; M6 em 2026-11-30 | Componentes listados abaixo; montagem, retarget e recorte dos ciclos: AGI Engine Project | Mista: malha, roupas e clipes UAL CC0 1.0; idle do 100STYLE **CC BY 4.0** (crédito obrigatório, abaixo); clipes do CMU sob os termos do CMU Graphics Lab (uso livre, inclusive em produto comercial; **proibido revender os dados**, mesmo convertidos) | Personagem animado do AGI Motion: corpo e roupas do Torvald do First Playable (mesmos dados), **sem** a lança e **sem** pose (a bind pose é o repouso do MakeHuman), com esqueleto `game_engine` (53 ossos) e pele (até 4 influências, renormalizadas); clipes de captura de movimento (idle, caminhada, trote, corrida, sprint) e da UAL (rolamento, ataque, conjuração, salto), a 60 quadros/s. Texturas só de cor base (JPEG 1024 px nas peças sem recorte; PNG 512/256 px em cabelo, barba, sobrancelha, cílios e olhos). Fontes, faixas de quadros e SHA-256 de cada arquivo: `tools/art/motion_clips.json`. |
| ↳ malha base, alvos `macrodetails`, esqueleto `game_engine` e pesos | [makehumancommunity/mpfb2](https://github.com/makehumancommunity/mpfb2) v2.0.18, `src/mpfb/data` (`LICENSE.ASSETS.md`) | MakeHuman Community | CC0 1.0 | Lidos como dados; corpo pelos macros do `npc_torvald.json` (masculino, idade 0,54, músculo 0,72, peso 0,52, altura 0,62: 1,935 m). |
| ↳ pele `toigo_light_skin_male_freckles` | [MakeHuman asset pack skins02](https://static.makehumancommunity.org/assets/assetpacks/skins02.html) | MargaretToigo | CC0 1.0 | Textura reduzida a 1024 px, JPEG. |
| ↳ `rehmanpolanski_viking_pants`, `_tunic`, `_boots`, `rehmanpolanski_beard_viking` | [MakeHuman asset packs suits02 e bodyparts05](https://static.makehumancommunity.org/assets/assetpacks.html) | Rehman Polanski | CC0 1.0 | Encaixe por `.mhclo`, pesos herdados do corpo; barba tingida (0,9; 0,7; 0,5). |
| ↳ cabelo `short04`, olhos `low-poly` (material `blue`), `eyebrow001`, `eyelashes01` | [MakeHuman system assets](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html) | MakeHuman Team | CC0 1.0 | Cabelo tingido (0,75; 0,55; 0,35); texturas reduzidas (512/256 px). |
| ↳ animação `Idle_Loop` (M6) | [100STYLE](https://ianxmason.github.io/100style) (Mason, Starke e Komura, 2022; [Zenodo 8127870](https://zenodo.org/records/8127870)), arquivo `Neutral_ID.bvh` (e `Neutral_FW.bvh` quadros 510–710 só como referência de postura neutra, M6.1) (download individual do autor, 2026-11-30), quadros 895–1195 | Ian Mason | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/legalcode). Crédito obrigatório: "The 100STYLE Dataset - Ian Mason" | Captura Xsens a 60 Hz, 5 s parado. Retargetada do esqueleto Xsens para o `game_engine` (mesmo método da UAL, pares de direção próprios), deriva horizontal removida e centrada, emenda do loop espalhada pelo ciclo (1,2° antes), ajuste vertical do dedo apoiado. Dedos sem dados: mão relaxada entre a aberta e o punho da UAL (desde a M6.1; antes, o punho do `Idle_Loop`). |
| ↳ animações `Walk_Loop`, `Jog_Loop`, `Run_Loop`, `Sprint_Loop` (M6; corrida e sprint trocados na M6.1) | [CMU Graphics Lab Motion Capture Database](http://mocap.cs.cmu.edu/) pela conversão BVH de B. Hahne (cgspeed; [meshula/cmu-mocap](https://github.com/meshula/cmu-mocap), `READMEFIRST.txt`: "no additional restrictions"), arquivos `35_05.bvh` (caminhada), `35_18.bvh` (trote), `09_10.bvh` (corrida, M6.1), `127_07.bvh` (sprint, M6.1), baixados em 2026-11-30; só como referência de postura neutra (nenhum quadro deles é exportado): `16_15.bvh` e `127_04.bvh`. Até a M6: `16_46.bvh` (corrida e base do sprint), fora do arquivo desde a M6.1 | Carnegie Mellon University (sujeitos 9, 16, 35 e 127) | Termos do CMU: "free for all uses… You may include this data in commercially-sold products, but you may not resell this data directly, even in converted form." Agradecimento pedido: "The data used in this project was obtained from mocap.cs.cmu.edu. The database was created with funding from NSF EIA-0196217." | Um ciclo de cada (corrida 09_10 quadros 15–107, sprint 127_07 quadros 34–104, escolhidos pela menor emenda), 120 Hz reamostrados a 60 Hz, retarget como acima (escala pelos comprimentos das pernas; desde a M6.1 tronco, pescoço, cabeça e clavículas tomam como referência a caminhada média da mesma pessoa e os braços são afastados só onde atravessariam o tronco vestido do aldeão), progressão em linha reta removida e centrada, emenda espalhada pelo ciclo. Até a M6 o sprint era adaptação autoral da corrida 16_46 (×1,3 e tronco inclinado); desde a M6.1 é a captura 127_07 sem amplificação. Mãos sem dados úteis: mão relaxada entre a aberta (`A_TPose`) e o punho (`Idle_Loop`) da UAL, quanto fechada por clipe. |
| ↳ animações `Jump_Stand`, `Jump_Run`, `Jump_Run_Mirror` (M6, etapa C) | Mesma base CMU (conversão BVH de B. Hahne), arquivos `16_01.bvh` (sujeito 16, "jump": salto vertical parado, dois pés) e `127_21.bvh` (sujeito 127, "Run Jump Stop Run": salto em corrida, impulso no pé esquerdo), baixados em 2026-11-30; SHA-256 no manifesto | Carnegie Mellon University (sujeitos 16 e 127) | Termos do CMU, como acima (uso livre, inclusive comercial; proibido revender os dados; agradecimento pedido) | Recortes sem loop: 16_01 quadros 96–230 (agachamento, impulso, voo de 0,39 s, aterrissagem e recuperação), 127_21 quadros 40–150 (passada, impulso, voo de 0,44 s, contato); 120 Hz reamostrados a 60 Hz, retarget como acima, deslocamento horizontal ancorado no primeiro quadro. `Jump_Run_Mirror` é o espelho esquerda↔direita de `Jump_Run` (impulso no pé direito). No jogo o voo é lido pela velocidade vertical do controlador e o arco dos quadris da captura é retirado (quem leva o corpo é a cápsula). |
| ↳ animações `Roll`, `Sword_Attack`, `Spell_Simple_Shoot`, `Jump_Start`, `Jump_Loop`, `Jump_Land` (M5: também `Idle_Loop`, `Walk_Loop`, `Jog_Fwd_Loop`, `Sprint_Loop`, substituídos na M6) | [Universal Animation Library \[Standard\]](https://opengameart.org/content/universal-animation-library) (enviado ao OpenGameArt pelo próprio autor; `License.txt` do pacote: CC0 1.0), arquivo `Godot/AnimationLibrary_Godot_Standard.glb`, baixado em 2026-11-30 | Quaternius | CC0 1.0 | Retargetadas do rig Rigify (DEF-\*) para o `game_engine` por transferência de rotação em espaço do mundo com referências alinhadas por direção de osso; translação só na pelve (deslocamento dos quadris × 1,156, razão das alturas do quadril) mais um ajuste vertical constante por clipe que põe o dedo apoiado na altura de repouso; reamostradas a 30 quadros/s, LINEAR. Os loops já eram estacionários e fechados na origem; nada de deslocamento de raiz foi acrescentado. Desde a M6.1 tronco, pescoço, cabeça e clavículas tomam como referência a média do `Walk_Loop` da própria UAL. O manequim da UAL não é distribuído. |
