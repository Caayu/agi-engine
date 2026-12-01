---
name: agi-arcana
description: "Magia sistêmica e combate corpo a corpo da AGI Engine (v0.6): ArcanaWorld e suas manifestações (telecinese, campos gravitacionais, corte de energia, aprimoramento), os três artefatos de antimagia (anulação, reflexão, absorção), SwordFighter (fases do ataque, comando lembrado, varredura da lâmina) e a camada jogável ArcanaGame e ArcanaVisuals do vilarejo, com a área de experimentação. Use ao alterar ou depurar engine/src/arcana, engine/src/combat ou sandbox/src/arcana, ao criar um efeito mágico, mudar regra de campo ou de artefato, ajustar tempos de golpe, ou investigar manifestação que continua agindo depois de encerrada, objeto que não dorme sob um campo, telecinese que oscila ou passa do ponto, golpe que não acerta ou acerta duas vezes. A física por baixo é de agi-physics; personagem, câmera e input são de agi-responsive-gameplay; objetos do .scene são de agi-assets; vida, dano, custos e efeitos temporários são de agi-rpg-core."
---

# AGI — Arcana e combate

Caminhos relativos à raiz do repositório. Regras de jogo, controles e padrões
experimentais estão em `docs/V0_6_ARCANA_AND_COMBAT.md`; os contratos, nos
comentários de `engine/include/agi/arcana/Arcana.hpp` e
`engine/include/agi/combat/SwordCombat.hpp`. Aqui fica o que governa uma mudança.

## Escopo

| Camada | Onde | Conhece |
| --- | --- | --- |
| Manifestações, regras, artefatos, eventos | `engine/src/arcana/Arcana.cpp` | física e `CharacterController` |
| Espada: fases e varredura | `engine/src/combat/SwordCombat.cpp` | física |
| Jogo: seleção, comandos, alvos, emissores, reinício | `sandbox/src/arcana/ArcanaGame.cpp` | as duas acima |
| Feedback visual temporário | `sandbox/src/arcana/ArcanaVisuals.cpp`, `sandbox/src/common/ShapeBatch.cpp` | cena |

Arcana e combate não se incluem, e nenhum dos dois inclui o RPG Core: quem os
junta é `ArcanaGame` (skill `agi-rpg-core`). Desde a v0.6.2 a Arcana inclui
Elements: projétil elemental, zona térmica e rajada (`ElementBolt`,
`ElementZone`, `WindGust`) mantêm fontes num `ElementWorld` dado por
`setElements`, e o que fazem à matéria é da skill `agi-elements`. O que as
três espadas fazem com cada uma está na tabela de `docs/V0_6_2_ELEMENTS.md`. Nada nas três primeiras camadas
conhece janela, renderer ou dispositivo: é o que deixa
`agi_arcana_village_tests` rodar o mesmo `ArcanaGame` do executável.

## O que é uma manifestação

Um registro `Manifestation` num `SlotMap` de `ArcanaWorld`, com
`ManifestationHandle` geracional. Guarda **handles** de corpos, revalidados a
cada tick. Tem origem (`source`, nunca muda), responsável (`owner`, muda na
reflexão), `serial` de conjuração, intensidade, duração, energia e
elegibilidade (`kNullifiable`, `kReflectable`, `kAbsorbable`).

Ordem por tick fixo, em `VillageApp::tick` e nos testes:
`ArcanaGame::tick` (comandos → `SwordFighter::update` → `ArcanaWorld::update`)
→ `CharacterController::update` → `PhysicsWorld::stepFixed`.

## Invariantes

- **Encerrada, não age mais.** `ArcanaWorld::end` apaga o registro na hora; as
  forças são aplicadas em `update` e consumidas pelo passo seguinte. Nada do que
  uma manifestação escreveu num corpo sobrevive a ela, exceto o que a física já
  fez (velocidade, posição): encerrar nunca desfaz consequência.
- **Estado derivado, nunca acumulado.** A gravidade de cada corpo sob campos e
  os `CharacterModifiers` do personagem são recalculados do zero a cada tick.
  Não multiplique um valor existente nem guarde "o valor de antes" para restaurar.
