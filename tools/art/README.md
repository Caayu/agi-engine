# tools/art — preparação offline da arte do vilarejo (First Playable)

Scripts que produziram os arquivos de `assets/village/art/`, `assets/village/ph/`
e `assets/village/people/`. Nada daqui roda no jogo nem nos testes: o jogo lê
os GLB/glTF versionados. Ficam aqui para que cada asset possa ser refeito e
auditado (licenças: [assets/LICENSES.md](../../assets/LICENSES.md), seções 5 e 6).

Requisitos: Blender 5.3 (`C:\Program Files\Blender Foundation\Blender 5.3\blender.exe`,
sempre com `-b --factory-startup`, sem extensões nem preferências do usuário) e Node 24.
Nenhum código de terceiros é executado: o Blender usa só o próprio importador e
exportador glTF; os dados do MakeHuman são lidos como dados.

| Script | Entrada | Saída |
| --- | --- | --- |
| `fetch.js tex\|model 1k id...` | API pública do Poly Haven | `./dl/<id>/` (cor base, glTF e `info.json` com autoria e URLs) |
| `jobs.js` | lista de modelos escolhidos | `job.json` para `ph_convert.py` |
| `ph_convert.py -- export job.json` | `dl/` | `assets/village/ph/*.glb` (só cor base, dizimado, JPEG onde não há alfa) |
| `retexture.py -- retexture_jobs.json` | `assets/village/models/nordic_*.glb`, rochas da Kenney | `assets/village/art/*.gltf` + `art/tex/` (mesmos triângulos, UV em metros) |
| `trees.py -- <art>` | `dl/fir_sapling`, `dl/pine_bark` | `art/fir_*.gltf`, `art/tex/fir_branch_card.png` |
| `kit.py -- <art> [peças]` | `dl/`, `assets/village/ph/wooden_lantern.glb` | barracas, cercas, poste, carroça, estandarte, velas do moinho, lenha, rebolo, cocho, balcão, sacos, varal de ervas, fogo |
| `items.py -- <art> [itens]` | `dl/` (inclusive `rusty_metal_02`, `ornate_medieval_dagger`), `assets/village/ph/axe.glb`, `mace.glb` | `art/sword.gltf` (a espada na mão, peças `steel_*` e `grip_leather`) e os 20 `art/item_*.gltf` do chão; imprime as meias-extensões a 1,3, que vão para `kVisuals` em `InventoryContent.cpp`. Texturas derivadas em `AGI_ART_TMP` |
| `npcs.js` (habitantes `npc_*` e pátio social `yard_*`) + `mh_build.py -- spec.json out.glb [preview.png]` | pacotes do MakeHuman em `$AGI_MH_ROOT/data`, dados do MPFB2 em `$AGI_MH_ROOT/mpfb/mpfb2-2.0.18/src/mpfb/data` | `assets/village/people/npc_*.glb`, `yard_*.glb` |

Variáveis: `AGI_REPO` (raiz do repositório, para os caminhos de saída),
`AGI_ART_DL` (pasta `dl/` do Poly Haven), `AGI_MH_ROOT` (pasta com `data/` dos
pacotes de assets do MakeHuman e `mpfb/` com o código-fonte do MPFB2 v2.0.18,
de onde só a pasta `data` é lida).

## Como um NPC é montado (`mh_build.py`)

1. Malha base `base.obj` (índices de vértice preservados) e alvos de forma
   `macrodetails` (gênero, idade, musculatura, peso, altura; etnia caucasiana)
   somados com os pesos do MakeHuman.
2. Roupas, cabelo, sobrancelhas, cílios e olhos encaixados pelos dados `.mhclo`
   (três vértices de referência, pesos e deslocamento escalado); as faces do
   corpo que a roupa esconde (`delete_verts`) saem.
3. Esqueleto `game_engine` e pesos do MPFB2; a geometria auxiliar sem peso herda
   o do vértice pesado mais próximo, e o peso de ossos de uma roupa vem só da
   parte positiva dos pesos de encaixe (pesos extrapolados geravam espinhos).
4. Pose por cinemática direta no referencial de repouso (braços, cotovelos,
   torção dos antebraços, dedos, cabeça), pele por pesos lineares, malha
   congelada; adereços (lança, livro) presos ao osso da mão.
5. Tecidos: cor tingida (`[r, g, b, contraste]`) ou uma fotografia CC0 tecida
   no espaço de UV da peça mantendo o alfa original; JPEG para o que não tem
   recorte, PNG reduzido para cabelo e afins.

O resultado é estático: não há esqueleto no GLB. A animação (AGI Motion) é
trabalho separado; quando integrada, estes NPCs podem ser refeitos com pele e
esqueleto pelo mesmo caminho.
