# Arcana Readiness — contratos e pontos de extensão (v0.5.1, atualizado na v0.6.0)

O que a engine oferece para magia sistêmica, telecinese, manipulação
gravitacional, combate marcial arcano e artefatos demoníacos, com o contrato
de cada ponto e o que falta. Escrito na v0.5.1, que só corrigiu a física por
baixo ([handoff](handoffs/v0.5.1.md)). **A v0.6.0 implementou a primeira
fundação sobre estes contratos** (`agi::arcana::ArcanaWorld`,
`agi::combat::SwordFighter`): regras e controles em
[v0.6 — Arcana & Combat](V0_6_ARCANA_AND_COMBAT.md); o que ela mudou aqui está
marcado *v0.6*. Cada item traz o símbolo no código; em caso de divergência, o
cabeçalho vence.

Regra geral de tempo: efeitos contínuos são reaplicados **por tick fixo**
(120 Hz), na ordem `plataformas cinemáticas → CharacterController::update →
PhysicsWorld::stepFixed`. Força aplicada uma vez por frame de render some
depois de um tick.

## A. Forças e impulsos

| Alvo | API | Contrato |
| --- | --- | --- |
| Corpo dinâmico | `RigidBody::applyForce`, `applyForceAtPoint` (N) | Acumula; consumida pelo próximo `stepFixed` (todos os subpassos de CCD) e zerada. Acorda o corpo. Ignorada em corpo estático/cinemático |
| Corpo dinâmico | `applyTorque` (N·m, *v0.6*) | Acumula como a força; ignorado com `lockRotation` |
| Corpo dinâmico | `applyImpulse`, `applyImpulseAtPoint` (N·s) | Muda a velocidade na hora. Acorda o corpo |
| Corpo dinâmico | `linearVelocity`/`angularVelocity` por `getBodyMut` | Escrita direta; o próximo passo acorda o corpo se a velocidade for não nula |
| Personagem | `CharacterController::addForce` (N, um tick), `addImpulse` (N·s), `addVelocity`, `setVelocity` | Valem no próximo `update()`. Velocidade para longe do chão descola o personagem |
| Vários corpos | `PhysicsWorld::wakeBody`, `wakeBodiesInAabb` | Acordam sem aplicar nada (efeito de área que só muda regras) |

- Ponteiro de `getBodyMut` expira em criação/remoção e **não deve ser guardado
  entre ticks**: é a aquisição que avisa a física de uma edição (pose,
  filtro, tipo, `gravityScale`). Guarde `BodyHandle`.
- **Telecinese** hoje: `raycast`/`overlapSphere` para escolher o alvo,
  `applyForce` por tick para segurar e mover (um controlador proporcional à
  distância do ponto desejado), impulso para arremessar. Puxar um corpo de uma
  pilha adormecida acorda a pilha inteira (ilha) e os corpos de cima caem ou
  vêm junto por atrito (`agi_sleep_solver_tests`: `testPullingFromAStack`,
  `testForceWakesThePile`).
- Corpo **cinemático** empurra com força limitada
  (`PhysicsConfig::kinematicPushAcceleration`, 250 m/s² × massa do empurrado):
  contra algo que não pode ceder, o cinemático atravessa em vez de esmagar,
  em qualquer velocidade (v0.5.1).
- *v0.6:* a telecinese (`ArcanaWorld::castTelekinesis`) é essa mola, com
  ganhos implícitos, amortecimento crítico linear e angular e limites de
  força, torque e velocidade de transporte por efeito.
- Falta: restrições/juntas (distância fixa, dobradiça).

## B. Gravidade por corpo

- `RigidBody::gravityScale` (escalar, padrão 1): a aceleração é
  `config().gravity * gravityScale`. `0` suspende, negativo inverte. Mudar por
  `getBodyMut` acorda o corpo no próximo passo; os vizinhos acordam por
  propagação se ele se mover.
- `PhysicsWorld::config().gravity` é a gravidade do mundo; mudá-la acorda
  todos os corpos adormecidos com `gravityScale != 0` no próximo passo.
