# Evidência — v0.6.7B Directional Gravity

Capturas do executável real, roteiro de playtest, tabelas de performance e
testes. A regra, os limites e as divergências do roadmap estão em
[gravidade direcional](../../../V0_6_7B_DIRECTIONAL_GRAVITY.md); o estado, no
[handoff](../../../handoffs/v0.6.7B.md).

## Capturas (executável real)

Todas de `agi_village` (preset `dev`, Release), 1280 × 720, sem pessoa: o
roteiro de captura usa os comandos do laboratório e as teclas reais (`G`, `J`,
`W`, botão do mouse). A linha dourada no HUD, sob o equipamento, diz de quem é
a gravidade, para onde, com que intensidade e o que o personagem faz.

| Arquivo | Comando (`--ui-page ... --smoke-frames F`) | O que mostra |
| --- | --- | --- |
| [01-laboratorio.png](01-laboratorio.png) | `lab`, 3 | As oito linhas da bancada de gravidade no topo do `F10` |
| [02-salao-chegada.png](02-salao-chegada.png) | `gravlab`, 100 | A chegada: parede norte vermelha com o alvo preso nela, leste ocre, oeste violeta, teto azul, rampa, pilar |
| [03-parede-leste.png](03-parede-leste.png) | `gravlab-0-east`, 300 | `G` na parede leste: de pé nela. O ocre é o chão, o teto azul ficou à esquerda |
| [04-teto.png](04-teto.png) | `gravlab-0-up`, 300 | `G` no teto: de pé nele, o piso cinza acima |
| [05-parede-norte-ataque.png](05-parede-norte-ataque.png) | `gravlab-0-north-walklate-light`, 320 | Na parede norte, meio segundo de `W` e um ataque leve no alvo que está de pé nela |
| [06-parede-terceira-pessoa.png](06-parede-terceira-pessoa.png) | `gravlab-0-east-walklate-third`, 330 | O corpo ao longo do próprio `up`, visto de trás, na parede |
| [07-anel-subindo.png](07-anel-subindo.png) | `gravlab-1-follow-walk`, 215 | `J` e `W` no anel: na face vertical, a meio caminho do teto |
| [08-anel-teto.png](08-anel-teto.png) | `gravlab-1-follow-walk`, 330 | O mesmo passeio, de cabeça para baixo no topo do anel, ainda girando para a face seguinte |
| [09-zona-sem-peso.png](09-zona-sem-peso.png) | `gravlab-2-walk`, 200 | Dentro da zona de 0 g: *sem peso* |
| [10-zona-lateral.png](10-zona-lateral.png) | `gravlab-5-walk`, 250 | Entrou andando na zona lateral: de pé na parede dela, pela gravidade *de um campo* |
| [11-zona-invertida.png](11-zona-invertida.png) | `gravlab-6-walk`, 255 | Sob a laje da zona invertida; o mundo abaixo, de cabeça para baixo |
| [12-parede-colisores.png](12-parede-colisores.png) | `gravlab-0-east`, 300, `--collision-debug` | `F3` na parede: a cápsula deitada em relação ao mundo, os colisores do salão |

O que cada execução registrou (`VILLAGE GRAVITY BENCH`) está em
[capturas.txt](capturas.txt).

## Roteiro de playtest

**Não executado por uma pessoa.** É o que falta para a entrega poder ser
aprovada humanamente.

```powershell
.\build\dev\sandbox\agi_village.exe
```

Controles novos: `G` gravidade para a superfície na mira · `H` gravidade do
mundo · `N` intensidade (1 → 0,3 → 2,5 → 0 g) · `J` a gravidade segue o chão.
O resto é o de sempre (`WASD`, `Espaço`, `Shift`, `Ctrl`/`C`, `V` câmera, botões
do mouse para a espada, `M` magia, `F10` laboratório, `F1` painel, `F3`
colisores). Se algo sair do controle: `H`. Se cair para fora do mundo, o jogo
devolve você à bancada.

