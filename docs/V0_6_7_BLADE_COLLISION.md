# Gate da v0.6.7 — a lâmina e o que é sólido

Requisito do responsável (2026-11-29, no fechamento da `v0.6.6`), contrato
atual da espada, casos de regressão, proposta para a *Motion Advanced*,
tolerâncias, limites e as consultas físicas que precisam existir antes.
**Nada aqui está implementado no motor**: a `v0.6.7` não foi iniciada. O que
existe é a medição (`agi_blade_clearance_tests`) e este documento.

## O requisito

> A espada não pode atravessar visualmente obstáculos sólidos, mesmo quando o
> dano já é bloqueado. A ausência de dano através da parede não é suficiente:
> a representação visual também precisa respeitar a colisão.

É **gate obrigatório da `v0.6.7`**: a milestone não fecha sem ele (seção
*O gate*). Não se promete ausência universal de penetração numérica; promete-se
uma tolerância medida dentro de limites declarados.

## O contrato atual (`v0.6.6`), medido

| O quê | Como é hoje | Onde |
| --- | --- | --- |
| Geometria | Uma cápsula só, do punho (0,45 m do ombro) à ponta (1,80 m), raio 11 cm. Serve para acertar; é bem mais grossa que a lâmina desenhada (7,2 × 1,6 cm) | `SwordConfig::gripDistance`, `reach`, `bladeRadius`; `SwordFighter::bladeAt` |
| Trajetória | Função só do tempo: o arco de `AttackConfig` é percorrido inteiro, sempre. Nada a interrompe | `SwordFighter::pose`, `arcAngles`, `sweep` |
| Obstáculos | Não param a lâmina. Um alvo só deixa de ser atingido se dois **raios** (ombro → ponto, base da lâmina → ponto) encontram geometria estática ou um corpo com `kBarrierCollisionCategory` | `SwordFighter::blockedFrom`, `strike` |
| Desenho | A mesma pose, sem saber de colisão, ancorada na câmera interpolada; a pose em si muda uma vez por tick | `ArcanaVisuals::drawSword` |
| Personagem andando | O ombro se move com ele; a lâmina vai junto para dentro do que estiver à frente, também em repouso | `ArcanaGame::swordFrame` |

Medição (`agi_blade_clearance_tests --report`, Release, 120 Hz salvo indicação).
"Atravessa" é quanto da lâmina desenhada está além da primeira superfície
sólida ao longo dela, ou quanto o lado dela entra quando só raspa; uma pose por
tick. Em campo aberto a medida dá 0 e o golpe acerta.

| Caso | Em repouso | Pior pose do golpe | Poses acima de 1,5 cm | Atingiu o que está atrás |
| --- | ---: | ---: | ---: | ---: |
| Parede de 6 cm a 1 m, ataque leve | 13,5 cm | 79,9 cm | 71 de 80 | 0 |
| Idem, ataque forte | 13,5 cm | 79,7 cm | 108 de 132 | 0 |
| Porta trancada a 1 m, leve | 17,0 cm | 82,9 cm | 61 de 80 | 0 |
| Idem, forte | 17,0 cm | 82,7 cm | 110 de 132 | 0 |
| Canto (parede à frente e à direita), leve | 13,5 cm | 88,0 cm | 74 de 80 | 0 |
| Idem, forte | 13,5 cm | 79,7 cm | 108 de 132 | 0 |
| Rápido: ataque leve a 30 Hz | 13,5 cm | 79,2 cm | 18 de 20 | 0 |
| Rápido: corte em 0,04 s (54 rad/s) | 13,5 cm | 79,6 cm | 55 de 63 | 0 |
| Colado: começa a 55 cm da parede, leve | 65,7 cm | 125,0 cm | 80 de 80 | 0 |
| Idem, forte | 65,7 cm | 124,8 cm | 122 de 132 | 0 |
| Colado: começa a 30 cm, leve | 94,8 cm | 135,0 cm | 80 de 80 | 0 |
| Andando a 1,6 m/s contra a parede, forte | 3,2 cm | 133,7 cm | 114 de 132 | 0 |
| Correndo a 6 m/s contra a parede, leve | 0,0 cm | 135,0 cm | 77 de 80 | 0 |

Em resumo: o dano através de obstáculos está resolvido desde a 6.6E (0 em
todos os casos); o desenho não. A lâmina tem 1,35 m: "135 cm" é ela inteira do
outro lado.

## A proposta

Uma peça nova entre "a pose que o golpe quer" e "a pose que vale": o
**resolvedor da lâmina**. Ele não sabe de onde vem a pose desejada (hoje, do
arco por tempo; depois, de uma animação) nem o que será feito com o contato
(hoje, parar; depois, impulso e reação).