- **Direção local diferente da do mundo (*v0.6*):** `RigidBody::gravityOverride`
  com `hasGravityOverride`. Enquanto ligado, o vetor vale no lugar de
  `config().gravity` para aquele corpo (`gravityScale` continua
  multiplicando), na integração e nos dois pontos de
  `PhysicsWorld::preStepConstraints` que descontam a gravidade do passo.
  Escreve-se por `getBodyMut`, como `gravityScale`: dar, tirar ou mudar o
  vetor acorda o corpo adormecido. Corpos sem override executam a mesma
  expressão de antes (golden hashes inalterados).
- Os campos de `ArcanaWorld` são donos desse vetor nos corpos dentro deles:
  não o use para outro fim num corpo que possa entrar num campo.
- *v0.6.6:* o sono exige suporte. Um corpo que a gravidade dele e as forças do
  passo moveriam (mais de 0,01 m/s²) só adormece enquanto os contatos devolvem
  pelo menos metade desse empurrão; um corpo sem peso adormece onde flutua
  (levitação parada). Até a `v0.6.5` um corpo sob menos de ~0,075 m/s²
  adormecia no ar; `canSleep = false` deixou de ser necessário para queda lenta.
- *v0.6.6:* os campos de `ArcanaWorld` desvanecem na borda e freiam, onde se
  opõem à gravidade de fora, o movimento ao longo dessa oposição: o que cai
  para cima para na borda. Regras e números em
  [v0.6.6, seção 6.6A](V0_6_6_PHYSICS_ADVANCED.md).

## C. Gravidade arbitrária no Character Controller

- `setGravityOverride(vetor)` / `clearGravityOverride()`: gravidade só deste
  personagem (ainda multiplicada por `CharacterConfig::gravityScale`).
  `gravity()` devolve a que está valendo.
- `setUpDirection(vetor)`: eixo da cápsula e referência de inclinação. A
  cápsula pivota no centro e o próximo `update()` despenetra. Chão, degraus,
  bordas e "andável" usam `up()`; nada no controlador lê `+Y`.
- Coberto por `agi_character_tests` (gravidade e `up` alterados, impulsos,
  forças) e exercitado no Playground (`G` alterna a gravidade do mundo, `F`
  aplica um impulso).
- *v0.6:* `setModifiers(CharacterModifiers)` escala velocidades e altura do
  salto sem tocar no `CharacterConfig`; é o que o aprimoramento usa.
  `ArcanaWorld` é dono do override de gravidade e dos modificadores do
  personagem que recebe.
- **Decisão da v0.6 sobre o salto:** a velocidade de decolagem continua
  calculada com a gravidade **do mundo**, como o `CharacterConfig` documenta
  (a força das pernas não muda). Um campo local muda a altura alcançada:
  medido 1,15 m sem campo, 2,30 m a meia gravidade, 0,575 m ao dobro
  (`agi_arcana_tests`). A proposta anterior, usar `gravity()`, manteria a
  altura e mudaria só a duração; **fica para o responsável confirmar jogando.**
- ***v0.6.7B* (referencial gravitacional):** os três limites que estavam aqui
  deixaram de existir. O `up` do personagem segue a gravidade que ele sente
  (`CharacterConfig::alignToGravity`), a `CharacterCamera` leva o seu
  referencial junto, e chão é o que sustenta o peso: num campo invertido ele
  anda no teto, num lateral cai para a parede e anda nela, sem peso deriva.
  Há uma terceira camada, a gravidade **própria** (`setPersonalGravity`), que
  vence a do lugar e a do mundo e tem outro dono: `ArcanaWorld` continua dono
  só de `setGravityOverride`. Regra, giro, limites e medições em
  [v0.6.7B](V0_6_7B_DIRECTIONAL_GRAVITY.md).
- Limites conhecidos: o Playground só alterna gravidades verticais; só o
  jogador tem referencial (não há NPC com controlador).

## D. Eventos de contato e impacto

Não há callbacks. O que existe é leitura depois do passo:

