# AGI Motion M6 — locomoção profissional

> **M6.1 (01/12/2026):** o playtest achou os braços "grudados". Postura, mãos, folga dos braços, corrida e sprint
> foram revistos offline: [AGI_MOTION_M6_1_HUMAN_MOTION.md](AGI_MOTION_M6_1_HUMAN_MOTION.md). O que este documento
> diz das capturas da corrida (16_46) e do sprint (adaptação autoral) vale só até o checkpoint `a225de4`.

Branch `feat/agi-motion-m6` (worktree `C:\Users\kaio-\workspace\agi-engine-motion-m6`), a partir do checkpoint da M5
`a7efffb`. **Não integrada à `main`, sem tag. Nenhum playtest humano:** tudo abaixo é medição, captura automática e
leitura de quadros pelo agente; a sensação de controle só se aprova jogando
([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)). Handoff:
[handoffs/AGI_MOTION_M6.md](handoffs/AGI_MOTION_M6.md). Evidências:
[releases/evidence/agi-motion-m6](releases/evidence/agi-motion-m6/README.md).

A regra de autoridade da M5 não mudou e vale para tudo aqui: o `CharacterController` decide posição, velocidade,
salto, queda, esquiva e cada comando; o `CharacterAnimator` só transforma em pose o que recebe, nunca atrasa nem
enfileira um comando, nunca move a cápsula. Velocidades, física, stamina, regras da esquiva, gravidade lateral,
reorientação e `BladeResolver` não foram tocados (mesma contagem de esquivas pagas e mesma stamina no mesmo roteiro
em M5 e M6).

## 1. O que mudou desde a M5

