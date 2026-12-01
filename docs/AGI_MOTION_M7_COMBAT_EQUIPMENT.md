# AGI Motion M7 — fundação de animação de combate e equipamentos

Branch `feat/agi-motion-m7` (worktree `C:\Users\kaio-\workspace\agi-engine-motion-m7`), a partir da M6 original
`a225de4` (a M6.1, `6868f15`, fica preservada como experimento na `feat/agi-motion-m6`). **Não integrada à `main`,
sem tag. Nenhum playtest humano:** tudo abaixo é medição, teste headless e captura automática do executável real; a
sensação de combate e a qualidade dos movimentos só se aprovam jogando
([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)). Handoff:
[handoffs/AGI_MOTION_M7.md](handoffs/AGI_MOTION_M7.md). Evidências:
[releases/evidence/agi-motion-m7](releases/evidence/agi-motion-m7/README.md).

**Os clipes desta entrega são provisórios** (UAL, Quaternius, CC0). O que se entrega é a tecnologia: a espada presa à
mão sem tirar a autoridade da física, ações dirigidas pelo relógio do gameplay sobre a locomoção, e um contrato de
dados para trocar qualquer clipe por um melhor sem tocar nas regras.

## 1. Autoridade (o que não mudou)

| Quem decide | O quê | Onde |
|---|---|---|
| `CharacterController` | posição, velocidade, salto, esquiva, cada comando | inalterado |
| `SwordFighter` / `BladeResolver` | fase, tempo e custo do golpe, onde a espada sólida está, o que ela toca | inalterados (gate `agi_blade_clearance_tests --gate` no CTest) |
| `ArcanaGame` | conjuração, manutenção, custos, durações | inalterado |
| inventário | o que está na mão (`armed()`) | inalterado |
| **animação (M7)** | só a pose do corpo: braço até a espada, tronco e outro braço pelo clipe, dedos fechados | `engine/src/motion`, `sandbox/src/motion` |

O mesmo roteiro com e sem o corpo animado dá o mesmo gameplay **bit a bit** (posição, stamina, mana, golpes,
esquivas; `agi_motion_combat_tests`). Nada da animação volta para as regras.

## 2. Arquitetura

```
ArcanaGame (regras) ──lê──> CombatPresentation (sandbox/src/motion, só leitura)
                                │  fase e progresso do golpe, série do ataque, guarda,
                                │  conjurações vistas após cada tick, o que está na mão,
                                │  a espada sólida desenhada neste quadro (renderPose)
                                v
                         VillageMotion (mundo <-> esqueleto, pedido de empunhadura, ação por significado)
                                v
                     CharacterAnimator (engine) ── ActionSet / ActionLayer / Equipment / LimbIk
                                v
                   pose -> paleta -> GPU skinning (inalterado)        ArcanaVisuals desenha a espada
                                                                      onde a física a mantém (rolagem da mão)
```

| Peça | Responsabilidade | Arquivo |
|---|---|---|
| `LimbIk` | solver de duas juntas como função: só rotações (osso nunca muda de comprimento), plano pelo polo, orientação final, `maxExtension` e **`minBend`** (o cotovelo não fecha além de 31°) | `engine/include/agi/motion/LimbIk.hpp` |
| `Equipment` | soquetes (quadro de equipamento no quadro de uma junta), a pega medida dos dedos (`measureHandHold`), `solveHandGrip` | `engine/include/agi/motion/Equipment.hpp` |
| `ActionLayer` | fases do gameplay → janelas de clipe, `ActionSet` (compartilhado, imutável), ordem de composição | `engine/include/agi/motion/ActionLayer.hpp` |
| `ActionManifest` | metadados de produção de um clipe, independentes da ferramenta | `engine/include/agi/motion/ActionManifest.hpp` |
| `CharacterAnimator` | composição explícita (§5) | `engine/src/motion/CharacterAnimator.cpp` |
| `CharacterAsset` | mãos, regiões (máscaras), soquetes, manifesto validado contra o asset | `sandbox/src/motion/AnimatedCharacter.*` |
| `CombatPresentation` | ponte só-leitura do gameplay para o corpo | `sandbox/src/motion/CombatPresentation.*` |
| `VillageMotion` | espaços, pedido de empunhadura, vista do equipamento | `sandbox/src/motion/VillageMotion.*` |