- *v0.6.1:* `PhysicsWorld::impacts()`: para corpos com
  `RigidBody::reportImpacts`, cada contato em que algum ponto fecha acima de
  `PhysicsConfig::impactSpeedThreshold` (1 m/s), **em todos os subpassos de
  CCD do passo**, com velocidade de fechamento, massa efetiva e a velocidade
  de cada lado, medidos no centro da área de contato antes de o solver
  responder (`ContactImpact`). Contato em repouso, pilha e deslize nunca
  entram; nada é descartado. É a evidência que o RPG Core converte em dano
  ([v0.6.1](V0_6_1_RPG_CORE.md)); os dois itens (1) e (2) da lista de faltas
  abaixo continuam abertos na forma geral (eventos de início e fim por par,
  maior impulso do tick).

- `PhysicsWorld::activeManifolds()`: os contatos resolvidos no **último
  subpasso**. Cada `ContactManifold` tem `bodyA`/`bodyB` (handles), `normal`
  (de A para B), até 4 `points` com `position`, `penetration` e
  `normalImpulse` (N·s acumulado no subpasso). A soma de `normalImpulse` de
  um manifold é o impacto daquele par; dividir por `dt` dá a força média.
  Válido até o próximo `stepFixed`.
- Só aparecem pares com pelo menos um corpo dinâmico acordado: corpo
  adormecido não tem manifold (v0.5.1). `isGrounded(handle)` segue a mesma
  regra.
- `PhysicsStepStats` (`lastStepStats()`): subpassos de CCD, manifolds, pontos
  de contato, corpos acordados/adormecidos, corpos acordados pelo mundo.
- Personagem: `CharacterEvents` (`landed` + `landingSpeed`, `jumped`,
  `leftGround`, `steppedUp`, `crushed`, `teleported`) e
  `CharacterDebugInfo::contacts` (ponto, normal e tipo de cada contato do
  último `update()`).
- *v0.6.6:* **início e fim de contato por par**, para corpos com
  `RigidBody::reportContacts`: `PhysicsWorld::contactEvents()` (um evento por
  par e por passo, deduplicado entre subpassos de CCD; fim = um passo inteiro
  sem manifold, e adormecer não encerra), `contactPairs()` e `areTouching()`
  para o estado. "Persistir" é estado, não evento. Remoção de corpo encerra o
  par no mesmo passo. Toques do CCD por varredura entram nos impactos e nos
  eventos. Contratos: [v0.6.6, seção 6.6C](V0_6_6_PHYSICS_ADVANCED.md).
- *v0.6.6:* `PhysicsWorld::kinematicBlocks()`: o corpo cinemático que não pôde
  seguir no último passo, quem o barrou e a normal.
- Falta: o maior impulso do tick inteiro quando há subpassos de CCD (só o
  último subpasso fica visível em `activeManifolds()`; `impacts()` cobre a
  velocidade de fechamento de todos).

## E. Volumes de influência

- Consultas (`PhysicsWorld`): `overlapAabb`, `overlapSphere`, `overlapBox`,
  `overlapCapsule`, `raycast`, `sphereCast`, `capsuleCast`, todas com
  `QueryFilter` (categoria/máscara, tipos de corpo, `ignoreBody`). Enxergam
  corpos adormecidos e o estado mais recente (edições ainda não aplicadas às
  árvores são testadas à parte). Ordem de grandeza: 1 a 2 µs por consulta em
  8 mil corpos.
- Padrão de um volume (campo gravitacional, cúpula de antimagia, onda de
  choque) hoje, por tick: consultar a forma, e para cada handle aplicar
  força/impulso ou trocar `gravityScale`. Aplicar força já acorda; se o
  volume só muda regras, chame `wakeBodiesInAabb`.
- `CollisionFilter` (categoria/máscara por corpo) separa quem colide com
  quem; o personagem usa `kCharacterCollisionCategory`. Um corpo com máscara
  zero não colide com nada e fica invisível às consultas com filtro padrão.