| # | Onde | Faça | O que observar |
| --- | --- | --- | --- |
| 1 | `F10` → *Bancada de gravidade: ir até lá* | Olhe em volta. Ande, corra, salte, ataque o alvo no chão (à direita) | Tudo como sempre: é a referência |
| 2 | Salão | Mire uma parede, `G`. Repita com outra parede e com o teto. `H` para voltar | A queda começa na hora; o corpo gira enquanto cai; você pousa de pé. **A câmera gira junto sem tranco? Dá enjoo? O giro é rápido ou lento demais?** |
| 3 | Numa parede | `WASD`, corrida, salto, agachar; vire o mouse em todas as direções; olhe reto para "cima" e para "baixo" | `W` vai para onde você olha, direita é direita, nada inverte, a vista nunca trava nem dá cambalhota |
| 4 | Numa parede e no teto | Ataque leve e forte no alvo que está de pé ali; ataque encostado no pilar e nas quinas; defesa | A espada acerta o alvo e **não entra** em parede, pilar ou teto (`F3` mostra a pose pedida e a mantida) |
| 5 | Salão | Salte e aperte `G` no ar mirando outra face; troque de novo no meio da queda; aperte `G` e ataque ao mesmo tempo | A velocidade que você tinha continua; nenhum toque se perde; nada atravessa nada |
| 6 | Salão | Suba a rampa de 25°; mire a rampa de 45° da parede oeste e `G`; ande até ela e por ela até a parede | Na de 45° você fica inclinado onde está (não escorrega) e a rampa vira chão plano |
| 7 | Parede leste | Ande até o degrau de 24 cm na parede e suba | Sobe como um degrau do chão |
| 8 | Qualquer face | `N` várias vezes; salte em cada intensidade | 0,3 g: salto alto e lento; 2,5 g: curto; 0 g: você flutua, e o salto só sai com algo sob os pés |
| 9 | `F10` → *Gravidade: mudar sozinha a cada 2,5 s* | Corra, salte e ataque sem parar por meio minuto. `H` encerra | Estabilidade: nada de tremor, de ficar preso, de ver através de parede |
| 10 | `F10` → *próxima estação* (anel) | `J`, depois `W` sem soltar: uma volta inteira; corra; pare no topo | Do chão à parede ao teto andando, sem cair. **A transição entre faces é natural?** Sem `J`, você para na segunda face |
| 11 | Próxima estação (sem gravidade) | Ande para dentro; empurre os caixotes; salte do chão | Entra derivando, sobe até o topo da zona e volta |
| 12 | Leve, pesada | Salte; na leve, suba no bloco de 3 m | — |
| 13 | Lateral | Ande para dentro | Você inclina ao cruzar a borda, cai para a parede e fica de pé nela, junto com os caixotes; saindo pela borda da parede, volta ao chão |
| 14 | Invertida | Ande para dentro; lá em cima, `G` mirando o chão; depois `H` | Sobe até a laje; a gravidade própria vence a zona; `H` devolve você a ela |
| 15 | Vilarejo (`F10` → *Praça central*) | `M` → gravidade → campo invertido ou lateral, conjure (`F`) junto de uma casa e entre nele | A magia que já existia agora põe você na parede ou no ar de cabeça para baixo; ao acabar o campo, você volta |
| 16 | Vilarejo | `G` mirando a parede de uma casa; ande nela; `H` | Funciona fora da bancada |
| 17 | Qualquer lugar | `V` (terceira pessoa) e repita 2, 3 e 10 | **A câmera em terceira pessoa acompanha bem o giro?** |

O que só você pode dizer: se as taxas do giro estão boas, se a câmera é
confortável, se o controle sem peso é o que você quer, se as teclas servem, se
o salto deve manter a altura sob outra gravidade.

## Performance

