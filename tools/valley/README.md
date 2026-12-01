# tools/valley — o mundo do jogo (The Northern Valley)

Scripts que produzem `assets/valley/`. Nada daqui roda no jogo nem nos testes: o jogo lê
os arquivos versionados. Ordem e comandos (da raiz do repositório; Blender 5.3 sempre com
`-b --factory-startup`; Node 24):

| Passo | Comando | Produz |
| --- | --- | --- |
| baixar fontes CC0 | `node tools/art/fetch.js tex 1k <ids>` / `model 1k <ids>` em `build/valley` | `build/valley/dl/<id>/` com `info.json` (autoria, URLs) |
| texturas | `blender ... --python tools/valley/valley_textures.py -- <dl> assets/valley/tex [atlas sky trees plants grass fx]` | atlas do chão, céu, vistas das coníferas, plantas, chamas, runas |
| céu | `blender ... --python tools/valley/sky_cleanup.py -- assets/valley/tex/sky.jpg x0 y0 x1 y1` | apaga um objeto moderno do panorama |
| construções | `blender ... --python tools/valley/valley_buildings.py -- <dl> assets/valley [ids]` | `gen/bld_*.gltf`, `gen/bldtex/`, `buildings.json` (colisores = caixas desenhadas) |
| sons | `blender ... --python tools/valley/valley_sounds.py -- <downloads> assets/valley/sound` | WAV 16 bits mono 22 050 Hz, laços sem emenda |
| mundo | `node tools/valley/valley_world.js` | `terrain.f32`, `gen/ground_*`, `far_*`, `trees_*`, `fartrees_*`, `plants_*`, `sky`, `water`, `flames`, `runes_*`, `northern_valley.scene`, `world.json` |
| conferir | `node tools/valley/ground.js x z ...` | altura do chão sólido (para poses e checagens) |

Onde mexer: o relevo, as trilhas, os lugares das construções e as densidades estão no topo
de `valley_world.js`; o que cada lugar guarda está em `valley_props.js` (coordenadas da
construção; cada objeto pousa no que está embaixo dele: chão, mesa, prateleira). Depois de
gerar, rode `agi_valley_tests` (chão desenhado = sólido, itens parados, a caminhada da
floresta à taverna).

Os downloads ficam em `build/valley` (ignorado pelo git). Licenças:
[`assets/LICENSES.md` §7](../../assets/LICENSES.md).
