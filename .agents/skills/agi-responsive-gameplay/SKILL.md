---
name: agi-responsive-gameplay
description: "Personagem jogável e sensação de jogo na AGI Engine: CharacterController (cápsula cinemática, degraus, rampas, bordas, salto com buffer e coyote, chão móvel, empurrar corpos), CharacterCamera de 1ª e 3ª pessoa, InputMap, Gamepad, captura de cursor, laço de tick fixo a 120 Hz com interpolação, e o código jogável de agi_playground e agi_village. Use ao alterar movimentação, câmera, input ou interação do jogador, ao investigar tremor, travamento em quina, input perdido, latência ou movimento que muda com o FPS, e ao ligar efeitos de gameplay (forças, gravidade, impulsos) ao personagem."
---

# AGI — gameplay responsivo

Caminhos relativos à raiz do repositório. Decisões e padrões de movimento estão
em `docs/V0_5_CHARACTER_AND_PLAYGROUND.md` (seções B a E); aqui fica o que
governa uma mudança.

## Escopo

`engine/include/agi/motion/`, `engine/include/agi/input/`,
`engine/include/agi/platform/` (janela, input, gamepad) e o código jogável em
`sandbox/src/playground/` e `sandbox/src/village/`. O solver e as consultas que
o personagem usa são de `agi-physics`.

AGI Motion M5 (branch isolada): em 3ª pessoa o jogador desenhado é o corpo
animado de `sandbox/src/motion/VillageMotion.hpp` (a cápsula volta só sem o asset ou
com `--no-character`). Ele lê pés, up, velocidade, chão e esquiva do controller e
a fase da espada; nunca escreve neles. A frente desenhada (para onde anda) é só
visual: mira, `bodyOrientation` e input não mudam, e nada é suavizado no input.
Desde a M6 o corpo também lê os eventos de salto e pouso (`CharacterEvents::jumped`/`landed`,
acumulados por quadro no `VillageApp`) e a velocidade vertical; a esquiva mantém a frente desenhada.
Nada disso atrasa o salto nem antecipa o pouso: ver `docs/AGI_MOTION_M6_PROFESSIONAL_LOCOMOTION.md`.

## Os quatro critérios, nesta ordem

1. **Gameplay primeiro.** A mudança existe para algo que se joga. Se o
   resultado não pode ser experimentado em `agi_playground` ou `agi_village`,
   falta a parte que importa.
2. **Resposta primeiro.** Nenhum toque se perde, se repete ou espera um frame a
   mais do que precisa. Suavização nunca entra no caminho entre o input e o
   movimento; ela é só visual.
3. **Fluidez por construção.** Simulação no tick fixo, desenho interpolado,
   câmera por frame. O resultado não pode depender da taxa de quadros.
4. **A sensação é decidida por uma pessoa.** Velocidades, acelerações, FOV,
   sensibilidade e tempos são escolhas de jogo: exponha em `CharacterConfig` e
   `CharacterCameraConfig`, explique o padrão, e deixe o ajuste para quem joga.
   Um agente não declara que algo "está gostoso de jogar".

## O laço, como está implementado

`PlaygroundApp` e `VillageApp` fazem o mesmo:

- acumulador com `frameDt` limitado a 0,1 s; ticks de `1/120 s`; teto de ticks
  por frame, e o resto é descartado em vez de acumular (sem espiral);
- **por tick:** plataformas cinemáticas recebem a velocidade do passo →
  `CharacterController::update(input, dt)` → `PhysicsWorld::stepFixed(dt)`
  (no vilarejo, `ArcanaGame::tick` antes dos dois e, desde a v0.6.7A,
  `ArcanaGame::lateTick` depois: a espada sólida é fixada para o mundo que
  será desenhado);
- **por frame:** `alpha = acumulador / dt`; personagem e corpos dinâmicos são
  desenhados interpolados entre os dois últimos ticks; a câmera roda sobre o
  personagem interpolado;
- **input por eventos:** `InputSystem` guarda cada mudança de tecla e botão do
  frame em ordem de chegada (`frameEvents()`) e `InputMap::update` reproduz o
  frame por ação, então apertar e soltar entre dois frames é um press e um release;