Nenhum framework paralelo: `Skeleton`, `Pose`, `AnimationClip`, `PoseBlender::maskedTwo`, `JointMask`,
`AnimationTransition`, dead blending, Foot IK e `GroundSampler` são os mesmos; a M7 acrescenta camadas ao mesmo
animador.

## 3. Contrato de attachments (M7A)

**Espaços**, de fora para dentro: mundo → personagem (+Y cima, +Z frente, +X direita, nos pés) → esqueleto
(`modelToCharacter`, `skeletonRoot`) → junta (`Pose::models`) → **equipamento** (origem no ponto de referência da peça,
na espada a guarda; +Z ao longo dela até a ponta; +X a largura; +Y a face). `VillageMotion::skeletonToWorld`,
`worldToSkeleton` e `skeletonToWorldRotation` fazem as conversões com o transform desenhado neste quadro.

| Conceito | Representação |
|---|---|
| articulação de referência | `Socket::joint`, `HandRig::{clavicle, upper, lower, hand}` |
| transformação local / orientação | `Socket::position`, `Socket::rotation` (quadro do equipamento no quadro da junta) |
| ponto de empunhadura | `HandRig::holdPoint`, `holdRotation` (medidos dos dedos na bind pose: linha dos nós, comprimento da mão, palma pelo polegar); `GripRequest::{holdNominal, holdMin, holdMax}` (onde no cabo, por arma: `gripProfileOf(VisualId)`) |
| soquete de armazenamento | `CharacterAssetConfig::sockets` (escrito no quadro do personagem relativo à junta na bind pose, convertido ao carregar: autoria sem conhecer os eixos dos ossos). O villager tem `back` em `spine_03` |
| identidade do equipamento | `VisualId` do item na mão (inventário) → perfil de pega; o tipo (`one_handed_blade`, `none`) escolhe a ação autorada para ele |

Nenhum offset de personagem no gameplay: o que é do rig está no asset; o que é da arma, no perfil da arma.

## 4. Empunhadura e Hand IK (autoridade física da espada)

A pose da espada é **sempre** a da espada sólida (`SwordFighter::renderPose(alpha)`, o caminho varrido pelo
`BladeResolver`). O corpo recebe guarda e eixo dela e leva a mão até o cabo:

1. a mão gira o mínimo a partir da rolagem do quadro anterior para que a pega fique ao longo do eixo, puxada para a
   rolagem da animação a 6/s (um clipe cujo pulso gira não gira a mão na espada);
2. onde no cabo: nominal; longe demais, o ponto do cabo mais perto do ombro; perto demais, deslizado para longe do
   ombro em proporção ao déficit — as duas escolhas são contínuas (sem salto de ponta a ponta do cabo);
3. além do braço, a clavícula gira até 0,30 rad em direção ao alvo;
4. duas juntas: o cotovelo no plano do cotovelo da animação (empurrado por uma dica "para baixo e para fora"),
   **nunca esticado** (≤ 99,9 % do comprimento) e **nunca dobrado além de 31°**;
5. os dedos fecham pela pose de `Sword_Idle` (máscara dos dedos da mão dominante) e, depois, **em volta do cabo**
   (`wrapFingers`): cada falange dos quatro dedos gira em torno do eixo da pega para que a junta seguinte fique no
   círculo raio do cabo + raio do dedo (0,019 + 0,009 m), no sentido em que o dedo já fecha; nenhum osso muda de
   comprimento.

**Correção feita na revisão do responsável** ("o personagem não está segurando a espada com os dedos encaixados").
Medido antes: a pose de dedos do clipe envolvia ~130° e as pontas ficavam a 1,5–2,2 cm do eixo, **dentro** do cabo de
1,7 cm. Depois: 2ª e 3ª falanges a 0,027–0,029 m do eixo em todo quadro segurado, em todos os lugares do teste
(`agi_motion_combat_tests`, `--hand` imprime cada junta; antes/depois em
[combat-report.txt](releases/evidence/agi-motion-m7/combat-report.txt)). Visto de perto no executável:
[gravacao/m7_mao_close.mp4](releases/evidence/agi-motion-m7/gravacao/m7_mao_close.mp4) (`--hand-camera`, câmera de
diagnóstico só de desenho). O polegar continua o do clipe.

O desenho da espada continua o de antes: **mesma guarda, mesmo eixo, mesma lâmina**; em 3ª pessoa só a rolagem em torno
do eixo vem da mão (o volume sólido é uma cápsula em torno do eixo: o que colide não muda). Em 1ª pessoa nada mudou.

