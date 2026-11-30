---
name: agi-physics
description: "Física de corpos rígidos da AGI Engine: PhysicsWorld, RigidBody, broadphase por árvores AABB, narrowphase SAT, solver de impulsos sequenciais, warm start, sono por ilha e wake-up, corpos cinemáticos, consultas espaciais, filtros de colisão, golden hashes e, desde a v0.6.6, juntas (distância, fixa, dobradiça, corrediça), sensores, eventos de contato, colisores cápsula, casco convexo e composto, CCD por varredura e gravidade arbitrária. Use ao alterar ou depurar engine/src/physics, ao investigar corpo que atravessa, quica, afunda, flutua, não dorme ou não acorda, porta ou mecanismo que cede, treme ou se solta, sensor ou evento de contato perdido ou repetido, e ao aplicar forças, impulsos ou gravidade por corpo (base de telecinese e magia). Não cobre o CharacterController (agi-responsive-gameplay) nem colisores de cenário .scene (agi-assets)."
---

# AGI — física

Caminhos relativos à raiz do repositório. Contratos completos estão nos
comentários de `engine/include/agi/physics/PhysicsWorld.hpp`; para o que o
código faz hoje, o cabeçalho vence um guia. Ele não revoga contrato aprovado
(ADR aceita, `AGENTS.md`, pilar de design): divergência é defeito ou dívida a
registrar.

## Escopo

`engine/include/agi/physics/`, `engine/src/physics/` e quem chama essas APIs.
Vizinhos: personagem em `agi-responsive-gameplay`; colisores declarados em
`.scene` em `agi-assets`; custo e medição em `agi-performance`.

## Antes de mexer

1. **Reproduza em teste primeiro.** Toda correção de física da v0.5 e v0.5.1
   começou por um teste que falhava com números (prensa a 2.000 m/s, caixa
   afundando 118 mm). Sintoma e causa de cada caso: [references/lessons.md](references/lessons.md).
2. Descubra se a mudança altera resultados de ponto flutuante. Se altera, os
   golden hashes mudam e isso precisa ser intencional (seção Golden).
3. Localize a etapa do passo que você vai tocar (abaixo) e leia a função inteira.

## O passo, na ordem real

`PhysicsWorld::stepFixed(dt)` em `engine/src/physics/PhysicsWorld.cpp`:

1. `beginEventStep()` e `applyPendingWakeUps()`: edições feitas desde o passo
   anterior chegam aos adormecidos e aos eventos.
2. Subpassos de CCD: discretos, até 16, mirando 45% do menor raio característico.
   Reduz tunelamento; não é garantia. Corpo com `RigidBody::sweptCcd` não entra
   nessa conta: é varrido sozinho (item 3).
3. Por subpasso, `stepSingleInternal`: integra forças e gravidade só nos
   dinâmicos acordados e classifica a atividade de cada corpo → `detectCollisions`
   (broadphase + narrowphase, wake-up e filtro por junta) → `prepareJoints` →
   `preStepConstraints` (duas passadas: tudo que lê velocidade, inclusive o
   orçamento de `limitKinematicPush`, antes de qualquer warm start) →
   `warmStartJoints` → por iteração de velocidade, juntas e depois contatos →
   `rebuildManifoldCache` → `sweepFastBodies` (só se algum corpo pediu) → integra
   poses → correção de posição (NGS: contatos e depois `solveJointPositions`) →
   `updateSleeping`. Depois de cada subpasso, `trackSubstep()` alimenta sensores
   e contatos relatados.
4. `finishEventStep()` publica os eventos do passo inteiro; zera acumuladores de
   força; atualiza as árvores para as consultas entre passos.

Padrões em `PhysicsConfig`: 120 Hz, 16 iterações de velocidade, 5 de posição,
`penetrationSlop` 3 mm, `kinematicPushAcceleration` 250 m/s², broadphase `Auto`
(laço quadrático abaixo de 256 corpos, árvores a partir daí).

## Invariantes

- **Ordem canônica de pares:** ordenados por `(indexA, indexB)` em todos os
  `BroadphaseMode`, igual a `computeBroadphasePairsReference`. O solver
  (Gauss-Seidel) e os golden dependem dela. O oráculo quadrático fica.
- **Zero alocação em regime estacionário** dentro do passo (buffers de scratch
  reutilizados).
- **Sono é por ilha e é do mundo.** Nunca escreva `RigidBody::isSleeping`. Um
  adormecido não gera par, manifold nem trabalho de solver, mas continua visível
  às consultas. `activeManifolds()` e `isGrounded()` não o incluem.
- **Edição por aquisição do tick:** pose, colisor, tipo, filtro, `gravityScale`,
  `gravityOverride` e `canSleep` são escritos por `getBodyMut`, `teleportBody` ou
  `setCollisionFilter` do tick corrente. É isso que acorda o que dependia do corpo.
