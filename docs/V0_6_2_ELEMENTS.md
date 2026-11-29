# v0.6.2 — AGI Elements

Especificação do que está implementado. Última atualização: 2026-11-29.
Continuidade e validação: [handoff v0.6.2](handoffs/v0.6.2.md). Números e
capturas: [evidência](releases/evidence/v0.6.2/README.md). Contratos no código:
`engine/include/agi/elements/Elements.hpp` e `engine/include/agi/arcana/Arcana.hpp`.

Todos os valores numéricos deste documento são **padrões experimentais**,
pendentes de playtest humano. Os modelos físicos são simplificados de propósito;
cada simplificação está dita com o seu número.

## A ideia

Fogo, gelo, eletricidade, água e vento não são tipos de dano. São coisas que
acontecem à **matéria**, e a matéria tem propriedades. Não existe no código uma
tabela "fogo + gelo = água" nem "água + raio = dano dobrado". O que existe:

- cada corpo é feito de uma **substância** com propriedades intrínsecas;
- cada corpo fora do equilíbrio tem um **estado** pequeno e mutável;
- o chão guarda **água localizada**, que congela e derrete;
- quatro tipos de **fonte** agem sobre essas propriedades: algo quente ou frio,
  um pulso de carga, uma massa de água, ar em movimento.

O resto decorre. Madeira molhada não pega fogo porque o calor que recebe ferve a
água antes; a água do degelo é por onde o próximo raio passa; uma poça congelada
é um corpo de gelo em que a física e o personagem já sabem escorregar; uma brisa
arranca uma chama recém-nascida e alimenta um fogo estabelecido.

## Camadas e dependências

| Camada | Onde | Conhece |
| :--- | :--- | :--- |
| Substância de um corpo | `agi::Substance` em `PhysicsMaterial` (`engine/include/agi/physics/PhysicsMaterial.hpp`) | nada |
| Matéria: estado, fontes, resultados | `agi::elements::ElementWorld` (`engine/src/elements/Elements.cpp`) | física |
| Manifestações elementais e antimagia | `agi::arcana::ArcanaWorld` (`engine/src/arcana/Arcana.cpp`) | física, personagem, Elements |
| Dano, resistência, efeitos | `agi::rpg::RpgWorld` | ninguém |
| Jogo: habilidades, custos, conversão em dano, área de Elementos | `sandbox/src/arcana/ArcanaGame.cpp` | todos |
| Feedback visual | `sandbox/src/arcana/ArcanaVisuals.cpp` | cena |

`ElementWorld` não conhece Arcana, RPG, personagem nem janela. Não tem vida nem
dano: reporta física. Nenhum sistema novo de entidades, solver ou framework foi
criado.

Ordem por tick fixo, dentro de `ArcanaGame::tick`: comandos → `SwordFighter::update`
→ `ArcanaWorld::update` → **`ElementWorld::update`** → resolução dos resultados
(`RpgWorld::applyDamage`) → `RpgWorld::update`. Depois, como antes,
`CharacterController::update` e `PhysicsWorld::stepFixed` (o vento é uma força
desse passo).

## Propriedades intrínsecas (`SubstanceProps`)

A substância vem do material do objeto no `.scene` (`wood`, `stone`, `metal`,
`rubber`, `ice`, `flesh`), **nunca do modelo**: os alvos da área de Elementos
são pilares com aparência de pedra feitos de carne. Um corpo sem preset é
`Generic` (mineral inerte).

| Substância | Calor específico J/(kg·K) | Camada térmica | Contato W/(m²·K) | Condutividade elétrica (0..1) | Queima | Ignição | Absorve água kg/m² | Outros |
| :--- | ---: | ---: | ---: | ---: | :--- | ---: | ---: | :--- |
| Madeira | 1700 | 3 mm | 25 | 0 | sim | 300 °C | 1,5 | chama a 800 °C; queima 120 s por metro |
| Pedra | 800 | 6 mm | 80 | 0 | não | — | 0,3 | |
| Metal | 450 | 50 mm | 600 | 1 | não | — | 0,15 | |
| Borracha | 2000 | 3 mm | 20 | 0 | sim (0,6) | 350 °C | 0,1 | |
| Gelo | 2100 | 20 mm | 150 | 0,02 | não | — | 0,1 | derrete a 0 °C |
| Carne | 3500 | 2 mm | 40 | 0,45 | não | — | 0,5 | mantém 36 °C (0,25/s) |
| Mineral | 800 | 6 mm | 60 | 0 | não | — | 0,3 | |

