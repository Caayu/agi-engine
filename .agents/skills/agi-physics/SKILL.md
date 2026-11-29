---
name: agi-physics
description: "Física de corpos rígidos da AGI Engine: PhysicsWorld, RigidBody, broadphase por árvores AABB, narrowphase SAT, solver de impulsos sequenciais, warm start, CCD, sono por ilha e wake-up, corpos cinemáticos, consultas espaciais (raycast, overlap, sphereCast, capsuleCast), filtros de colisão e golden hashes. Use ao alterar ou depurar engine/src/physics, ao investigar corpo que atravessa, quica, afunda, flutua, não dorme ou não acorda, e ao aplicar forças, impulsos ou gravidade por corpo (base de telecinese e magia). Não cobre o CharacterController (agi-responsive-gameplay) nem colisores de cenário .scene (agi-assets)."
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

1. `applyPendingWakeUps()`: edições feitas desde o passo anterior chegam aos adormecidos.
2. Subpassos de CCD: discretos, até 16, mirando 45% do menor raio característico.
   Reduz tunelamento; não é garantia.
3. Por subpasso, `stepSingleInternal`: integra forças e gravidade só nos
   dinâmicos acordados e classifica a atividade de cada corpo → `detectCollisions`
   (broadphase + narrowphase) → `preStepConstraints` (duas passadas: tudo que lê
   velocidade, inclusive o orçamento de `limitKinematicPush`, antes de qualquer
   warm start) → solver de velocidade → `rebuildManifoldCache` → integra poses →
   correção de posição (NGS split-impulse) → `updateSleeping`.
4. Zera acumuladores de força; atualiza as árvores para as consultas entre passos.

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
- `+Y` embutido: `isGrounded`, guarda de costura da narrowphase, altura do salto.
  Inventário em `docs/ARCANA_READINESS.md`, seção G; não troque sem critério.
- Corpo sob aceleração muito fraca adormece no ar (backlog P17).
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
`agi_golden_physics_tests`, `agi_data_foundation_tests`, `agi_engine_tests`. Se contato ou movimento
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
- `engine/src/physics/PhysicsWorld.cpp`, `Narrowphase.cpp`
- `docs/ARCANA_READINESS.md` (forças, gravidade, eventos de contato, volumes: o que existe e o que falta)
- `docs/adr/0007-dynamic-aabb-tree-broadphase.md`, `docs/V0_4_SCALABLE_PHYSICS.md`
- `docs/handoffs/v0.5.1.md`, `docs/releases/evidence/v0.5.1/README.md`