| Ponto do requisito | Proposta |
| --- | --- |
| Volume, comprimento e espessura | Separar três volumes que hoje são uma cápsula: o **de acerto** (generoso, raio 11 cm, o que existe), o **sólido** (o que não pode entrar em nada: o segmento punho → ponta de 1,35 m com raio igual à meia largura desenhada, 3,6 cm; contém a lâmina de 7,2 × 1,6 cm) e a **guarda** (uma esfera no punho). Uma fonte só para o desenho e para a colisão (`SwordConfig`) |
| Varredura linear e angular | A cada tick, o movimento da última pose **resolvida** (no mundo, com o deslocamento do personagem) até a pose desejada é varrido como um segmento em movimento geral: avanço conservativo num parâmetro `t`, com a distância segmento × corpo como folga e, como limite de velocidade, o deslocamento do ombro mais alcance × giro (mais o que o obstáculo pode andar, se ele se move) |
| Primeiro obstáculo | O menor `t` entre os candidatos de uma única consulta em volta do ombro; fica registrado corpo, ponto, normal e fração do arco |
| Interrupção em pose de contato válida | O corte termina na pose de `t*` recuada pela margem. A fase ativa dá lugar a uma parada curta e a recuperação parte **dali**, não do fim do arco. A espada relata `bladeStopped` e o contato |
| Dano através de obstáculos | Só é atingido o que o volume sólido de fato percorreu (`t ≤ t*`). Os dois raios de hoje ficam como linha de visada do volume de acerto, que é mais grosso que o sólido |
| Movimento simultâneo do personagem | O deslocamento do ombro é parte do movimento varrido. Fora do corte (repouso, guarda, preparação, volta) a pose também é resolvida: a lâmina **cede** (recolhe ao longo do próprio eixo, depois ergue a ponta); o personagem nunca é empurrado pela espada |
| Interpolação visual entre passos | A espada guarda a pose resolvida anterior e a atual; o desenho interpola entre **duas poses válidas** e reancora no ombro interpolado. O erro no meio do caminho é a flecha do arco de um tick (tabela de tolerâncias) |
| Animação esquelética, IK, combate cinético | A entrada do resolvedor é "pose desejada da lâmina no mundo, por tick"; a saída é "pose resolvida e contato". Uma animação fornece a entrada; a saída vira alvo de IK da mão; o contato (ponto, normal, velocidade relativa, massa efetiva) é o que um combate cinético precisa. Nada disso é implementado na `v0.6.7` além da interface |
| Cápsula, convexo ou aproximação | **Cápsula** para o volume sólido: a distância segmento × caixa, casco, cápsula e esfera já existe e é a consulta mais barata. É conservadora no plano da lâmina (para 2,8 cm antes do que uma caixa fina pararia quando chega de chapa). Um casco fino só se o playtest mostrar que essa folga incomoda |

**Viabilidade, medida.** O teste traz um resolvedor de referência (amostra o
caminho a cada 1 cm da ponta, com `overlapCapsule` e `sphereCast`; não é a
implementação) que percorre os mesmos treze casos: pior pose **0,0 cm** em
todos, o corte para em todos, e fora do corte a lâmina é recolhida a no mínimo
59% do braço a 1 m da parede, 32% a 55 cm e **17% a 30 cm**. Custo: de 13 a
120 consultas por tick por lutador (a amostragem é cara; o avanço conservativo
deve ficar em uma dúzia de avaliações de distância).

## Tolerâncias e limites propostos

| Tolerância | Valor | De onde vem |
| --- | --- | --- |
| Lâmina dentro ou além de algo sólido, em qualquer pose desenhada | **≤ 1,5 cm** | folga do solver (3 mm) + margem e passo do resolvedor (≤ 1 cm) + arredondamento |
| Erro da interpolação visual entre duas poses válidas, a 120 Hz | ≤ 6 mm (dentro dos 1,5 cm) | flecha do arco de um tick: `alcance × (1 − cos(Δθ / 2))`; ataque forte 2,8 mm, leve 5,2 mm |
| Parada antes do toque, chegando de chapa | ≤ 2,8 cm | a cápsula contém a lâmina |