**Capacidade térmica efetiva:** `calor específico × densidade × min(volume, área
× camada térmica)`, com teto de 600 kg de camada. É o que faz a mesma chama
acender um caixote em 2 s, deixar uma pedra a 180 °C e mal aquecer um bloco de
ferro. A tabela é configurável (`ElementConfig::substances`).

## Estado mutável (`ElementObject`)

Temperatura (°C), água e gelo sobre o corpo (kg), condutividade dessa água,
combustível (1 → 0), força da chama (0 → 1), fração de massa que resta (gelo),
e quem responde por ele: a última fonte que o aqueceu, a que o esfriou e quem o
acendeu (`Attribution{owner, origin}`).

**Um corpo participa sem registro.** A primeira fonte que o alcança cria o seu
estado, lido do material; quando ele volta ao repouso o estado é descartado.
Ficam lembrados só os que não se recuperam do corpo sozinho (queimado, derretido)
e os vinculados de propósito (`bind`: corpos de combatentes, que reportam
exposição). O jogador é um *ator*: uma cápsula posicionada a cada tick.

Modificadores temporários não vivem aqui: lentidão por frio e por choque são
efeitos do RPG Core.

## Modelos e simplificações

| Fenômeno | Modelo | Simplificação declarada |
| :--- | :--- | :--- |
| Temperatura | Um valor por corpo (camada externa), acoplado por condutâncias (W/K) a cada fonte, ao ambiente e aos vizinhos; integrado exatamente por tick (tende à média ponderada; nenhuma taxa estoura) | Sem gradiente interno. Corpos com raio envolvente acima de **3 m** são chão: não têm temperatura própria (`maxLumpedExtent`) |
| Ambiente | 15 °C; troca de 60 W/(m²·K), multiplicada por `1 + 0,5 × vento` | Várias vezes o valor real, para as coisas voltarem ao equilíbrio em um ou dois minutos |
| Fusão e congelamento | A 0 °C, limitados pelo calor disponível | Calor latente **120 kJ/kg** (cerca de um terço do real) para congelar e derreter em segundos |
| Ebulição num corpo | Acima de 100 °C a água sobre ele ferve a `4·10⁻⁴ kg/(m²·s·K)` e leva o calor (2,26 MJ/kg, real) | O corpo pode estar muito acima de 100 °C ainda molhado |
| Ebulição no chão | A água no chão nunca passa de 100 °C; ferve no máximo a 0,04 kg/(m²·s) | O calor excedente vai embora com o vapor |
| Secagem | 0,004 kg/(m²·s) em ar parado, mais rápido quente e ao vento | Taxa de jogo: não resfria o corpo |
| Combustão | Acende ao atingir a ignição; mantém-se pelo próprio calor; consome combustível por tempo (`burnSecondsPerMeter × tamanho`); apaga abaixo de 70% do caminho até a ignição, sem chama, ou sem combustível | Sem oxigênio modelado, sem perda de massa, sem fumaça. No máximo **48** corpos acesos; alcance das chamas 0,6 m |
| Gelo que é corpo | A massa derretida vira água no chão sob ele; o colisor e a massa encolhem em degraus de 5%; abaixo de 30% do tamanho some | O corpo sumido é estacionado (sem colisão) até o reinício. Em repouso, um bloco de gelo **não derrete sozinho** |
| Água no chão | Disco com kg de água, kg de gelo, temperatura e condutividade; espalha até 2 kg/m² e 3 m de raio | Não é fluido: não escorre nem flui; o excedente é contado como perdido. Up é +Y |
| Gelo no chão | Com 0,5 kg/m² de gelo, a poça ganha um **corpo estático de gelo** de 1,6 cm (`PhysicsMaterial::ice`) | Quadrado inscrito no disco. Derrete devagar no ambiente (8 W/(m²·K)) |
| Eletricidade | Pulso que parte do que foi atingido; passa a quem toca (6 cm) e pela água; a cada salto fica 70% × a pior condutividade do par; o ramo mais forte é seguido primeiro | Instantâneo. No máximo **6 saltos** e **24 coisas** por pulso; ramo abaixo de 4 unidades morre |
| Vento | `F = ½ ρ Cd A v²` sobre a área que o corpo mostra ao ar, relativa à velocidade do corpo | Sem sombra de vento, sem turbulência. Aceleração limitada a 60 m/s² (18 no personagem) |
| Vento e fogo | Alimenta até ×1,8 (queima e calor); esfria; arranca a chama a `0,05 × vento × (1 − força)` por segundo | Chama jovem apaga com brisa; fogo estabelecido resiste a uma rajada e só cede a vendaval sustentado |

