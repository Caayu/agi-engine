# v0.6.7A — a lâmina e o que é sólido

Primeira unidade da `v0.6.7` (*Motion Advanced*). O requisito do responsável
(2026-11-29, no fechamento da `v0.6.6`), o que o motor faz desde a `v0.6.7A`,
por que isso é seguro, com que tolerâncias e dentro de que limites, o que foi
medido e o que continua em aberto. Estado do trabalho e commits:
[handoff v0.6.7A](handoffs/v0.6.7A.md). Evidências (capturas, roteiro de
playtest, tabelas): [evidence/v0.6.7A](releases/evidence/v0.6.7A/README.md).

> **`v0.6.7C-R1` (2026-11-30):** o playtest mostrou a lâmina atravessando o
> que se desenhava sem ser sólido (telhados) e a revisão mostrou que o estado
> "sem espaço" guardava, desenhava e golpeava de uma pose penetrada. As
> construções são sólidas onde são desenhadas; o resolvedor recua a mão, cola
> a espada ao corpo (`Withdrawn`) ou declara que não há pose (`Obstructed`:
> não é pose livre, não golpeia); em repouso a espada volta à posição como um
> movimento. Um teste deste gate mudou de sentido (no poço de 60 cm o ataque é
> recusado, não feito). Detalhe: [v0.6.7C-R1](V0_6_7C_R1_WORLD_COLLISION.md).

## O requisito

> A espada não pode atravessar visualmente obstáculos sólidos, mesmo quando o
> dano já é bloqueado. A ausência de dano através da parede não é suficiente:
> a representação visual também precisa respeitar a colisão.

Com as condições da tarefa: a espada não encolhe (o braço cede, o aço não), o
personagem não é empurrado, corpos dinâmicos também são sólidos, e a
interpolação visual não pode reintroduzir o defeito.

## Antes e depois

| O quê | Até a `v0.6.6` | Desde a `v0.6.7A` |
| --- | --- | --- |
| Geometria | Uma cápsula de 11 cm de raio, que **encolhia** com o braço (97 cm em repouso) | Três volumes sobre uma reta pelo ombro: o **de acerto** (11 cm, como era), a **lâmina** sólida (1,35 m, raio 3,69 cm: contém a seção de 7,2 × 1,6 cm) e o **punho** sólido (guarda, empunhadura e pomo: 23,8 cm, raio 8,65 cm). Comprimento fixo: `reach - gripDistance` |
| Trajetória | Função só do tempo | O tempo dá a pose **pedida**; a pose **mantida** é a que o mundo permite (`combat::BladeResolver`) |
| Obstáculos | Não paravam a lâmina; só dois raios poupavam o que estava atrás | O corte **termina** no primeiro sólido que o aço encontra, estático, cinemático ou dinâmico; fora do corte a espada **cede** |
| Desenho | Outra origem (modelo de visão preso à câmera), pose do tick | A pose mantida, no mundo, no caminho que o tick varreu (`SwordFighter::renderPose`), em primeira e terceira pessoa |
| Personagem andando | A lâmina ia junto para dentro da parede | O deslocamento do ombro, o giro da mira e o movimento dos corpos fazem parte do caminho varrido |

## Como funciona

### A espada e sua pose

`SwordConfig` é a fonte única das dimensões (`bladeShape()`): o desenho
(`ArcanaVisuals::drawSword`) e a colisão leem os mesmos números. Uma pose é
`BladePose{origin, direction, grip}`: o pivô do braço (o ombro), a direção da
lâmina e a distância da guarda ao ombro. A espada fica sempre sobre uma reta
pelo ombro. **Ceder** é diminuir `grip` (até `BladeTuning::minGrip`, 25 cm) e
depois girar `direction`; nada muda o comprimento. Uma mão fora dessa reta
(o cotovelo dobrado para o lado) pede braço e IK: fora do escopo.

### Um tick

| Momento | Quem | O quê |
| --- | --- | --- |
| antes de o personagem andar | `SwordFighter::update` | comandos e fases; no corte, **sonda** o caminho do aço até o fim do trecho do arco (`BladeResolver::probe`) e decide os golpes: só golpeia o trecho que o aço percorreu |
| depois do personagem e de `stepFixed` | `SwordFighter::settle` (`ArcanaGame::lateTick`) | **resolve**: da pose mantida no tick anterior até a pedida agora, contra o mundo como ele ficou, com os corpos varridos de onde estavam até onde estão |
| a cada quadro | `SwordFighter::renderPose(alpha)` | a pose a desenhar: a **mesma função** de interpolação que foi varrida |

