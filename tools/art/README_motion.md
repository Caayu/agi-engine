# tools/art — personagem animado do AGI Motion (`assets/characters/villager.glb`)

`mh_skinned.py` monta um humano vestido e texturizado com esqueleto e pele (não
congelado) e sete clipes de animação reais. Nada daqui roda no jogo nem nos
testes: o motor lê o GLB versionado. Licenças e alterações:
[assets/LICENSES.md](../../assets/LICENSES.md), seção *AGI Motion*.

## Como refazer

Requisitos: Blender 5.3 (`-b --factory-startup`, sem extensões), os pacotes de
dados do MakeHuman e o MPFB2 v2.0.18 em `$AGI_MH_ROOT` (mesma estrutura que o
`mh_build.py` usa: `data/` e `mpfb/mpfb2-2.0.18/src/mpfb/data`) e a
Universal Animation Library [Standard] da Quaternius (CC0, OpenGameArt).

```powershell
$env:AGI_MH_ROOT = 'C:\caminho\mh'
& 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe' -b --factory-startup --python tools\art\mh_skinned.py -- "$env:AGI_MH_ROOT\specs\npc_torvald.json" 'C:\caminho\AnimationLibrary_Godot_Standard.glb' assets\characters\villager.glb C:\caminho\preview
```

Desde a M6 o segundo argumento é o manifesto `tools/art/motion_clips.json`
(fontes BVH do CMU e do 100STYLE e a biblioteca UAL, cada uma com SHA-256
conferido antes do uso), com as fontes em `$env:AGI_ART_SOURCES` (em
2026-12-01: `C:\Users\kaio-\workspace\agi-art-sources`, com os dados do
MakeHuman em `mh`; a variável não está definida no ambiente do usuário). ~85 s
na M6, ~140 s desde a M6.1 (a folga dos braços mede a malha a cada quadro):

```powershell
$env:AGI_ART_SOURCES = 'C:\Users\kaio-\workspace\agi-art-sources'; $env:AGI_MH_ROOT = "$env:AGI_ART_SOURCES\mh"
& 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe' -b --factory-startup --python tools\art\mh_skinned.py -- "$env:AGI_MH_ROOT\specs\npc_torvald.json" tools\art\motion_clips.json assets\characters\villager.glb C:\caminho\preview
```

O último argumento é opcional: folhas de contato (frente e perfil, sete quadros
por clipe) para conferir à vista. O log termina com `REPORT` (duração, deriva
do quadril, emenda do loop, ajuste vertical, velocidade de chão) e `MHSKINNED`.

## Como funciona

1. **Geometria**: executa o `mh_build.py` do First Playable sem alterá-lo no
   disco (o arquivo é idêntico ao da branch `feat/first-playable-living-village`),
   com três trocas em memória verificadas: guarda os pesos de osso de cada
   malha, grava os JPEG temporários numa pasta própria e usa pose vazia (a bind
   pose é o repouso do MakeHuman). O adereço (lança) sai: preso a osso é outro
   contrato.
2. **Esqueleto e pele**: um Armature com as cabeças, caudas e rolagens do
   `rig.game_engine.json` (53 ossos); grupos de vértice com as quatro maiores
   influências renormalizadas; modificador Armature.
3. **Retarget offline (Rigify DEF-\* → `game_engine`)**, por osso e em espaço
   do mundo: `alvo(t) = fonte(t) · fonte_ref⁻¹ · alvo_ref`. `fonte_ref` é o
   repouso da UAL (pose T, igual ao clipe `A_TPose`); `alvo_ref` é o repouso do
   MakeHuman com cada osso girado pelo menor arco que o aponta para onde aponta
   o osso correspondente da UAL (direções de junta a junta filha), de modo que
   as duas referências são a mesma postura; ossos-folha herdam o giro do pai.
   Só a pelve translada: o deslocamento dos quadris da UAL × razão das alturas
   do quadril (1,156), mais uma constante vertical por clipe que põe o dedo
   apoiado (junta `ball`) na altura de repouso (exceto `Roll`).
4. **Exportação**: uma faixa NLA por clipe, glTF com pele e animações
   amostradas a 30 quadros/s (LINEAR), sem morph targets, +Y para cima, frente
   +Z, pés em y = 0, metros.

## M6.1 — postura neutra, mãos relaxadas, braços fora do tronco

Diagnóstico e números: [AGI_MOTION_M6_1_HUMAN_MOTION](../../docs/AGI_MOTION_M6_1_HUMAN_MOTION.md).
O manifesto ganhou:

- por fonte, `"neutral": {"source", "frames"}` (ou `"action"` numa fonte glTF):
  a caminhada média da mesma pessoa é a referência de pelve, coluna, pescoço,
  cabeça e clavículas (`REST_MATCH` no script). Esses ossos não são mais
  apontados pelo menor arco: cada esqueleto coloca essas juntas do seu jeito
  (na M6, cabeça 16–25° para trás e ombros levantados). `"trunk": "align"` numa
  fonte, ou `"alignTrunk": true` no manifesto, volta ao método da M6;
- `"relaxed": {"open": "A_TPose"}` e, por clipe, `"hand"` (0 aberta, 1 o punho
  do `Idle_Loop`): mão relaxada, cada dedo um pouco mais fechado que o anterior;
- `"armMargin"` (m, 0,015) e `"armFrom"` (0,75 do braço): onde o cotovelo ou o
  antebraço entraria no tronco vestido do aldeão, o braço inteiro gira para
  fora no ombro o mínimo necessário, suavizado no tempo (`arm_clearance`, só
  clipes BVH; `"clearance"` por clipe muda isso). O log `CLIP` diz, por lado, a
  profundidade antes e o giro máximo e médio.

O log também imprime `ALIGN` (giro de alinhamento de cada osso por fonte) e
`NEUTRAL` (giro da postura neutra), úteis para ver um esqueleto mal calibrado.

## Limites conhecidos

- Retarget por direção alinha o eixo do osso, não a torção: punhos e antebraços
  herdam a torção da UAL relativa ao repouso; nas folhas de contato não há
  "candy wrapper" visível, mas não foi medido. A pronação/supinação das
  capturas CMU (no osso `LeftHand` do BVH) não é usada: a mão segue o antebraço
  com a torção da mão relaxada.
- Proporções diferentes (MakeHuman 1,935 m, UAL ~1,8 m): o ajuste vertical
  corrige a altura do pé apoiado, não o comprimento do passo; braços podem
  roçar o quadril em poses largas.
- `Jog_Fwd_Loop` e `Sprint_Loop` da UAL têm passadas muito longas: velocidade
  de chão medida ~7,0 e ~10,3 m/s neste corpo. Quem toca a animação deve
  ajustar a taxa à velocidade do `CharacterController`, nunca o contrário.
- Cabelo, barba, sobrancelha e cílios dependem de recorte alfa (`alphaMode`
  BLEND no GLB): sem suporte a recorte no renderer, aparecem como superfícies
  opacas.
