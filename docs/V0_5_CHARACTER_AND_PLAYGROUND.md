# v0.5 — Character Controller & Player Experience

Estado: **implementada** e integrada à `main` (sem push, sem tag). Entrega um personagem jogável em primeira e terceira pessoa sobre a
física e as consultas da v0.4, e o **AGI Playground**, o ambiente permanente
de experimentação. Continuidade: [handoff](handoffs/v0.5.0.md).

Este documento separa o que foi **medido**, o que é **decisão** e o que ficou
**pendente**. Nenhum playtest humano foi feito: a sensação da movimentação é
para ser avaliada no executável.

## A. Pré-requisito: contatos cinemático × dinâmico × estático (P3)

**Medição (antes, `d61094c`).** Uma prensa cinemática descendo a 2 m/s sobre
uma caixa de 333 kg apoiada no chão acumulava 13.000 N·s de impulso normal em
cada um dos dois contatos opostos; os corpos vizinhos chegavam a 2.000 m/s e o
CCD saturava em 16 subpassos. Plataformas varrendo entulho: 1.286 m/s.

**Causa.** Um corpo cinemático tem massa infinita. Prensar um corpo dinâmico
contra algo que não cede é um par de restrições sem solução; impulsos
sequenciais respondem crescendo os dois impulsos acumulados a cada iteração e
a cada passo (warm start). Esse impulso armazenado vira velocidade quando os
dois lados deixam de se cancelar (normal que inverte, manifold que some).

**Correção** (`PhysicsWorld::limitKinematicPush`). Cada manifold
cinemático–dinâmico recebe um orçamento de impulso normal: parar a aproximação
do corpo dinâmico (com restituição) mais `PhysicsConfig::kinematicPushAcceleration`
(250 m/s², ≈ 25 g) sobre a massa dele no passo. Três detalhes:

- o orçamento é do **manifold** (os pontos o dividem), porque um corpo apoiado
  num canto precisa dele inteiro num ponto só;
- a velocidade de aproximação é lida **antes** de qualquer warm start, senão o
  impulso armazenado realimenta o próprio limite (medido: o limite dobrava a
  cada passo);
- um manifold que termina a solução de velocidade no limite **cedeu**: a
  correção de posição o ignora, então o obstáculo estático segura o corpo e o
  cinemático o atravessa, em vez de empurrá-lo parede adentro.

Manifolds sem corpo cinemático mantêm limite infinito: os mesmos valores são
calculados e os golden hashes da v0.2.2 continuam idênticos. `infinity` em
`kinematicPushAcceleration` restaura o contato da v0.4.

**Medição (depois).** `tests/KinematicContactTests.cpp`, Release:

| Cenário | Antes | Depois |
| --- | --- | --- |
| Prensa vertical | 2.000 m/s, CCD 16 | 3,6 m/s, CCD 1 |
| Varredura em entulho (3 plataformas, 120 corpos) | 1.286 m/s, CCD 16 | 17,6 m/s, CCD 2 |
| Cadeia empurrador → 3 caixas → parede | 31,5 m/s | 13,3 m/s |
| Prensa horizontal | caixas atravessavam a parede | ficam antes da parede |
| Elevador com pilha de 4 + empurrador livre | — | sem cedência depois de assentar |

**Limites conhecidos.** (1) O que sobra na cadeia (≈ 13 m/s com empurrador a
2,5 m/s) vem da restituição, que lê a velocidade depois do warm start dos
manifolds anteriores; corrigir muda os golden hashes — backlog P11. (2) Um
cinemático abaixo de ≈ 2 cm/s não chega ao limite e pode espremer um corpo
aos poucos (análise, não medido) — P12. (3) Pelo parâmetro, um cinemático
sustenta ≈ 25 corpos de massa igual à do que ele toca (250 / 9,81); acima
disso a pilha afunda nele (derivado, não medido; o teste cobre 4).

**Atualização v0.5.1 (2026-11-28).** Os limites (1) e (2) foram corrigidos:
a velocidade de impacto de todos os manifolds é lida antes de qualquer warm
start (cadeia: 13,3 → 3,45 m/s) e o warm start passou a ser integral, o que
faz um empurrão inviável chegar ao limite e ceder em qualquer velocidade
(prensa a 0,2 cm/s: a caixa afundava 118 mm, agora 1,8 mm). Causas, medições e
golden hashes em [evidência v0.5.1](releases/evidence/v0.5.1/README.md).

