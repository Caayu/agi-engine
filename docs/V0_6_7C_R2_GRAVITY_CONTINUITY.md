# v0.6.7C-R2 — Continuidade gravitacional, aterrissagem e estabilidade da câmera

> **Errata de 2026-11-30 (decisão posterior, prevalece):** a gravidade lateral
> está **REPROVADA NA VALIDAÇÃO HUMANA — INVESTIGAÇÃO ADIADA** e congelada. Os
> playtests, próximos passos e planos de integração abaixo que dependam dela
> estão suspensos; nada aqui está aprovado por causa dos testes. O texto fica
> como história. [Status](GRAVITY_LATERAL_STATUS.md).
>
> **Rastreabilidade:** o `build\dev\sandbox\agi_village.exe` indicado para o
> playtest, escrito às 15:11 (anterior ao código da R2) e não religado por estar
> aberto, não contém a R2. Há indício, não prova, de que a gravação da
> reprovação o mostra: a R2 pode nunca ter sido vista por uma pessoa. Isso não
> altera a reprovação.

Segunda correção sobre a `v0.6.7`, pedida depois do playtest da
[v0.6.7C-R1](V0_6_7C_R1_WORLD_COLLISION.md) (2026-11-30, gravação das 15:39):
ao voltar da parede para o chão sob a *Gravidade lateral* (campo regional), o
personagem parecia pousar de lado, ficava um tempo desalinhado e a câmera
girava de modo desorientador. Os colisores novos e o beiral ficaram como
estão. **Implementada e validada por testes e pelo executável roteirizado;
playtest humano e revisão independente pendentes. Nada aprovado.**

Estado, commits e validação: [handoff](handoffs/v0.6.7C-R2.md). Logs por tick,
roteiros e roteiro de playtest:
[evidence/v0.6.7C-R2](releases/evidence/v0.6.7C-R2/README.md).

## 1. Diagnóstico (antes de mudar qualquer algoritmo)

Reproduzido no `agi_village` real, diante da `house_sw`, com a magia da
gravação. `--tick-log` (novo) grava uma linha por tick fixo: gravidade sentida
e de quem ela é (mundo, campo, própria), profundidade e peso na borda do campo,
`up` e `up` desejado, velocidade do giro, velocidade, apoio e sua normal, giros
recusados, pouso e sua velocidade, olhos, vista como foi desenhada e os
comandos. Medido na cena `expira` (o campo expira com o jogador de pé na
empena) e `expira-baixo` (o mesmo, baixo na parede):

| O que se mediu | Antes |
| --- | --- |
| A gravidade no fim do campo | muda de direção em **1 tick** (90°), de campo para mundo, uma vez |
| O corpo | parte a **540°/s no primeiro tick**, alivia por uma exponencial e termina a 60°/s: **0,41 s** fora de linha |
| Pouso | toca o chão ainda girando: **0,05 a 0,15 s de pé desalinhado** (2,6° a 9,0° ao tocar) |
| A vista | **presa ao corpo**: 536°/s de um frame para o outro, **63.810°/s²** |
| Os olhos | até 10,1 cm num tick |
| Ao entrar no campo andando | o corpo até 46° atrás da gravidade; no chão até 28,9° fora de linha |
| Quem manda na gravidade | troca 2 vezes na cena inteira (entrar, sair); nunca mais de 1 vez em 0,5 s |
| Transporte do referencial | sem defeito: guinada e arfagem intactas, referencial volta à identidade |

A causa não era um erro de transporte nem a fronteira: era **dinâmica**. A
gravidade dá um degrau, o corpo respondia com velocidade angular máxima no
mesmo tick (aceleração angular sem limite), terminava devagar, muitas vezes já
no chão, e a vista, rigidamente presa ao corpo, levava tudo isso para a tela.

## 2. O que mudou

Três coisas que antes eram uma só, cada uma com a sua dinâmica:

| | De quem é | Como muda |
| --- | --- | --- |
| Gravidade sentida | mundo, campo, própria | **na hora** (inalterado): o momento e a queda são os da física |
| Orientação do corpo | `CharacterController::reorient` | giro com aceleração e velocidade limitadas |
| Orientação da vista | `CharacterCamera::followUp` | segue o corpo com limites próprios, mais brandos |
| Guinada e arfagem | o jogador | aplicadas inteiras, no frame em que são pedidas |

### O giro do corpo

Parte do repouso, ganha velocidade a no máximo `reorientAcceleration`
(7200°/s²), nunca passa de `reorientMaxRate` (540°/s) e desacelera para chegar
em repouso (`math::stoppingSpeed`: depois do passo, o que resta ainda basta
para parar; vale para passos de qualquer duração). A velocidade tem eixo: um
giro para o outro lado parte do repouso. `reorientGain` e `reorientMinRate`
saíram. Um quarto de volta leva **0,25 s**, meia volta **0,41 s**.

