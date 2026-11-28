# Arcana Readiness — contratos e pontos de extensão (v0.5.1)

O que a engine **já oferece** para magia sistêmica, telecinese, manipulação
gravitacional, combate marcial arcano e artefatos demoníacos, com o contrato
de cada ponto e o que falta. Nada aqui implementa um sistema mágico: a v0.5.1
só corrigiu a física por baixo (sono, solver, identidade, telemetria — ver
[handoff](handoffs/v0.5.1.md)). Cada item traz o símbolo no código; em caso de
divergência, o cabeçalho vence.

Regra geral de tempo: efeitos contínuos são reaplicados **por tick fixo**
(120 Hz), na ordem `plataformas cinemáticas → CharacterController::update →
PhysicsWorld::stepFixed`. Força aplicada uma vez por frame de render some
depois de um tick.

## A. Forças e impulsos

| Alvo | API | Contrato |
| --- | --- | --- |
| Corpo dinâmico | `RigidBody::applyForce`, `applyForceAtPoint` (N) | Acumula; consumida pelo próximo `stepFixed` (todos os subpassos de CCD) e zerada. Acorda o corpo. Ignorada em corpo estático/cinemático |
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
- Falta: restrições/juntas (segurar um corpo a distância fixa hoje é força de
  mola), limite de força por efeito, e amortecimento angular dedicado para
  objetos levitados.

## B. Gravidade por corpo

- `RigidBody::gravityScale` (escalar, padrão 1): a aceleração é
  `config().gravity * gravityScale`. `0` suspende, negativo inverte. Mudar por
  `getBodyMut` acorda o corpo no próximo passo; os vizinhos acordam por
  propagação se ele se mover.
- `PhysicsWorld::config().gravity` é a gravidade do mundo; mudá-la acorda
  todos os corpos adormecidos com `gravityScale != 0` no próximo passo.
- **Direção local diferente da do mundo:** ainda não há vetor de gravidade por
  corpo. O equivalente hoje é `gravityScale = 0` mais
  `applyForce(massa * g_local)` por tick. Funciona, mas a restituição e o
  teste de separação do solver descontam só a gravidade *do mundo* escalada
  (`gravScaleDiff` em `PhysicsWorld::preStepConstraints`), então o quique de
  um corpo sob gravidade local por força tem um erro de até `|g_local| · dt`
  (8 cm/s a 1 g).
- Menor extensão correta para a v0.6: um vetor opcional por corpo (por
  exemplo `gravityOverride` + flag) somado no mesmo ponto de
  `stepSingleInternal` em que a gravidade entra, e usado nos dois lugares de
  `preStepConstraints` que hoje leem `gravityScale`. Mudança de três linhas na
  integração; os testes de sono já cobrem a mudança de gravidade por corpo.
- Um corpo sob aceleração muito fraca (abaixo de ~0,075 m/s², isto é,
  `gravityScale` menor que ~0,008 a 1 g) não passa de 0,045 m/s em 0,6 s, é
  considerado em repouso e **adormece no ar**: o critério de sono olha só
  velocidades (0,045 m/s e 0,065 rad/s por 0,6 s). Para levitação parada isso
  é o desejado; para uma queda muito lenta use `canSleep = false` no corpo
  enquanto o efeito durar.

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
- Limites conhecidos: a altura do salto é calculada com o módulo da gravidade
  **do mundo**, não do override (`CharacterController::jump`); a
  `CharacterCamera` recebe `up` no alvo mas a vista ainda assume `+Y`; o
  Playground só alterna gravidades verticais.

## D. Eventos de contato e impacto

Não há callbacks. O que existe é leitura depois do passo:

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
- Falta, nesta ordem de utilidade para dano por impacto e áudio: (1) eventos
  início/persistência/fim por par — o cache de warm start já mantém as chaves
  de par ordenadas de um passo para o outro (`m_cacheKeys`), e a diferença
  entre duas listas ordenadas é o lugar natural para emiti-los; (2) o maior
  impulso do tick inteiro quando há subpassos de CCD (hoje só o último
  subpasso fica visível); (3) corpos sensores.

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
- Falta: corpo sensor (sobreposição sem resposta) com eventos de entrada e
  saída. Até existir, entrada/saída é a diferença entre os conjuntos de
  handles de dois ticks, mantida por quem é dono do volume.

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
| `Narrowphase.cpp`, guarda de costura em `collideBoxBox` (`faceAxis(slot).y`) | Em contato raso (< 1,5 cm) entre caixa estática e dinâmica, prefere a face `+Y` da estática como suporte, para não tropeçar na emenda de dois pisos | Sobre uma "parede que virou chão" a guarda não age: volta o risco de enroscar na emenda. Não cria contato errado | Ao ter chão em outra orientação: passar a direção de suporte (`-g` do corpo dinâmico) |
| `PhysicsWorld::isGrounded` (`normal.y`) | Suporte = normal com componente `+Y` | Responde errado para corpo sob gravidade não vertical | Junto com o vetor de gravidade por corpo (seção B). Hoje só o cubo de `agi_sandbox` usa |
| `CharacterController::jump` | Módulo da gravidade do mundo | Altura de salto errada sob override de módulo diferente | Usar `gravity()` (uma linha), com teste |
| `CharacterCamera` / `Camera` (`lookAtLH` com `Vec3::up()`) | Horizonte do mundo | Com `up` do personagem inclinado a câmera não rola junto | Quando a gravidade do jogador puder mudar de direção em jogo |
| `Capsule::upright` | Constrói no eixo `Y` | Só um construtor de conveniência; o controlador usa `m_up` | Não precisa |
| Normais de fallback (`Vec3::up()` em contatos degenerados) | Eixo arbitrário quando dois centros coincidem | Nenhum | Não precisa |
| Critério de sono | Nenhum eixo, mas ignora forças | Ver seção B (adormecer no ar sob gravidade fraca) | Se levitação precisar ficar ativa |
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
