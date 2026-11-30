# v0.6.7B — gravidade direcional e locomoção em qualquer referencial

> **Errata de 2026-11-30 (decisão posterior, prevalece):** a gravidade lateral
> está **REPROVADA NA VALIDAÇÃO HUMANA — INVESTIGAÇÃO ADIADA** e congelada.
> Qualquer aprovação dela citada abaixo está invalidada. O texto fica como
> história. [Status](GRAVITY_LATERAL_STATUS.md).

Segunda unidade da `v0.6.7` (*Motion Advanced*), depois da
[espada sólida](V0_6_7_BLADE_COLLISION.md). **Implementada e validada por
testes; playtest humano não feito.** A versão declarada no código continua
0.6.6 até a `v0.6.7` fechar. Estado, validação e pendências:
[handoff v0.6.7B](handoffs/v0.6.7B.md). Capturas, roteiro de playtest e tabelas:
[evidence/v0.6.7B](releases/evidence/v0.6.7B/README.md).

## O pedido

Gravidade como propriedade da engine, com direção e intensidade quaisquer, e um
personagem que anda, corre, salta e combate no referencial que a gravidade dele
define: chão, parede ou teto. Nada de efeito visual, de teleporte corretivo
nem de caso por orientação.

## Uma regra, não uma lista de casos

**O "para cima" do personagem é o oposto da gravidade que ele sente.** Tudo o
mais é consequência: o que é chão, para onde ele salta, como a vista gira, para
onde `W` leva, onde a espada está. Não existe no código a palavra "parede" nem
"teto": existe `up()`.

### De onde vem a gravidade

Três camadas; vale a primeira que estiver ligada (`CharacterController`):

| Camada | Quem escreve | API | É de quem |
| --- | --- | --- | --- |
| Própria | uma reorientação do próprio personagem (a bancada hoje; uma magia depois) | `setPersonalGravity(vetor)`, `clearPersonalGravity()` | do personagem: vai com ele, não age em mais ninguém |
| Do lugar | os campos de `ArcanaWorld` (zonas, magias de campo) | `setGravityOverride` (existia desde a v0.6) | da região: age em todo corpo dentro dela |
| Do mundo | `PhysicsConfig::gravity` | — | de tudo |

Cada camada tem um dono só, então duas fontes nunca brigam pelo mesmo valor.
Tirar uma camada devolve a que sobra, de onde o personagem está e com a
velocidade que ele tem: encerrar um campo (por tempo, pelo conjurador ou por
uma espada de antimagia) é exatamente isso, e é testado.

Para corpos rígidos nada mudou: `RigidBody::gravityOverride`, escrito pelos
campos, já existia, e a física já não supunha `+Y` desde a `v0.6.6`.

### O referencial

> **Substituído na `v0.6.7C-R2`:** o giro passou a ter aceleração limitada
> (`reorientAcceleration`), chega em repouso, e `reorientGain` e
> `reorientMinRate` saíram; a vista deixou de estar presa ao corpo. A fórmula
> abaixo é a desta entrega, guardada como história. Ver
> [v0.6.7C-R2](V0_6_7C_R2_GRAVITY_CONTINUITY.md).

`CharacterConfig::alignToGravity` (ligado por padrão). A cada tick o eixo da
cápsula gira para o oposto da gravidade sentida, pelo arco mais curto, de

```
clamp(ângulo × (1 − exp(−reorientGain × dt)), reorientMinRate × dt, reorientMaxRate × dt)
```

com `reorientMaxRate` 540 °/s, `reorientGain` 9 /s e `reorientMinRate` 60 °/s:
o giro começa no tick em que a gravidade muda, tem taxa limitada e desacelera
no fim (um quarto de volta em 0,42 s, meia volta em cerca de 0,6 s). São
padrões para julgar jogando, não medidas de qualidade.

- **Pivô.** No ar, o meio da cápsula. No chão, o centro da calota de baixo:
  uma esfera que gira sobre o próprio centro não sai do lugar, então o contato
  com o chão é o que era e o giro só muda o quanto aquele chão é inclinado
  para o personagem.