**Pivô.** No ar, o meio da cápsula (o meio segue a balística). No chão, o
centro da calota de baixo. E, novo, também o centro da calota de baixo quando
os pés **já repousam em algo que sustenta o peso** e o corpo ainda não está de
pé: ele se levanta de onde os pés estão, em vez de girar em torno do meio
para dentro do chão. É uma varredura de esfera de 3,7 cm sob os pés, só nos
ticks em que o corpo está no ar e desalinhado.

**Antecipação de contato: investigada, não adotada.** O giro já começa no tick
em que a gravidade muda e é o mais rápido que os dois limites permitem.
Começar antes seria a gravidade agir antes de mudar; girar mais rápido é só
mexer nos dois números. Nenhuma consulta à frente daria tempo que a regra já
não dá, e não há assistência que mexa na queda: quem cai de 1,4 m ou mais
pousa de pé porque dá tempo, e quem toca antes se levanta dos pés.

### A vista

O `up` da vista vai ao do corpo pelo arco mais curto, a no máximo
`viewTurnMaxRate` (360°/s) e com aceleração de no máximo
`viewTurnAcceleration` (2400°/s²), em todo frame, de qualquer duração. Taxa 0
é a vista rígida de antes. Casos tratados: vetores quase paralelos (chegada
exata; de pé de novo o referencial é a identidade, bit a bit); opostos (rola
em torno de para onde a vista aponta no seu chão, que fica à frente); nada lê
`+Y` do mundo. A posição dos olhos continua a do **corpo** (`target.up`).
`bodyOrientation()` põe o corpo ao longo do `up` dele, não do da vista.

Guinada e arfagem não entram nisso: são ângulos do referencial da vista,
aplicados no frame em que são pedidos. Em todos os cenários medidos, **nenhum
frame** teve os ângulos diferentes dos pedidos.

### A mira

O tick recebe a direção **da vista**, exata: o que está sob a mira é o que um
raio, uma conjuração e a espada visam, também enquanto a vista ainda vai ao
`up` do corpo. Os olhos e o `up` são os do corpo, de agora
(`VillageApp::aimFrame`, `ArcanaGame::lateTick`). `AimFrame::carryTo`, da R1,
saiu: levava o olhar junto com o corpo e, com a vista em ritmo próprio,
miraria ao lado da mira.

### Fronteiras dos campos (P1): nada mudou, com evidência

Nos logs, quem manda na gravidade troca exatamente 2 vezes por cena (entrar,
sair), nunca mais de 1 vez em meio segundo; parado em 34 pontos da borda, o
giro inverte no máximo 1 vez e repousa em todos; atravessando, o chão é perdido
no máximo 1 vez. Não há instabilidade a corrigir: **sem histerese, sem mudança
de precedência**, e a regra de mistura é a mesma. A regra da R1 (enquanto a
direção da gravidade muda, nenhum passo passa de metade do que falta) ficou.

## 3. Medidas

`agi_gravity_continuity_tests --report` joga o jogo, o personagem e a câmera
como o executável (frames de qualquer duração). Antes → depois:

| Cenário | Corpo fora de linha | Disso, de pé no chão | Ao tocar | Vista |
| --- | --- | --- | --- | --- |
| Parede → chão, campo expira, 1,4 a 6 m | 0,41 → **0,25 s** | 0,14 → **0,00 s** | 0,0° | 540°/s, 64.800°/s² → **360°/s, 2401°/s²** |
| Parede → chão saindo pela borda (3 m) | **0,37 s** | **0,07 s** | 0,0° | 360°/s, 2401°/s² |
| Teto → chão (7 m, meia volta) | 0,57 → **0,41 s** | **0,00 s** | 0,0° | 360°/s, 2400°/s² |
| Trocas de 90° e 180° (gravidade própria) | **0,25 / 0,41 s** | **0,00 s** | | 360°/s, 2400°/s² |
| Campos sobrepostos: o lateral acaba, resta o leve | **0,25 s** | **0,00 s** | 0,0° | 360°/s, 2401°/s² |
| Deitado a 25 cm do chão (sem tempo) | **0,25 s** | 0,33 → **0,15 s** | 49,5° | 360°/s, 2401°/s² |
| Beco de 2,1 m | **0,25 s** | **0,00 s** | 0,0° | idem |
| Sob uma laje a 1,8 m | **0,25 s** | 0,26 → **0,11 s** | 27,0° | idem; 0 giros recusados |
| Girando a vista durante a troca, 1ª e 3ª pessoa | **0,25 s** | **0,00 s** | 0,0° | idem; ângulos exatos |
| 60, 120, 240 FPS e frames de 1/37 a 1/240 s | **0,25 s** | **0,00 s** | 0,0° | 360°/s, 2400 a 2406°/s² |