- **Donos.** `ArcanaWorld` é dono de `RigidBody::gravityOverride` nos corpos
  dentro de seus campos e, no personagem que recebe, do override de gravidade.
  Dos `CharacterModifiers` só com `ArcanaConfig::driveCharacterModifiers`
  ligado (o padrão); no vilarejo está desligado e quem os escreve é
  `ArcanaGame`, a partir dos efeitos do RPG Core. Um escritor só.
- **Eventos são apresentação.** `ArcanaWorld::events` é limitada e descarta o
  que não cabe (`ArcanaStats::eventsDropped`). O que uma regra precisa saber
  sai do retorno da chamada (`ArtifactOutcome`, o handle do `cast...`) ou de
  `slashContacts` e `guardOutcome`, que valem pelo último `update` e nunca
  descartam. Não leia carga, dano ou contagem de um evento.
- **Regra de sobreposição de campos:** o campo direcional conjurado por último
  substitui a gravidade do mundo; atração e repulsão somam, em ordem de
  `serial`, com teto. A ordem é a de conjuração, não a do armazenamento (que
  muda em toda remoção): `fieldGravityAt` percorre uma lista ordenada.
- **Campo escreve só quando a gravidade muda.** É o que deixa um corpo dormir
  dentro de um campo e não acorda o resto do vilarejo. Corpos são achados por
  `overlapSphere`, nunca varrendo o mundo.
- **Um campo reorienta o personagem (v0.6.7B).** `ArcanaWorld` continua
  escrevendo só a gravidade do lugar (`setGravityOverride`); quem transforma
  isso em andar na parede ou no teto é o controlador, cujo `up` segue a
  gravidade sentida. Não escreva `setUpDirection` nem a gravidade **própria**
  (`setPersonalGravity`) a partir de um campo: a própria é outra camada, de
  outro dono, e vence a do campo. Encerrar um campo devolve a gravidade que
  resta, de onde o personagem está e com a velocidade que tem. Tudo o que o
  jogo faz a partir da mira usa `AimFrame::up` e, para a guinada,
  `AimFrame::frame` (`facing()`, `heading()`): nunca monte um vetor
  `{sin, 0, cos}` da guinada. Detalhe: `docs/V0_6_7B_DIRECTIONAL_GRAVITY.md`.
- **Reorientação gravitacional (v0.6.7C)** é `ManifestationKind::GravityShift`:
  carregada pelo personagem como o aprimoramento, uma por conjurador
  (`castGravityShift` substitui). `applyShift` roda depois de
  `applyGuardToWielder` (retirada num tick, não é sentida nele), escreve a
  gravidade própria e retira só o valor que escreveu. Antimagia: a guarda de
  quem a carrega, com Nullifier ou Absorber; o Reflector nunca; uma lâmina
  varrida pelo corpo não a alcança. No jogo é `Ability::Reorientation`
  (`ArcanaGame::castReorientation`, `sustainReorientation`): a magia só
  escolhe a gravidade, nunca mexe em pose ou velocidade. Uma técnica nova
  entra no fim de `Ability` e fora de `kAbilityCycle` (o `Tab` histórico).
  Detalhe: `docs/V0_6_7C_GRAVITY_REORIENTATION.md`.
- **Todo campo desvanece na borda (v0.6.6).** O peso do campo cai linearmente
  na faixa `ArcanaWorld::fieldEdgeWidth` e, onde o campo se opõe à gravidade
  que o corpo teria sem ele, a velocidade ao longo dessa oposição é freada
  (`ArcanaConfig::fieldEdgeDamping`). O freio é uma mudança de velocidade, não
  uma força: não acorda o corpo nem zera o timer de sono, e nunca age no
  movimento lateral nem num campo que só deixa mais leve ou mais pesado. As
  duas frações em zero devolvem a borda dura da v0.6.0. Medições:
  `docs/V0_6_6_PHYSICS_ADVANCED.md`, seção 6.6A.