- **Inversão exata.** Quando a gravidade inverte, todo eixo é tão curto quanto
  outro. O giro é feito em torno de para onde o personagem olha
  (`CharacterInput::facing`): ele rola, e o que estava à frente continua à
  frente. Em torno do lado ele terminaria de costas.
- **Geometria estática tem a última palavra.** Um giro é um movimento. Se a
  cápsula girada não pode ser tirada do que passa a sobrepor (resíduo acima de
  3 cm depois da despenetração), o giro não é feito, o personagem fica como
  estava (`events().reorientBlocked`) e tenta de novo no tick seguinte.
  Medido numa fenda de 1,3 m (a cápsula tem 1,8 m): 353 giros recusados em 360
  ticks, eixo nunca a menos de um raio de uma parede, e agachado (1,1 m) ele
  gira e fica de pé na parede.

### O que é chão

Chão é o que **sustenta o peso**: uma superfície andável para a cápsula
(`maxSlopeAngle` contra `up()`) e, enquanto a cápsula ainda gira, também para a
gravidade. As duas perguntas são a mesma sempre que `up()` é o oposto da
gravidade, isto é, sempre menos durante um giro. Consequências, todas da mesma
regra:

- a gravidade vai para uma parede: o piso deixa de sustentar **no mesmo tick**
  e o personagem cai para ela; ao chegar, a parede é chão;
- a gravidade inclina menos que a rampa mais íngreme (50°): o personagem fica
  onde está, inclinado, e não escorrega; inclina mais: o piso virou rampa
  íngreme demais e ele desce até onde a gravidade o apoia;
- sem peso (abaixo de `weightlessGravity`, 0,30 m/s²): nada é chão.

### Sem peso

O personagem deriva com a velocidade que tinha, mantém o referencial que tinha
(não há direção para seguir), manobra como no ar (até a velocidade de
caminhada) e **empurra-se** do que estiver sob os pés ao alcance de um passo
(`groundSnapDistance`): o salto. No meio de uma sala não há no que se empurrar
e o salto não acontece.

### O que uma mudança de gravidade não faz

Não move o personagem e não muda a velocidade dele. Muda a aceleração. Quem
troca a gravidade no meio de um salto continua subindo com o que tinha; quem
anda no teto quando o campo acaba cai andando. Não há teleporte, encaixe nem
correção de pose em nenhum caminho.

### Salto

Decola ao longo de `up()` com a velocidade da gravidade **do mundo** (a
decisão registrada na `v0.6`, preservada: as pernas não mudam). Logo a altura
muda com a gravidade sentida: 1,15 m a 1 g, 3,83 m a 0,3 g, 0,46 m a 2,5 g
(medidos). Se o responsável preferir altura constante, é uma linha
(`CharacterController::jump`, usar `gravity()`).

### Queda

O dano de queda é o mesmo, em qualquer direção: cair até uma parede fere como
cair até o chão (no vilarejo, chegar a 13,4 m/s custou 16 pontos de vida e a
18,1 m/s custou 45: capturas 03 e 05 da evidência). Quando a
cápsula toca o chão novo antes de terminar de girar, a velocidade com que
chegou é guardada por 0,3 s e relatada no pouso (`landingSpeed`), para o dano
não depender de quanto do giro já tinha sido feito.

## A câmera

`CharacterCamera` mede guinada e arfagem num **referencial próprio**, cujo eixo
Y é o `up` do personagem. Quando o `up` gira, o referencial é levado junto pela
rotação mais curta do `up` antigo ao novo, e os ângulos não são tocados.

- **Sem inversão de controle:** virar o mouse para a direita é virar para a
  direita de quem está de pé ali, em qualquer superfície. Medido: `direita =
  up × frente` com erro de 6 × 10⁻⁷ ao longo de uma volta completa.
- **Sem singularidade:** a arfagem é limitada contra o `up` do próprio
  personagem; nenhuma direção de gravidade é um polo da vista. Nada é
  recalculado a partir de um eixo do mundo, então nada "vira" quando o `up`
  passa por um.