**Estados, explícitos** (`motion::GripState`, linha *AGI Motion M7* do `F1`):

| Estado | Quando | O que se vê |
|---|---|---|
| `Held` | a mão está no cabo (≤ 2 mm) | mão na espada |
| `Short` | o alvo está fora do alcance anatômico (longe demais ou perto demais do ombro); `shortfall` diz quanto | braço no limite, mão a `shortfall` do cabo; a espada fica onde a física diz |
| `Releasing` | a espada saiu da mão (`Withdrawn`, `Obstructed`) ou nada pede a mão | a mão solta **no mesmo quadro** e volta à animação em 0,10 s |
| `None` | nada a segurar | braço da animação |

**Incompatibilidade estrutural registrada (não corrigida, por regra).** O contrato físico atual põe o pivô da espada em
`olhos − 0,22 up + 0,20 direita + 0,15 frente` (cápsula de 1,80 m) e, junto a paredes, recolhe a guarda até a 0,25 m
do pivô e até 0,30 m **atrás** do ombro (`BladeTuning::minGrip`, `maxDrawBack`). O ombro anatômico do villager (1,94 m)
não coincide com esse pivô; quando a espada é recolhida para perto/atrás do ombro, nenhuma pose de braço humano chega
ao cabo. Medido em `agi_motion_combat_tests` (rotina de ataques, guarda, caminhada e esquiva, 60 Hz):

| Lugar | `Held` | `Short` | maior falta | média |
|---|---|---|---|---|
| pátio aberto (chegada) | 100 % | 0 % | — | — |
| bancada: área aberta / objetos soltos / corredor estreito | 95,8 / 99,3 / 97,4 % | 4,2 / 0,7 / 2,6 % | 0,036 / 0,014 / 0,057 m | 0,014–0,020 m |
| parede a 1 m / a 0,5 m | 62,7 / 77,1 % | 37,3 / 22,9 % | 0,080 / 0,064 m | 0,028 / 0,050 m |
| porta trancada / móvel / barreira | 56,2 / 82,7 / 78,8 % | 43,8 / 17,3 / 21,2 % | 0,127 / 0,104 / 0,092 m | 0,030–0,046 m |
| corredor, virado para a parede | 49,0 % | 51,0 % | 0,109 m | 0,061 m |
| **todos (3 060 quadros)** | **79,9 %** | **20,1 %** | **0,127 m** | **0,041 m** |

(Relatório completo: [combat-report.txt](releases/evidence/agi-motion-m7/combat-report.txt).)

Nenhum quadro com braço esticado (erro de comprimento ≤ 1 µm), nenhum com a mão segurando uma espada fora da mão,
eixo desenhado = eixo sólido (erro 0). Opções para o responsável (nenhuma aplicada): (a) aproximar o pivô do
`swordFrame` do ombro do corpo desenhado (regra física: muda alcance e acertos); (b) limitar `maxDrawBack`/`minGrip`
ao alcance anatômico (regra física); (c) aceitar `Short` junto a paredes (hoje); (d) soltar a mão acima de uma falta
(visual, pior leitura).

**A face do corpo.** A pose de repouso da espada é relativa à **mira** (`SwordFrame::forward`), não à frente visual do
corpo. Para a mão alcançar a espada, enquanto ela está na mão o corpo encara a mira (locomoção direcional da M6:
lados e ré). Fora disso (nada na mão nem no golpe) o corpo volta a virar para onde anda. Isso muda o visual da
caminhada armada em relação à M6 (antes o corpo virava para onde andava e a espada ficava na mira, solta).

## 5. Composição das camadas (M7B)

Ordem explícita em `CharacterAnimator::update` (e no cabeçalho de `ActionLayer.hpp`):

1. **locomoção** (andaduras, direções, ar, clipe de esquiva) pela sua transição;
2. **ação**: o clipe substitui a região `override` (no combate armado, `off_arm`: o braço que não segura — o braço que
   segura é do equipamento) e **soma** ao tronco (`additive`) a sua mudança desde uma referência (o próprio clipe no
   início, ou outro clipe: a postura da guarda medida do idle), com peso (`additive_weight`; o `Sword_Attack` gira o
   peito 164°, entra um terço). As pernas continuam andando e o *warping* da coluna da M6 fica;