- o salto é consumido no tick com `InputMap::consumePress(ação, janela)`: um
  toque vale exatamente uma vez, haja zero ou vários ticks naquele frame.

## Invariantes

- **O controlador não conhece dispositivo nem câmera.** Recebe `CharacterInput`
  com `move` já em espaço de mundo.
- **A cápsula é cinemática e movida por consultas;** o solver nunca a move.
  Corpos dinâmicos a sentem por quatro esferas cinemáticas de proxy.
- **Nada assume `+Y` nem gravidade constante**, no controlador nem na câmera
  (v0.6.7B): use `up()` e `gravity()`; na câmera, `moveForward()`,
  `moveRight()`, `lookDirection()`, `frame()` e `bodyOrientation()`. Guinada
  e arfagem são ângulos do referencial da câmera, não do mundo: quem precisa
  de uma direção pede a direção, não a reconstrói de `yaw()`.
- **O `up` é o oposto da gravidade sentida (v0.6.7B).** Três camadas, um dono
  cada: própria (`setPersonalGravity`), do lugar (`setGravityOverride`, dos
  campos), do mundo. A gravidade sentida muda na hora; o eixo gira para ela
  como um corpo (v0.6.7C-R2): velocidade e aceleração limitadas
  (`reorientMaxRate`, `reorientAcceleration`), chegando em repouso
  (`math::stoppingSpeed`), em torno do meio da cápsula no ar, do centro da
  calota de baixo no chão e também quando os pés já repousam em algo que
  sustenta o peso. Um giro que deixaria a cápsula dentro de algo estático não
  é feito (`events().reorientBlocked`). Parede e teto não são casos: não
  escreva um.
- **Corpo, vista e comandos são três coisas (v0.6.7C-R2).** O `up` do corpo
  (`target.up`) põe os olhos. O `up` da vista segue o do corpo com limites
  próprios (`viewTurnMaxRate`, `viewTurnAcceleration`; taxa 0: rígida). Guinada
  e arfagem são do jogador e entram inteiras no frame em que são pedidas:
  nunca suavize, atrase ou "compense" o olhar por causa de um giro automático.
  Quem precisa do `up` da simulação lê `CharacterController::up()`, não
  `CharacterCamera::up()`. `agi_gravity_continuity_tests` mede tudo isso.
- **Chão é o que sustenta o peso (v0.6.7B):** andável para a cápsula e, durante
  um giro, para a gravidade (`supports`). Sem peso
  (`CharacterConfig::weightlessGravity`) nada é chão; o salto vira um empurrão
  no que está sob os pés ao alcance de `groundSnapDistance`.
- **Trocar a gravidade não move nem freia o personagem.** Muda a aceleração.
  Nenhum caminho teleporta, encaixa ou corrige pose; a velocidade que ele tem
  atravessa a troca (um roteiro que troca a gravidade durante uma queda de
  4 cm leva essa queda adiante: é o comportamento certo).
- **Empurrão de corpo cinemático não atravessa parede (v0.6.6):**
  `CharacterController::depenetrate` varre contra os estáticos o deslocamento
  que um cinemático impõe; se não há para onde ir, o personagem fica e
  `CharacterEvents::crushed` é relatado. Antes, uma laje a 1,5 m/s punha o
  eixo da cápsula 1 m além de uma parede de 5 cm.
- **O degrau exige topo andável:** cápsula, casco e composto (v0.6.6) colidem
  com o personagem, mas um tronco redondo de 24 cm o barra em vez de ser
  subido. É contrato do controlador até a `v0.6.7`, não defeito da física.
- **Mouse é deslocamento, analógico é taxa.** Só o analógico multiplica por `dt`.
- **Borda de input nunca vem de comparar dois níveis:** a taxa de quadros
  decide quando um toque é visto, nunca se. Limites em `InputMap.hpp`: um press
  por ação por frame; gamepad por polling (toque mais curto que um frame some).
- **Perder o foco** libera o cursor e solta todas as teclas; a captura só volta
  por decisão da aplicação.
