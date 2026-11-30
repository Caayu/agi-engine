# Performance Backlog

Registro vivo de regressões relevantes e oportunidades medidas. Cada item diz
o que foi **medido**, o que é **hipótese** e o que seria necessário para
decidir. Não é plano aprovado: entra numa milestone quando um requisito
concreto (jogo, orçamento de frame) ou uma medição o justificar. Criado na
v0.4 (*Scalable Physics*), atualizado na v0.5, na v0.5.1 (medições desta em
[evidência v0.5.1](releases/evidence/v0.5.1/README.md)), na v0.6.0 (P20, P21:
[evidência v0.6.0](releases/evidence/v0.6.0/README.md)) e na v0.6.1 (P20, P22:
[evidência v0.6.1](releases/evidence/v0.6.1/README.md)), na v0.6.2 (P23 a P25) e na
v0.6.3 (P25 a P27: [evidência v0.6.3](releases/evidence/v0.6.3/README.md)) e na v0.6.3.1 (P28:
[evidência v0.6.3.1](releases/evidence/v0.6.3.1/README.md)); números da campanha em
[`benchmarks/baselines/v0.4.0/`](../benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md)
salvo indicação.

## Abertos

**PERF-01 (2026-11-29):** campanha do cenário jogável e metas aspiracionais em
[Performance Observatory](PERF_01_OBSERVATORY.md) e
[baseline com dez candidatos](audits/2026-11-29-perf01-baseline.md).
P8 continua aberto: A/A de elementos em 1080p variou −19,7%/−11,2% em P95/P99.
A descrição histórica de P18 não representa
a v0.6.4: `VillageApp::onInit` liga o culling; `Renderer::renderScene` testa
frustums de câmera e luz e compartilha constantes por objeto entre passes.
Ordenação/instancing continuam candidatos, sem ganho presumido. Resultados
históricos da tabela não são medições desta campanha.