3. **corpo**: inclinação e esquiva procedural (raiz, pelve, coluna);
4. **contato**: pés no chão (Foot IK, pelve);
5. **mão**: dedos fechados e o braço até a espada (§4), por último, sobre o corpo final;
6. a hierarquia é avaliada para o que mudou.

Cada camada escreve só as suas juntas: a ação nunca escreve as pernas, a empunhadura só o braço e os dedos. Foot IK e
ação coexistem (testes de locomoção da M6 **idênticos** às evidências da M6 quando nada é segurado; com ação os pés
seguem a locomoção).

**Regiões** (máscaras construídas de subárvores no carregamento): `torso` (spine 1–3, pescoço, cabeça), `arms`
(as duas clavículas), `off_arm`, `upper_body` (spine_01 e acima), `dominant_hand` (mão e dedos), `full_body`.

**Mudança de ação = dead blending.** Começar, cortar, terminar ou trocar de ação (ou de instância: um ataque
encadeado) congela a pose que estava na tela e a desvanece no tronco e braços em 0,12 s. O estado novo aparece **no
mesmo quadro**; o antigo só desvanece, nunca continua a tocar (`AnimatorDebug::actionChanges`, `upperFade`).

## 6. Combate animado (M7C)

| Fase do gameplay | Ação mostrada | Progresso |
|---|---|---|
| `Windup` | `light_attack` / `heavy_attack` / `arcane_attack`, janela `enter` | `(phaseTime + alpha·dt) / windup` |
| `Active` | janela `active` | `/ active` |
| `Recovery` (inclusive a interrompida pela esquiva ou pelo corte parado no sólido) | janela `recover` | `/ recovery` |
| `Guard` | `guard`, janela `hold` em laço | tempo na guarda |
| `Idle` | nenhuma (locomoção) | — |

A instância é a série do ataque (`attackSerial`): um ataque encadeado, mesmo do mesmo tipo, é uma ação nova. Durações,
custos e cancelamentos são os do `SwordFighter`; nada foi mudado para acomodar clipes. **Interrupção**: a esquiva chama
`SwordFighter::interrupt` → a fase vira `Recovery` e o corpo mostra a recuperação **no mesmo quadro** (teste). **Ataque
espelhado** (o 2º leve encadeado vai da esquerda para a direita): o braço segue a espada real; o tronco do clipe não é
espelhado (sem espelhamento em runtime; limitação).

**Saque e armazenamento.** O jogo não tem estado de "sacar": equipar e tirar a arma é instantâneo, no menu (pausa).
A representação segue o estado real: arma na mão → espada na mão (nenhuma nas costas); mão vazia → **nenhuma espada na
mão** e a arma carregada desenhada no soquete `back`; equipada de novo → de volta à mão. Sem duplicação nem sumiço
(teste). Nenhuma animação de saque foi inventada: não há fase de gameplay para ela, e uma espada visual a caminho da
mão desenharia uma espada onde a física não está. **Limitação registrada:** desarmado, o `SwordFighter` continua com o
volume da lâmina (golpe do punho, regra existente); a mão segue esse ponto e nada é desenhado nele (o `F3` mostra o volume).

## 7. Conjuração (M7D)

O jogo conjura no tick do comando (sem preparação) e mantém só a telecinese segurada. Estados usados:

| Estado real | Ação | Como |
|---|---|---|
| uma manifestação nova do jogador (série nova em `ArcanaWorld`, lida após cada tick; a fenda de energia da espada fica com o ataque) | `cast_release`, janela `exit` (a mão esquerda está erguida e desce) | 0,45 s de acompanhamento **visual**: o feitiço já existe; qualquer ação da espada tem prioridade no mesmo quadro |
| `isHolding()` (telecinese) | `cast_sustain`, janela `hold` em laço | idade da manutenção contada após cada tick |
| fim da manutenção | dead blending de volta | — |

Preparação e liberação separadas **não existem** no gameplay: não foram inventadas (documentado). O clipe UAL de magia
usa a mão esquerda: a direita continua na espada. Nenhuma magia, regra, custo, duração ou VFX novo.

## 8. Contratos para produção futura

`<asset>.actions` (texto ao lado do GLB; `agi_village --character-actions ARQ` troca o arquivo) — formato em
[ActionManifest.hpp](../engine/include/agi/motion/ActionManifest.hpp):