- **Paridade 1ª/3ª pessoa:** uma direção de olhar serve às duas vistas; alternar
  preserva orientação e base de movimento.
- **O near plane inteiro fica fora do que é sólido (v0.6.7C-R1).** O olho e o
  pivô da terceira pessoa são alcançados do eixo da cápsula por uma esfera que
  contém o near plane (`CharacterCameraConfig::viewGuard`, `nearPlane`,
  `aspectRatio`; o alvo leva `height` e `radius` da cápsula). Proteger o ponto
  do olho não é proteger o retângulo: os cantos estão a 17 cm do olho a 66° e a
  26 cm a 100°. O que precisa sair sai no quadro; o que vai precisar (0,12 s à
  frente, até onde o corpo chega) começa a descer antes. Em campo aberto a
  câmera é bit a bit a de antes, e o olhar nunca é suavizado.
- **Um instante só (v0.6.7C-R1, revisto na R2).** O tick recebe a direção da
  vista, exata (o que está sob a mira), com os olhos e o `up` do corpo; depois
  de `CharacterController::update` quem ainda usa a mira refaz olhos e `up`
  do corpo como ele está (`ArcanaGame::lateTick`). A direção não é levada ao
  `up` do corpo. Nada do tick lê a taxa de renderização.
- **Gravidade que responde ao giro (v0.6.7C-R1).** Na borda de um campo a
  gravidade lida no meio da cápsula muda quando a cápsula gira. Enquanto a
  direção da gravidade muda (e por 0,25 s), nenhum passo do giro passa de
  metade do que falta; contra uma gravidade parada nada mudou. Não leia a
  gravidade no pivô do giro: troca uma oscilação por outra (medido).
- **A esquiva é um movimento do controlador (v0.6.7D).** `dodge(direção)` é
  aceita só com `canDodge()` e começa no update seguinte, já no pico: nada
  acelera até ela. Cada tick anda a integral exata do perfil
  (`dodgeDistanceAt`), então a distância não depende da taxa de ticks; ela
  passa por `slideGround`/`slideAir` como andar (parede, degrau, borda, corpo
  dinâmico) e entrega a velocidade de saída ao andar. Salto, impulso acima de
  `dodgeInterruptSpeed`, teleporte e perda de peso a encerram. Custo, buffer e
  o que ela faz à espada são do jogo (`ArcanaGame::updateDodge`), nunca do
  controlador.
- **O boom não pula por coisa fina (v0.6.7D).** Parede, ou câmera encostada em
  algo, entra no mesmo quadro; um oclusor de até `thinOccluder` de
  profundidade com a câmera livre fica até `occlusionTolerance`; a volta é
  criticamente amortecida (`distanceRecoveryRate`). `testThirdPersonBoomComfort`
  mede poste, parede que pisca e câmera dentro de algo.
- **Efeito externo entra pela interface de influência**
  (`addForce`, `addImpulse`, `addVelocity`, `setVelocity`,
  `setGravityOverride`, `setUpDirection`, `setModifiers`), por tick fixo. Não
  escreva nos campos internos do controlador.
- **Efeito temporário não mexe no `CharacterConfig`.** Velocidade e salto
  aumentados passam por `CharacterModifiers` (v0.6): encerrar o efeito é
  escrever a identidade, sem valor antigo para restaurar.
- **A aderência vem do chão, não de uma regra de gelo (v0.6.2).** A aceleração
  e a frenagem no chão são multiplicadas pelo atrito estático do corpo sob os
  pés sobre `CharacterConfig::slipperyFriction`, entre `minTraction` e 1. Em
  todo material comum o fator é exatamente 1 (nada muda, bit a bit); em
  `PhysicsMaterial::ice` é 0,12. A velocidade máxima não é tocada.
  `groundTraction` diz o valor. Quem cria o gelo é a skill `agi-elements`.
- **Comando de jogo é consumido no tick**, não lido no frame: no vilarejo,
  ataque, defesa e conjuração passam por `InputMap::consumePress`, como o salto
  (`VillageApp::gatherArcanaCommands`).