Água não é toda igual: cada poça tem a condutividade da sua água (0 a 1). Na
cena, a mineral tem 0,80 e a quase pura 0,04; a conjurada tem 0,50 e a do
degelo 0,25. Congelada, conduz 2% disso.

## Manifestações elementais (`ArcanaWorld`)

Uma manifestação elemental é magia enquanto vive e nada mais: mantém uma fonte
no `ElementWorld` ou entrega uma coisa ao terminar. Encerrá-la remove a fonte e
**só isso**.

| Manifestação | O que faz | Anular | Refletir | Absorver |
| :--- | :--- | :---: | :---: | :---: |
| Projétil de fogo | Ao atingir, dá meio segundo do seu calor ao que atingiu e deixa uma zona | sim | sim | sim |
| Projétil de gelo | Idem, com frio (−150 °C) | sim | sim | sim |
| Raio | Ao atingir, solta um pulso de 100 unidades | sim | sim | sim |
| Orbe de água | Ao atingir, derrama 8 kg num raio de 1,3 m e empurra | sim (a água cai onde estava) | sim | **não** (é matéria) |
| Zona térmica | Fonte de calor ou frio de 1,4 m por 4 s | sim, tocando o núcleo | **não** (é um lugar) | sim, tocando o núcleo |
| Rajada | Coluna de ar de 12 m × 1,5 m a 70 m/s por 0,7 s | sim, lâmina dentro da coluna | **não** | sim |

O que **nenhuma** espada toca, porque já não é manifestação: fogo que queima por
conta própria, calor já transferido, água e gelo no chão, corpos já em
movimento, dano já aplicado. Autoria (`source`) e responsável atual (`owner`)
seguem do projétil para a zona, para a fonte de calor, para o fogo que ela acende
e para o dano: um projétil refletido que incendeia algo responde ao refletor e
ainda nomeia quem o conjurou. Uma lâmina de aço em guarda não detém calor, frio,
corrente nem água.

A intensidade (o `ArcanePower` de quem conjura, aplicado **uma vez**, na
conjuração) escala a distância da temperatura ao ambiente, a carga, a massa de
água e a força da rajada.

## Integração com o RPG Core

`ElementWorld` entrega duas listas por atualização, que nunca descartam:

- `exposures()`: por objeto que reporta, quanto tempo e quão longe a sua
  temperatura passou de 55 °C (calor) ou ficou abaixo de 20 °C (frio), em K·s,
  no máximo uma entrada por tipo a cada 0,25 s, com um número de pulso que
  nunca se repete;
- `electricHits()`: cada coisa alcançada por cada pulso, uma vez.

`ArcanaGame::resolveElements` transforma cada entrada num `DamageRequest`
(`CombatRules`):

| Física | Dano | Padrão | Referência medida |
| :--- | :--- | ---: | :--- |
| K·s acima de 55 °C | Fogo | 0,04 por K·s | 4 s dentro de uma zona: 25,7 de vida |
| K·s abaixo de 20 °C | Frio | 0,5 por K·s | 4 s dentro de uma zona: 24,0 de vida |
| Unidade de carga recebida | Elétrico | 0,25 por unidade | raio direto: 25; por água mineral: 7,9 |

Resistência, vulnerabilidade, imunidade e morte são decididas por
`RpgWorld::applyDamage`, como todo dano. **Condutividade física, resistência de
RPG e imunidade são coisas diferentes:** o alvo imune a dano elétrico continua
conduzindo para quem está na mesma água; o resistente a fogo é aquecido igual e
perde 40% do que o comum perde. Frio aplica lentidão (até −50% de velocidade)
enquanto durar; um pulso, −40% por 1 s. São consequências, não magia: a espada
de anulação não as remove.