- **Sem salto:** a vista gira com o corpo e não mais rápido. Maior giro da
  vista num tick: 4,5° (o limite da cápsula). O `up` é interpolado entre ticks
  como a posição, então o giro é tão suave quanto o movimento a qualquer taxa
  de quadros (medido com frames de 1/144, 1/37, 1/61 e 1/240 s alternados).
- **De volta ao normal:** levar um referencial por um circuito fechado o gira
  (é geometria, não erro). De pé no mundo de novo, esse giro é somado à
  guinada e o referencial volta a ser a identidade: com `+Y` para cima a câmera
  é, valor por valor, a da `v0.5`.

`Camera` ganhou `setFrame`: com a identidade (o padrão) a matriz de vista é a
de antes, bit a bit.

Em terceira pessoa a haste gira com o referencial: é a mesma vista, vista de
trás. O corpo é desenhado ao longo do próprio `up`.

## Movimento, combate e magia

- **Movimento.** A base de movimento (`moveForward`, `moveRight`) está no plano
  perpendicular ao `up`. 60 toques de `W`, `A`, `S` e `D` em cinco superfícies
  e três guinadas: o deslocamento sai na direção pedida (cosseno 1,00000).
  Degraus, rampas, bordas, aderência e empurrão de corpos são o mesmo código de
  antes, que já só lia `up()`.
- **Espada.** `SwordFrame` já recebia o `up` do portador. O pivô do braço, a
  varredura e a espada sólida da `v0.6.7A` funcionam no referencial do
  personagem sem alteração; o que faltava era a direção "à frente no plano"
  quando se olha ao longo do `up`, que agora vem do referencial da vista
  (`AimFrame::frame`).
- **Magia.** Campos, telecinese, cortes de energia, elementos: partem da mira
  e do `up` do personagem, como antes. Um corpo seguro pela telecinese gira
  junto com o referencial de quem o segura.
- **Campos gravitacionais já existentes** (leve, pesado, sem peso, invertido,
  lateral, atração, repulsão): passam a reorientar quem está dentro. Um campo
  lateral junto a uma parede é andar na parede; um invertido sob um teto é
  andar no teto. Nenhuma linha foi escrita para isso.

## A bancada de gravidade

No `agi_village`: `F10`, primeira linha. Fica numa plataforma própria
(`sandbox/src/lab/GravityLab`), longe do vilarejo. Sete estações:

| # | Estação | O que há | O que experimentar |
| --- | --- | --- | --- |
| 0 | **Salão** | Sala fechada de 14 × 7 × 14 m, cada face de uma cor (norte vermelha, leste ocre, sul verde, oeste violeta, teto azul), rampa de 25°, rampa de 45° do chão à parede oeste, pilar do chão ao teto, degrau de 24 cm na parede leste, três alvos (chão, parede norte, teto), um caixote e uma bola | `G` mirando qualquer face; andar, correr, saltar, atacar em cada uma; contornar o pilar numa parede; subir o degrau da parede leste |
| 1 | **Anel** | Túnel de doze faces, 30° entre vizinhas | `J` (a gravidade segue o chão) e `W`: do chão ao teto e de volta, andando. Sem `J`: para na segunda face |
| 2 | **Sem gravidade** | Zona de 0 g, dois caixotes | Entrar andando, derivar, empurrar-se do chão |
| 3 | **Gravidade reduzida** | 0,25 g, bloco de 3 m | Saltar sobre o bloco |
| 4 | **Gravidade elevada** | 2,5 g, degrau de 40 cm | Saltar |
| 5 | **Gravidade lateral** | Gravidade para uma parede a leste, dois caixotes | Entrar andando: cai para a parede e fica de pé nela |
| 6 | **Gravidade invertida** | Gravidade para cima, laje a 5,5 m, dois caixotes | Entrar andando: sobe até a laje e anda sob ela |

As zonas são campos de `ArcanaWorld` (esferas de 5 m, com a borda que
desvanece de todo campo) e só existem enquanto o jogador está na plataforma.
Na bancada a vida se recompõe sozinha (40 pontos por segundo): quedas ferem
ali como em qualquer lugar, e a bancada não é para morrer disso.