- **Menu aberto não é jogo (v0.6.3.1).** Com um menu de `PlayerUi` aberto
  `VillageApp::simulate` não roda tick algum e zera o acumulador; ao fechar,
  `UiInputGate` segura o input de jogo até teclado, mouse e controle estarem
  soltos. Uma tecla que vinha apertada do menu não move nem ataca. Os bindings
  normais do vilarejo são os de `docs/V0_6_3_1_PLAYER_EXPERIENCE.md`; os da
  v0.6.3 só existem com `--arcana-demo`. Detalhe na skill `agi-ui`.
- **Recusa de jogo não é input perdido (v0.6.1).** Uma ação sem stamina ou
  mana é recusada no tick em que seria aceita, com mensagem e a barra do
  recurso piscando (`ArcanaGame::refuse`). Correr é mascarado por
  `ArcanaGame::canSprint` e o derrotado não envia movimento
  (`VillageApp::gatherCharacterInput`); os modificadores do personagem saem
  dos atributos efetivos do RPG Core, que valem a identidade sem efeitos
  (a caminhada sem nada ativo continua bit a bit a de antes).

## Antes de mexer

1. Reproduza no nível real: `tests/PlaygroundLevelTests.cpp` e
   `tests/VillageLevelTests.cpp` percorrem os níveis sem janela. Um caso novo
   de movimento entra ali ou em `tests/CharacterControllerTests.cpp`.
2. Veja o que o personagem tocou: `CharacterDebugInfo::contacts` traz ponto,
   normal, tipo e `body` de cada contato. No vilarejo, `F3` desenha os
   colisores e nomeia o que bloqueou; no Playground, `F2` mostra cápsula,
   contatos e sonda de chão.
3. Confira se o defeito é do personagem ou do cenário. Na v0.5.3, "obstáculos
   invisíveis" eram colisores e terreno errados, não o controlador (`agi-assets`).
4. Leia a decisão existente antes de mudar a regra:
   [references/controller-decisions.md](references/controller-decisions.md).

## Erros conhecidos

- Aplicar força ou ler input uma vez por frame de render: some depois de um
  tick ou se repete em frames com vários ticks.
- Achar o toque amostrando o nível da tecla uma vez por frame: descida e
  subida no mesmo `pollEvents` não deixavam borda. Medido antes da correção:
  68 de 256 toques de 4 a 80 ms perdidos (19/32 a 15 FPS, 4/32 a 120 FPS). O
  teste antigo injetava `jumpPressed` no tick e não passava por esse caminho.
- Suavizar a posição do personagem no tick para "tirar o tremor": o tremor vem
  de desenhar sem interpolar; suavizar no tick vira latência.
- Medir `stepHeight` até os pés: um obstáculo mais alto era escalado em duas
  etapas pela borda. Mede-se até a superfície.
- Deslizar sobre borda no ar convertendo velocidade em altura: um salto de
  1,15 m passava 1,25 m. No ar, superfície inclinada que daria altura é parede.
- Tratar quina de degrau como face: a normal inclina na calota da cápsula
  embora a superfície seja plana.
- Aceitar o primeiro contato da sonda de chão: encostado num obstáculo com
  altura próxima do raio da cápsula (0,34 a 0,44 m), o personagem ficava "no
  ar" parado sobre o piso, sem pulo. `probeGround` procura chão andável além
  dele. O defeito era antigo e só apareceu quando as caixas do vilarejo
  ganharam o colisor do modelo: mudança de cenário pede reteste do personagem.
- Usar `capsuleCast` do mundo para o movimento: devolve só o primeiro contato
  (distância 0) quando o personagem já encosta em algo.
- Reconstruir uma direção a partir da guinada (`{sin(yaw), 0, cos(yaw)}`):
  só vale de pé no mundo. Em `ArcanaGame` havia quatro (pivô da espada, corpo
  seguro, item largado, visual do corpo); saíram na v0.6.7B.
- Tomar o que está sob a cápsula por chão enquanto a gravidade aponta para
  outro lado: o personagem ficava preso ao piso sob gravidade lateral e
  "andava" sem peso. A pergunta é quem sustenta o peso.
