# First Playable — Living Village (nome candidato v0.7.1)

**Estado: implementada; aguarda a validação manual do responsável. Nada aqui
está aprovado por ter passado nos testes** ([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)).
Branch `feat/first-playable-living-village`, criada da `main` em `76d22e1`
(v0.6.7D integrada). **Não integrada à `main`** (pedido do responsável). A
versão no CMake continua 0.6.6: “v0.7.1” é o nome candidato do
[planejamento](https://github.com/Caayu/agi-knowlogy/blob/main/knowledge/roadmaps/FIRST_PLAYABLE_LIVING_VILLAGE.md),
e a numeração é decisão do responsável. Gravidade lateral não tocada
(reprovada e congelada, [status](GRAVITY_LATERAL_STATUS.md)). AGI Motion
(`codex/agi-motion-m0`) não tocado. Handoff: [v0.7.1](handoffs/v0.7.1.md).

Prioridades pedidas, nesta ordem: qualidade visual e ambientação; sensação de
mundo habitado; interações e diálogos; responsividade e consistência física;
performance. Referências de composição: Riverwood e os vilarejos de Kingdom
Come: Deliverance II, sem alegar paridade gráfica nem copiar nada.

## O que o jogador encontra

O mesmo vale de 150 × 150 m, com os mesmos edifícios, colisores e rotas (os
testes de rota e de superfície continuam valendo), vestido de outra forma:

- **Arte fotográfica em tudo o que se vê de perto.** Paredes de tábuas e toras,
  fundações de pedra, telhados de palha, junco, ripas e ardósia, piso de
  tábuas no salão, praça de paralelepípedos, estrada de terra, grama com
  variação de cor, montanhas de rocha: texturas CC0 do Poly Haven sobre os
  mesmos triângulos de antes, com UV em metros (antes cada caixa esticava uma
  textura procedural).
- **Coníferas de verdade:** tronco de casca fotográfica e galhos em cartões
  com recorte alfa, de um galho real renderizado do modelo *Fir Sapling*. O
  tronco baixo é exatamente o cone colisor aprovado na R1.
- **Luz de fim de tarde** (sol baixo e quente, sombras longas, névoa azulada).
- **Peças cartunescas substituídas:** barracas com toldo de linho tingido,
  cercas de varas, postes com lanterna de madeira, carroça, estandartes,
  velas do moinho, bancos, baú, rochas — mesmos nomes e posições.
- **Lugares com identidade**, cada um com seu habitante:
  - *Chegada* (sul): Torvald, guarda do Jarl, com lança, ferido; o canto da
    guarda junto à torre (os itens de bancada saíram do meio da estrada).
  - *Praça e mercado*: barracas do verdureiro (maçãs, cebolas, peras, nabos,
    cestos, queijo) e do oleiro (jarras, taças, potes), sacos, barris.
  - *Ferraria* (oeste da praça, agora aberta para a praça): Eirik junto à
    fornalha acesa; rebolo, cocho, lenha, ferramentas na bancada, armas e
    escudo, as peças dele à venda à frente.
  - *Taverna “Salão da Lareira”* (o salão do Jarl, interior explorável):
    Ragnhild atrás do balcão, prateleiras com jarras, mesas postas com pratos,
    tigelas e taças, castiçais, lustres, crânio de touro, escudos na parede,
    fogo na lareira (a luz pontual da cena é a dela).
  - *Horta da herbalista* (leste da praça): Solveig, varal de ervas,
    canteiros, mesa com tigela e pote, cestos, cerca.
  - *Canto do estudioso* (terraço norte): Halvard lendo, mesa com lente e
    castiçal, baú, uma pedra rúnica de estudo.
- **Vida entre as casas:** pilhas de lenha, tocos com machado, escada, vassoura,
  barris, baldes, roda de fiar, samambaias e arbustos contra as paredes, tufos
  de grama, pedras com musgo, tronco caído, coníferas jovens.
- **A espada da mão** é um modelo (lâmina lenticular com um sulco que acaba
  antes da ponta, guarda curva, empunhadura de couro enrolado, pomo em roda)
  com aço fotográfico, nas medidas de `combat::BladeShape`, na mesma pose do
  lutador: o que se desenha continua sendo o que colide. A lâmina de aço é
  desenhada como foi feita; uma espada de poder tinge a fotografia pela sua cor
  (e só ela clareia ao golpear). Era um conjunto de caixas.
- **Os itens do chão** (20 modelos, `tools/art/items.py`, segunda iteração):
  frascos de vidro escuro com rolha, lacre e cordão (vermelho, azul, verde e
  âmbar), pão com cortes, dois lingotes, bolsa de couro com cordão, bigorna de
  chifre, espada e espada velha enferrujada, elmo de nasal com rebites, gorro
  de couro, peitoral de ferro com correias, gibão de couro aberto e amarrado,
  manto de lã dobrado com broche, manoplas, botas; machado e maça são modelos
  CC0 do Poly Haven deitados, a adaga também. Cada um repousa como repousaria
  (inclinado sobre o casco inferior). Eram os modelos procedurais da v0.6.4.
- **O pátio social** (sudeste, segunda iteração): as oito pessoas da bancada
  social são humanos posados e vestidos como os cinco habitantes
  (`people/yard_*.glb`): Ingrid de lança, Ulf de escuro, Bjorn de couro, as
  aldeãs de saia. Eram caixas com nariz.
- **Efeitos no vilarejo** (segunda iteração; fora de `--arcana-demo`): a
  telecinese não desenha mais caixas de arame. O que ela segura é rodeado de
  centelhas (azuis; âmbar quando passa da capacidade) e um fio delas vai da mão
  até ele; o que ela tomaria agora, poucas. Um golpe que acerta solta faíscas
  que caem; ferimento, recusa e derrota ficam com a HUD (sem estilhaços
  vermelhos nem anéis cruzados no mundo); progresso sobe em pontos dourados.
  Marcadores das bancadas (alvos, barras de vida, raias, estações) aparecem só
  a até 16 m delas; o que os Elementos fazem só vira mensagem a até 20 m do
  jogador (a água da bancada congelando não aparece mais na taverna). As magias
  elementais mantêm as formas de antes: é área de planejamento do
  responsável. Com `--arcana-demo` tudo é desenhado como a bancada sempre foi.

## Os habitantes

Cinco pessoas com identidade permanente no mundo social (os mesmos
`CharacterId` vão para o save, para sempre), valores próprios, combatentes como
toda pessoa do vilarejo, e conversas escritas à mão. Nomes e falas são
conteúdo provisório, **não cânone**.

| Id | Nome | Ofício | Onde | Personalidade |
| --- | --- | --- | --- | --- |
| 109 | Eirik | ferreiro | ferraria, oeste da praça | ríspido, orgulhoso do ofício e do avô; conta cada prego; dono das peças à venda |
| 110 | Ragnhild | estalajadeira | Salão da Lareira, atrás do balcão | calorosa, viúva, ouvido bom e memória melhor; vive de boatos |
| 111 | Torvald | guarda do Jarl | estrada sul, na chegada | desconfiado, leal à lei; voltou ferido da trilha do norte |
| 112 | Solveig | herbalista | horta a leste da praça | maternal, franca, velha demais para mentir bem |
| 113 | Halvard | estudioso das runas | terraço norte | curioso, falador, guarda dúvidas perigosas sobre a mana |

Os modelos são humanos texturizados e vestidos (pele fotográfica do MakeHuman,
roupas de época tingidas ou com tecido fotográfico), em pose natural preparada
offline: braços relaxados, mãos entrelaçadas, a lança empunhada, o livro na
palma. **Não há animação:** ninguém anda nem vira para o jogador (nada de
T-pose nem de corpo deslizando). A representação é só visual: a autoridade
física é a caixa ajustada ao modelo, como para toda pessoa do pátio social, e
a identidade é a do `identity::Registry`. Quando o AGI Motion for integrado,
os mesmos personagens podem ser refeitos com esqueleto pelo mesmo pipeline
([tools/art](../tools/art/README.md)).

## As conversas

### Como interagir

- Mire na pessoa: o HUD mostra **nome · ofício** e `E Conversar`.
- `E` abre a conversa. O tempo do jogo para enquanto ela está aberta (como em
  todo menu); o mundo continua desenhado atrás do painel.
- O painel mostra quem fala (nome e ofício), a fala e as respostas numeradas.
  Escolha com `1`–`8`, ou setas `↑`/`↓` e `Enter` (ou `E`), ou o mouse.
- `Esc` encerra a conversa a qualquer momento. Uma resposta de despedida
  (“Até mais…”) também encerra.
- Respostas marcadas **entregar** fazem algo de verdade: devolver ao dono o que
  é dele ou dar uma poção a quem está ferido (as mesmas regras de antes,
  `VillageSociety::interact`).

### O que cada um tem a dizer

São 42 nós e 89 respostas no total: de 7 a 9 nós por pessoa (ofício, o
vilarejo, boatos, a magia, histórias pessoais), de 1 a 6 respostas por nó. A sociedade do vale depende da magia em
tudo: a runa de brasa na fornalha e na lareira, as pedras de vigia que seguram
lobos e geada, a essência nos unguentos, a crença de que cada um nasce com a
centelha que tem.

**Gancho de aventura** (não é sistema de missões): dois lenhadores sumiram na
trilha da cumeeira norte; Torvald voltou ferido; as pedras de vigia da trilha
foram apagadas; nobres compram pedras de mana carregadas; uma luz azul pisca
no santuário velho da cumeeira; a filha do moleiro voltou “sem a centelha”.
Ragnhild, Solveig e Eirik contam pedaços; **Torvald só conta a verdade a quem o
ajudou** (homens de capa com broche de corvo de prata levando alguém amarrado
ao santuário), e então Halvard propõe ir até lá quando a neve der trégua.

### Respostas que dependem do que é verdade

As condições leem o mundo real, nunca um roteiro:

| Quem | Condição | O que muda |
| --- | --- | --- |
| Torvald | ferido (vida abaixo do máximo, desde o início) | fala da perna, pede uma poção |
| Torvald | o jogador carrega poção de cura | aparece **“Tome, beba isto”**: entrega real, registrada como `kHelp` |
| Torvald | **sabe que o jogador o ajudou** (conhecimento da mente dele) | agradece, conta o que viu e abre o gancho; antes disso, “Lobos, forasteiro” |
| Torvald | a lei conhece crimes do jogador | fala de multa e da lei do vale |
| Eirik | **viu o jogador roubar** uma peça da bancada dele | abre com hostilidade; oferece devolver |
| Eirik | o jogador tem algo que é dele | **“Tome. Isto é seu.”**: devolução real (`kPropertyReturn`), e então ele reconhece |
| Eirik | o jogador carrega a espada velha do salão | reconhece a marca do avô (*Legados*) |
| Ragnhild | opinião dela sobre o jogador abaixo de −0,25, ou sabe de agressão | recebe com frieza ou aviso |
| Ragnhild, Solveig, Torvald, Halvard | já conversou com alguém, ou ouviu um boato | o assunto aparece (memória da conversa) |
| Todos | segunda visita | outra saudação |

Conversar sozinho não é um ato: não muda acontecimentos, conhecimento,
opiniões nem itens (medido em `agi_dialogue_village_tests`). Só as respostas
**entregar** agem, e agem pela sociedade.

### Formato e código

- Dados: `assets/village/dialogue/vilarejo.dlg` (texto, UTF-8, português;
  versionado com o jogo). Formato no cabeçalho de
  `sandbox/src/dialogue/Dialogue.hpp`: `pessoa`, `id`, `nome`, `oficio`,
  `no`, `fala [condição]`, `+` (parágrafo), `opcao [condição] texto -> nó|fim
  {marca:x desmarca:y acao:entregar}`. Condições: `flag`, `visitou`,
  `sabe:<roubo|agressao|morte|dano|devolucao|ajuda>`, `ferido`, `crimes`,
  `opiniao<x`, `opiniao>x`, `tem:<item>`, `pode_devolver`, `pode_curar`, `!`.
- A carga valida tudo e recusa com `arquivo:linha: motivo`: destino que não
  existe, nó sem fala incondicional ou sem saída incondicional, condição ou
  efeito desconhecido, pessoa sem `inicio`, ids repetidos.
- `agi_dialogue` (`Dialogue.hpp/.cpp`): livro, condições e uma sessão, sem
  tipos do jogo. `VillageDialogue` (em `agi_arcana_game`): responde às
  condições lendo `VillageSociety` e o inventário; mantém a memória de flags da
  sessão. `ArcanaGame` só guarda e expõe (`dialogue()`, `openDialogue`,
  `chooseDialogue`, que entrega pela sociedade antes de seguir).
  `PlayerUi` desenha e lê teclado/mouse (`UiPage::Dialogue`). O `VillageApp`
  carrega o livro com o cenário (F5 recarrega os dois) e abre a conversa no
  `E`; as pessoas do pátio social, sem livro, respondem como antes.
- Não é um framework: não há scripts, variáveis, missões, localização,
  vozes, LLM. É uma fundação: mais pessoas e mais falas são dados.

## O que mudou no motor (mínimo necessário)

- **Recorte alfa** (`Material::alphaCutout`): glTF `MASK`/`BLEND` ou
  `doubleSided` são desenhados por dois PSOs novos, de dupla face com
  `clip()`, inclusive no passe de sombra (as frestas dos galhos e do cabelo
  deixam a luz passar). O caminho opaco não mudou (mesmo shader, só reorganizado
  em `shadeLit`); `BuiltinShaders.hpp` é a cópia exata dos `.hlsl`
  (`check-shader-parity.ps1`: OK). O escritor de GLB grava `alphaMode` e
  `doubleSided`.
- **1024 SRVs** no heap visível ao shader (eram 256): NPCs e props
  fotográficos passam de 256 texturas. Custo de memória do heap: desprezível.
- Nada mais no renderer, nenhum render graph, nenhuma dependência nova.

## Bancadas preservadas

F10, Círculo Rúnico, Área de Elementos, Bancada de Progressão, Pátio social,
bancadas de colisão, lâmina e gravidade: intactos, nos mesmos lugares e
caminhos. Os seis itens da estrada de chegada estão no canto da guarda, junto à
torre (mesmos nomes; os testes os encontram onde estiverem). As pessoas do
pátio social mudaram só de modelo (mesmos nomes, lugares e direções; a caixa
física é a ajustada ao novo modelo) e os testes sociais passam sem ajuste. O
visual de bancada (caixas de arame, fio e cruz da telecinese, todos os
marcadores, as rajadas antigas) continua com `--arcana-demo`
(`ArcanaVisuals::View::bench`); com `F3` a telecinese volta às caixas.

## Validação

| O quê | Resultado |
| --- | --- |
| Suíte inteira, presets `dev` (Release) e `dev-debug` (Debug), 58 testes cada | 100% nos dois (inclui os dois novos), também depois da segunda iteração, sem ajuste de teste; Profiling, Distribution e ASan não rodados |
| `agi_dialogue_tests` (fast) | formato, 9 recusas com linha e motivo, sessão, condições, o livro real: 5 pessoas = pessoas da sociedade, todo nó alcançável, só Latin-1, respostas ≤ 70 caracteres |
| `agi_dialogue_village_tests` (village) | os 5 no cenário e na mira; a poção entregue pela conversa é `kHelp`, Torvald passa a saber e a fala muda até o gancho do Halvard; o roubo visto pelo Eirik muda a fala e a devolução pela conversa é real; conversar sem entregar não altera o estado social (bytes iguais) |
| `agi_gpu_validation`, `agi_engine_tests`, `agi_asset_scene_tests` | passam com os PSOs de recorte e os 1024 SRVs |
| Executável real | carga sem erro; capturas abaixo; saída 0 |

**Testes ajustados, com o motivo** (nenhum enfraquecido sem razão medida):
`EngineTests` (capacidade de SRV 256 → 1024); `SocialVillageTests` (8 e 9
registros de propriedade: as 5 peças do Eirik); `VillageSurfaceAuditTests`
(orçamento da folhagem dos pinheiros 92% → 97,5%: cartões medem 96,8%; o tronco
continua exato); `WorldIntegrationTests` (a varredura da espada não conta a
folhagem dos pinheiros como superfície desenhada sólida — ela não é sólida por
projeto, e o relatório agora nomeia o objeto do triângulo mais penetrado);
`VillageLevelTests` (o relatório diz quem bloqueou ao lado da barraca).
Cercas do pátio NW/NE deslocadas 1 m para fora: a cerca nova é centrada e a
da Kenney tinha o pivô na ponta.

**Performance (uma execução de cada, indicativa, não comparação consolidada):**
roteiro `walk`, 8 s, 1280 × 720, vsync, Release com profiling, AMD Radeon RX
7700 XT, Ryzen 7 5800X. Antes (executável e cena da `main`) → agora:
GPU por quadro mediana 0,25 → 1,64 ms (sombra 0,09 → 1,22 ms, forward 0,16 →
0,55 ms); draws forward 211 → 435, de sombra 314 → 649; triângulos 0,27 → 0,70
milhão. CPU de update sem mudança (mediana 86 → 80 µs). Cabe com folga em 8,3 ms;
o passe de sombra é o maior custo novo (props pequenos e os NPCs projetam
sombra). Oportunidades no [backlog](PERFORMANCE_BACKLOG.md).

## Limitações e pendências

- **NPCs estáticos:** sem animação, sem olhar para o jogador, sem rotinas.
  Dependem da integração do AGI Motion (não duplicado aqui).
- **Avatar em 3ª pessoa continua cápsula.** Um humano estático deslizando ao
  andar seria pior (e foi proibido); depende do AGI Motion. A 1ª pessoa é o
  padrão.
- **Efeitos ainda feitos de formas:** as centelhas e faíscas são cubinhos
  brilhantes do `ShapeBatch` (o motor não tem partículas nem billboards); as
  magias elementais (fogo, gelo, raio, água, vento) e os artefatos de antimagia
  continuam com anéis e linhas, por serem área de planejamento do responsável.
- **Céu de cor única** (a cor da névoa): um céu com gradiente pediria um passe
  novo no renderer; ficou de fora.
- **Fogo** é um cartão com tinta clara, não emissivo; sem fumaça nem
  partículas.
- Os itens do chão mudaram de tamanho físico (a caixa ajustada é a do modelo
  novo; a espada deitada, por exemplo, ficou mais estreita); `kVisuals` em
  `InventoryContent.cpp` acompanha. Os `models/item_*.glb` e `person_*.glb`
  procedurais continuam gerados pelo `VillageAssetBuilder`, sem uso no `.scene`.
- A mão do guarda envolve a lança de longe; de muito perto os dedos não fecham
  bem.
- A memória das conversas (flags, quem já foi visitado) vale para a sessão:
  não vai para o save ainda.
- Licença CC BY de quatro peças de roupa: versão exata a confirmar
  ([LICENSES](../assets/LICENSES.md#63-créditos-obrigatórios-cc-by)).
- A pasta `C:\out` (vazia) foi criada por engano por uma renderização de
  prévia; não removi (a remoção fora do repositório foi recusada pela
  segurança da sessão).
- Sensação, legibilidade e composição só se confirmam jogando: **o playtest é
  do responsável**.

## Capturas do executável

`docs/releases/evidence/v0.7.1-first-playable/capturas/` (JPEG, 1600 × 900,
`agi_village --smoke-frames 30 --pose ... --screenshot`; as conversas por
`--ui-page dialogue-<pessoa>[-pocao][-N...]`, que abre a conversa pela UI real
e responde N em ordem): chegada, praça, mercado, ferraria, salão e balcão da
taverna, horta, estudioso, guarda, 3ª pessoa, e as conversas de Torvald,
Eirik, Ragnhild (boatos), Solveig (doentes) e Halvard (o santuário). Segunda
iteração: itens no canto da guarda (16), poções e pão no mercado (17),
mercadorias da forja (18), pátio social (19), itens da taverna (20) e a
telecinese pelas teclas reais (`--script`): mirando um barril (21) e
segurando-o (22).

## Roteiro de playtest

1. Abra o jogo: chegada pela estrada sul, Torvald à esquerda. Olhe a
   composição, a luz, as árvores.
2. `E` no Torvald: leia, pergunte da perna, saia com `Esc`.
3. Vá ao canto da guarda (à esquerda, junto à torre), pegue a poção vermelha
   (`E`). Volte ao Torvald: a resposta “Tome, beba isto” aparece; dê. A fala
   muda; pergunte da trilha.
4. Praça e mercado; ferraria: converse com o Eirik. Pegue uma peça da
   bancada **na frente dele** e fale com ele de novo; devolva pela conversa.
5. Entre no salão (norte): Ragnhild no balcão; peça boatos.
6. Horta a leste: Solveig. Terraço norte: Halvard (pergunte do santuário depois
   do Torvald).
7. Ataque perto de paredes, barris e árvores: a espada nova deve parar onde
   sempre parou.
8. Telecinese (`M`, ou o padrão ao abrir): mire um barril, `F` segura, `E`
   arremessa. Nada de caixas de arame; centelhas em volta e um fio até a mão.
9. Pátio social (`F10` → *Pátio social*, ou a pé a sudeste): oito pessoas.
10. Regressivo: F10, bancadas (com `--arcana-demo` o visual de bancada volta),
    magia, inventário (pegue e largue itens: o novo modelo cai e repousa),
    esquiva, câmera.