Em todos: olhos a 17 cm ou mais do sólido mais próximo, nenhum salto dos olhos
além do caminho do corpo, 0 frames com o olhar atrasado.

**Momento e dano.** Sem comando de movimento, o meio do corpo se afasta 0,0 mm
de uma queda balística pura durante o giro. A velocidade de pouso é a da
queda (3,9 m/s de 1,4 m; 12,2 m/s de 6 m, 9,5 de vida; 12,3 m/s do teto a 7 m,
10,1 de vida) e é idêntica, bit a bit, a 60, 120, 240 FPS e com frames
irregulares, junto com o lugar onde o personagem para. Nenhum dano foi
retirado.

**No vilarejo real** (`house_sw`, mesmas cenas, antes → depois): fora de linha
0,41 → 0,25 s; de pé desalinhado 0,05 → 0,00 s (`expira`) e 0,15 → 0,06 s
(`expira-baixo`: toca primeiro o rodapé da parede, a 38 cm); vista 536 → 360°/s
e 63.810 → cerca de 2.450°/s² (o CSV tem 4 casas); ao entrar no campo andando,
no chão até 28,9° → 8,0° fora de linha. O mesmo a 60 e 240 FPS, com frames
irregulares, em 3ª pessoa e girando a mira durante a troca. Espada: 0 frames
atravessando um triângulo; 0 giros recusados.

**Custo** (preset `bench`, esta máquina). De pé, sob a gravidade do mundo,
nada do que é novo roda: `agi_character_bench` contra a R1 em A/B/A/B dá os
**mesmos bits finais** nas quatro cenas (a caminhada é a mesma) e tempos dentro
do ruído A/A (parado 5,33 a 5,52 µs contra 5,37 a 5,40; andando 6,78 a 6,90
contra 6,91 a 7,01; câmera 17,1 a 19,7 contra 17,2 a 17,3). Durante um giro:
`CharacterController::update` 2,55 µs por tick contra 2,00; `CharacterCamera::
update` 1,80 µs por frame contra 0,97.

## 4. Contratos que mudaram (e os testes ajustados)

| Antes | Agora | Onde |
| --- | --- | --- |
| O `up` da vista **é** o do corpo em todo frame | segue o do corpo (até 60° atrás no caminho; igual depois); com `viewTurnMaxRate = 0`, é o do corpo em todo frame | `agi_gravity_frame_tests` |
| O olho em 3ª pessoa anda no máximo queda + balanço | idem, descontado o que o boom encolhe diante de uma parede (regra antiga: entra de uma vez) | `agi_gravity_frame_tests` |
| `lateTick` leva a direção da mira ao `up` do corpo | a direção é a da vista, como foi dada ao tick | `agi_world_integration_tests` |
| `--ui-check` dava à vista o tempo real do frame | dá o mesmo frame que dá à simulação (1/60 s) | `VillageApp::onUpdate` |
| Resumo da sonda dividia o giro da vista pelo tempo simulado | divide pelo tempo do próprio frame (`frame_dt`); a 240 FPS lia 15.000°/s nos frames sem tick | `VillageProbe` |

Nada mais foi afrouxado: borda de campo (1 reversão, como na R1), portões da
espada e dos colisores passam sem alteração.

## 5. Limites e o que só o playtest diz

- **A vista chega depois do corpo.** No quarto de volta o corpo está de pé em
  0,25 s e a vista em 0,42 s, até 44° atrás no meio. É a suavização em si;
  360°/s e 2400°/s² são valores de sensação, provisórios, **decisão sua**.
- **Sem tempo para girar** (deitado a 25 cm do chão): toca a 49,5° e se
  levanta dos pés em 0,15 s. Não há como pousar de pé sem mexer na queda.
- **Os olhos sobem enquanto o corpo se levanta no ar.** O giro é em torno do
  meio do corpo; girar em torno da cabeça deixaria o olho na balística, mas
  mudaria o caminho do meio (o momento). Não foi feito.
- **3ª pessoa:** com a vista ainda a caminho, o boom pode encontrar o chão ou
  uma parede e encolher de uma vez (regra antiga). Medido uma vez no teste de
  frames desiguais.
- **Espada na mão em 1ª pessoa:** é disposta em torno do `up` do corpo (o que
  se desenha é o que colide); durante os 0,2 s em que a vista ainda rola ela se
  move em relação à tela.
- Na borda de um campo o giro continua a seguir uma gravidade que muda:
  atravessando a 4,5 m/s, 90° em 0,13 s é mais do que 540°/s, e o corpo sai da
  parede até 29° atrás. É a taxa, não um defeito.
- Não depende do AGI Motion; sem esquiva, sem nada da v0.7.