| # | Área | Observação (medida) | Hipótese / oportunidade | Para decidir |
| ---: | --- | --- | --- | --- |
| P2 | Streaming de células | `physics.broadphase_stream_cells_8192_v1`: mediana 151 µs, mas P95 1,79 ms: reconstrução SAH da árvore estática (7,3 mil folhas ≈ 1,7 ms) a cada ~4 lotes de 256 | Reconstruir só a subárvore afetada, fatiar a reconstrução em vários frames, ou elevar o limiar para streaming; construção ~230 ns/folha também pode cair (ordenação por Morton, bins incrementais) | Orçamento de hitch do streaming do jogo; medir com o tamanho real de célula |
| P4 | Consultas | Raycast 1,0 µs, sobreposição de esfera (r = 5 m) 1,6 µs, cast de cápsula (10 m) 1,4 µs por consulta em 8.192 corpos (campanha) | Ordenar lotes de consultas por Morton, nós de 32 B ou layout em largura após reconstrução (menos misses de cache) | Contadores de hardware (L2/L3 misses) e um perfil real de consultas do jogo |
| P5 | Mundos pequenos | Abaixo de 256 corpos o laço empacotado O(N²) ainda vence (128 corpos: 8,3 × 12 µs); `BroadphaseMode::Auto` usa-o | Limiar fixo (256) medido em uma máquina; poderia ser calibrado | Medir em outra CPU |
| P6 | Caixa gorda após repouso | Corpo que para mantém a caixa estendida por 4 passos de velocidade: candidatos extras até a próxima reinserção | Encolher a caixa ao dormir (reinserção única) | Contar candidatos falsos no mundo aberto em repouso |
| P7 | Ordenação de pares | `std::sort` das chaves de pares a cada passo (K log K) | Radix sort, ou manter pares persistentes (P1) | Só relevante com K ≫ 10⁴ |
| P8 | Herdado da v0.3 | Gate de cauda P95/P99 adiado por exceção; `scene.lookup_missing_*` e layout de código | — (fora da v0.4 por instrução) | Milestone de performance |
| P9 | Churn de corpos | `physics.body_churn_*` (128 remoções + 128 criações por amostra): mediana +3,6% (128) a +31% (32.768) contra `9277781`; P99 do controle +8% a +49% em N ≥ 8.192. O registro de proxy por slot (48 B) e a fila são tocados em cada criação/remoção; em N grande é um acesso fora do cache por remoção | Separar os campos lidos na remoção (árvore, folha, geração) num array compacto de 8 B por slot | Só se o churn real (streaming de entidades) aparecer no perfil |
| P10 | Solver frio no modo árvore | Passo de 8.192 corpos (Profiling, execução única): solver 2,87 ms com árvores × 1,42 ms com força bruta (32.768: 20,8 × 16,5 ms), mesmo estado | Hipótese: o laço quadrático lê todos os corpos e aquece o cache; com árvores o solver paga os misses. Ordenar manifolds/corpos por localidade, ou ilhas (P1) | Contadores de hardware; medir com corpos ordenados espacialmente |
| P13 | Personagem | `agi_playground --smoke-frames 1500` (Release, VSync 120 Hz, 436 corpos): atualização do personagem 7,4 a 8,1 µs por tick (v0.5.0 e v0.5.1). O passo da física era 229 µs e caiu para 39 µs na v0.5.1 (a hipótese "custo de corpos dormindo" se confirmou). Cada varredura de cápsula consulta a árvore por AABB e testa os candidatos um a um; a contagem por tick aparece no painel | Reaproveitar os candidatos entre as varreduras do mesmo tick (uma consulta de AABB expandido); só se vários personagens (NPCs) aparecerem no perfil | Perfil com dezenas de personagens |
| P14 | Varreduras por corpo no passo | v0.5.1, demo em repouso (800 dinâmicos, 7 acordados, ≈ 11,7 mil estáticos): passo 71,6 µs, dos quais só 18,7 µs nas zonas de broadphase, narrowphase e solver. Cena de 1.503 corpos toda adormecida: 3,4 µs por passo; com 5 ativos: 27 µs | Hipótese: os ≈ 53 µs restantes são os laços lineares sobre **todos** os corpos, estáticos inclusive (estado de atividade, subpassos de CCD, zerar forças, integração). Manter uma lista de corpos móveis/acordados e percorrer só ela | Decompor por zona antes; só pesa com dezenas de milhares de estáticos |
| P15 | Acordar a frio | Os contatos de uma ilha adormecida não ficam no cache de warm start (ele é refeito por passo com os manifolds ativos); ao acordar, o solver parte de impulso zero. Não medido como problema: pilhas acordadas por toque ou força voltam a dormir sem deriva nos testes | Guardar os impulsos da ilha ao dormir e devolvê-los ao acordar | Só se aparecer afundamento visível ao acordar pilhas altas |
| P16 | Ilha grande acorda inteira | Por contrato, tocar um corpo acorda tudo o que se alcança por sobreposição de AABB. No auge da chuva do demo o passo ficou igual ou pouco mais caro (3.867 → 4.021 µs; 611 → 697 acordados) porque nenhum corpo dorme antes da sua ilha | Critério de ilha por contato (manifold) em vez de AABB; dormir subilhas | Medir com as pilhas reais do jogo (vila, entulho) |
| P17 | Sono ignora forças | Análise: o critério olha só velocidades; um corpo com aceleração abaixo de ≈ 0,075 m/s² adormece no ar (0,045 m/s em 0,6 s). Ver [Arcana Readiness](ARCANA_READINESS.md), seção B | Considerar a força resultante, ou exigir contato para dormir sob gravidade não nula | Quando houver gravidade local fraca no jogo |
| P18 | Renderer sem culling, ordenação ou instancing | Avaliação técnica de 2026-11-28 (P0-02), **não verificado nem medido nesta entrega**: todo objeto da cena é desenhado nos dois passes | Frustum culling, ordenação de draws, instancing | Milestone de renderer; medir com a cena-alvo |
| P19 | Upload síncrono de malhas e texturas | Idem (P0-03), **não verificado nem medido**: criação de recurso espera a GPU (`waitForGpuIdle`) | Upload em lote sem esperar a fila | Pipeline de assets |
| P20 | Arcana ociosa | v0.6.0, `agi_village --smoke-frames 600` (Release, 197 corpos, 3 execuções): a camada de Arcana e combate custa 11,0 a 11,3 µs por tick sem nada conjurado (o personagem custa 6,4 µs). **v0.6.1** (com o RPG Core na mesma camada; `--smoke-frames 3000`, 3 execuções alternadas no mesmo dia): 12,5 · 13,0 · 13,3 µs contra 11,1 · 11,5 · 13,3 µs do executável da v0.6.0; a dispersão da v0.6.0 sozinha cobre a diferença. Sem janela, o tick ocioso do jogo mede 5,7 µs, dos quais `RpgWorld::update` 19 ns (`agi_rpg_village_tests --bench`) | Hipótese, não medida por zona: as duas consultas de mira da telecinese (`raycast` + `sphereCast` de 14 m para destacar o objeto que seria pego) feitas a cada tick; uma vez por frame bastaria. O RPG Core não é o custo: 19 ns | Zona de profiler em `ArcanaGame::tick`, ou repetir o smoke com outra habilidade selecionada |
| P22 | Memória de combatente | v0.6.1, análise (não medido como problema): `rpg::Combatant` guarda as 26 propriedades duas vezes (base e efetiva), a memória de 8 golpes e os registros, cerca de meio quilobyte, e `RpgWorld::update` toca cada combatente a cada tick (19 ns com 8) | Separar o que o tick lê (vivo, recursos, tempos, três máximos e três taxas) do resto, e pular quem está com tudo cheio; contar o tempo desde o gasto por relógio em vez de somar a cada tick | Só com centenas de combatentes simulados ao mesmo tempo (NPCs); medir então |
| P23 | Estados de matéria que não repousam | v0.6.2: um bloco de metal de 0,5 m aquecido a 26 °C estava a 21,5 °C depois de 25 min (`agi_elements_tests`), e fica ativo enquanto isso; um corpo parado dentro de uma poça molha, seca e molha de novo e nunca repousa (1 na área de Elementos). Cada estado ativo custa da ordem de 0,2 µs por tick (5,3 a 5,8 µs com 25 ativos) | O critério de repouso é a distância ao equilíbrio (1,5 K); a constante de tempo de corpos grandes é de dezenas de minutos | Só agir se uma cena acumular centenas de ativos: repouso por taxa de variação, ou atualização a cada N ticks para quem só esfria |
| P24 | Fontes de calor consultam a cada tick | v0.6.2: cada fonte faz uma `overlapSphere` por tick (`ElementWorld::stepSources`); cada corpo aceso ou quente refaz a lista de vizinhos a cada 0,25 s. Pico medido: 11 consultas por tick no cenário movimentado, 6 no experimento E. Teto de 64 fontes | Custo proporcional a fontes × corpos tocados; sem medição com dezenas de conjuradores | Medir com NPCs conjurando antes de pensar em cache de vizinhos por fonte |
| P25 | Tick ocioso do jogo | v0.6.2, `agi_rpg_village_tests --bench` (Release, 2 execuções): 9,0 e 9,4 µs por tick ocioso com 14 combatentes, contra 5,7 µs na v0.6.1 com 8. `ElementWorld::update` responde por 0,6 µs disso. **v0.6.3** (execuções alternadas com o executável da v0.6.2): 8,49 · 8,54 · 8,56 µs contra 8,79 · 8,47 · 8,41 µs; a progressão não mudou este item. **Medido de passagem** (`agi_progression_village_tests --bench`, 2 execuções): com o barril seguro pela telecinese o tick do jogo cai para 1,13 µs (ocioso, na mesma medição, 8,2 µs), embora passe a fazer uma cobrança e um relato de prática por tick. O único trabalho que esse estado deixa de fazer é `ArcanaGame::pickTelekinesisTarget` (um `raycast` e um `sphereCast` de 14 m por tick com Telecinese selecionada e nada seguro): cerca de 7 dos 8,5 µs são dela, que é a hipótese da P20 e não a desta linha | **Hipótese, não isolada:** os seis alvos e combatentes novos nos laços por alvo de `ArcanaGame::tick` e a resolução das duas listas de resultados | Perfilar `ArcanaGame::tick` por etapa antes de mexer |
| P26 | Fatores de proficiência por tick | v0.6.3: `ProgressionWorld::factor` (16 ns; percorre os aspectos da perícia e o que se conhece dela) é chamado algumas vezes por tick do jogo para o jogador (capacidade da espada, custos dos golpes e do corte, corrida, sustentação), e `practice()` custa 40 ns por relato (`agi_progression_tests --bench`). Caminhada `--smoke-frames 3000`, 3 execuções de cada: camada de jogo 15,8 · 15,8 · 16,5 µs contra 15,2 · 15,4 · 15,5 µs do executável da v0.6.2 (a cena também ganhou 4 corpos estáticos) | Guardar os fatores por personagem e refazê-los só quando o grau ou o conhecimento mudar | Só com dezenas de personagens que progridem (NPCs); medir então |
| P27 | Deduplicação de dano com muitas fontes | **Análise, não medido** (necessidade registrada pelo responsável na abertura da v0.6.3): desde a v0.6.2 o golpe que não cabe nos 8 lugares do combatente vai para uma lista única de `RpgWorld` (`m_hitOverflow`), percorrida a cada pedido de dano contra um combatente que tenha algo nela e a cada `update` | Custo linear no número de golpes em transbordo no mundo todo; no vilarejo é zero | Medir com dezenas de fontes simultâneas sobre vários combatentes antes de trocar por uma estrutura por alvo |
| P28 | Passe de UI | v0.6.3.1, medição de uso no `agi_village` (Release, RX 7700 XT, 600 frames, 3 execuções): o passe `UiPass` custa 2,7 µs de GPU no HUD e 36 µs no menu de magia em 1280×720, e 10 a 13 µs e 200 µs em 3840×2160; a CPU fica em 9 a 23 µs para montar e 3 a 7 µs para submeter, com 1 draw e 0 alocações. O atlas é RGBA (4 MiB mais mips) para guardar só cobertura; o vértice tem 32 bytes com cor em quatro `f32`. | O custo de GPU dos menus é área coberta: véu e painel de tela cheia sobre o mundo já desenhado. Com o jogo pausado, desenhar o mundo uma vez e reaproveitar, ou não desenhar o mundo sob um painel opaco, tiraria isso. Atlas em R8 e cor em `u32` cortariam memória e upload (análise, não medido). | Só quando um menu passar a pesar no frame (hoje é 1% de um frame de 60 Hz em 4K) ou quando o inventário multiplicar o texto na tela. |
| P29 | Busca do item na mira | v0.6.4, `agi_rpg_village_tests --bench` (Release, 3 execuções alternadas com o executável da v0.6.3.1 sobre o mesmo `.scene`): com `ArcanaGame::pickItem` (um `raycast` de 3,4 m e um `sphereCast`) a cada tick, 20,3 · 21,1 · 21,0 µs contra 10,9 · 12,0 · 11,1 µs. Com a busca a 20 Hz (`kItemScanPeriod`, como entregue): 12,6 · 13,3 · 12,6 µs contra 11,2 · 11,1 · 11,3 µs, isto é, cerca de 1,5 µs por tick a mais, pagos mesmo sem item por perto. O comando de pegar consulta de novo no próprio tick; o aviso do HUD pode atrasar até 50 ms. | A busca é a mesma dupla consulta da telecinese (P25, P20), e roda com qualquer magia selecionada. Uma única consulta servindo às duas, ou pular a busca quando nenhum item solto está num raio de alguns metros do jogador (um `overlapSphere` de vez em quando), tiraria o custo de onde não há item (hipótese, não medido). | Quando o tick do jogo pesar, ou junto com a P20/P25, que têm a mesma causa. |
| P21 | Campos gravitacionais | v0.6.0: cada campo faz uma `overlapSphere` por tick e reavalia a gravidade de todos os corpos tocados (`ArcanaWorld::applyFieldsToBodies`). Roteiro `gravity` (1 campo, 9 corpos sob efeito, Release): a camada inteira ficou em 18 µs por tick | Custo proporcional a corpos × campos que os contêm; hoje o teto é 3 campos por conjurador. Sem medição com muitos conjuradores | Medir com dezenas de campos (NPCs conjurando) antes de pensar em cache por campo |