- **Barreira para a lâmina é categoria (v0.6.6).** Um golpe não fere através
  de corpo estático nem de corpo com `kBarrierCollisionCategory` (uma folha de
  porta): `SwordFighter::blockedFrom` testa do ombro e da base da lâmina até o
  ponto, e conta em `SwordEvents::hitsBlocked`. Um caixote no caminho não é
  barreira: é golpeado. Quem cria uma porta ou parede móvel marca a categoria.
  Isso vale para o **volume de acerto** (11 cm), que é mais grosso que o aço.
- **A espada é sólida (v0.6.7A).** O relógio do golpe dá a pose *pedida*
  (`SwordFighter::pose`); a pose *mantida* é a que o mundo permite
  (`combat::BladeResolver`, `SwordFighter::solidPose`). O corte termina no
  primeiro sólido, de qualquer tipo de corpo (`SwordEvents::bladeStopped`,
  `bladeContact`) e a recuperação parte dali; fora do corte a espada cede
  (recolhe a guarda, gira a lâmina) e nunca encolhe. Dois momentos por tick:
  `SwordFighter::update` sonda e golpeia antes de o personagem andar;
  `SwordFighter::settle` (`ArcanaGame::lateTick`) fixa a pose depois de
  `PhysicsWorld::stepFixed`, com a mira **do instante em que o personagem
  está** (v0.6.7C-R1: os olhos e o `up` refeitos dos pés e do `up` de agora;
  reaproveitar o deslocamento dos olhos de antes do giro deixava o ombro até
  11 cm fora a 120 Hz). A **direção** é a da vista, como foi dada ao tick
  (v0.6.7C-R2: o que está sob a mira; não a leve ao `up` do corpo, a vista
  segue o corpo em ritmo próprio). O desenho usa `SwordFighter::renderPose`: o
  caminho que foi varrido, não outra interpolação. Dimensões: uma fonte só,
  `SwordConfig::bladeShape`. Antes de mexer na espada leia
  `docs/V0_6_7_BLADE_COLLISION.md` e rode `agi_blade_clearance_tests --report`.
- **Uma pose dentro de algo nunca é guardada como pose (v0.6.7C-R1).** Sem
  pose livre perto da pedida, em ordem: `Stowed` (dez direções, a mão onde
  fica e depois recuada até `maxDrawBack`; a direção livre mais próxima de
  onde a lâmina aponta), `Withdrawn` (colada ao corpo, dentro do volume da
  própria cápsula, que `SwordFrame::feet/bodyHeight/bodyRadius` descreve:
  livre, mas **não é arma**) e `Obstructed` (há algo no espaço do próprio
  corpo: não é pose livre, `isClear()` é falso, `penetration()` diz quanto).
  `bladeInHand(status)` / `SwordFighter::canStrike()` dizem se golpeia: fora da
  mão um ataque pedido é recusado sem custo (`SwordEvents::noRoom`) e um corte
  em curso termina sem golpear (`bladeWithdrawn`). Em repouso a volta à pose
  pedida é um movimento (`BladeTuning::returnRate`), nunca durante um ataque.
  `agi_blade_recovery_tests`.
- **Não "conserte" clipping com escala, ocultação ou tolerância.** Se a espada
  não cabe, o resolvedor diz (`BladeStatus::Obstructed`, `penetration()`).
  `SwordConfig::solidBlade = false` existe para medir e para os contratos
  antigos dos testes; o jogo só o desliga pela bancada, e avisa.
- **A telecinese varre o que segura** (`ArcanaConfig::sweepHeldBodies`, ligado
  desde o fechamento da v0.6.6; a flag `RigidBody::sweptCcd` fica no corpo
  depois de solto). Contrato das duas configurações:
  `agi_telekinesis_throw_tests` e `agi_arcana_village_tests`.
- **Limites por conjurador** (uma telecinese, um aprimoramento, N campos, N
  cortes): o excedente encerra o mais antigo (`EndReason::Replaced`).
- **Reflexão é a mesma manifestação** com outro responsável: mesmo handle e
  `serial`, intensidade nunca acima da original, no máximo
  `ArcanaConfig::maxReflections` vezes.