Máquina: Ryzen 7 5800X, RX 7700 XT, Windows 11. Preset `bench`. Outros
processos pesados conferidos antes de medir (carga de CPU de 2% a 8%).

### Contra a `main` anterior (`58ff410`)

`agi_character_bench` construído nas duas árvores (o arquivo só usa a API da
`v0.5`). Um processo por variante, intercalados, a base duas vezes por rodada
(A/A), 7 rodadas, cada processo com `start /b /wait /high /affinity C000`,
3 rodadas internas de 12.000 ticks. Estatística: mediana, entre os processos,
da mediana de cada processo. Microssegundos por chamada.

| Medida | Base | Nova | Base (2) | A/A | A/B |
| --- | ---: | ---: | ---: | ---: | ---: |
| `character.update_stand` | 5,161 | 5,208 | 5,152 | −0,2% | +1,0% |
| `character.update_walk` | 7,277 | 7,318 | 7,279 | 0,0% | +0,5% |
| `character.update_jump` | 5,960 | 5,985 | 5,948 | −0,2% | +0,5% |
| `character.camera_third_person` | 6,533 | 6,618 | 6,541 | +0,1% | +1,2% |

O personagem termina os três roteiros no **mesmo ponto, bit a bit**, nas duas
versões (o programa imprime os bits da posição final).

**Uma medição que não se repetiu, registrada como aconteceu.** A primeira
rodada desta comparação, com outro binário (antes de o programa imprimir a
posição final), deu `camera_third_person` 6,664 → 7,310 µs (+10,1%, A/A −0,8%)
e o resto igual ao da tabela. Para atribuir, a árvore antiga foi construída só
com as quatro fontes novas da câmera: 6,681 µs, igual à base (6,657). O código
da câmera não era a causa; reconstruídos os dois binários, a diferença foi a
da tabela. Interpretação (hipótese, não medida): sensibilidade daquela função
à disposição do código no binário. Fica anotado para quem medir a câmera de
novo.

`agi_rpg_village_tests --bench` (tick ocioso do jogo no vilarejo, 5 processos
por variante, intercalados): base 2.272 ns (2.249 a 2.285), nova 2.277 ns
(2.251 a 2.285).

### Na bancada

`agi_gravity_lab_tests --bench` (preset `dev`, melhor de 5 rodadas de 6.000
ticks, `CharacterController::update`):

| Cenário | µs |
| --- | ---: |
| Parado no chão, gravidade do mundo | 4,08 |
| Andando no chão, gravidade do mundo | 5,19 |
| Andando no chão, gravidade própria para baixo | 5,23 |
| Andando na parede leste (degrau e pilar no caminho) | 6,31 |
| Andando no teto | 5,23 |
| Gravidade mudando a cada 2,5 s (quedas e giros) | 6,01 |

No executável (`--smoke-frames 1200`, média de 1.198 ticks, uma execução
cada): na bancada de gravidade física 37,8 µs, personagem 3,8 µs, Arcana e
combate 14,3 µs; na bancada da lâmina 38,0 / 4,0 / 11,6 µs. A diferença em
Arcana são os cinco campos das zonas.

Nenhuma alocação nova por tick: `CharacterController` não aloca, e a linha de
contexto do HUD só é formatada enquanto a gravidade não é a do mundo.

### Frame times

`agi_village --perf-csv PREFIXO --perf-scenario gravity|walk` (o instrumento
do PERF-01, preset `dev`, 1280 × 720, monitor de 120 Hz). `gravity` é novo:
o salão da bancada com a gravidade mudando sozinha a cada 2,5 s, correndo,
olhando em volta e atacando o tempo todo. `walk` é a caminhada pelo
vilarejo que já existia, aqui como referência. Uma execução de cada; o
primeiro segundo fica de fora. Microssegundos.

