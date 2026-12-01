---
name: agi-assets
description: "Pipeline de assets e cenários da AGI Engine: importação glTF 2.0/GLB (GltfAsset, cgltf, stb_image), AssetCache, formato textual .scene (SceneManifest: arquétipos, objetos, colisores), o vilarejo assets/village/nordic_village.scene, modelos procedurais do VillageAssetBuilder, colisores ajustados ao modelo, terreno físico contra a malha desenhada e registro de licenças. Use ao adicionar, trocar ou reposicionar modelos e objetos, ao editar um .scene ou seus colisores, ao investigar obstáculo invisível, objeto flutuando ou buraco no chão, ou ao incluir asset de terceiros."
---

# AGI — assets e cenários

Caminhos relativos à raiz do repositório. Visão geral do que a fundação entrega:
`docs/V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md`. Sintaxe do `.scene`:
[references/scene-format.md](references/scene-format.md).

## Escopo

`engine/include/agi/assets/`, `engine/src/assets/`, `assets/`,
`sandbox/src/village/VillageAssetBuilder.*`. O que existe: importador
glTF/GLB estático, cache de recursos, cenário declarativo em texto.
Desde o First Playable a cor base pode ter recorte alfa (glTF `MASK`/`BLEND` ou
`doubleSided` → `Material::alphaCutout`); arte nova do vilarejo vem de
`tools/art` (Blender offline, licenças em `assets/LICENSES.md` §5–6), inclusive
os itens do chão (`art/item_*.gltf`, `items.py`: ao refazer um, copie as
meias-extensões que ele imprime para `kVisuals` em `InventoryContent.cpp`) e as
pessoas do pátio social (`people/yard_*.glb`). Os `models/item_*`/`person_*`
do `VillageAssetBuilder` ficaram sem uso no `.scene`.
O mundo do jogo é `assets/valley/northern_valley.scene`, **gerado** por `tools/valley`
(`valley_world.js`, `valley_props.js`, scripts Blender; nunca edite o `.scene` à mão).
Diretivas novas: `heightfield` (grade de alturas → compostos de cascos convexos por célula;
o sólido é a malha desenhada quando ela divide cada célula pela diagonal convexa;
`SceneHeightfieldDesc::heightAt`), `sound`, `ambient_zone`, `fog_height`, `wind`,
`archetype_shading`, `archetype_wind`, `point_light` repetido. Colisor de casco longe da
origem do modelo pode não fechar (precisão): use caixas independentes (`collider_box`).
Depois de gerar: `agi_valley_tests`.
**Não existem:** skinning, animação, mapas além de `baseColor`, formato binário
próprio (`.agimesh` e afins são só recomendação de uma avaliação), editor,
streaming, LOD, geração de colisor por malha. Não os descreva como disponíveis;
é o estado do código hoje, não uma decisão contra o que o roadmap prevê.

## Regra central (v0.5.3)

**O que colide corresponde ao que se vê, dentro de uma tolerância medida.**
Colisor é sempre uma aproximação do modelo (uma caixa para um barril, poucas
caixas para uma casa). Aproximar é permitido quando há motivo (custo,
estabilidade, jogabilidade) e a diferença foi medida e registrada. O que não se
aceita é física escrita sem olhar o modelo, origem de todo defeito do playtest
do vilarejo:

- colisores de 20 arquétipos digitados à mão ficavam até 0,96 m fora do modelo
  (bancas), perpendiculares a ele (cerca) ou eram uma caixa invisível de
  8 × 12 × 8 m (moinho);
- o colisor da caixa era um cubo de 0,68 m para um modelo de 0,82 × 0,35 × 0,41 m;
- 35% da área jogável do terreno físico diferia da malha em mais de 6 cm, com
  1.767 amostras sem chão.

Por isso: prop usa a caixa ajustada aos limites do próprio modelo; colisor
declarado só quando uma caixa não representa o objeto; terreno físico e malha
saem da mesma função; e um teste mede tudo contra os arquivos reais.