- **A intensidade do que o jogador conjura é composta num lugar** (v0.6.3):
  `ArcanaGame::castIntensity`, o atributo vezes a proficiência, limitado. A
  manifestação a carrega desde então; não multiplique de novo ao resolver.
  `ArtifactOutcome::foreign` diz quantas das manifestações que uma lâmina
  tocou eram de outro conjurador (skill `agi-progression`).
- **Um comando é um tick.** `PlayerCommands` traz bordas já consumidas por
  `InputMap::consumePress`; a espada lembra um comando (`SwordConfig::inputBuffer`).
- **Golpe e corte não dependem do tamanho do tick:** o arco é amostrado a cada
  espessura de lâmina; o corte anda por `capsuleCast`.

## Antes de mexer

1. Rode os três testes da área com `--report` e leia os números de antes.
2. Um tipo novo de manifestação entra em `ManifestationKind`, ganha campos no
   registro, um `cast...` que valida e aplica o limite por conjurador, um passo
   em `ArcanaWorld::update`, um caso em `sweepArtifact` (como a lâmina o toca)
   e um teste. Não crie interface nem hierarquia para isso.
3. Fixture nova do cenário: objeto no `.scene` com prefixo `arcana_`, lido em
   `ArcanaGame::bind`. Rode `agi_village_collision_tests` (skill `agi-assets`).
4. Valores de jogo vão para `ArcanaConfig`, `SwordConfig` ou
   `ArcanaGameConfig`, com o porquê do padrão. Quem decide é quem joga.
5. Golpe que precisa poder ser recusado (custo): a espada lê
   `SwordInput::lightAllowed` e os outros dois no instante em que o golpe
   começaria e avisa em `SwordEvents::commandRefused`. O número do golpe
   (`SwordFighter::attackSerial`) é o que deixa contar um golpe uma vez por alvo.

## Erros conhecidos

- **Corpo sob campo de atração acordava toda vez que adormecia.** A gravidade
  que ele recebeu veio da posição de um tick antes de congelar; num campo que
  varia com a posição a diferença de um fio reescrevia o vetor e o acordava.
  Um adormecido só é reescrito para mudança acima de `kSleeperGravityTolerance`.
- **Corpo pesado passava do ponto de sustentação.** A mola pedia mais frenagem
  do que a força permitia. A velocidade de transporte agora cai com a massa
  (o que sobra da força depois do peso precisa frear). O piso
  `kMinCarryAcceleration` existe para o que não sai do chão ainda ser arrastado.
- **Testar a lâmina só no fim do tick** perde um poste de 6 cm a 20 e 30 Hz
  (controle em `agi_sword_combat_tests`). Mantenha a varredura.
- **Golpe forte arremessava para fora do alcance** a caixa do levitador:
  `SwordConfig::maxHitSpeed` limita a velocidade que um golpe dá.
- **Objeto oscilando para sempre na fronteira de um campo invertido** (v0.6.0
  a v0.6.5): a gravidade trocava de sinal num degrau. Resolvido pela borda que
  desvanece; o teste mantém a reprodução com a borda dura
  (`agi_gravity_stability_tests`).
- **Resto de ponto flutuante lido como oposição:** um campo sem peso deixa
  ≈ 1e-6 m/s² de gravidade, e o freio da borda tirava 6% da velocidade de uma
  bola que só atravessava. O teste de oposição tem um limiar de 0,01 m/s².
- **"A telecinese varrida muda o arremesso" era um defeito, não um gosto.**
  Com `ArcanaConfig::sweepHeldBodies` ligado o caixote arremessado movia o
  topo da pilha 0,24 m em vez de 1,43 m e a opção ficou desligada "à espera de
  decisão de sensação". Medindo o toque tick a tick: a varredura respondia
  sozinha contra o primeiro corpo tocado e o caixote saía girando a 13,9 rad/s.
  Corrigido no fechamento da v0.6.6 (o solver responde: skill `agi-physics`);
  ligada por padrão desde então, 1,41 m. Diferença de comportamento entre duas
  configurações se mede antes de virar "decisão de quem joga".