| Execução | Medida | P50 | P95 | P99 | Pior |
| --- | --- | ---: | ---: | ---: | ---: |
| `gravity`, sem vsync, 8 s (23.900 frames) | frame inteiro | 273,6 | 440,7 | 511,2 | 1.044,0 |
| | atualização (ticks, câmera, HUD) | 71,0 | 94,0 | 125,3 | 423,9 |
| | personagem, por tick | 7,4 | 11,2 | 14,0 | 122,9 |
| | Arcana e combate, por tick | 16,5 | 24,9 | 33,5 | 56,2 |
| `walk`, sem vsync, 8 s (17.208 frames) | frame inteiro | 403,3 | 474,0 | 537,2 | 959,7 |
| | atualização | 22,2 | 41,3 | 52,8 | 233,2 |
| | personagem, por tick | 4,0 | 7,8 | 10,9 | 15,5 |
| | Arcana e combate, por tick | 9,4 | 14,0 | 22,9 | 56,1 |
| `gravity`, vsync, 20 s (2.281 frames) | frame inteiro | 8.333,2 | 8.610,2 | 8.760,4 | 11.090,8 |
| `walk`, vsync, 20 s (2.281 frames) | frame inteiro | 8.332,2 | 8.622,1 | 8.761,4 | 9.287,1 |

O que os números dizem: com a gravidade trocando, o corpo girando e a espada
em uso, nenhum frame passou de 1,05 ms sem vsync, e com vsync o P99 é o da
caminhada de referência (8,76 ms num quadro de 8,33). O que eles não dizem:
um frame de 11,09 ms em 20 s (um vblank perdido) não foi atribuído; a
caminhada teve 9,29 ms no pior. É uma execução de cada, sem repetição: serve
para dizer que não há instabilidade visível no instrumento, não para comparar
médias. Um tick do personagem de 122,9 µs apareceu uma vez (P99 de 14,0 µs);
também não atribuído.

A atualização por frame custa 71 µs na bancada contra 22 µs na caminhada.
Hipótese (não medida): o desenho dos cinco campos das zonas, feito a cada
frame; está na entrada P30 do backlog. Duas execuções sem vsync de 20 s
encheram o buffer do instrumento (32.768 frames) e saíram com erro: foram
descartadas e repetidas com 8 s.

## Testes

Matriz de fechamento (2026-11-30), `tools/agi.ps1 -Preset P -Test '*'`:

| Preset | Build | CTest |
| --- | --- | --- |
| `dev` (Release) | 63,6 s, sem avisos | 48 de 48 em 40,9 s |
| `dev-debug` | 41,9 s | 48 de 48 em 88,8 s |
| `dev-profiling` | 61,9 s | 48 de 48 em 38,4 s |
| `dev-distribution` | 92,1 s | 48 de 48 em 39,9 s |
| `asan` | 57,8 s | 47 de 47 em 148,2 s (sem o alvo de benchmarks, como sempre) |

Nenhum teste pulado (conferido nos cinco logs). Eram 46 testes por preset na
`v0.6.7A`; os dois novos são `agi_gravity_frame_tests` e
`agi_gravity_lab_tests`. Depois da matriz entrou uma última mudança, só no
executável `agi_village` (o cenário `--perf-scenario gravity`, em
`sandbox/src/village/main.cpp` e `VillagePerf.cpp`): ele foi reconstruído
nos cinco presets e o único teste que depende dele, `agi_village_ui_check`,
foi repetido e passou em todos. Logs completos em `build/<preset>/logs/`
(não versionados).

`agi_gravity_frame_tests --report` e `agi_gravity_lab_tests --report`:
[medicoes.txt](medicoes.txt). O gate da `v0.6.7A`
(`agi_blade_clearance_tests --gate`) foi repetido em todo preset e passa como
passava; nenhuma fonte de `engine/src/combat` nem de `engine/src/physics`
mudou nesta unidade. Além dele, a espada desenhada foi medida em todo frame
sob gravidade mutável e em combate na parede e no teto: 0,0 cm.