Sem `setDeferredSettle(true)`, `update` resolve sozinho no fim (testes e donos
simples). Um `settle` adiado que nunca chega é compensado no `update` seguinte.

Por que dois momentos: os golpes precisam da parada no mesmo tick do comando
(contrato de dano inalterado); a pose precisa valer para o que será desenhado,
que só existe depois de o personagem e a física andarem. Em campo aberto os
dois custam uma consulta de broadphase cada.

### A varredura (Q1) e por que é segura

`SpatialQuery::castRodMotion`: uma haste rígida com seções de espessuras
próprias vai de uma pose a outra em uma unidade de tempo. Um ponto da reta
(`origin`) anda em linha reta, a direção gira pelo arco de círculo máximo por
interpolação normalizada (`m(t) = (1-t) d0 + t d1`, `d(t) = m/|m|`) e a guarda
desliza ao longo da direção. Um corpo pode se mover: reta mais `Quat::slerp`,
como o `agi_village` interpola o que desenha.

Avanço conservativo sobre a distância **exata** entre a seção e cada parte
convexa do corpo. No instante `t` a distância é `gap`; o movimento avança até
o maior de dois instantes, mede de novo, e assim por diante.

**Limite 1, alcance.** Nenhum ponto da seção se move, em relação ao corpo, mais
rápido que

`v = |ΔO| + |Δgrip| + ℓmax · 2 tan(θ/2) + |Δp| + Θ · D`

por unidade de tempo: a translação da origem, o deslize, o giro da direção no
ponto mais distante da seção (`|d'| ≤ |d1 − d0| / |m| ≤ 2 sin(θ/2) / cos(θ/2)`,
pois `|m| ≥ cos(θ/2)`), a translação do corpo e o giro do corpo à maior
distância `D` que a seção fica do centro dele. A distância entre dois
conjuntos é 1-Lipschitz no deslocamento de um deles; logo ela não cai mais que
`v·Δt`, e até `t + (gap − limite)/v` não há toque.

**Limite 2, plano.** A parte é convexa: está inteira atrás do plano que passa
pelo seu ponto mais próximo, normal à reta de menor distância. A altura de uma
ponta da seção sobre esse plano é `h(t) = hO(t) + w(t)·Q(t)`, com `hO` linear
(a origem), `Q` quadrática (o deslize vezes a direção não normalizada) e
`w = 1/|m(t)|` entre limites conhecidos no trecho. Então
`h(t) ≥ min(hO + w₋Q, hO + w₊Q)`: duas quadráticas. Enquanto as duas pontas
ficam mais de `raio + limite` à frente do plano (deslocado pelo quanto um
ponto do corpo pode andar), a seção inteira fica, e não há toque: até a
primeira raiz. Para uma parede é o próprio instante do contato; para uma
lâmina que desliza ao longo dela é "nunca", em uma avaliação.

Nenhum dos dois depende da espessura do obstáculo. A hipótese que sustenta os
dois é a distância ser um **limite inferior** verdadeiro (Q5):
`agi_rod_motion_tests` confere, para caixa, esfera, cápsula, casco e composto,
que as duas testemunhas distam o que a consulta diz, que o corpo está atrás do
plano da sua e o segmento à frente do plano da outra (erros de 2·10⁻⁵ m), e
compara a varredura com o movimento amostrado em 4000 instantes: em 8400
varreduras, com corpos parados e em movimento, a seção nunca passou do limite
(0,00 mm) e nenhuma parada foi dada a mais de 0,25 mm dele (0,5 mm para a
haste que já começa encostada na pele e é parada onde está).

**Limites explícitos.** `RodCastParams::maxSteps` (24) avaliações por par: ao
esgotar, a haste é dada como parada onde o último avanço seguro a deixou
(perde-se tempo, não se atravessa nada). Giro acima de 120° em uma varredura:
não varrido, resposta "não se mova". Entrada não finita: idem.

**Começar perto e começar dentro.** Uma seção que começa dentro da pele
(`skin`, 4 mm) pode afastar-se ou deslizar; se o movimento a aproximaria mais
que `creep` (0,5 mm), fica onde está (tempo 0): pressionar tick após tick não
gasta a folga. Uma que começa a menos de `overlap` (1 mm) não é varrida: a
consulta relata a sobreposição e a saída (Q2,
`SpatialQuery::separationSegmentBody`: separação com sinal e direção de saída
também dentro de caixa e casco).