**Deduplicação.** Cada pulso tem um número; a chave do dano é esse número, então
um pulso é um dano por combatente por quantos caminhos chegar. Os corpos de um
combatente são um só objeto de matéria. A memória de golpes do RPG Core deixou
de ter limite de fontes (ver o handoff).

## Área de Elementos e controles

`agi_village`, tecla **`5`** (platô leste, ao norte do Círculo Rúnico).

| Tecla | Ação |
| :--- | :--- |
| `I` | próximo elemento: Fogo → Gelo → Raio → Água → Vento (de qualquer outra habilidade, vai direto ao Fogo) |
| `Tab` | próxima habilidade (agora nove; passa também pelos elementos) |
| `F` | conjura (o projétil vai para onde a mira aponta) |
| `H` | encerra as suas manifestações do elemento; o que já fizeram à matéria continua |
| `K` | bancada: o que os emissores disparam (cortes, fogo, gelo, raios, água) |
| `X`, botão direito | trocar de espada, defender (as três espadas agem nos projéteis) |
| `0` | reinicia: fogos apagados, queimado e derretido inteiros de novo, água da cena no lugar |
| `F8` | restaura vida, mana e stamina |
| `5` | teleporta para a área de Elementos |

Controles anteriores não mudaram. Custos de mana: fogo 14, gelo 14, raio 16,
água 8, vento 10.

**Inspeção:** o painel (`F1`) tem duas linhas novas. *Matéria na mira* diz a
substância, a massa, a temperatura, se está molhado, quanto conduz, se queima e
a que temperatura, o combustível restante, ou a poça ou gelo sob a mira.
*Elementos* resume estados ativos, fogos, poças, fontes, custo da atualização e
a temperatura do próprio jogador.

**Leitura visual:** chamas sobre o que queima; contorno do vermelho-escuro ao
branco sobre o que está quente e ciano sobre o que está frio; gotas azuis no que
está molhado; cinza-escuro no carbonizado; poças como discos azuis e gelo como
discos claros; projéteis por cor; zonas como esfera com chamas ou cristais;
rajada como riscos na coluna; arcos onde a carga saltou.

### A área

| Fileira | O que há | Para quê |
| :--- | :--- | :--- |
| z = 22 | caixote de madeira, bloco de pedra, bloco de ferro; três caixotes lado a lado e um afastado; alvo resistente a fogo; boneco de madeira | o mesmo calor em materiais diferentes; propagação |
| z = 27 | dois blocos de gelo, um bloco de ferro e um alvo comum a menos de 2 m | derreter e depois eletrificar |
| z = 32 | poça mineral com dois alvos (um imune a eletricidade), poça quase pura com um alvo fraco a frio e um bloco de ferro | condução, congelar |
| entre 22 e 32 | pista de gelo (x = 53) com dois caixotes | escorregar |
| z = 37 | caixote pequeno, caixote, barril e ferro lado a lado; lenha fixa adiante | vento e massa; vento e fogo |

## Experimentos (como validados)

Cada um é uma sequência de conjurações comuns em `agi_elements_village_tests`,
e tem um roteiro pelo input real: `agi_village --arcana-demo elements-a`
(`-b`, `-c`, `-d`, `-e`, `elements-reflect`, `elements-nullify`)
`--smoke-frames 60000`.

| Experimento | Sequência | Medido |
| :--- | :--- | :--- |
| A | Raio na pedra seca; três fogos no bloco de gelo; o mesmo raio | Seco: ninguém atingido. Gelo a 68%, 44%, 26%; poça de 23,6 kg, raio 1,95 m. Depois: alvo perde 4,38 (esperado `100 × 0,7 × 0,25 × 0,25`), o ferro é alcançado |
| B | Água na pedra; gelo; andar; fogo | Poça de 8 kg; gelo em 1,48 s; parada do personagem 0,26 m na pedra seca e molhada, 0,69 m no gelo; caixote 0,16 m na pedra e 1,95 m na pista; depois do fogo, 6,7 kg de água e aderência total |
| C | Um fogo em cada material | Madeira a 477 °C, acesa em 1,98 s e queimando 61 s sem magia; pedra a 183 °C; ferro a 27 °C |
| D | Uma rajada em quatro massas; rajada em fogo jovem e em fogo estabelecido | 17 kg anda 2,11 m; 77 kg, 1,58 m; 318 kg e 212 kg de ferro não saem. Chama jovem apaga com o combustível intacto; fogo estabelecido segue |
| E | Um pulso na poça; alvo imune atingido direto; dez conjuradores no mesmo tick; doze conjurações em seis segundos | 7,88 por pulso, uma vez por alvo; o imune perde 0 e repassa 2,48; dez pulsos somam 78,75 exatos; nada recusado, nada duplicado |

