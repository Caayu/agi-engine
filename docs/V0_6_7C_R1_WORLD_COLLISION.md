# v0.6.7C-R1 — World Collision & Gravity Integration Hardening

> **Errata de 2026-11-30 (decisão posterior, prevalece):** a gravidade lateral
> está **REPROVADA NA VALIDAÇÃO HUMANA — INVESTIGAÇÃO ADIADA** e congelada. Os
> playtests, próximos passos e planos de integração abaixo que dependam dela
> estão suspensos; nada aqui está aprovado por causa dos testes. O texto fica
> como história. [Status](GRAVITY_LATERAL_STATUS.md).

Correção sobre a `v0.6.7`, aberta pelo playtest humano de 2026-11-30 (gravação
`Gravando 2026-11-30 124729.mp4`): com a gravidade direcional o jogador passou
a alcançar telhados e paredes, e ali a espada atravessava o que se via, a
câmera encostava no desenho e o referencial dava trancos. **Implementada e
validada por testes e pelo executável roteirizado. Playtest humano e revisão
independente pendentes: nada aqui está aprovado.** A `v0.6.7` continua aberta e
a versão no código continua 0.6.6. Estado e commits:
[handoff](handoffs/v0.6.7C-R1.md). Capturas, CSVs, roteiros e playtest:
[evidence/v0.6.7C-R1](releases/evidence/v0.6.7C-R1/README.md).

## O que foi reproduzido, e onde estava

Executável testado: `build\dev\sandbox\agi_village.exe`, compilado às 11:46:53
do código da `8a9e311`. A casa da gravação é `house_sw` (um `cottage_b`). Tudo
abaixo foi reproduzido no executável real por roteiro de entrada
(`agi_village --script`), ou num teste que falhava antes da correção.

| # | Causa | Onde | Medido antes |
| --- | --- | --- | --- |
| 1 | **O que é sólido não era o que se desenha.** A casa era uma caixa plana a 4,0 m; o telhado vai a 5,2 m, a empena e os beirais não tinham física, postes, venezianas e fundação saíam 10 a 18 cm da caixa | `assets/village/nordic_village.scene` (colisores digitados contra os *limites* do modelo, que é o que o teste da `v0.5.3` media) | De pé sobre a caixa, sob o telhado: lâmina além da telha em 348 de 520 quadros, até 1,30 m, a 21 cm do sólido mais próximo e nunca obstruída. Junto à parede: 295 de 900 quadros, olhos a 20 cm de um poste desenhado. 20 a 38 % dos raios divergentes em cada construção |
| 2 | **O resolvedor guardava uma pose sabidamente dentro de algo** ("a menos ruim") como pose, desenhada e capaz de golpear | `BladeResolver::place` | Num vão de 0,8 m sob teto a 1,9 m: 11,9 cm dentro da parede, 18 golpes saídos dessa pose |
| 3 | **O `lateTick` usava a mira de antes do giro.** Só os pés vinham do estado novo; deslocamento dos olhos, `up` e direção eram os do início do tick | `ArcanaGame::lateTick` | Ombro pedido à espada até 226 / 113 / 57 mm fora e lâmina até 7,7° / 3,8° / 1,9° (60 / 120 / 240 Hz): erro proporcional ao passo |
| 4 | **O near plane não era protegido.** O olho fica dentro da cápsula; os cantos do near plane não necessariamente, e o olho de quem acabou de agachar ainda está descendo | `CharacterCamera::update` | 11,8 cm (66°) e 14,4 cm (100°) de near plane dentro de uma viga ao agachar correndo; 5,4 cm num teto inclinado a 100°; 2,3 cm sob teto baixo em terceira pessoa. A 66°, contra paredes e tetos inclinados: nada |
| 5 | **Na borda de um campo o giro oscilava.** A gravidade lida no meio da cápsula responde ao giro que move esse meio, e a taxa mínima do giro fechava o último meio grau num tick | `CharacterController::reorient` | Parado na borda (onde o campo empurra para dentro): ~470 inversões do giro em 4 s, nunca em repouso; andando ao longo da borda, 17 inversões |