## B. Character Controller (`agi/motion/CharacterController.hpp`)

Cápsula **cinemática** movida por consultas; o solver nunca a move. Não
conhece teclado, câmera nem renderer: recebe `CharacterInput` (direção em
espaço de mundo, correr, agachar, salto) por tick fixo.

**Ordem por tick** (a mesma do Playground):

1. plataformas cinemáticas recebem a velocidade do passo;
2. `CharacterController::update(input, dt)`;
3. `PhysicsWorld::stepFixed(dt)`.

O personagem anda com o corpo em que pisa pelo deslocamento que esse corpo
terá no passo seguinte, então os dois chegam juntos (medido: deriva de
1,7 µm em 10 s numa plataforma a 3 m/s; 0,5 µm num elevador a 4 m/s; raio
mantido em 1 cm após 12 rad numa mesa giratória).

**Dentro do `update`:** agachar/levantar (só levanta se couber) →
despenetração de estáticos e cinemáticos → sonda de chão → carona no chão
móvel → forças/impulsos externos → velocidade (chão: aceleração e frenagem
configuráveis; ar: gravidade e controle aéreo) → salto → movimento → sonda de
chão no referencial futuro → peso sobre o corpo de apoio → proxies.

### Decisões

| Decisão | Por quê |
| --- | --- |
| Varredura própria sobre `overlapAabb` + `SpatialQuery::castCapsule`, sem *skin width* | Um personagem vive encostado em superfícies. Um corpo já tocado precisa bloquear o movimento contra ele e ser ignorado para movimento ao longo ou para longe dele, **por corpo**; `capsuleCast` devolve só o primeiro contato (distância 0). Corpos convexos tornam a regra exata. `capsuleCast`/`sphereCast`/`overlapCapsule` do mundo seguem em uso (câmera, caber em pé, despenetração) |
| Chão por movimento em plano, parede por normal achatada | No chão a velocidade horizontal é preservada (rampa muda a altura, não a velocidade); tudo que não é andável vira parede vertical, então nada íngreme é escalado |
| Borda ≠ face | A cápsula toca a quina de um degrau com o lado da calota: a normal de contato inclina embora a superfície seja plana. A borda só é chão se o **espelho sob ela** tiver até um degrau de altura (raio logo fora da borda). Escadas são subidas e descidas pela quina; uma borda sobre um vão é abandonada na hora, sem "escorrer" em volta dela |
| `stepHeight` medido até a superfície | Medido até os pés, um obstáculo mais alto era escalado em duas etapas pela borda |
| No ar, superfície inclinada que daria altura vira parede | Deslizar sobre a borda transformava velocidade em altura: salto de 1,15 m passava 1,25 m. Agora a altura de salto é o limite real |
| Corpos dinâmicos: impulso limitado + peso + proxies | Empurrão = momento do primeiro impacto (massa reduzida) + `pushForce` (1.200 N) por tick; o peso real é aplicado ao corpo de apoio. Para que corpos dinâmicos colidam com o personagem, quatro esferas cinemáticas ficam 4 cm para dentro da cápsula; a correção da seção A impede que uma caixa prensada entre o personagem e a parede seja arremessada |
| Gravidade é vetor; `up` é explícito | `setGravityOverride`, `gravityScale`, `setUpDirection`; nada assume vertical ou constante (teste: gravidade e `up` invertidos, o personagem anda no teto) |

### Interface para magia (sem escolas de magia implementadas)

`addForce` (contínua, por tick), `addImpulse`, `addVelocity`, `setVelocity`,
`setGravityOverride`/`clearGravityOverride` (zero = levitação),
`config().gravityScale`, `setUpDirection`. Uma mudança de velocidade que
vence a gravidade do tick tira o personagem do chão; uma força menor que o
peso não. Interromper um efeito é parar de chamar (`addForce`) ou
`clearGravityOverride`.

### Padrões (`CharacterConfig`)

Cápsula 0,35 × 1,80 m (1,10 m agachado), 80 kg; andar 4,6, correr 7,6,
agachado 2,2 m/s; aceleração 42 e frenagem 38 m/s²; controle aéreo 14 m/s²;
salto de 1,15 m com buffer de 120 ms, coyote de 100 ms e corte ao soltar;
gravidade × 1,5; inclinação máxima 50°; degrau 0,30 m.