- **Gravidade local (v0.6):** com `hasGravityOverride`, `gravityOverride` vale
  no lugar de `config().gravity` para o corpo (`gravityScale` ainda multiplica).
  Corpos sem override executam a expressão antiga, bit a bit: é o que mantém os
  golden. Os campos de `ArcanaWorld` são donos desse vetor (skill `agi-arcana`).
- **Força é por tick fixo.** `applyForce*` é consumida pelo próximo `stepFixed`
  e zerada; efeito contínuo reaplica a cada tick, na ordem plataformas
  cinemáticas → `CharacterController::update` → `stepFixed`.
- **Manifold cinemático–dinâmico tem orçamento de impulso;** os demais têm
  limite infinito, o que mantém seus resultados bit a bit.
- **Impactos (v0.6.1):** `PhysicsWorld::impacts` lista, por `stepFixed` e com
  todos os subpassos de CCD, os contatos de corpos com
  `RigidBody::reportImpacts` em que algum ponto fecha acima de
  `PhysicsConfig::impactSpeedThreshold`: velocidade de fechamento, massa
  efetiva e quanto cada lado vinha (`ContactImpact`), medidos no centro da
  área de contato **antes** do solver. Só leitura dentro de
  `preStepConstraints`: contato em repouso nunca entra, nada é descartado e
  os golden não mudam. O que um impacto significa é de quem lê (`agi-rpg-core`).
- **`PhysicsMaterial` diz também do que o corpo é feito (v0.6.2):** `Substance`
  (madeira, pedra, metal, borracha, gelo, carne), posta pelos presets e
  guardada no que era preenchimento. A física não a lê; quem lê é o
  `ElementWorld` (`agi-elements`), que também cria e remove corpos estáticos de
  gelo em tempo de execução e aplica o vento com `applyForce`.
- **Gravidade arbitrária (v0.6.6):** "para cima" de um corpo é o oposto da
  gravidade efetiva dele. `isGrounded` e `isSupported` usam isso, a guarda de
  emenda da narrowphase (`supportUp`) também. Um corpo só dorme se algo o
  sustenta: os impulsos de contato e de junta do subpasso têm de segurar ao
  menos metade de massa × aceleração × dt quando a aceleração passa de
  `kSleepAccelerationFloor`. Para `-Y` o resultado é bit a bit o de antes.
- **Juntas (v0.6.6):** `JointHandle` geracional; remover um corpo remove as
  juntas dele; corpos ligados não colidem entre si a menos que a junta peça;
  ilha, sono e wake-up atravessam juntas. Velocidade: juntas antes dos
  contatos. Posição: juntas depois dos contatos (a junta tem a última palavra
  sobre onde o corpo fica). Sem juntas no mundo o passo é o da v0.6.5.
  Contratos e limites: `docs/V0_6_6_PHYSICS_ADVANCED.md`, seção 6.6B.
- **Sensores e eventos de contato (v0.6.6):** sensor não é corpo (árvore
  própria, invisível a consultas e à broadphase de colisão). Eventos saem uma
  vez por `stepFixed`, nunca por subpasso, e nunca por callback. "Ficar" é
  estado (`sensorContains`, `areTouching`), não evento. O rastreador só encerra
  um par quando um dos lados foi olhado no subpasso: adormecer não encerra
  contato nem tira ninguém de um sensor.
- **Formas (v0.6.6):** `Collider` continua com 20 bytes (afirmado em
  `Collider.hpp`); cápsula é do próprio colisor, casco e composto vêm do
  registro `CollisionShapes` por índice e geração (forma destruída vira colisor
  vazio). `halfExtents` das formas novas é a caixa envolvente. Caixa × caixa,
  esfera × esfera e esfera × caixa são os caminhos dos golden: não passam pelo
  código novo. Um par pode ter vários manifolds (`Narrowphase::collideAll`,
  `ContactManifold::featureId` no cache de warm start). Matriz do que é
  suportado: `docs/V0_6_6_PHYSICS_ADVANCED.md`, seção 6.6D.
- **CCD por varredura (v0.6.6):** opcional por corpo, custo só de quem pede. A
  garantia é do **centro** do corpo varrido contra o que existe no subpasso;
  cinemático rápido e teleporte não são varridos. Contra estático ou
  cinemático a varredura responde e o corpo segue no mesmo subpasso (até 4
  impactos). Contra **dinâmico** ela só para o corpo no toque, com a velocidade
  que trazia: quem responde é o solver, no subpasso seguinte, com tudo o mais
  que segura ou toca os dois (fechamento da v0.6.6).