## Resolvidos

| # | Área | O que era | Resolução |
| ---: | --- | --- | --- |
| P3 | Esmagamento por cinemáticos | Corpo dinâmico prensado entre plataforma cinemática e estático chegava a ~1.500 m/s; CCD saturava em 16 subpassos (v0.4) | v0.5, `1052358`: orçamento de impulso por manifold cinemático–dinâmico e cedência posicional (`PhysicsConfig::kinematicPushAcceleration`). Prensa vertical 2.000 → 3,6 m/s; entulho 1.286 → 17,6 m/s, CCD ≤ 2. Detalhes e limites em [v0.5](V0_5_CHARACTER_AND_PLAYGROUND.md), seção A; resto em P11 e P12 |
| P1 | Sono e ilhas | Demo com 8 de 800 dinâmicos acordados sobre 11,7 mil estáticos: passo ≈ 2,0 ms (broadphase 0,55, narrowphase 0,35, solver 1,01 ms): corpos dormindo geravam pares, manifolds e 16 iterações de solver contra estáticos. Além do custo, um corpo adormecido não acordava quando perdia o suporte | v0.5.1: sono por ilha (union-find sobre os pares de dinâmicos acordados), pares dormentes fora da narrowphase e do solver, pares gerados a partir dos corpos ativos quando eles são menos de um quarto, passo vazio quando nada está ativo, e wake-up por propagação e por mudança de suporte. Mesmo demo: 2.082 → 72 µs; cena de 900 dinâmicos adormecidos: 1.365 → 3,4 µs; Playground: 228 → 39 µs. Golden da pirâmide com sono regenerado. [Evidência](releases/evidence/v0.5.1/README.md); restos em P14 a P16 |
| P11 | Restituição em pilhas comprimidas | Cadeia empurrador (2,5 m/s) → 3 caixas → parede: 13,3 m/s. A velocidade de impacto de um manifold já incluía o warm start dos manifolds anteriores do passo | v0.5.1: `preStepConstraints` em duas passadas (tudo que lê velocidade antes de qualquer warm start). Cadeia 3,45 m/s; entulho 17,6 → 6,0 m/s. O mesmo defeito zerava o warm start de contatos comprimidos: corrigido junto. Golden da pirâmide e da arena regenerados |
| P12 | Cinemático lento | Reproduzido: prensa a 0,2 cm/s afundava a caixa 118 mm no chão sem ceder; a 1 cm/s sobre duas caixas, 39 mm | v0.5.1: warm start integral (o decaimento de 0,85 equilibrava o impulso abaixo do orçamento) e a gravidade do passo deixa de contar como separação. Cede após ≈ 1 mm em qualquer velocidade: 1,8 mm nos três casos. O warm start integral também corrigiu pilhas que desabavam sozinhas (coluna de 8, pirâmide de 11) |