**Filtros (Q3).** `QueryFilter::movingCategoryBits` ("geometria estática, ou o
que se move e é destas categorias", em uma consulta: a linha de visada do
golpe caiu de dois raios para um) e `ignoreMore` (até quatro corpos ignorados).

### Parar e ceder

`BladeResolver::resolve` recebe a pose pedida e a intenção.

- **`Cut`** (corte que está no seu arco): para no primeiro contato. O corte
  termina ali (`SwordEvents::bladeStopped`, `bladeContact`: corpo, ponto,
  normal, fração do tick, posição ao longo da espada, velocidade relativa), a
  fase ativa dá lugar à recuperação e a recuperação parte **da pose de
  contato**, não do fim do arco.
- **`Carry`** (repouso, guarda, preparação, volta): cede. Do contato sai um
  plano; a pose pedida é projetada para ficar `clearance` (8 mm) à frente
  dele: primeiro recolhendo a guarda (linear em `grip`), depois girando a
  lâmina o mínimo (na direção da normal; para cima, se a lâmina aponta reto
  para o plano; solução exata em dois planos para um canto). O caminho até a
  pose projetada é varrido; cada falha acrescenta o plano do que encontrou e
  pede metade do caminho (uma pose livre pode estar fora de alcance pelo
  caminho reto).
- **Plano usado.** O do contato, se o ombro está à frente dele; senão o plano
  do corpo voltado para o ombro (contato com a aresta de algo mais alto que o
  portador: nenhuma pose em torno do ombro fica à frente do plano tangente).
- **Retida antes do corte.** Se a preparação termina com a espada contida
  (parede a 55 cm, teto a 2,2 m), o corte não "para": a espada pressionada
  golpeia o que a contém (uma vez por ataque) e entra no arco quando o caminho
  até ele fica livre. É o que mantém o ataque forte sob um teto baixo.

### Quando não há pose (fallback explícito)

Em ordem, tudo relatado em `BladeResolver::status()`:

1. `Stopped`: nenhuma pose que ceda foi alcançada; a espada fica onde o último
   caminho livre a deixou, ou é levada como estava junto com o portador.
2. Colocação (`snapped()`, desenhada sem interpolar): primeiro uso, teleporte
   (pivô a mais de 1 m), algo apareceu dentro da espada, ou a pose mantida
   ficou mais de 25 cm para trás do portador. Procura-se a pose pedida, depois
   as que cedem ao que ela sobrepõe.
3. `Stowed`: dez poses junto ao corpo (para cima, sobre o ombro, para o lado,
   para baixo...), a primeira livre.
4. `Obstructed`: nenhuma livre. Fica a menos ruim, sobreposta, com
   `penetration()` dizendo quanto. Não se esconde a espada nem se encolhe.
   O gate tem um caso que exige exatamente isso (um poço de 60 × 60 cm com
   tampa: 12,2 cm).

## Tolerâncias e limites

| Tolerância | Valor | Medido |
| --- | --- | --- |
| Espada desenhada dentro ou além de algo sólido, nos ticks e entre eles | **≤ 1,5 cm** (limite máximo provisório do gate) | **0,0 cm** em 68 casos |
| Aço mais perto de um obstáculo parado do que | 2,5 mm (afirmado) | 3,8 mm no pior caso; 4 a 8 mm no comum |
| Comprimento do aço | ± 0,1 mm | 1,4·10⁻⁵ m |
| Erro de interpolação visual | nenhum a somar: desenha-se o caminho varrido | — |
| Parada antes do toque, de chapa | ≤ 3,3 cm (a cápsula contém a lâmina; pele de 4 mm) | por construção |

Reduzir a tolerância de 1,5 cm: os números permitem 0,5 cm com folga. Fica
como proposta; o limite do gate não foi alterado nesta unidade.