- **Posição medida logo após teleporte** inclui os 5 cm de assentamento no
  chão: num teste, espere o personagem assentar antes de medir empurrão.
- **Pose de repouso e de defesa não acertam nada** (o que acerta é o arco de
  `AttackConfig`), mas desde a v0.6.7A são sólidas como as outras. A espada
  é desenhada onde está: o pivô do braço é `ArcanaGame::swordFrame` (22 cm
  sob o olho, 20 cm à direita, 15 cm à frente, 10 cm para dentro da cápsula do
  personagem). Movê-lo muda o enquadramento da primeira pessoa **e** o alcance
  dos golpes: mais para fora da cápsula e o punho fica sem espaço junto a uma
  parede; mais para baixo e o corte a um banco no chão para antes, no chão.
- **Um corte que "não acerta" junto a parede** quase sempre terminou nela: o
  arco tem 1,8 m e pega a parede ao lado do alvo antes. `F3` mostra a pose
  pedida (laranja), o volume sólido, o contato e o caminho da ponta.
- **Espada retida não é corte parado.** Se a preparação termina com a espada
  contida, não há `bladeStopped`: a espada pressionada golpeia o que a
  contém e entra no arco quando o caminho fica livre. Teste que conta paradas
  deve aceitar as duas respostas onde a geometria permite as duas (30 e 60 Hz).

## Performance

Medição de uso (Release, vilarejo, 197 corpos, caminhada de 5 s): Arcana e
combate ≈ 11 µs por tick sem nada conjurado; o passo da física com a caixa do
levitador acordada 44,5 µs contra 43,8 µs sem a camada. Nenhuma alocação por
tick em regime (`agi_arcana_tests`, 2.000 rajadas). Servem para notar
regressão, não como orçamento.

## Validação

`agi_telekinesis_throw_tests` (o arremesso com e sem varredura: barreiras,
impacto, momento, energia, a pilha), `agi_blade_clearance_tests` (o gate da
espada sólida: 68 casos, ticks e poses intermediárias; `--bench` mede o
custo), `agi_blade_lab_tests` (a bancada da lâmina sem janela),
`agi_arcana_tests` (regras sobre o mundo e o personagem reais, e os resultados
de `update` com a fila de eventos cheia), `agi_sword_combat_tests` (tempos de
30 a 240 Hz, varredura, comandos, golpe recusado), `agi_arcana_village_tests`
(o jogo no `.scene` real, reinício, recarga, Playground) e
`agi_rpg_village_tests` (custos, dano e derrota no mesmo jogo). Os roteiros `agi_village --arcana-demo NOME --smoke-frames N`
passam pelo caminho real de input e registram o estado final. Mudança que toca
`PhysicsWorld` ou `CharacterController` segue as skills dessas áreas.
**Sensação de combate e de telecinese só se valida jogando.**

## Pronto quando

- o efeito é jogável no vilarejo, aparece no painel `F1` e no documento da entrega;
- existe teste que mostra o efeito agindo e deixando de agir ao ser encerrado,
  anulado, com o alvo removido e após reinício;
- os três testes da área passam e os números do `--report` foram conferidos;
- padrões novos estão marcados como experimentais, pendentes de playtest.

## Referências

- `engine/include/agi/arcana/Arcana.hpp`, `engine/include/agi/combat/SwordCombat.hpp`
- `sandbox/src/arcana/ArcanaGame.hpp`, `sandbox/src/village/VillageApp.cpp`
- `tests/ArcanaTests.cpp`, `tests/SwordCombatTests.cpp`, `tests/ArcanaVillageTests.cpp`
- `docs/V0_6_ARCANA_AND_COMBAT.md`, `docs/V0_6_1_RPG_CORE.md`, `docs/ARCANA_READINESS.md`, `docs/handoffs/v0.6.0.md`
- `docs/V0_6_6_PHYSICS_ADVANCED.md` (borda dos campos, telecinese e parede, lâmina e barreira), `tests/GravityStabilityTests.cpp`, `tests/CollisionIntegrityTests.cpp`