## Decisões e descartes registrados

- **Consulta por corpo vs descida árvore × árvore** (v0.4): a primeira
  versão fazia uma descida da raiz por corpo de massa finita: 1.024 corpos
  em 210 µs. Com descida simultânea (cada par de nós uma vez): 148 µs.
- **Árvore incremental pura:** após carga em lote os filhos da raiz cobriam o
  mapa (30–50 nós por consulta; 8.192 corpos ≈ 590 µs por broadphase).
  Reconstrução SAH por limiar: ≈ 330 µs no mesmo cenário.
- **Teste de nó com seis desvios vs comparação empacotada:** 1.024 corpos
  370 → 312 µs com a comparação empacotada (mesmo truque da ADR 0006).
- **Sono: filtro local sem ilhas** (v0.5.1, descartado por análise, não
  implementado). Pular apenas os pares (adormecido, estático) mantendo o sono
  por corpo deixaria corpos acordados apoiados em adormecidos; acordar o
  vizinho a cada toque impede qualquer um de dormir, e não acordar deixa o de
  cima no ar quando o de baixo sai devagar (o que a v0.5.0 já fazia). Com
  ilhas, nada acordado encosta em algo adormecido.
- **Sono: terceira árvore só de adormecidos** (v0.5.1, não feito). Tiraria os
  adormecidos da descida árvore × árvore, mas `RigidBody::wakeUp()` é chamado
  fora do mundo (forças, impulsos) e um corpo acordado esquecido na árvore
  errada atravessaria o chão. A consulta por corpo ativo deu o mesmo ganho
  (pares do demo 2.153 → 10) sem mover proxies.
- **Prensa lenta: cedência geométrica** (v0.5.1, descartado). Ceder quando o
  corpo tem contato oposto além da folga precisa de limiares e de percorrer a
  cadeia até um estático; um elevador com pilha oscila em torno da folga e
  cederia por engano. A causa era o impulso não acumular (P12).
- **Warm start 0,85 → 1,0** (v0.5.1, medido). Com o decaimento só nos contatos
  cinemáticos a prensa sobre duas caixas ainda não cedia (impulso parava em
  279 de 693 N·s). Integral em todos: cede, e a coluna de 8 caixas deixa de
  tombar. Nenhum teste existente dependia do decaimento.