**Dentro dos limites do modelo não basta (v0.6.7C-R1).** Com a gravidade
direcional o jogador alcança telhados e paredes: a caixa de uma cabana estava
dentro dos limites da cabana e 1,2 m abaixo da cumeeira. O que se mede agora é
a **superfície**: `agi_village_surface_tests` lança raios de cinco lados contra
os triângulos do modelo e contra os corpos. Construção se declara peça a peça,
as peças de que o modelo é feito (`VillageAssetBuilder.cpp`): caixas, caixas
giradas (as águas de um telhado: `yaw pitch roll`, o `roll` é a inclinação),
`archetype_hull` (o sótão sob o telhado), `archetype_cone` (torres, telhados
pontudos), `archetype_model_hull id [8]` (pedras). Degrau que se sobe é caixa,
não casco: o personagem não sobe degrau de casco.

## Procedimentos

**Adicionar ou trocar um objeto no vilarejo**

1. Edite `assets/village/nordic_village.scene`. Arquétipo novo: `archetype id caminho`.
2. Não declare `archetype_box`/`archetype_sphere` para props: sem colisor
   declarado, o arquétipo recebe a caixa dos limites do modelo, em qualquer escala.
3. Declare colisores só para o que uma caixa não é (construção com porta,
   árvore com tronco, rocha), e mantenha-os **dentro** do modelo.
4. Dinâmico nasce apoiado, fora dos colisores vizinhos, na altura real da
   superfície (as pilhas usam a altura medida do modelo, não um palpite).
5. Rode `agi_village_collision_tests` (`--report` para ver cada medida),
   `agi_village_surface_tests` (`--report`: % de raios em que desenhado e
   sólido diferem, por arquétipo) e `agi_village_level_tests`. Veja no jogo com `F3`; `F5` recarrega o `.scene`
   sem recompilar.

**Mudar o terreno**

`sampleVillageTerrainHeight` (`sandbox/src/village/VillageAssetBuilder.cpp`) é
a única definição da altura. Ao mudá-la: recompile, apague
`assets/village/models/nordic_terrain.glb` (ele é regenerado) e ajuste os
`collider_box terrain_*` do `.scene` para os mesmos sólidos.

**Mudar um modelo procedural (`nordic_*.glb`)**

`ensureVillageAssetsOnDisk` só gera o que **falta**. Recompile primeiro, depois
apague o GLB obsoleto; um executável antigo regeneraria o modelo antigo. Os
GLB gerados são versionados: confira o diff do binário antes de commitar.

**Incluir asset de terceiros**

Registre arquivo, autor, licença e origem em `assets/LICENSES.md` no mesmo
commit. Tudo no repositório hoje é CC0 ou MIT. Sem licença verificável, o
asset não entra. Escolher e posicionar arte é decisão de quem dirige o jogo:
proponha, não troque nem "embeleze" por conta própria.

**Importador ou cache**

Leia `engine/include/agi/assets/GltfAsset.hpp`. A parte CPU (`GltfModelData`,
`loadGltfModelData`, `writeGlbFile`) é testável sem GPU. O `AssetCache`
deduplica modelo CPU, modelo GPU e textura por caminho canônico; só imagens
referenciadas como `baseColorTexture` são decodificadas e enviadas. Um arquivo
de imagem é decodificado uma vez, por `loadTexture` (o modelo só guarda o
caminho, `GltfImageLoading::EmbeddedOnly`); quem só quer geometria carrega com
`GltfImageLoading::None`. Um cenário entra por `loadModels`: modelos e imagens
em threads (`preloadCpuModels`), malhas num upload só (`Mesh::uploadBatch`).

## Invariantes

- **O `.scene` do repositório é a única fonte do cenário.** Não embuta cópia no
  executável nem em teste (a cópia embutida divergiu e foi removida na v0.5.3).
- **`instantiate()` e `instantiatePhysicsOnly()` criam os mesmos corpos, na
  mesma ordem.** Objeto criado em jogo passa por
  `SceneManifest::instantiateObject()`, o mesmo caminho do carregador.
- **Papéis:** `static` cria todos os colisores do arquétipo; `dynamic` cria um
  só corpo rígido (o primeiro colisor, ou a caixa ajustada); `decor` não cria corpo.
- **Um objeto estático é vários corpos com o mesmo nome (v0.6.7C-R1).** Quem
  identifica uma coisa do cenário por corpo (alvo, estação, emissor, matéria
  de `ElementWorld`) identifica por nome ou liga todos os corpos: `ArcanaGame`
  faz as duas coisas (`targetOf`, `stationAt`, `bind`). Os limites do objeto
  são os de todos os seus corpos.