- **Consultas de haste (v0.6.7A):** `SpatialQuery::castRodMotion` e
  `PhysicsWorld::castRodMotion` (`RodMotionCast.cpp`) varrem seções de uma
  haste rígida de uma pose a outra, com translação, giro e deslize, contra
  corpos parados ou em movimento. O avanço conservativo só é seguro porque a
  distância de `closestSegmentBody` é exata (limite inferior) e cada parte é
  convexa: ao criar um tipo de colisor, a distância segmento × forma dele tem
  de valer as duas coisas, ou a espada atravessa (`agi_rod_motion_tests`
  confere testemunhas e planos por tipo). `separationSegmentBody` dá
  separação com sinal e saída também dentro de caixa e casco.
  `QueryFilter::movingCategoryBits` e `ignoreMore` valem para todas as
  consultas. Nada disso roda no passo. Provas e limites:
  `docs/V0_6_7_BLADE_COLLISION.md`.
- Reprodutibilidade vale para o mesmo build; não entre toolchains.

## Golden hashes

`tests/GoldenPhysicsTests.cpp` congela cinco hashes: os manifolds da
narrowphase e quatro trajetórias. Narrowphase e barragem de CCD ainda são os
valores da v0.2.2; as duas pirâmides e a arena foram regenerados na v0.5.1
porque o comportamento antigo estava errado.

- Mudança que não deveria alterar resultados: o teste tem de passar intacto.
- Mudança que altera de propósito: rode `agi_golden_physics_tests --print`,
  atualize a tabela, escreva no próprio teste por que mudou e afirme ao lado um
  invariante que mostre que o novo comportamento é o certo (a pirâmide repousa,
  mantém a forma e dorme inteira). Um hash só diz "igual a quando foi gravado".
- Os quatro perfis sempre produziram os mesmos valores; divergência entre
  perfis é defeito.

## Erros conhecidos

Resumo; diagnóstico completo em [references/lessons.md](references/lessons.md).

- Ler velocidade de impacto depois de warm start de outro manifold → quique espúrio.
- Decair o warm start (×0,85) → pilhas desabam sozinhas e prensa lenta não cede.
- Tratar par (adormecido, estático) como ativo → custo de mundo inteiro em repouso.
- Suporte removido sem acordar quem estava em cima → caixas no ar.
- `+Y` embutido: a física não tem mais (v0.6.6); o que resta (altura do salto,
  câmera, queda de água de Elements) está em `docs/ARCANA_READINESS.md`,
  seção G; não troque sem critério.
- Gravidade que troca de sinal num degrau (borda dura de um campo invertido) é
  um poço sem perda: o corpo oscila para sempre. Quem escreve a gravidade tem
  de desvanecê-la (`ArcanaWorld::fieldEdgeWidth`, skill `agi-arcana`).
- Junta resolvida antes dos contatos também na posição: porta trancada abre
  1,47° sob um caixote. Fechar a folga de âncora por impulso com limite
  engatado desfaz a rotação recém-corrigida (use translação).
- Varredura que para antes de tocar: a narrowphase não vê contato e o corpo
  fica preso com velocidade, ou gira em torno da ponta e atravessa. O avanço
  termina um pouco dentro (40% da folga).
- Ponto de contato tirado do eixo separador em vez do manifold na pose do
  toque: alavanca de metros numa parede grande, e a caixa atravessa.
- Amostrar mais direções do que candidatos ao construir um casco: os candidatos
  vêm todos de uma calota e o casco sai com 20% do volume.
- Responder a um impacto fora do solver, contra um corpo dinâmico, como se ele
  fosse livre e o único tocado: um caixote varrido que encostava em dois
  caixotes de uma pilha era respondido pelo que tocava com uma tira da face e
  saía girando a 13,9 rad/s (`agi_telekinesis_throw_tests --trace` mostra o
  toque tick a tick). A varredura acha o instante e o lugar; a resposta contra
  o que o solver conhece é do solver.
- Membro que possui memória dentro de `RigidBody`: `PhysicsMaterial::name` era
  `std::string` e copiar um corpo (a varredura copia dois por toque, o composto
  um por par de filhos) alocava em Debug, pelo proxy de depuração da STL, e
  alocaria em qualquer build com um nome de mais de 15 caracteres. Só a matriz
  Debug viu (3.600 alocações em 12.000 ticks; Release 0). Hoje o nome é
  `std::string_view` e `RigidBody` é afirmado trivialmente copiável: rode os
  testes de "zero alocação" também em Debug.
- Medir alocação com aquecimento que não chegou ao pico de contatos: os vetores
  do solver ainda crescem e parecem vazamento do código novo.