- *v0.6.6:* **sensores** (`PhysicsWorld::createSensor`, `SensorHandle`):
  volume de caixa, esfera ou cápsula sem resposta física, com filtro próprio,
  fora das árvores de colisão e invisível às consultas. `sensorEvents()` dá
  entrada e saída por passo (com o motivo da saída: saiu, corpo removido,
  sensor removido); "estar dentro" é estado (`sensorOverlaps`,
  `sensorContains`), sem evento por tick: um corpo adormecido dentro de um
  sensor parado custa zero. Um volume de gameplay que só precisa saber quem
  entrou e saiu deve usar um sensor em vez de consultar a forma a cada tick;
  os campos da Arcana continuam por consulta (não foram migrados). Contratos:
  [v0.6.6, seção 6.6C](V0_6_6_PHYSICS_ADVANCED.md).

## F. Identidade de manifestações mágicas

- `BodyHandle` e `EntityHandle` são identidades geracionais de 64 bits
  (`SlotMap`, [ADR 0003](adr/0003-generational-slot-storage.md)): um handle
  antigo devolve `nullptr` depois de remoção, de reutilização do slot **e de
  `clear()`** — verificado na v0.5.1 por testes de reset múltiplo em
  `SlotMap`, `Scene`, `PhysicsWorld` e `CharacterController`. Toda API que
  recebe handle obsoleto devolve `false`/`nullptr` e não altera nada.
- Uma manifestação (feitiço ativo, vínculo telecinético, artefato em uso) deve
  viver num contêiner próprio do gameplay, de preferência outro
  `SlotMap<Manifestacao, Tag>`, guardando **handles** dos alvos e
  revalidando-os a cada tick (`isAlive`/`getBody`). Nunca ponteiros.
- `RigidBody::linkedEntity` liga corpo e entidade; vínculo obsoleto é
  detectado e limpo na sincronização ([ADR 0004](adr/0004-change-driven-physics-sync.md)).
- Handles valem dentro de um processo e de um contêiner. Não sobrevivem a
  save/load nem identificam "o mesmo objeto" entre dois mundos: identidade
  persistente (GUID de conteúdo, ID de save) é um conceito separado, ainda
  não implementado.

## G. Onde `+Y` ainda é "para cima"

Caminhos que assumem a vertical do mundo e podem interferir com gravidade
local. Nenhum foi alterado nesta entrega; trocar todos por um vetor sem
critério mudaria comportamento validado.