| Metadado | Campo |
|---|---|
| identidade semântica | `action light_attack` (nomes fixos do jogo: `light_attack`, `heavy_attack`, `arcane_attack`, `guard`, `cast_release`, `cast_sustain`) |
| clipe | `clip Sword_Attack` |
| rig compatível | `rig game_engine` (outro rig: recusado) |
| duração | `duration 1.533` (conferida contra o clipe, ±20 ms: um clipe trocado sem atualizar o manifesto é recusado) |
| loop / one-shot | `mode` |
| janelas das fases | `window enter|active|recover|hold|exit INÍCIO FIM` (segundos do clipe) |
| máscara | `override`, `additive`, `reference [CLIPE] T`, `additive_weight` |
| contatos | `contacts locomotion` (as pernas são da locomoção) |
| orientação | `facing model` (a frente medida do asset) |
| equipamento | `equipment one_handed_blade | none | any` (a ação autorada para o que está na mão vence a de `any`) |
| empunhadura | `grip dominant` (a pega é do rig, medida; o perfil de onde segurar é da arma) |
| proveniência e licença | `source "..."`, `license` (obrigatórios) |

Um manifesto que não cabe no asset é **recusado inteiro, com o motivo** (linha, clipe, rig, duração, janela); o corpo
então não mostra ações e nada mais muda. Kimodo, Blender, captura ou biblioteca entram pelo mesmo caminho: um GLB do
rig `game_engine` com os clipes e um `.actions`. Nada de IA no runtime.

**Substituição provada** (`tests/data/villager_alternate.actions`: só o ataque leve com espada trocado de
`Sword_Attack` para `Punch_Cross`, outras janelas, outra duração): mesmo gameplay bit a bit, o outro clipe aparece
exatamente nos mesmos 81 quadros, o peito difere até 17°. Um manifesto de outro rig é recusado com
"authored on rig 'mixamo', the asset is 'game_engine'".

## 9. Responsividade

| Verificação | Resultado (teste) |
|---|---|
| ação do corpo = ação do gameplay em **todo** quadro (fase, instância), em 10 lugares e na rotina inteira | 0 divergências |
| conjuração com 4 ticks por quadro (30 Hz × 120 Hz) | 3 conjurações vistas 3 vezes (nem perdidas nem duplicadas) |
| esquiva no windup de um ataque | quadro da esquiva: gameplay `Recovery`, corpo `recover` |
| espada fora da mão | mão solta no mesmo quadro (`Releasing`), segura de novo no quadro em que volta |
| atacar andando, guarda andando, sair da guarda atacando, encadear, esquivar, colidir atacando | na rotina; gameplay idêntico com e sem corpo |
| atrasos ou bloqueios de comando | nenhum: o corpo só lê |

## 10. Primeira e terceira pessoa

Terceira pessoa: tudo acima. Primeira pessoa: espada desenhada exatamente como antes (mesma pose, mesma rolagem),
mesma câmera, colisão e resposta; o corpo não é desenhado (o animador continua atualizando: custo de §11). Única
diferença: **desarmado, nenhuma espada é desenhada na mão** (antes, desarmado, a espada aparecia). Sem viewmodel de
primeira pessoa (etapa própria).

## 11. Desempenho

Ryzen 7 5800X, RX 7700 XT, preset `dev`. **A máquina estava carregada** (até 18 processos Python do usuário durante as
medições): as execuções separadas de `agi_motion_skinning_bench` variaram 2× entre rodadas da mesma variante e não
servem como número. A medida usada alterna as duas variantes **quadro a quadro no mesmo processo**
(`agi_motion_combat_tests --bench`, 1 200 quadros, mesmo asset):

| µs por quadro (update + paleta) | só locomoção | M7 (ataque leve contínuo + espada na mão) | acréscimo |
|---|---|---|---|
| 1 personagem, mediana (mín.) | 33,7 (30,2) | 53,3 (47,0) | **+19,6** |
| 8 personagens, mediana (mín.) | 271,1 (245,0) | 439,4 (397,1) | **+168 (+21,0 por personagem)** |
| alocações | 0 | 0 | — |