- Caso raro (forma nova, composto) escrito dentro de função quente:
  `RigidBody::updateWorldInertia` e `Narrowphase::collide` ficaram 16% a 23%
  mais lentas para caixa e esfera na v0.6.6 até o caso raro sair da função
  (`CollisionShapes::worldInvInertia`, `collideDeepest`). As funções inline de
  `Collider.hpp` só tratam caixa e esfera; o resto é chamado fora de linha.
  Diagnóstico e método: skill `agi-performance`, *Erros conhecidos*.
- Campo novo no fim de `RigidBody`: o corpo cresce e o custo aparece longe
  (a v0.6.1 pôs `reportImpacts` no fim e depois o moveu para o preenchimento
  ao lado de `hasGravityOverride`, onde não muda o tamanho). Procure um buraco
  de alinhamento antes de aumentar a estrutura.
- Reescrever a cada tick, por `getBodyMut`, um valor que depende da posição do
  corpo (gravidade de um campo radial): a diferença de um fio entre a pose de um
  tick e a do seguinte acorda o corpo toda vez que ele adormece. Compare antes
  de escrever, com tolerância para adormecidos (v0.6, `applyFieldsToBodies`).

## Performance

Ordem de grandeza medida (Release, Ryzen 5800X): vilarejo andando ≈ 26 µs por
tick com 173 corpos (v0.5.3); Playground 39 µs com 436 e cena de 1.503 corpos
toda adormecida 3,4 µs (v0.5.1); consulta espacial 1 a 2 µs em 8 mil corpos
(v0.4). Cada número vale para a cena, o commit e a máquina em que foi medido:
serve para notar regressão em cena parecida, não é orçamento nem meta do jogo. Itens abertos
(P2, P9, P10, P13 a P17) em `docs/PERFORMANCE_BACKLOG.md`; não os resolva de
passagem.

## Validação

Proporcional ao risco (tabela em `agi-testing`). Para mudança que toca o
passo: `agi_sleep_solver_tests`, `agi_kinematic_contact_tests`,
`agi_contact_impact_tests`, `agi_spatial_physics_tests`,
`agi_golden_physics_tests`, `agi_data_foundation_tests`, `agi_engine_tests`,
e os da v0.6.6 conforme a área: `agi_gravity_stability_tests`,
`agi_joint_tests`, `agi_sensor_tests`, `agi_collider_tests`,
`agi_collision_integrity_tests`, `agi_telekinesis_throw_tests` e
`agi_collision_lab_tests` (a bancada inteira sem janela; `--report` imprime as
medições). Consultas espaciais e filtros: também `agi_rod_motion_tests` e
`agi_blade_clearance_tests` (a espada depende delas). O rótulo `physics` do
CTest roda todos. Se contato ou movimento
mudou, também `agi_character_tests`, `agi_playground_level_tests` e os dois
testes do vilarejo: o personagem e os níveis dependem do comportamento exato.
Casos adversariais exigidos (NaN, dt inválido, suporte retirado, gravidade
alterada em adormecidos): `docs/QUALITY_GATES.md`.

## Pronto quando

- existe teste que falhava antes e passa agora, com o número medido antes e depois;
- golden intactos, ou regenerados com a justificativa escrita no teste;
- os testes da seção Validação passam em Release, e a suíte nos quatro perfis
  no fechamento;
- mudança de contrato está no comentário de `PhysicsWorld.hpp`;
- o que ficou em aberto foi para o backlog com medição e hipótese separadas.

## Referências

- `engine/include/agi/physics/PhysicsWorld.hpp` (contratos, seção *Sleeping*), `RigidBody.hpp`, `Contact.hpp`, `SpatialQuery.hpp`, `DynamicAabbTree.hpp`
- `engine/src/physics/PhysicsWorld.cpp`, `Narrowphase.cpp`, `Joints.cpp`, `Sensors.cpp`, `CollisionShapes.cpp`, `ConvexPolytope.cpp`, `ContinuousCollision.cpp`
- `engine/include/agi/physics/Joint.hpp`, `Sensor.hpp`, `PairTracker.hpp`, `CollisionShapes.hpp`, `Collider.hpp`
- `docs/V0_6_6_PHYSICS_ADVANCED.md` (contratos, matriz de colisores, mecanismos de CCD, limites e tolerâncias), `docs/handoffs/v0.6.6.md` (causas medidas e decisões)
- `sandbox/src/lab/CollisionLab.hpp` (a bancada: exemplo de porta, mecanismo, sensor e disparo varrido só com a API pública)
- `docs/ARCANA_READINESS.md` (forças, gravidade, eventos de contato, volumes: o que existe e o que falta)
- `docs/adr/0007-dynamic-aabb-tree-broadphase.md`, `docs/V0_4_SCALABLE_PHYSICS.md`
- `docs/handoffs/v0.5.1.md`, `docs/releases/evidence/v0.5.1/README.md`