| Local | O que assume | Efeito com gravidade local | Quando mexer |
| --- | --- | --- | --- |
| `Narrowphase.cpp`, guarda de costura em `collideBoxBox` | **Resolvido na `v0.6.6`:** a face preferida é a que sustenta o corpo móvel contra a gravidade dele (`supportUp`) | Parede ou teto que é chão para o corpo recebe a mesma guarda | — |
| `PhysicsWorld::isGrounded` | **Resolvido na `v0.6.6`:** "para cima" é `-effectiveGravity` do corpo; `isSupported(h, up)` aceita qualquer direção | Corpo sem peso responde `false` | — |
| `CharacterController::jump` | Módulo da gravidade do mundo | A altura do salto muda com o campo local (decisão da v0.6, seção C) | Se o responsável preferir altura constante: `gravity()` (uma linha) |
| `ArcanaWorld::fieldGravityAt`, `ArcanaWorld::reflect` (*v0.6*) | `Vec3::up()` como eixo de desempate: repulsão exatamente no centro do campo; envergadura de um corte refletido | Nenhum fora desses casos degenerados | Junto com gravidade arbitrária do personagem |
| `ArcanaGame::fieldCenter`, emissores e raias (*v0.6*) | Campos e raias montados sobre o chão em `+Y` | É conteúdo do vilarejo | Ao criar cenário com outro "para baixo" |
| `CharacterCamera` / `Camera` (`lookAtLH` com `Vec3::up()`) | **Resolvido na `v0.6.7B`:** a vista tem um referencial levado com o `up` do personagem (`CharacterCamera::frame`, `Camera::setFrame`); com `+Y` é a identidade | — | — |
| `Capsule::upright` | Constrói no eixo `Y` | Só um construtor de conveniência; o controlador usa `m_up` | Não precisa |
| Normais de fallback (`Vec3::up()` em contatos degenerados) | Eixo arbitrário quando dois centros coincidem | Nenhum | Não precisa |
| Critério de sono | **Resolvido na `v0.6.6`:** exige suporte contra a gravidade do corpo e as forças do passo (seção B) | — | — |
| `ElementWorld` (queda d'água) | Continua com `+Y` | Água conjurada cai para o chão do mundo mesmo junto de quem anda numa parede | Quando houver água em cenário com outro "para baixo" |
| `ArcanaGame::swordFrame`, corpo seguro, item largado (guinada em `+Y`) | **Resolvido na `v0.6.7B`:** a guinada é um ângulo de `AimFrame::frame` | — | — |
| `PlaygroundLevel`, `PlaygroundApp` (`cycleGravity`, respawn, HUD) | Nível construído com `Y` para cima; gravidades só verticais | É conteúdo, não engine | Ao criar a bancada de gravidade local |
| Renderer (`computeLightViewProj`) | `up` de referência da luz | Sem relação com a física | Não precisa |

## H. Sono: o que o gameplay precisa saber

Regra completa em `PhysicsWorld.hpp` ("Sleeping"). Em resumo: corpos que se
tocam formam uma ilha, a ilha dorme e acorda inteira, e um corpo adormecido
custa zero até ser tocado, empurrado, ter o suporte alterado ou a gravidade
mudada. `RigidBody::isSleeping` é só leitura para o jogo. Suporte removido,
teleportado, com filtro trocado ou plataforma que começa a andar acordam o
que estava em cima; o teste `agi_sleep_solver_tests` cobre cada caso.

## I. Escopo consolidado de entrada da `v0.6.0` (Arcana e Artefatos Demoníacos)

> *v0.6:* os itens 2 a 4 foram implementados, com uma diferença deliberada no
> salto (seção C). O item 1 continua aberto: nenhum playtest humano foi feito.
> Estado e limites: [handoff v0.6.0](handoffs/v0.6.0.md).

Conforme o [Master Roadmap](MASTER_ROADMAP.md) e a [Visão de Produto](vision/GAME_DESIGN.md), a `v0.6.0` inaugura a fundação de RPG com um recorte enxuto e representativo apoiado nos contratos acima:

1. **Verificação prévia de responsividade (`v0.5.3` / `2abbbf9`):**
   - A perda de toques curtos de teclado e mouse dentro do mesmo frame foi corrigida em `0c46522` (`InputSystem::frameEvents()` + `InputMap::update`, validada por `agi_input_tap_tests`; [evidência](releases/evidence/v0.5.3/input-taps.md)).
   - Permanece pendente o **playtest humano** de movimentação/câmera/sombras e a decisão humana sobre dois limites registrados: *polling* uma vez por frame no gamepad XInput e redução de até 1 frame na antecedência garantida do *jump buffer* em FPS baixo.
2. **Ajustes cirúrgicos na física/controlador (Seções B e G):**
   - `CharacterController::jump` passando a usar `gravity()` em vez da gravidade global do mundo;
   - Vetor opcional de gravidade por corpo (`gravityOverride`) integrado em `stepSingleInternal` e `preStepConstraints`, evitando erro de restituição quando a direção gravitacional difere do mundo.
3. **Mecânicas iniciais de `AGI Arcana`:**
   - **Telecinese:** seleção (`raycast`/`overlapSphere`), sustentação, atração/repulsão, ajuste de distância, rotação e arremesso sobre corpos dinâmicos reais;
   - **Gravidade local:** redução, aumento, inversão, redirecionamento e volumes localizados sobre corpos e `CharacterController`;
   - **Magia aplicada a armas:** aprimoramento temporário, manipulação espacial e projeção de cortes de energia, com VFX funcional e legível.
4. **Artefatos demoníacos de antimagia (*decisão criativa aprovada; regras técnicas em experimentação*):**
   - A antimagia **não** é escola aprendível convencional, mas poder raro vinculado às **três espadas demoníacas**: **Anulação** (encerra sustentação mágica ativa sem reverter consequências físicas já produzidas, como queda gravitacional subsequente ou calor já transferido), **Reflexão** (redireciona manifestações elegíveis preservando atribuição e impedindo ciclos infinitos entre refletores) e **Absorção** (captura até capacidade finita com estado visual legível; reúso de carga como hipótese experimental).