Custo previsível: um clipe amostrado, uma máscara, três avaliações da hierarquia (IK do braço, dedos, final); os
dedos em volta do cabo custam ~5 µs dos 20. GPU
skinning, sombras = geometria, frames em voo, recursos, compartilhamento do asset e independência entre instâncias:
inalterados (nenhum recurso novo; 2 `Pose` a mais por personagem, ≈ 4 KB). Oportunidade registrada: **P42** no
[Performance Backlog](PERFORMANCE_BACKLOG.md). Sem campanha de benchmarks, sem otimização de multidões (M10).

## 12. Gates

| Gate | Resultado (código final, `c12eed4`) |
|---|---|
| CTest `dev` (Release) | 72/72 |
| CTest `dev-debug` | 72/72 |
| CTest `dev-profiling` (contadores de alocação ligados) | 72/72; 0 alocações em 120 quadros do corpo e em 200 resoluções de empunhadura |
| CTest `dev-distribution` | 72/72 |
| CTest `asan` (`/fsanitize=address`, sem benchmarks) | 71/71 |
| `agi_blade_clearance_tests --gate` | passa (no CTest de todos os presets) |
| `agi_village --d3d12-validation` (Debug Layer + GPU-Based Validation), skinning GPU, `combate.txt`, 760 quadros | 0 erros, 0 avisos |
| idem, `--cpu-skinning`, `parede.txt`, 300 quadros | 0 erros, 0 avisos |
| `agi_motion_locomotion_tests --report` contra a evidência da M6 | números idênticos (fora as colunas de tempo) |
| Playtest humano | **não feito** (não é do agente) |

Testes novos: `agi_motion_equipment_tests` (solver, pega, soquetes, janelas, manifesto, alocações) e
`agi_motion_combat_tests` (vilarejo e bancada: mão, ossos, dedos, eixo, ações no mesmo quadro, gameplay com e sem
corpo, troca de clipe, manifesto recusado, conjuração em 4 ticks, esquiva que corta, equipamento, alocações).

## 13. Licenças

Clipes novos no `villager.glb` (`Sword_Idle`, `Spell_Simple_Enter`, `Spell_Simple_Idle_Loop`, `Spell_Simple_Exit`,
`Punch_Cross`) e os já existentes usados aqui (`Sword_Attack`): Universal Animation Library [Standard], Quaternius,
**CC0 1.0** ([assets/LICENSES.md](../assets/LICENSES.md)). O GLB foi regenerado pelo pipeline da M6
(`tools/art/mh_skinned.py`, `tools/art/motion_clips.json`); os clipes que já existiam saem iguais (sonda de locomoção
idêntica à evidência da M6).

## 14. Limitações e pendências

- **Nenhum playtest humano.** Clipes provisórios e estilizados (o `Sword_Attack` é um golpe giratório de duas mãos
  reduzido a um terço no tronco; o `Punch_Cross` é um soco de boxe).
- **"Movimentos esquisitos"** (revisão do responsável): o que se vê e de onde vem, sem tentar resolver a arte aqui:
  (1) no ataque o braço esquerdo do `Sword_Attack` abre para o lado (o clipe gira o corpo inteiro; aqui só o tronco
  gira um terço, então o braço livre fica estendido sem o giro que o justificava); (2) com a espada na mão o corpo
  sempre encara a mira e anda de lado/de ré (§4); (3) o braço da espada segue uma espada cujo arco é o do gameplay
  (yaw ±62° em 0,12 s em torno de um pivô que não é o ombro do corpo). São alavancas de dados e de regra, não de
  código: trocar os clipes no `.actions` (sem build), `override none` nos ataques (o braço livre fica o da
  locomoção), e as decisões de §4.
- `Short` junto a paredes (§4): estrutural, decisão de regra física do responsável.
- O corpo encara a mira enquanto segura a espada (§4).
- Sem saque/guarda animados: o gameplay não tem esses estados (§6).
- Desarmado, o volume da lâmina continua (regra existente), nada é desenhado nele (§6).
- Sem espelhamento de clipe em runtime (ataque encadeado espelhado mostra o tronco do mesmo lado).
- Reação a dano (`Hit_Chest`) não ligada: a composição tem o lugar (aditivo no tronco), o clipe não foi importado;
  ficou fora para não ampliar a entrega.
- O IK das pernas (M6) e o do braço (M7) têm a mesma matemática em dois lugares (o da perna continua o da M6 para não
  mudar números); unificar é tarefa própria.
- Socket `back` posicionado a olho para uma lâmina de 1,35 m (atravessa as costas na diagonal).