### Controles

Os de sempre, mais quatro teclas (jogo normal; com `--arcana-demo` essas
letras têm os usos históricos):

| Tecla | Faz | Linha do `F10` |
| --- | --- | --- |
| `G` | A gravidade do jogador vai para a superfície na mira (qualquer corpo, até 60 m) | *Gravidade: para a superfície na mira* |
| `H` | Volta a gravidade do mundo (e a do campo em que estiver) | *Gravidade: voltar à do mundo* |
| `N` | Próxima intensidade da gravidade própria: 1 → 0,3 → 2,5 → 0 g | *Gravidade: próxima intensidade* |
| `J` | A gravidade segue o chão sob os pés: liga e desliga | *Gravidade: seguir o chão* |
| — | Muda sozinha a cada 2,5 s (para testar com as mãos ocupadas) | *Gravidade: mudar sozinha* |
| — | Repõe alvos e caixotes | *Gravidade: repor alvos e caixotes* |

`G`, `H`, `N` e `J` valem em qualquer lugar do vilarejo, não só na bancada.
Enquanto a gravidade não é simplesmente a do mundo, o HUD diz de quem ela é,
para onde, com que intensidade e o que o personagem está fazendo (*de pé*,
*girando*, *sem espaço para girar*, *sem peso*, *no ar*). `F1` mostra a mesma
linha sempre. Sair dos limites do mundo (em qualquer direção) devolve o jogador
à bancada, se foi de lá que ele caiu.

## Tolerâncias e limites

| O quê | Valor | Onde |
| --- | --- | --- |
| Cápsula dentro de algo estático, mundo normal e gravidade trocada 80 vezes em 12 s | no máximo 0,92 mm | `agi_gravity_frame_tests` |
| Idem, 16 trocas em 40 s correndo, saltando e atacando no salão | no máximo 1,0 mm | `agi_gravity_lab_tests` |
| Giro recusado por falta de espaço | resíduo acima de 3 cm (`kCrushDepth`, o mesmo de "esmagado") | `CharacterController::update` |
| Espada desenhada dentro de algo, em todo frame, no salão sob gravidade mutável e em combate no chão, parede e teto | 0,0 cm (tolerância do gate: 1,5 cm) | `agi_gravity_lab_tests`, `agi_village --ui-check` |
| Mesmo giro e mesma queda a 60, 120 e 240 Hz | giro 0,417 / 0,417 / 0,413 s; pouso 0,767 / 0,750 / 0,750 s; posição final a menos de 2 cm | `agi_gravity_frame_tests` |

Limites conhecidos, nenhum escondido:

- **Sem espaço para girar** o personagem fica desalinhado até caber (agachar
  resolve onde 1,1 m cabe). Não há resposta de jogo além do aviso.
- **Quina convexa:** com a gravidade seguindo o chão, andar para fora de uma
  aresta é cair ao longo da última gravidade, não dar a volta na aresta. Dar a
  volta pede uma sonda além da borda; não foi feito.
- **A gravidade própria vence o campo inteiro**, inclusive a atração e a
  repulsão de um campo radial. Se uma magia de reorientação deve somar-se a
  uma singularidade é decisão de design da magia.
- **Zonas são esferas.** Um volume em caixa (sala, corredor) pediria uma forma
  nova em `GravityFieldDesc`; não havia consumidor além da bancada.
- **Só o jogador tem referencial.** Corpos rígidos caem para onde o campo
  manda (já caíam); NPCs com controlador próprio não existem.
- **Terceira pessoa:** a haste de 3,6 m gira com o referencial (o olho chegou
  a 46 m/s numa troca durante a queda) e encurta contra o que estiver atrás;
  encostado numa superfície atrás, o corpo some da vista como já sumia.
- **Água de `ElementWorld`** continua caindo em `−Y` do mundo; emissores e
  raias do pátio são conteúdo montado em `+Y`.