## Performance (medições de uso, não orçamento)

Ryzen 7 5800X, Release, duas execuções de cada bench, sem nada mais rodando; servem para notar regressão.

| Medição | Valor |
| :--- | :--- |
| `ElementWorld::update`, laboratório em repouso (24 corpos, 1 poça, 1 ator, nada ativo) | 0,92 e 0,95 µs |
| `ElementWorld::update`, laboratório movimentado (fogo, frio, água; média de 25 estados ativos; 12.000 ticks) | média 5,3 e 5,8 µs; pior tick 16 e 58 µs |
| Vilarejo em repouso na área de Elementos (15 registros, 3 poças): tick inteiro (jogo + personagem + física) | 38,8 e 42,7 µs, dos quais `ElementWorld::update` 0,50 e 0,59 µs |
| Vilarejo com a pilha em chamas, pulsos e rajadas (pico de 4 ativos, 3 acesos) | 67,2 e 67,4 µs, dos quais `ElementWorld::update` 2,4 µs |
| Tick ocioso só do jogo (`agi_rpg_village_tests --bench`, 14 combatentes) | 9,0 e 9,4 µs (v0.6.1: 5,7 µs com 8 combatentes e sem matéria) |
| Alocações em regime | 0 em 4.800 ticks movimentados (`agi_elements_tests`) e em 2.400 ticks ociosos no vilarejo |
| Consultas espaciais | pico de 11 por tick no cenário movimentado; 6 no experimento E |
| Memória | 93 KB reservados em repouso; 228 KB com os 512 estados em uso |

O custo é proporcional ao que está fora do equilíbrio: um corpo em repouso não
tem registro; uma poça que ninguém toca é olhada cinco vezes por segundo; os
corpos do mundo só são alcançados por consultas espaciais em torno de fontes,
corpos acesos e poças. Não há varredura do mundo.

## Estruturas limitadas

512 estados, 64 poças, 64 fontes de calor, 16 ventos, 16 pulsos por
atualização, 256 eventos de apresentação. Cada uma diz quando encheu
(`ElementStats`: `recordsRefused`, `patchesRefused`, `pulsesRefused`,
`ignitionsRefused`, `eventsDropped`, `waterLost`); nada autoritativo é
descartado em silêncio. A lista de eventos pode encher sem mudar nenhum
resultado (testado bit a bit).

## Limitações conhecidas

- **Não houve playtest humano.** Tempos de ignição, dano por exposição, custos,
  alcance e a leitura visual são padrões por análise.
- Superfície **molhada** não muda aderência; só o gelo muda. O personagem perde
  aceleração e frenagem no gelo, não velocidade máxima.
- Corpos maiores que 3 m (terreno, paredes de edifícios) não aquecem nem queimam.
  Árvores e barracas, sim: fogo solto no vilarejo se espalha até onde houver
  madeira a 0,6 m, limitado a 48 corpos acesos.
- Um corpo é uma temperatura só: um bloco grande de metal leva dezenas de
  minutos para voltar ao ambiente, e fica ativo enquanto isso.
- Um corpo parado dentro de uma poça fica sempre ativo (molha, seca, molha).
- Poça é um disco no chão com +Y para cima: não sobe paredes, não escorre em
  rampa, não enche buraco. Uma poça grande congela por inteiro, devagar, sob uma
  fonte pequena.
- Rios, lagos e volumes de água não existem. O contrato para o futuro é o de
  `SurfacePatch` (massa de água e gelo, temperatura e condutividade por região).
- Objetos queimados não mudam de aparência nem de massa; edifícios não desabam.
- Projéteis elementais são mágicos e não são desviados pelo vento; corpos
  arremessados são.
- Só o jogador é alcançado por projéteis como personagem; os alvos são corpos.
- Sem som. Efeitos visuais são caixas e linhas.
- Gamepad: nada novo ligado.