| Limite suportado | Valor | Fora dele |
| --- | --- | --- |
| Taxa de tick | 30 a 240 Hz (testado em 30, 60, 120, 240) | — |
| Giro da lâmina por tick | até 113° (54 rad/s a 30 Hz testado; 60 rad/s cabem a partir de 31 Hz) | a espada é colocada, não varrida; o corte é dado como bloqueado |
| Velocidade de um corpo junto à espada | até 10 m/s (`maxObstacleSpeed`) e 46° por tick | o corpo é tomado onde está; se entrar na espada, ela é recolocada |
| Espaço mínimo | algum lugar para uma haste de 1,6 m a partir do ombro | `Obstructed`, relatado |
| O que é sólido | tudo o que o filtro do portador vê | — |
| Referencial | qualquer "para cima" (`SwordFrame::up`): testado em pé numa parede, pendurado num teto e torto | — |
| Deslocamento do pivô por tick | até 1 m | teleporte: colocação |

## Resultados

`agi_blade_clearance_tests --report` (Release, 2026-11-30). "Antes" é a tabela
do fechamento da `v0.6.6`; "depois" é a espada que o motor mantém e desenha,
nos ticks e entre eles.

| Caso | Antes: repouso / pior pose | Depois | O golpe |
| --- | ---: | ---: | --- |
| Parede de 6 cm a 1 m, leve | 13,5 / 79,9 cm | 0,0 cm | termina na parede |
| Idem, forte | 13,5 / 79,7 cm | 0,0 cm | termina na parede |
| Porta trancada a 1 m, leve | 17,0 / 82,9 cm | 0,0 cm | termina na porta |
| Idem, forte | 17,0 / 82,7 cm | 0,0 cm | termina na porta |
| Canto, leve | 13,5 / 88,0 cm | 0,0 cm | retida; golpeia as duas paredes |
| Canto, forte | 13,5 / 79,7 cm | 0,0 cm | termina na parede |
| Leve a 30 Hz | 13,5 / 79,2 cm | 0,0 cm | a parede responde |
| Corte em 0,04 s (54 rad/s) | 13,5 / 79,6 cm | 0,0 cm | a parede responde |
| A 55 cm da parede, leve | 65,7 / 125,0 cm | 0,0 cm | retida; golpeia a parede |
| Idem, forte | 65,7 / 124,8 cm | 0,0 cm | termina na parede |
| A 30 cm, leve | 94,8 / 135,0 cm | 0,0 cm | retida; golpeia a parede |
| Andando a 1,6 m/s contra a parede, forte | 3,2 / 133,7 cm | 0,0 cm | termina na parede |
| Correndo a 6 m/s, leve | 0,0 / 135,0 cm | 0,0 cm | retida; golpeia a parede |

Em todos: nada atrás do obstáculo foi atingido. Casos novos, todos com 0,0 cm:
parede de 1 cm (120, 30 e 240 Hz, corte rápido, correndo); bloco de pedra
dinâmico; caixote solto no arco (o alvo adiante não é atingido por aquele
corte); porta destrancada; folha num eixo (o golpe forte termina nela e ela
gira); porta cinemática vindo contra a espada em repouso e durante três
golpes; corredor de 1 m; teto a 2,2 m (o golpe forte alcança o alvo);
armário de 1,2 × 1,2 m; entre dois pilares; repouso a 120, 90, 55 e 30 cm de
uma parede; andar ao longo dela, girar a 3 e a 12 rad/s, chegar andando e
correndo, recuar golpeando, três cortes girando a 6 rad/s; 60 e 240 Hz;
`update` sozinho; e os mesmos casos em três referenciais de gravidade.

Em campo aberto a espada sólida não muda nada: os mesmos golpes nos mesmos
ticks, ponto a ponto idênticos aos do volume de acerto sozinho, e a espada a
2,7·10⁻⁷ m de onde o relógio diz.

## Performance

`agi_blade_clearance_tests --bench` (preset `dev`, Release; 8 lutadores,
120 Hz, mediana de 9 execuções de 6000 ticks, processo em prioridade alta num
núcleo; máquina a 1% de CPU). Custo por lutador por tick, `update` + `settle`.

| Cenário | Com a espada sólida | Sem | Diferença | Tick mais lento (total) |
| --- | ---: | ---: | ---: | ---: |
| Campo aberto, em repouso | 0,24 µs | 0,03 µs | **+0,21 µs** | 1,3 µs |
| Campo aberto, um corte a cada 0,5 s | 0,49 µs | 0,24 µs | **+0,25 µs** | 2,6 µs |
| Em repouso a 55 cm de uma parede | 0,42 µs | 0,03 µs | **+0,39 µs** | 1,7 µs |
| Um corte a cada 0,5 s contra uma parede a 1 m | 1,52 µs | 0,74 µs | **+0,78 µs** | 6,5 µs |
| Um corte a cada 0,5 s num corredor de 1 m | 1,53 µs | 1,05 µs | **+0,48 µs** | 8,6 µs |