## C. Input (`agi/input/InputMap.hpp`, `agi/platform/Gamepad.hpp`)

- **`InputMap`**: ações e eixos numerados pelo jogo, cada um ligado a até
  quatro fontes (tecla, botão do mouse, botão do controle, eixo do controle
  além de um limiar; par de teclas, analógico, movimento do mouse, roda).
  Ligações são dados: remapear é `clearAction` + `bindAction`.
- **Eventos, não amostras** (v0.5.3): `InputSystem` guarda cada mudança de
  tecla e botão do frame em ordem, e `InputMap` reproduz o frame por ação. Um
  toque que começa e termina entre dois frames é um press e um release; a
  taxa de quadros decide quando ele é visto, nunca se
  ([evidência](releases/evidence/v0.5.3/input-taps.md)). O gamepad continua
  lido por polling.
- **Buffer**: `consumePress(ação, janela)` entrega um toque uma vez, dentro
  da janela. O Playground consome o salto no tick fixo, então um toque não
  se perde nem se repete quando há zero ou vários ticks num frame.
- **`Gamepad`** (XInput): zona morta radial nos analógicos (com reescala,
  sem salto na borda) e nos gatilhos; slot vazio é sondado ~1 vez por segundo.
- **Janela**: `setCursorCaptured` esconde e confina o cursor e passa a usar
  movimento bruto (`WM_INPUT`). Perder o foco libera o cursor e solta todas
  as teclas (com borda de "solto"); a captura só volta por decisão da
  aplicação (clique).
- **`computeLookDelta`**: sensibilidade, inversão por dispositivo e curva de
  resposta do analógico. Mouse é deslocamento (não depende do frame);
  analógico é taxa.

## D. Câmeras (`agi/motion/CharacterCamera.hpp`)

Uma direção de olhar (yaw, pitch) serve às duas vistas; alternar preserva a
orientação e a base de movimento e só desloca o ponto de vista, em 0,28 s.
Roda por **frame**, sobre o personagem interpolado: nem o tick fixo nem a taxa
de quadros aparecem como tremor (teste: deslocamento do olho constante com
frames de 1/144, 1/37 e 1/61 s alternados).

- **1ª pessoa**: altura dos olhos segue a postura suavemente; *head bob*
  opcional de 1,8 cm; degraus são amortecidos pelo
  `stepSmoothingOffset()` do controlador.
- **3ª pessoa**: pivô acima da cabeça, deslocamento para o ombro (troca de
  lado), distância ajustável. O braço é varrido por esfera contra estáticos e
  cinemáticos: encurta **na hora** ao ser obstruído e volta suavemente; o
  corpo é ocultado quando a câmera fica muito perto. O corpo vira para o
  movimento, não para a câmera.
- Limitação: a orientação da vista assume +Y para cima (convenção de
  `Camera`); o deslocamento dos olhos segue o `up` do personagem.

## E. AGI Playground (`sandbox/src/playground/`, alvo `agi_playground`)

`PlaygroundLevel` (só simulação) + `PlaygroundApp` (desenho, input, loop).
Zonas, com a cor dizendo o que cada superfície é (verde/azul: andável;
amarelo/laranja: exige salto ou agachar; vermelho: bloqueia; ciano: move
sozinho; laranja-madeira: física):

| Zona | Conteúdo |
| --- | --- |
| À frente | barreiras de 15, 28, 45, 80 e 125 cm |
| Leste | rampas de 15°, 25°, 35°, 45° e 55° |
| Oeste | escadas com espelhos de 15, 25 e 42 cm |
| Norte | corredores de 1,20, 0,90 e 0,74 m; túnel de 1,30 m; vigas a 1,75, 1,40 e 1,15 m |
| Nordeste | vaivém, elevador com torre, mesa giratória, prensa |
| Noroeste | pirâmide, muro e torre de caixas, esferas, caixas leves e pesadas, prancha |
| Sudeste | percurso de saltos (vãos de 1,5 a 5 m), escada de alturas, viga estreita |
| Sudoeste | canto interno, canto agudo, pilares, parede curva |
| Em volta do spawn | entulho e pedras |