| Limite suportado | Valor | Fora dele |
| --- | --- | --- |
| Taxa de tick | 60 a 240 Hz com interpolação | A 30 Hz a flecha do ataque leve é de 8 cm: desenha-se a pose resolvida do tick, sem interpolar |
| Velocidade angular da lâmina | até 60 rad/s (caso de 54 rad/s na regressão) | acima disso, não garantido |
| Velocidade relativa entre lâmina e obstáculo móvel | até 10 m/s (valor proposto, a confirmar na implementação) | porta ou plataforma mais rápida, e teleportes: não garantido |
| O que é sólido para a lâmina | geometria estática e corpos com `kBarrierCollisionCategory` | um caixote solto é **atingido**, não é obstáculo: a lâmina passa por ele depois de golpear. Tratar corpos pesados como sólidos é decisão de jogo, em aberto |
| Espaço livre mínimo | ~45 cm entre o ombro e o obstáculo em alguma direção | com menos que isso nenhuma pose estendida cabe: a espada fica recolhida (17% do braço a 30 cm, na referência). Uma pose "erguida" de verdade pede braço e IK |
| Começar dentro de geometria (personagem nascido numa parede) | — | sem garantia: a lâmina é recolhida |
| Espessura do obstáculo | qualquer uma: o avanço conservativo não depende dela. Regressão com 6 cm; acrescentar 1 cm na implementação | — |

## Consultas físicas a aprimorar antes da v0.6.7

Identificadas agora, como pedido. As três primeiras são necessárias; as outras
são para custo.

| # | Falta | Hoje | Por quê |
| --- | --- | --- | --- |
| Q1 | **Varredura de cápsula em movimento geral** (translação e rotação, com o movimento do obstáculo): fração, ponto, normal e corpo | `capsuleCast` e `sphereCast` só transladam, com orientação fixa; o avanço conservativo existe só dentro de `PhysicsWorld::sweepFastBodies`, para corpos | É o golpe: um arco, não uma reta. As peças existem (`convex::separation`, `SpatialQuery::closestSegmentBody`); falta a consulta pública |
| Q2 | **Distância com sinal** (ou penetração com direção) de um segmento ou cápsula contra um corpo | `ClosestPoints::distance` vale 0 para caixa e casco que se cruzam, e a normal é um palpite | Golpe que começa encostado ou dentro, e a margem do contato: é preciso saber para onde sair |
| Q3 | Um filtro que diga "estático, **ou** cinemático/dinâmico destas categorias", e mais de um corpo ignorado | Duas consultas por teste (estáticos; barreiras) e um único `QueryFilter::ignoreBody` | Metade das consultas da referência é essa duplicação; o portador tem vários corpos (os *proxies* do personagem, o que ele segura) |
| Q4 | Distância de um segmento a **todos** os candidatos de uma consulta, numa passada | Uma descida na árvore e uma chamada por corpo | Custo com vários lutadores |
| Q5 | Conferir que a distância segmento × casco e segmento × composto é um **limite inferior** garantido | Casco: exata pelas feições; composto: a do filho mais próximo | O avanço conservativo só é seguro com limite inferior |

Orçamento a medir na implementação: ≤ 5 µs por lutador por tick com a espada
em movimento, nada quando ela está parada longe de tudo.

## O gate

A `v0.6.7` só fecha com todos:

1. **`agi_blade_clearance_tests --gate` passa** e vira o modo padrão do CTest:
   a lâmina que o motor desenha fica em ≤ 1,5 cm nos treze casos e em repouso.
   Hoje falha em 25 verificações (é o esperado: exit 1).
2. **O corte para**: a espada relata a parada e o contato, a pose ao fim da
   fase ativa é a de contato e nenhuma pose posterior vai além dela.
3. **Nada atrás é atingido**, como hoje: os casos de lâmina de
   `agi_sword_combat_tests` e `agi_collision_integrity_tests` passam sem
   alteração.
4. **O que se desenha é o que colide**: uma fonte só para a pose (a espada),
   verificada nas poses interpoladas (várias frações por tick), não só nas do
   tick.
5. **Casos a acrescentar** na implementação: parede de 1 cm, porta abrindo
   contra a lâmina, referencial com outro "para cima" (parede e teto, o tema
   da `v0.6.7`), espada de um NPC, e o custo por lutador.
6. O julgamento de **sensação** (a parada, o recuo) é de quem joga: não é
   automatizável e não substitui os itens acima.

## Fora do escopo desta preparação

Animação esquelética, IK, efeitos visuais e sonoros do contato, combate
cinético (impulso da lâmina no obstáculo), outros tipos de arma. A interface do
resolvedor é desenhada para recebê-los; nenhum é implementado agora.

## Reprodução

```powershell
.\tools\agi.ps1 -Target agi_blade_clearance_tests -Test '^agi_blade_clearance_tests$'
```

```powershell
.\build\dev\tests\agi_blade_clearance_tests.exe --report
```

```powershell
.\build\dev\tests\agi_blade_clearance_tests.exe --gate
```

O último falha até a `v0.6.7` cumprir o gate.