- **Todo corpo de cenário tem nome** (`SceneBodyInfo`): diagnósticos e testes
  citam `village_well`, não coordenadas.
- **Convenção de matriz preservada na importação:** row-major, vetor-coluna,
  mão esquerda. A conversão está em `GltfAsset.cpp`; não reconverta fora dele.
- **Recarregar não vaza:** N recargas voltam às mesmas contagens de entidades,
  corpos, vínculos, malhas e texturas GPU (`agi_village --reload-check N`).
- **1024 SRVs no total** (256 até a v0.6.7D). O vilarejo do First Playable usa
  bem mais de 256 texturas com NPCs e props fotográficos; prefira 512 px para props pequenos.

## Erros conhecidos

- Colisor escrito sem medir o modelo (acima). Meça com `--report`.
- Confiar no nome do arquivo: `kenney/windmill.glb` é só a roda de pás; a torre
  é `models/nordic_mill_tower.glb`.
- Objeto dinâmico posicionado dentro de outro colisor: é ejetado e tomba no
  carregamento (10 casos na v0.5.2).
- Peça modular com pivô na borda do ladrilho (cercas da Kenney): a física segue
  o desenho; reposicionar é decisão de arte, não correção de física.
- Barril dinâmico é uma caixa (até ≈ 11 cm de canto além da curva) e rola como
  caixa: aproximação aceita, medida e registrada, não defeito a "corrigir" de passagem.
- Estandartes e pás do moinho são `decor`: desenhados, não sólidos, de propósito.

## Performance

Uma instância a mais de um modelo já carregado não custa geometria nem textura
novas: confira por `AssetCacheStats`. O carregamento é síncrono; malhas sobem
em lotes de até 64 MB, texturas ainda uma a uma com espera (backlog P19). O
tempo de carga se mede pelas linhas `STARTUP` (`StartupTrace`), nunca como
custo de frame; um carregador que decodifica a mesma imagem por modelo custou
17,5 s e 8 GB ao vale (v0.7.1). Colisores compostos custam um corpo estático por caixa: prefira poucas
caixas que caibam no modelo a muitas que o contornem.

## Validação

- `agi_village_surface_tests` (v0.6.7C-R1): a superfície sólida contra a
  desenhada, por arquétipo: colisor declarado dentro de 6 cm em tudo menos
  0,2 % dos raios; caixa ajustada sem nada desenhado fora dela; exceções
  (folhagem, pedras, altar) listadas no teste com a medida que não pode piorar.
- `agi_village_collision_tests`: corpos dentro do modelo (≤ 4 cm), base e
  tamanho dos dinâmicos (≤ 1 cm), terreno × malha (≤ 2 cm, sem buracos),
  estáticos não pairam, dinâmicos dormem onde nasceram, 6 recargas limpas.
- `agi_village_level_tests`: 8 rotas a pé, bloqueios pelo nome do colisor.
- `agi_asset_scene_tests`: round-trip GLB, assets reais, deduplicação, culling.
- `agi_village --reload-check 6` e uma captura com `--collision-debug`.
- Aparência e sensação de andar pelo cenário só se confirmam jogando.

## Pronto quando

- os três testes acima passam e o `--report` não mostra objeto fora da tolerância;
- todo asset novo está em `assets/LICENSES.md`;
- nenhum colisor sai do modelo além da tolerância do teste, toda aproximação
  maior que isso está justificada no documento da entrega, e nenhum dinâmico
  nasce em sobreposição;
- o que mudou no cenário está no documento da entrega, com captura quando visual.

## Referências

- `engine/include/agi/assets/SceneManifest.hpp`, `GltfAsset.hpp`; `engine/src/assets/SceneManifest.cpp`, `GltfAsset.cpp`
- `assets/village/nordic_village.scene`, `assets/LICENSES.md`
- `sandbox/src/village/VillageAssetBuilder.hpp`, `sandbox/src/common/CollisionDebugView.hpp`
- `tests/VillageCollisionAuditTests.cpp`, `tests/VillageLevelTests.cpp`, `tests/AssetAndSceneTests.cpp`
- `docs/handoffs/v0.5.3.md` (causas medidas), `docs/V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md`