A meta de 5 µs por lutador por tick é cumprida **na média** em todos os
cenários medidos. No **tick mais lento** de contato o total (golpe mais
resolvedor) chega a 6,5 e 8,6 µs: acima da meta naquele tick. Sem alocação em
regime (0 em 3 s com oito lutadores, contador ligado em Debug e Profiling).
O repouso junto a um obstáculo reaproveita a resposta do tick anterior
enquanto nada muda (uma consulta de broadphase). Oportunidades registradas no
[Performance Backlog](PERFORMANCE_BACKLOG.md).

## O que mudou de contrato

1. **O corte termina no primeiro sólido.** Um golpe não acerta mais tudo o que
   está no arco: acerta o que o volume de acerto alcançou até a parada.
2. **Corpos dinâmicos são sólidos.** Um caixote solto na frente poupa, daquele
   corte, o que está atrás dele.
3. **A lâmina tem comprimento fixo.** Em repouso ela era desenhada com 97 cm.
4. **A espada é vista onde está.** O modelo de visão preso à câmera acabou; o
   pivô do braço (`ArcanaGame::swordFrame`) foi 15 cm à frente e 4 cm à
   direita, na altura que tinha.

Os testes que diziam o contrário rodam como eram sobre
`SwordConfig::solidBlade = false` e ganharam o caso com a espada sólida
(lista no handoff).

## Em aberto (decisões de quem joga)

- **Alvo com parede ao alcance.** Um alvo a 1,3 m com uma parede 26 cm atrás:
  o arco de 1,8 m pega a parede ao lado do alvo antes e termina ali. É a
  consequência direta de "o corte termina no primeiro sólido". Se um contato
  só de raspão deve deixar o corte seguir ao longo da parede é decisão de
  combate (medido em `CollisionIntegrityTests`, não afirmado).
- **Enquadramento em primeira pessoa.** A espada física ocupa mais a tela do
  que o modelo de visão antigo. Ajustam isso o pivô (`ArcanaGame::swordFrame`)
  e a pose de repouso (`kRestPose`), não o desenho.
- **Mira em terceira pessoa.** A mira converge no ponto sob a cruz; a um metro
  de uma porta isso inclina o arco (o golpe forte acabou no batente, não na
  folha). Comportamento anterior da câmera, agora visível.
- **Resposta por tipo de superfície.** Hoje é uma só: parar. O contato já
  carrega corpo, tipo, ponto, normal, posição na espada e velocidade relativa;
  diferenciar superfície rígida, porta trancada ou móvel, objeto pesado ou
  deslocável, material e alvo vivo é uma função a mais em
  `SwordFighter::stopCut`, sem trocar o resolvedor.

## Preparado para depois, não implementado

Animação esquelética (a entrada do resolvedor é uma pose pedida no mundo, de
onde quer que venha); IK (a saída é a pose da guarda e a direção: alvo da
mão); combate cinético (`BladeContact`); referenciais de gravidade
(`SwordFrame::up`, testado); espada de NPC (`SwordFighter` não sabe quem o
empunha; oito lutadores num mundo no teste).

## O gate

`agi_blade_clearance_tests --gate`, no CTest de todo preset:

1. Nada do que se desenha fica mais de 1,5 cm dentro ou além de algo sólido,
   nos ticks e entre eles.
2. O corte termina: relatado, com contato; a pose ao fim do tick da parada é
   de contato e nenhuma posterior chega mais perto.
3. Nada atrás é atingido.
4. O que se desenha é o que colide: uma pose, as mesmas dimensões.
5. O aço mantém o comprimento.
6. A sensação (a parada, o recuo, o enquadramento) é de quem joga: não é
   automatizável e **não foi validada**.

## Reprodução

```powershell
.\tools\agi.ps1 -Target agi_blade_clearance_tests,agi_rod_motion_tests,agi_blade_lab_tests -Test '^(agi_blade_clearance_tests|agi_rod_motion_tests|agi_blade_lab_tests)$'
```

```powershell
.\build\dev\tests\agi_blade_clearance_tests.exe --report
```

```powershell
.\build\dev\tests\agi_blade_clearance_tests.exe --bench
```

```powershell
.\build\dev\sandbox\agi_village.exe --ui-check
```