**Loop.** A simulação roda no tick fixo de 120 Hz (até 8 ticks por frame); o
frame desenha personagem e corpos móveis interpolados entre os dois últimos
ticks. `F3` limita o FPS (30/60/120) para conferir que o movimento não muda.

**Linha de comando.** `--third-person`, `--no-vsync`,
`--smoke-frames N` (roteiro de entrada pelo caminho real de input e saída
automática), `--screenshot ARQ` (último frame em BMP),
`--pose X Y Z YAW PITCH` (vista pausada para inspeção).

### Controles

| Entrada | Ação |
| --- | --- |
| `W A S D` / analógico esquerdo | mover |
| Mouse / analógico direito | olhar |
| `Espaço` / `A` | pular (segurar = salto cheio) |
| `Shift` / clique do analógico esquerdo | correr |
| `Ctrl` (segurar), `C` / `B` (alternar) | agachar |
| `V` / `Y` | 1ª ↔ 3ª pessoa |
| `Q` / clique do analógico direito | trocar o ombro |
| Roda do mouse | distância da câmera |
| Botão esquerdo, `E` / `X` | empurrar o corpo mirado |
| Botão direito / `RB`, `RT` | arremessar uma esfera |
| `1` `2` `3` `4` (`LB` = caixa) | criar caixa, esfera, pilha, caixa pesada |
| `R` / `Start` | respawn |
| `Backspace` / `Back` | reiniciar o ambiente |
| `G` / D-pad esquerda | gravidade: normal → lunar → zero |
| `F` / D-pad direita | impulso externo no personagem |
| `T`, `P` | câmera lenta, pausa |
| `F1` / D-pad cima | painel: compacto → com controles → oculto |
| `F2` / D-pad baixo | debug: cápsula, contatos, sonda de chão, velocidade |
| `F3`, `F4` | limite de FPS, VSync |
| `PgUp` `PgDn`, `+` `-`, `Y`, `B` | FOV, sensibilidade, inverter Y, *head bob* |
| `Esc` | libera o mouse; de novo, sai. Clique na janela recaptura |

## F. Validação executada

Testes automatizados (CTest, 15 alvos): os 11 da v0.4 mais

| Alvo | Cobre |
| --- | --- |
| `agi_kinematic_contact_tests` | seção A |
| `agi_character_tests` | parado, velocidades, paredes, cantos, corredor, rampas, escadas, salto (ápice 1,1499 m para 1,15 m configurado), coyote, bordas e ledges, agachar sob obstáculo, plataformas, corpos dinâmicos, forças/gravidade/`up`, teleporte, túnel a 90 m/s, determinismo bit a bit, 60/120/240 Hz, lifetime |
| `agi_input_camera_tests` | zonas mortas, ações, buffer, foco, remapeamento, olhar, 1ª/3ª pessoa, colisão e recuperação da câmera |
| `agi_playground_level_tests` | o personagem percorre o nível **real** sem janela: cada percurso se comporta como a cor promete; prensa e 100 s de caminhada aleatória |

Independência da taxa de renderização: a simulação só anda no tick fixo. Com
o próprio tick em 60/120/240 Hz o ápice do salto dá 1,14984 / 1,14990 /
1,15000 m e a distância andada em 2 s difere 0,3 mm.

Os números de build, CTest por configuração e tempos estão no
[handoff](handoffs/v0.5.0.md).

ASan (Release, 14 alvos, sem benchmarks): 0 relatórios.

**Não validado:** sensação da movimentação e das câmeras (playtest humano),
controle físico (o caminho XInput foi exercitado só por testes da camada de
ações com estado sintético), a aplicação com janela sob ASan, campanha de
benchmarks com controle A/A (fora do escopo por instrução).

## G. Refinamentos registrados (não bloqueiam a entrega)

- Mantle/ledge grab deliberado (a tolerância de borda foi removida de propósito).
- Limiar de "poleiro": hoje a cápsula fica de pé com o eixo sobre a
  superfície por menor que seja a margem.
- Superfícies com materiais (gelo, lama) e deslizamento em rampas.
- Câmera alinhada a um `up` arbitrário.
- Sombra do corpo em 1ª pessoa; retícula e texto 2D no renderer.
- Interpolação de poses como serviço da engine (hoje é do Playground).
- Personagens colidem entre si (hoje a categoria de personagem se ignora).
- Itens de performance: [backlog](PERFORMANCE_BACKLOG.md) P11–P13.