- **Sem controle (gamepad)** para as quatro teclas novas.
- **Seguir o chão sobre um corpo dinâmico** segue a normal de um corpo que
  pode estar tombando: é modo de bancada.

## Resultados

`agi_gravity_frame_tests --report` e `agi_gravity_lab_tests --report`
(Release, 120 Hz):

| Cenário | Medido |
| --- | --- |
| Chão → parede (sala de 10 m), gravidade própria | de pé em 89 ticks (0,74 s); pouso a 11,04 m/s (queda livre de 4,1 m: 10,98) |
| Parede: caminhada, corrida, salto | velocidade igual à do chão (diferença < 0,001 m/s); salto de 1,15 m ± 2 cm afastando-se da parede |
| Volta completa chão → parede → teto → parede → chão | `up` final exatamente `(0, 1, 0)`; sobreposição máxima 0,0006 mm |
| Inversão exata, três direções de olhar | `up` nunca inclina para a frente ou para trás (desvio < 10⁻⁴) |
| Troca no meio do salto | velocidade preservada; pousa na superfície nova |
| Salão, seis superfícies pela mira | de pé em 0,75 a 1,06 s; deriva lateral da queda ≤ 4,3 cm (2 mm fora da inversão) |
| Rampa de 45° mirada | fica onde está, inclinado, sem sair do chão; andando, pisa a rampa a 0,000 m da face |
| Degrau de 24 cm na parede leste | subido (0,240 m) e descido |
| Anel com a gravidade seguindo o chão | volta inteira em 5,28 s andando e 3,21 s correndo; pés entre 3,999 e 4,118 m do eixo; 0 ticks no ar |
| Zona sem peso | entra derivando; empurra-se do chão e sobe até 7,27 m (a zona acaba em 8) |
| Zonas de 0,25 g e 2,5 g | salto de 4,60 m e 0,46 m |
| Zona lateral e invertida | de pé na parede e sob a laje, com os caixotes |
| Campo encerrado por artefato, andando no teto | um tick depois está a menos de 12 cm de onde estava, com a velocidade que tinha; cai e fica de pé |
| 16 trocas em 40 s, 64 ataques | cápsula ≤ 1,0 mm; espada 0,0 cm; 0 ticks sem pose; 0 giros recusados |
| Mesmo golpe no chão, na parede norte e no teto | 2 acertos no alvo em cada; espada 0,0 cm |
| Salto pedido 0,08 s antes de pousar numa parede | executado no pouso, uma vez |
| Caminhada sob a gravidade do mundo, com e sem o alinhamento | idêntica bit a bit; e idêntica à da `v0.6.7A` (`agi_character_bench`) |

## Performance