Não reproduzido: instabilidade de suporte ao **atravessar** a borda (1 perda de
chão por travessia, antes e depois) e penetração da espada em geometria
**física** (o gate da `v0.6.7A` sempre valeu; o que ela atravessava não tinha
colisor).

## 1. O que é sólido é a superfície que se desenha

- **Formato do `.scene`** (`engine/src/assets/SceneManifest.cpp`): além de caixa
  e esfera, um arquétipo declara cascos convexos. `archetype_hull id x y z ...`
  (pontos), `archetype_cone id y0 y1 r0 r1 fatias [cx cz]` (tronco de cone, com
  os vértices onde o construtor de modelos os põe) e `archetype_model_hull id
  [8]` (o casco do próprio modelo; com `8`, um por octante, para pedras com
  reentrâncias). Uma forma por colisor e escala, do manifesto e de suas cópias.
- **Construções declaradas peça a peça**, as mesmas de que o modelo é feito:
  fundação, degrau, paredes, sótão (casco), as duas águas do telhado com beiral
  (caixas giradas), postes, porta, venezianas, chaminé, vigas, cumeeira,
  remates; torre de vigia (colunas, deque, parapeito, telhado em cone); moinho,
  poço, pedras rúnicas, altar, troncos dos pinheiros.
- **Teste novo, `agi_village_surface_tests`**: raios numa grade de 9,7 cm, de
  cinco lados, contra os triângulos do modelo e contra os corpos, na posição,
  rotação e escala em que o objeto está. Três exigências: colisor **declarado**
  → a mesma superfície dentro de 6 cm em tudo menos 0,2 % dos raios; **caixa
  ajustada** (props, decisão da `v0.5.3`) → nada desenhado fora do sólido;
  **exceção listada** → o motivo e a medida que não pode piorar.

| Arquétipo | Antes: só desenhado · desenhado à frente (máx.) · só sólido | Depois |
| --- | --- | --- |
| `cottage_a` | 21,2 % · 25,8 % (6,38 m) · 0,6 % | 0,0 % · 0,0 % · 0,0 % |
| `cottage_b` | 24,1 % · 26,4 % (1,36 m) · 0,8 % | 0,0 % · 0,0 % · 0,0 % |
| `longhouse` | 27,5 % · 37,6 % (8,69 m) · 0,0 % | 0,0 % · 0,0 % · 0,0 % |
| `blacksmith` | 32,3 % · 28,9 % (4,69 m) · 0,7 % | 0,0 % · 0,0 % · 0,0 % |
| `watchtower` | 24,0 % · 27,0 % (6,85 m) · 26,3 % | 0,0 % · 0,0 % · 0,0 % |
| `mill_tower` | 18,0 % · 30,2 % (1,84 m) · 3,7 % | 0,0 % · 0,0 % · 0,0 % |
| `well` | 37,3 % · 20,3 % (2,17 m) · 6,2 % | 0,0 % · 0,0 % · 0,0 % |
| `runestone_pillar` | 7,5 % · 8,8 % (0,10 m) · 9,7 % | 0,0 % · 0,0 % · 0,0 % |
| `runestone_altar` | 10,1 % · 20,0 % (1,10 m) · 1,3 % | 3,4 % · 6,7 % (0,29 m) · 0,0 % |
| `boulder` | 29,9 % · 28,0 % (0,49 m) · 2,1 % | 3,8 % · 11,8 % · 0,5 % |
| `rock_large` | 11,7 % · 9,3 % (0,35 m) · 20,2 % | 3,8 % · 11,2 % · 11,3 % |

Aproximações que ficaram, medidas e fixadas no teste:

- **Folhagem dos pinheiros não é sólida** (90 % dos raios): torná-la sólida
  fecharia caminhos do vilarejo (a copa do pinheiro médio começa a 1,4 m). Os
  troncos passaram a ser o tronco desenhado. **Decisão sua.**