- Mirar com `G` e estranhar para onde a gravidade foi: ela vai para a normal
  da face atingida, de qualquer corpo. A face de baixo de um alvo preso à
  parede manda a gravidade para o teto.
- Supor que a altura do salto é constante sob `setGravityOverride`: `jump()`
  decola com a velocidade da gravidade do mundo, então um campo de meia
  gravidade dobra o salto (1,15 → 2,30 m, medido). É decisão registrada da
  v0.6, pendente de playtest (`docs/ARCANA_READINESS.md`, seção C).

## Performance

`CharacterController::update` custou ≈ 7 a 8 µs por tick nas medições de uso
da v0.5.0 à v0.5.2 (Release, Ryzen 5800X): serve para notar regressão, não é
orçamento. `CharacterDebugInfo::sweeps` conta as varreduras; não há alocação
por tick (`m_scratch`). Reaproveitar candidatos entre varreduras é o P13 do
backlog e só importa com dezenas de personagens.

## Validação

- Esquiva (v0.6.7D): `agi_dodge_tests` e `agi_dodge_village_tests` (`--report`).
- `agi_character_tests`, `agi_input_camera_tests`, `agi_playground_level_tests`,
  `agi_village_level_tests`, `agi_kinematic_contact_tests`.
- Referencial gravitacional (v0.6.7B): `agi_gravity_frame_tests` e
  `agi_gravity_lab_tests` (`--report` imprime as medições). Uma mudança no
  controlador tem de deixar a caminhada sob a gravidade do mundo igual bit a
  bit: `agi_character_bench` imprime onde o personagem termina; compare com a
  árvore anterior.
- Input: `agi_input_tap_tests` leva eventos pelo laço real (um toque = um
  comando de 15 a 240 FPS, foco, troca de fonte); `--report` lista os perdidos.
- Independência de taxa: os testes rodam o tick em 60/120/240 Hz (ápice do
  salto 1,14984 / 1,14990 / 1,15000 m) e a câmera com frames de 1/144, 1/37 e
  1/61 s alternados. Uma regra nova de movimento precisa do mesmo tipo de prova.
- Smoke sem pessoa: `agi_playground --smoke-frames 600 --screenshot arq.bmp`
  (roteiro pelo caminho real de input) nas duas vistas (`--third-person`).
- **Gravidade lateral reprovada e congelada** (2026-11-30): não a corrija nem a
  avance sem o responsável reabrir (`docs/GRAVITY_LATERAL_STATUS.md`).
- **Playtest humano não é substituível.** O relato diz explicitamente "nenhum
  playtest humano" e o que precisa ser sentido jogando. Latência
  *input-to-motion* nunca foi medida neste projeto: não cite um número.

## Pronto quando

- o comportamento novo é jogável em um dos executáveis e tem controle
  documentado no HUD ou no menu que o expõe e no documento da entrega;
- os testes de personagem, câmera e nível passam, incluindo o caso novo;
- o resultado é igual em 60/120/240 Hz dentro da tolerância do teste;
- padrões novos estão em `CharacterConfig`/`CharacterCameraConfig`, com o
  porquê, e marcados como pendentes de avaliação jogando.

## Referências

- `engine/include/agi/motion/CharacterController.hpp` (ordem por tick, contrato), `CharacterCamera.hpp`
- `engine/include/agi/input/InputMap.hpp`, `engine/include/agi/platform/Input.hpp`, `Gamepad.hpp`, `Window.hpp`; `tests/InputTapTests.cpp`
- `sandbox/src/playground/PlaygroundApp.cpp`, `sandbox/src/village/VillageApp.cpp`, `sandbox/src/common/CollisionDebugView.hpp`
- `docs/V0_6_7B_DIRECTIONAL_GRAVITY.md` (a regra, o giro, a câmera, limites), `sandbox/src/lab/GravityLab.hpp` (a bancada: como escolher a gravidade de um personagem só com a API pública)
- `docs/V0_5_CHARACTER_AND_PLAYGROUND.md`, `docs/ARCANA_READINESS.md` (seções A, C, G)
- `docs/vision/GAME_DESIGN.md` (Pilar 1: resposta e paridade 1ª/3ª pessoa)