Medido contra a `main` de antes (`58ff410`), binários do preset `bench`, um
processo por variante intercalado com a base duas vezes (A/A), 7 rodadas,
prioridade alta e afinidade fixa. Método e tabela completa na
[evidência](releases/evidence/v0.6.7B/README.md#performance).

| Medida | Antes | Depois | A/A | Diferença |
| --- | --- | --- | --- | --- |
| `CharacterController::update`, parado | 5,16 µs | 5,21 µs | 0,2% | +1,0% |
| idem, andando e correndo | 7,28 µs | 7,32 µs | 0,0% | +0,5% |
| idem, saltando | 5,96 µs | 5,99 µs | 0,2% | +0,5% |
| `CharacterCamera::update`, 3ª pessoa | 6,53 µs | 6,62 µs | 0,1% | +1,2% |
| Tick ocioso do jogo no vilarejo | 2.272 ns | 2.277 ns | — | indistinguível |

**Frame times** (instrumento do PERF-01, cenário novo `gravity`: o salão
com a gravidade mudando sozinha, correndo e atacando; uma execução): sem vsync
273,6 µs no P50, 511,2 µs no P99 e 1,04 ms no pior frame; com vsync a 120 Hz o
P99 é 8,76 ms, o mesmo da caminhada de referência no vilarejo, com um frame de
11,09 ms em 20 s que não foi atribuído.

O custo de existir o referencial é da ordem de 40 a 80 ns por tick. Andar numa
parede ou no teto custa o mesmo que andar no chão (5,2 µs no salão; 6,3 µs na
parede leste, que tem o degrau e o pilar no caminho). Na bancada, o tick de
Arcana e combate sobe 2,7 µs: são os cinco campos das zonas, que só existem com
o jogador lá.

## Contratos que mudaram

1. **Num campo gravitacional o personagem se reorienta.** Até a `v0.6.7A`, num
   campo invertido ele subia e ficava no ar; num lateral, no chão, nada
   acontecia. Eram limites registrados
   ([Arcana Readiness](ARCANA_READINESS.md), seção C); deixaram de existir.
2. **Sem peso não há chão.** Antes, num campo de 0 g o personagem seguia
   "apoiado" e andava normalmente.
3. **`CharacterInput::facing`** existe (opcional).
4. **`CharacterCamera`**: `moveForward`, `moveRight` e `lookDirection` estão no
   referencial do personagem; `frame()`, `up()`, `heading()` e
   `bodyOrientation()` são novos. `CharacterCameraPose` ganhou `frame` e `up`.
5. **`AimFrame::frame`** (identidade por padrão): a guinada é um ângulo dele.

Nenhum teste existente foi alterado ou enfraquecido; os 46 que havia passam
como estavam.

## Divergências do roadmap, ditas explicitamente

O [Master Roadmap](MASTER_ROADMAP.md) descreve a `v0.6.7` como a
"reorientação gravitacional do jogador" e lista, no mesmo marco, "esquiva,
movimentação avançada e melhorias de câmera". Em relação a ele:

- **Entregue como capacidade da engine e bancada, não como magia.** O jogador
  muda a própria gravidade por teclas de bancada, sem custo de mana, sem
  manifestação em `ArcanaWorld`, fora do menu de magia. O pedido desta unidade
  foi a fundação; a magia é a camada fina que falta sobre
  `setPersonalGravity` (uma manifestação sustentada que escreve a camada
  própria enquanto vive e a limpa ao acabar).
- **"Anular uma manifestação gravitacional devolve o jogador à gravidade
  restante"** vale e é testado para **campos**. A gravidade própria ainda não
  é uma manifestação, então nenhuma espada a encerra.
- **Esquiva** não foi pedida nesta unidade e não foi feita.
- **Animação** não existe na engine; o corpo desenhado (uma cápsula) segue o
  referencial.
- **Contato por triângulo** para malha estática (citado na `v0.6.6` como
  trabalho da `v0.6.7`) não foi pedido nem feito.
- Decisões anteriores **preservadas**: velocidade de decolagem do salto pela
  gravidade do mundo; campos donos de `gravityOverride`; ordem por tick; a
  espada sólida e seu gate.

## Em aberto (decisões de quem joga)

- Taxas do giro (`reorientMaxRate`, `reorientGain`, `reorientMinRate`).
- Altura do salto constante ou dependente da gravidade.
- Sem peso: quanto controle no ar, e o alcance do empurrão.
- Terceira pessoa durante o giro (a haste acompanha o corpo, sem atraso).
- Se a gravidade própria deve somar-se a campos radiais.
- Teclas (`G`, `H`, `N`, `J`).

## Reprodução

```powershell
.\tools\agi.ps1 -Target agi_gravity_frame_tests,agi_gravity_lab_tests,agi_blade_clearance_tests -Test '^(agi_gravity_frame_tests|agi_gravity_lab_tests|agi_blade_clearance_tests|agi_village_ui_check)$'
```

```powershell
.\build\dev\tests\agi_gravity_lab_tests.exe --report
```

```powershell
.\build\dev\sandbox\agi_village.exe
```

Capturas sem pessoa: `agi_village --ui-page gravlab[-N][-east|-north|-up][-follow][-walk|-walklate][-light][-third]
--smoke-frames F --screenshot arq.bmp --resolution 1280 720` (`N` de 0 a 6); a
linha `VILLAGE GRAVITY BENCH` do log diz onde a gravidade deixou o jogador.