- **Pedras e pedregulhos**: oito cascos de até 32 vértices. O que se vê sem ser
  sólido caiu de 12–30 % para 4 %; o ar sólido nas reentrâncias das pedras da
  Kenney continua alto (44 % dos raios, até 1,3 m na pedra de escala 1,8).
- **Altar**: os dois degraus redondos são 16 lados retos de caixas (um degrau
  se sobe numa caixa; num casco o personagem parava), a meio da borda inclinada
  que é desenhada: ±7,5 cm.
- **Props e pessoas** continuam em caixa ajustada ao modelo: nada desenhado
  fora da caixa, mas ar sólido dentro dela (bancas 66 %, pessoas 34 %).

O que os colisores compostos mexeram, e foi corrigido: um alvo de vários corpos
é um alvo (`ArcanaGame::targetOf`) e uma estação é achada por qualquer dos seus
corpos (`stationAt`); os limites de um objeto são os de todos os seus corpos;
uma coisa de vários corpos conduz eletricidade como uma só e tem a superfície e
a massa térmica de todos (`ElementWorld::addBody` e o pulso elétrico). O emissor
dispara 15 cm mais à frente (a boca é medida do pedestal, mais fundo que a
laje). Dois testes existentes mudaram: a parada junto à torre do moinho (a
expectativa codificava o colisor antigo, 0,3 m dentro da parede desenhada) e o
ponto de partida do harness (nascia na origem do mundo, que é dentro do poço).

## 2. A espada onde não há espaço

Três coisas distintas, com nome (`BladeStatus`, `bladeInHand`,
`BladeResolver::isClear`):

| Estado | Pose | É arma? |
| --- | --- | --- |
| `Free`, `Stopped`, `Yielded`, `Stowed` | livre de tudo, na mão | sim |
| `Withdrawn` (novo) | livre de tudo, **colada ao corpo**, dentro do volume que o próprio corpo ocupa | não: não golpeia, não reporta contato |
| `Obstructed` | **não é uma pose livre**: há algo dentro do espaço do próprio corpo. Guarda-se onde ela seria recolhida e `penetration()` diz quanto | não |

- **Antes de recolher, recua.** `Stowed` tenta dez direções com a mão onde
  costuma ficar e depois recuada em passos (até 30 cm atrás do ombro): é assim
  que 1,6 m de espada cabem num vão de 1,9 m (ponta para baixo, junto ao corpo).
  Escolhe-se a direção livre mais próxima de onde a lâmina aponta.
- **`Withdrawn` não é a solução universal**: só quando nenhuma pose na mão
  cabe. No vilarejo inteiro, em repouso, apareceu **uma** vez em 792 poses (num
  canto do salão, atrás de um poste, olhando para cima). Em primeira pessoa
  olhando à frente não se vê (fica 12 cm atrás do eixo); olhando para baixo
  vê-se a lâmina junto ao corpo; em terceira pessoa, num canto, a câmera já
  está dentro do volume do corpo e a espada aparece muito perto dela (capturas
  05 a 08). De pé a espada cabe; **agachado não** (1,6 m não cabem em 1,1 m):
  ali, sem pose na mão, o estado é `Obstructed` com a pose menos ruim.
- **Sem dano de pose inválida.** Um ataque pedido sem espaço é recusado na
  hora, sem custo (`SwordEvents::noRoom`); um corte em curso termina sem golpear
  (`bladeWithdrawn`). Com espaço de novo a espada volta à mão no tick seguinte.
- **Continuidade.** Em repouso, a volta à pose pedida e a pose que cede são
  alcançadas a no máximo 900°/s (`BladeTuning::returnRate`), não num tick; uma
  espada deixada para trás é trazida ao ombro como aponta (ou com a mão
  recuada) antes de ser girada. Durante um ataque nada mudou.
- **Um teste do gate mudou de sentido**, por contrato: no poço de 60 × 60 cm o
  ataque era feito da pose penetrada; agora é recusado
  (`BladeClearanceTests.cpp`, `refusedForWantOfRoom`). Nenhuma tolerância mudou.