| Etapa | Estado | Onde |
|---|---|---|
| A — locomoção natural (mocap CMU/100STYLE, pés travados, inclinação, partida e parada) | feita na sessão anterior (`9db5dcb`) | [§7](#7-medições-m5--m6) |
| B — locomoção direcional em guarda (9 clipes 100STYLE, warping da pelve) | feita na sessão anterior (`b724894`) | [§6](#6-locomoção-direcional-limites-e-alternativas) |
| C — salto, queda, aterrissagem | **feita** (`7a90e02`, `47d6953`) | [§2](#2-etapa-c--salto-queda-e-aterrissagem) |
| D — esquiva | **procedural, funcional; aguarda julgamento** (`47d6953`) | [§3](#3-etapa-d--esquiva) |
| E — continuidade das transições | **feita** (crossfade interrompido corrigido) | [§4](#4-etapa-e--continuidade) |
| F — pés e terreno | **feita**, com um limite estrutural registrado | [§5](#5-etapa-f--pés-e-terreno) |

## 2. Etapa C — salto, queda e aterrissagem

**Fontes.** Dois saltos reais do CMU (avaliados em folhas de contato contra `49_04`, `75_01` e o `Jump_*` estilizado da
UAL): `16_01` (salto vertical parado, dois pés) e `127_21` (salto em corrida, impulso no pé esquerdo) mais o espelho
deste (impulso no direito). `49_04` (salto com braços abertos) é teatral demais; `75_01` é baixo (voo de 0,2 s). Os
três clipes entram no `villager.glb` pelo pipeline da M6 (`tools/art/motion_clips.json`, SHA-256 conferido).
`analyseJump` mede cada um na carga: instante em que o último pé sai, em que o primeiro volta, qual pé, altura da
pelve nesses instantes (`Jump_Stand` voo 0,39 s; `Jump_Run` 0,44 s).

**Estados, todos do controlador.** `CharacterEvents::jumped`/`landed`/`landingSpeed` são acumulados por quadro pelo
`VillageApp` (um quadro pode ter vários ticks) e chegam ao animador junto com a velocidade vertical:

- *Preparação e impulso.* O salto sai no tick do comando (nada é atrasado). O que a captura tem de preparação antes
  de o pé sair não pode aparecer antes; aparece o fim do impulso (`jumpPushLead`, 0,05 s da captura) em tempo real
  enquanto o corpo deixa o chão, mesclado ao passo em 0,12 s.
- *Subida, ápice, queda.* O voo é lido pela velocidade vertical: `s = ½ − ½·v/v0`, o ápice é onde o controlador tem
  `v = 0`, para qualquer altura, gravidade ou corte de salto. O arco dos quadris da captura é retirado (quem leva o
  corpo é a cápsula) e o salto em corrida usa a variante cujo pé de impulso é o pé apoiado no comando.
- *Queda sem salto* (borda de plataforma): `fallDelay` 0,06 s depois a metade descendente do voo, pernas buscando o
  chão conforme a velocidade de queda (`fallSpeedRef`). Salto e queda nunca se confundem (`airVoluntary`).
- *Aterrissagem.* Nenhuma sola é desenhada abaixo dos pés da cápsula nem do chão sob ela enquanto o controlador está
  no ar: o pé só toca quando a cápsula toca (medido: "air depth" ≤ 0 em todos os cenários). No toque, a andadura volta
  no mesmo quadro, começando no pé que pousa; a compressão (pelve desce `0,02 m` por m/s acima de 1,5 m/s, até 12 cm,
  pés seguros pelo IK, coluna flexiona) desce em 80 ms e volta em 240 ms. Parado, toca a aterrissagem capturada do
  salto parado; mover-se a substitui na taxa da andadura (0,10 s).
- *Contato dos pés.* Sair do chão solta as travas em `lockRelease` (antes eram apagadas num quadro: pé saltava até
  13 cm); voltar ao chão readquire as travas normalmente.

## 3. Etapa D — esquiva

**Clipes avaliados.** Nenhuma captura serve a 0,32 s e 3 m: `127_13/14` ("Run Side Step") são desvios graduais de
1,5 s; `141_05` ("Jump Sideways") é um pulinho de 0,3 m com voo de 0,13 s; o `Roll` UAL dura 1,47 s e não foi
acelerado. **Decisão: esquiva procedural** sobre a locomoção direcional, dirigida pelo relógio do gameplay
(`dodgeProgress`), com as tecnologias que já existiam (seleção de clipe por direção, blending, camadas
procedurais sobre a pose):

- as pernas dão um passo de investida no clipe da direção (frente, lado, ré) **na cadência do próprio clipe**
  (`dodgeGaitRate` 1,15), não acelerado até 12 m/s; o corpo leva o resto do deslocamento;
- o corpo desce 12 cm no impulso, inclina 0,24 rad para onde vai, volta 0,12 rad para frear e se endireita; numa
  esquiva para trás o peito fica sobre os pés e inclina um pouco para frente (antes parecia sentar);
- a direção visual é mantida durante a esquiva e 0,15 s depois (uma esquiva para trás não é um giro; na M5 o corpo
  virava e corria para trás);
- interrompida pelo gameplay, a camada sai de onde estava em 0,12 s; encadeada, o que aparecia é carregado e decai em
  80 ms (sem salto de pose).

Duração, física, custo de stamina e cancelamento intocados. **Limite:** os pés deslizam durante o burst (o passo cobre
~1,5 m dos 3 m; deslize mediano/velocidade 0,7–0,8 em esquivas laterais e para trás). É uma esquiva legível, não de
qualidade de captura; o julgamento é do responsável. Alternativa registrada: autoria de três clipes curtos (frente,
lado, ré) de 0,32 s, ou captura própria.

## 4. Etapa E — continuidade

Roteiro `roteiros/transicoes.txt` gravado (parar e voltar, frente/ré/lados, salto na corrida, esquiva, colisão com o
poço, sprint, giro de 180°) mais `salto_esquiva.txt`, `salto_lado.txt` e `degraus.txt`. Defeito encontrado e corrigido:
quando a velocidade cruzava um segundo ponto de troca de andadura no meio de um crossfade, o clipe de que se vinha
sumia num tick (pulo de 0,26 m de uma junta no giro de 180°, presente desde a etapa B). Agora a última pose é
congelada e desaparece em 0,15 s (*dead blending*): pior passo por tick no giro de 180° 0,265 → 0,073 m.

## 5. Etapa F — pés e terreno

**Causa dos 14,5 cm.** Três coisas somadas, medidas no CSV do probe: (1) o raio do chão saía de onde o dedo estava
no quadro anterior; (2) a altura do chão sob o pé era suavizada a 1,6 m/s mesmo quando subia sob um pé que pousava
(0,18 m levavam 0,11 s, com o pé dentro do degrau); (3) só o dedo era amostrado, nunca o calcanhar.

**Correção (sem IK universal, só o IK de duas juntas existente).** O animador pergunta durante o `update`, por uma
interface `GroundSampler` implementada pelo chamador (raios do `VillageMotion`), o chão sob o dedo e o calcanhar de
cada pé **onde ele será desenhado neste quadro**:

- borda (dedo e calcanhar em degraus diferentes, > 6 cm): o pé apoia no mais alto, plano;
- rampa: o pé inclina com a superfície (até 20°, só quando apoiado, desaparece ao levantar);
- nenhum ponto da sola abaixo do chão sob ele, nunca (piso rígido);
- pé apoiado acompanha o chão a 6 m/s; pé no ar sobe a 4 m/s e desce a 1,6 m/s (um degrau não é um salto);
- a pelve desce, criticamente amortecida, só o que as pernas precisam para alcançar além do que a animação já
  alcança, até 12 cm; um pé que mesmo assim não alcança é solto (levanta);
- o IK é só visual: a cápsula não é tocada.

**Resultado** (probe, controlador real): penetração máxima nos degraus 0,145 → **0,000 m**; na rampa 0,059 → 0,000;
descer degraus 0,000; correr escada acima 0,000. Custo: 4 raios por quadro no jogador (eram 2).

**Limite estrutural.** A caminhada tem passo de 0,73 m e os degraus 0,32 m: cada passo atravessa dois degraus e os pés
pousam até 0,4 m de altura um do outro. Isso não se resolve com IK: pede passadas de escada (clipes ou ajuste de
passada pelo terreno), outra etapa. Hoje o joelho da perna de cima dobra mais e o pé de baixo pode ficar até ~0,2 m
acima do degrau mais baixo enquanto a passada o leva ("reach" 0,18–0,24 m no probe).

## 6. Locomoção direcional: limites e alternativas

Em guarda o personagem anda de lado e para trás a 4,6 m/s; nenhuma captura humana livre verificada passa de ~2,4 m/s
(100STYLE `Rushed_BR` 2,39, `BigSteps_SR` 2,07). O clipe toca na taxa máxima (1,6×) e os pés deslizam o resto
(deslize p95 1,18 m/s em "guard right (keys)"). As velocidades de gameplay **não** foram reduzidas. Alternativas para a
decisão do responsável:

1. Manter 4,6 m/s (hoje): leitura de "corrida lateral acelerada", pés deslizando parte do passo.
2. Reduzir a velocidade lateral/ré em guarda para ~2,0–2,5 m/s (decisão de gameplay, não da animação): pés travados
   como na frente.
3. Ampliar o *orientation warping* nos lados (até ~90°, pernas na corrida frontal, tronco torcido para a mira):
   cobre lateral e diagonais a 4,6 m/s com clipe natural; a ré continua o limite.
4. Clipes próprios de corrida lateral rápida (*crossover*) e de ré: captura ou autoria.
5. Combinação de 2 (só a ré) e 3 (lados).

## 7. Medições (M5 → M6)

`agi_motion_locomotion_tests --report` com o controlador real; linha de base da M5 em
[probe-m5-baseline.txt](releases/evidence/agi-motion-m6/probe-m5-baseline.txt), relatório completo da M6 em
[probe-m6.txt](releases/evidence/agi-motion-m6/probe-m6.txt). Profundidade = sola dentro do chão; pulo = maior
deslocamento de uma junta num tick a 120 Hz.

| cenário | M5 deslize mediano m/s | M6 | M5 profundidade máx. m | M6 | M5 pulo máx. m | M6 |
|---|---|---|---|---|---|---|
| andar 50% | 0,199 | 0,000 | 0,000 | 0,000 | 0,055 | 0,029 |
| corrida (teclas) | 0,223 | 0,000 | 0,016 | 0,000 | 0,062 | 0,054 |
| sprint | 0,375 | 0,000 | 0,016 | 0,000 | 0,101 | 0,087 |
| parar e voltar | 0,005 | 0,000 | 0,053 | 0,000 | 0,580 | 0,086 |
| giro 90° | 0,293 | 0,000 | 0,016 | 0,000 | 0,062 | 0,096 |
| giro 180° | 0,352 | 0,000 | 0,056 | 0,000 | 0,659 | 0,073 |
| rampa sobe/desce | 0,240 | 0,035 | 0,080 | 0,000 | 0,386 | 0,155 |
| degraus (sobe) | 0,232 | 0,000 | 0,166 | 0,000 | 0,055 | 0,107 |

Dois pulos máximos pioraram: giro de 90° (0,062 → 0,096 m, a troca de clipe direcional com warping) e degraus
(0,055 → 0,107 m: na M5 o pé simplesmente entrava no degrau; agora ele é levantado até a superfície no tick em que a
passada cruza a borda). Ficam registrados para o playtest; não foram suavizados para não reintroduzir penetração.

Cenários novos da M6 (sem equivalente na M5, que mantinha a passada congelada no ar e não tinha esquiva visível):
sola no chão antes do contato em nenhum salto ou queda; pior passo por tick nos 0,3 s depois do toque 0,08–0,10 m;
giro dos quadris durante a esquiva 6–17° (é a própria passada; a direção é mantida).

Contato: aquisição e liberação das travas medidas no CSV (`--csv`), colunas `toeL`, `toeR`, `pelvisDrop`, `air`,
`landDepth`; variação da pelve por tick ≤ 5 mm em degraus e rampa, ≤ 16 mm na aterrissagem, ≤ 26 mm na esquiva
(o perfil de 12 cm em 80 ms).

## 8. Desempenho

AMD Radeon RX 7700 XT, Ryzen 7 5800X, preset `dev` (Release). Medições curtas, sem campanha.

**M5 × M6**, `agi_motion_skinning_bench --counts 1,8 --frames 600` (fonte idêntica nas duas versões; cada uma com o
seu `villager.glb`), intercalado M5, M6, M5 de novo (A/A), 3 rodadas, prioridade alta, dois núcleos fixos. A máquina
estava ruidosa (processos do usuário: o A/A variou até 2× nas rodadas 1 e 2); só a 3ª rodada é limpa, e o mínimo por
variante (ruído só soma tempo) é a estimativa usada:

| µs por quadro (caminho GPU) | M5 | M6 | diferença |
|---|---|---|---|
| `animate`, 1 personagem | 28 | 43 | +15 µs |
| `animate`, 8 personagens | 194 | 314 | +15 µs por personagem |
| skinning GPU, 1 / 8 | 6,2 / 27,0 | 6,1 / 27,0 | igual |
| `renderScene` CPU, 1 / 8 | 13,1 / 53,2 | 13,1 / 57,9 | igual dentro do ruído |
| alocações em update + render | 0 | 0 | — |

O acréscimo é das camadas procedurais que a M5 não tinha (inclinação, warping, contato com IK de duas juntas,
verificação do ar); o `contact()` passou a avaliar a hierarquia uma vez em vez de até quatro (−5 µs na rodada limpa).
GPU skinning, sombras = geometria (mesmo VB deformado nos dois passes), frames em voo, compartilhamento do asset e
independência das instâncias não mudaram (a arquitetura de skinning da M5 não foi tocada).

**Jogador inteiro** (`VillageMotion::updatePlayer`: 4 raios de chão, animador, paleta), coluna "us" do
[probe-m6.txt](releases/evidence/agi-motion-m6/probe-m6.txt): 35–44 µs de mediana em locomoção, guarda, rampa e
degraus; 45–51 µs nos saltos (duas capturas amostradas); 37–40 µs nas esquivas. Oportunidade registrada: P40 no
[Performance Backlog](PERFORMANCE_BACKLOG.md).

**Alocações:** zero por atualização em Release, Profiling **e Debug** (o Debug alocava 2 por atualização desde a M5:
`std::swap` de duas poses move vetores, e o STL de depuração aloca um proxy por contêiner movido; agora as poses se
alternam por índice).

## 9. Gates

| Gate | Resultado |
|---|---|
| CTest `dev` (Release) | 70/70 |
| CTest `dev-debug` | 70/70 (falhava 69/70 no teste de alocação, corrigido) |
| CTest `dev-profiling` (contadores de alocação ligados) | 70/70; 0 alocações em 200 e 240 atualizações |
| CTest `dev-distribution` | 70/70 |
| CTest `asan` (`/fsanitize=address`, sem benchmarks) | 69/69 |
| `agi_village --d3d12-validation` (Debug Layer + GPU-Based Validation), `transicoes.txt`, 520 quadros, skinning GPU | 0 erros, 0 avisos |
| idem, `--cpu-skinning`, `salto_lado.txt`, 240 quadros | 0 erros, 0 avisos |
| `agi_motion_locomotion_tests` (limites da M6, sem `--report`) | passa |
| Playtest humano | **não feito** (não é do agente) |

## 10. Gravações e comparação visual

Executável real (`agi_village`, SHA-256 `649F28FD…69BF`, ver o [handoff](handoffs/AGI_MOTION_M6.md)) dirigido pelos
roteiros, 854×480 a 30 quadros/s: transições contínuas, salto e esquiva de perfil e de costas, degraus, guarda, e a
M5 (`a7efffb`) no mesmo roteiro de perfil — lista em [evidências](releases/evidence/agi-motion-m6/README.md). Com a
mesma entrada as duas versões pagam as mesmas esquivas com a mesma stamina (gameplay idêntico); só o corpo muda
([comparação](releases/evidence/agi-motion-m6/capturas/m5_vs_m6_salto_esquiva.jpg)).

## 11. Licenças e fontes

`Jump_Stand` (CMU 16_01), `Jump_Run` e `Jump_Run_Mirror` (CMU 127_21), termos do CMU Graphics Lab (uso livre inclusive
comercial, proibido revender os dados, agradecimento pedido): [assets/LICENSES.md](../assets/LICENSES.md). Fontes
duráveis em `C:\Users\kaio-\workspace\agi-art-sources` (`SHA256SUMS.txt`); o pipeline lê `AGI_ART_SOURCES`
(variável **não definida** no ambiente do usuário em 2026-12-01: o comando de recriação a define na própria sessão,
ver [README_motion](../tools/art/README_motion.md)).

## 12. Limitações

- Nenhum playtest. Esquiva procedural com deslize no burst (§3). Escada com passo de chão (§5). Lateral e ré em guarda
  a 4,6 m/s acima de qualquer captura (§6).
- A preparação do salto anterior ao comando não existe: o salto sai no tick do comando, por regra.
- Salto parado: a captura `16_01` é um salto vertical de pernas estendidas; o salto do jogo (1,15 m) é muito mais alto
  que o da pessoa capturada: o voo é esticado pela velocidade vertical (lido, não acelerado).
- Sem sprint real a 7–8 m/s (adaptação autoral da corrida, etapa A).
- Mãos sem dados nas capturas CMU (pose relaxada da UAL).