## 3. Um instante só: mira, olhos, `up`, ombro

> **Mudou na `v0.6.7C-R2`:** os olhos e o `up` continuam a ser os do corpo no
> instante em que ele está; a **direção** passou a ser a da vista, exata, e
> `AimFrame::carryTo` saiu ([v0.6.7C-R2](V0_6_7C_R2_GRAVITY_CONTINUITY.md)).

`ArcanaGame::lateTick` leva a mira ao `up` que o personagem **tem**
(`AimFrame::carryTo`, a mesma rotação mínima da câmera) e põe os olhos onde os
pés e esse `up` os põem. `VillageApp::aimFrame` leva o referencial da câmera,
que segue o `up` **desenhado**, ao `up` da simulação. Nada lê a taxa de
renderização; nenhum comando foi atrasado. Depois: 0,0 mm e 0,03° em 60, 120 e
240 Hz (`agi_world_integration_tests`).

## 4. O near plane inteiro

`CharacterCamera` (`viewGuard`): o olho e o pivô da terceira pessoa são
alcançados a partir de um ponto do eixo da cápsula por uma esfera que contém o
near plane (0,17 m a 66°, 0,26 m a 100°) e param onde ela tocaria algo. Não é
só o ponto do olho: é o retângulo inteiro, para qualquer direção do olhar. O
que precisa ser tirado é tirado na hora; mas a proteção olha 0,12 s à frente,
até onde o corpo consegue ir, e começa a baixar os olhos antes (4 m/s): correndo
para baixo de uma viga os olhos descem, não saltam. Em campo aberto a câmera é,
bit a bit, a de antes; o mouse continua aplicado no quadro.

Limites: vale contra o que é **sólido** (estático e cinemático), não contra o
que só é desenhado nem contra corpos dinâmicos. Agachando no último instante a
7,6 m/s (três quadros antes da viga) não há tempo: o olho desce 8 cm de uma vez
a 66°, 28 cm a 100°, escolhido em vez de ver através da viga. Acima de ~110°
de campo de visão os cantos do near plane saem da esfera que a cápsula permite.

## 5. A borda dos campos

A regra de mistura das gravidades **não mudou**. Mudou o passo do giro da
cápsula: enquanto a direção da gravidade está mudando (e por 0,25 s depois),
nenhum passo é maior que metade do que falta. Contra uma gravidade parada nada
muda (a caminhada de pé segue bit a bit). Depois: no máximo 1 inversão, 1 perda
de chão, repouso em todos os 34 pontos testados. Foi tentado e descartado ler a
gravidade no pivô do giro: acabava com a oscilação parado e criava outra
(66 perdas de chão atravessando devagar).

O que continua como é, por regra: na borda (0,6 m para o campo de 4 m) a
gravidade é uma mistura e o corpo fica inclinado; atravessá-la a pé leva 0,13 s
e o giro de 90° que se segue, 0,4 s a até 540°/s. Se isso é "brusco" é ajuste
de sensação (`reorientMaxRate`, `reorientGain`), **decisão sua**. (Revisto na
[v0.6.7C-R2](V0_6_7C_R2_GRAVITY_CONTINUITY.md): 0,25 s, com aceleração limitada.)

## Validação no executável real

`agi_village --script ROTEIRO --probe-log SAIDA.csv` (teclas e mouse reais).
Cinco cenários em cinco variantes (120, 60 e 240 quadros por segundo, quadros
irregulares de 37 a 240 Hz, terceira pessoa): 25 execuções.

| Cenário | Antes | Depois (as 5 variantes) |
| --- | --- | --- |
| No telhado da `house_sw`, olhando para baixo e em volta | lâmina além da telha em 348 de 520 quadros, até 1,30 m | 0 quadros; espada a +4 mm ou mais do sólido e do desenhado |
| Junto à parede: andar, correr, girar, saltar | 295 de 900 quadros atravessando; olhos a 20 cm do desenhado | 0 quadros; olhos a 34–35 cm (18 cm a câmera em 3ª pessoa) |
| Campo lateral diante da casa (a gravação) | o jogador sobe a empena e atravessa empena e telhado; olhos a 2 cm de um triângulo | para sob o beiral da empena; 0 quadros |
| No telhado: ataque leve, forte, cumeeira, giro, salto, beiral | (o lugar não existia) | 0 quadros; +4 mm |
| Reorientação pessoal na parede sul: subir até o beiral, atacar, encerrar | (idem) | 0 quadros; +4 mm; 0,2 de dano ao cair para a parede |

Em nenhuma: `Obstructed`. Saltos da espada desenhada de mais de 20° num quadro:
0 em 15 execuções, 1 a 6 nas outras (as de quadros irregulares somam vários
ticks por quadro; no roteiro da parede resta um salto de 157°, ao saltar sob o
beiral com a lâmina para cima). `agi_world_integration_tests` repete a espada
inteira (lâmina e punho) em 33 lugares do vilarejo: 792 poses em repouso e
59.400 em 132 ataques, nunca a menos de 3,5 mm do sólido, no pior caso 1,1 cm
dentro de um triângulo desenhado (o piso do salão, que é sólido 1,5 cm abaixo).

## Custo

`agi_village_geometry_bench` (preset `bench`, a mesma fonte compilada na
`8a9e311` e aqui, 2 execuções alternadas de cada, medianas de 7, um núcleo):

| Medida | Antes | Depois |
| --- | --- | --- |
| Corpos estáticos do vilarejo | 178 | 473 |
| Corpos perto de uma caixa do tamanho do personagem | 1,45 (4 no máximo) | 1,77 (8) |
| Consulta à broadphase | 165 ns | 209 ns |
| Raio de 12 m | 576 ns | 735 ns |
| `CharacterController::update` contornando a `house_sw` | 2,18 µs | 3,28 µs |
| Espada por tick (ali) | 1,21 µs; 0,9 corpo, 1,0 varredura | 2,09 µs; 1,6 corpo, 2,1 varreduras |
| `stepFixed`, tudo dormindo | 0,59 µs | 1,15 µs |
| `stepFixed`, todos os dinâmicos acordados (83 pares, 318 contatos) | 74,2 µs | 74,5 µs |
| Tick ocioso do jogo (`agi_rpg_village_tests --bench`, 7 processos) | 2.372 ns | 2.436 ns |

A/A dentro de 5 %. Nada passa de 1,1 µs por tick (0,013 % de um quadro a
120 Hz). O passo com tudo dormindo dobrar com os estáticos é um laço linear
sobre corpos que não se movem: [backlog P33](PERFORMANCE_BACKLOG.md).

## Limitações

- Playtest humano e revisão independente **não feitos**.
- Folhagem, pedras, altar, props e pessoas: aproximações acima.
- Agachado, sem espaço para a espada: `Obstructed` com a pose menos ruim.
- A espada presa por algo que não consegue contornar ainda é recolocada num
  quadro (uma vez no roteiro da parede).
- A proteção da câmera não vale contra corpos dinâmicos nem acima de ~110° de
  campo de visão; agachar no último instante desce o olho de uma vez.
- Terreno: o chão físico difere da malha em até 2 cm (limite da `v0.5.3`).
- Rotação do `.scene` em caixa girada com escala não uniforme do objeto não é
  cisalhada (os telhados estão em objetos de escala 1).

## Reprodução

```powershell
.\tools\agi.ps1 -Target agi_village_surface_tests,agi_blade_recovery_tests,agi_world_integration_tests,agi_village -Test '^(agi_village_surface_tests|agi_blade_recovery_tests|agi_world_integration_tests|agi_blade_clearance_tests|agi_village_ui_check)$'
```

```powershell
.\build\dev\sandbox\agi_village.exe --script docs\releases\evidence\v0.6.7C-R1\roteiros\telhado.txt --probe-log build\results\telhado.csv --smoke-frames 520 --no-vsync
```
