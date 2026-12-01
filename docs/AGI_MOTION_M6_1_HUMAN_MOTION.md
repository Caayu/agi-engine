# AGI Motion M6.1 — movimento humano (refinamento visual)

Branch `feat/agi-motion-m6` (worktree `C:\Users\kaio-\workspace\agi-engine-motion-m6`), sobre o checkpoint da M6
`a225de4`, que fica preservado. **Não integrada à `main`. Nenhum playtest humano: aguarda a aprovação visual e manual
do responsável** ([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)). Pedido: tirar do
personagem a aparência de "boneco de massinha" (braços colados, rigidez) sem tocar em física, responsividade ou
autoridade do `CharacterController`. Registro no Knowlogy: IMP-M27 (e IMP-M21). Evidências:
[releases/evidence/agi-motion-m6.1](releases/evidence/agi-motion-m6.1/README.md); handoff:
[handoffs/AGI_MOTION_M6_1.md](handoffs/AGI_MOTION_M6_1.md).

Tudo o que mudou no movimento foi feito **offline**, na autoria dos clipes (`tools/art/mh_skinned.py` e
`tools/art/motion_clips.json`). O runtime de animação, o controlador, a física, as velocidades, a esquiva, a
gravidade e o `BladeResolver` não foram tocados; o único código novo de runtime é o modo de diagnóstico
`agi_village --motion-raw`. No mesmo roteiro de teclas, a M6 e a M6.1 terminam no mesmo ponto e pagam as mesmas
esquivas (gameplay idêntico; só o corpo muda).

## 1. Diagnóstico: por que parecia artificial

Comparação sistemática, mesmos clipes, quadros e vistas (frente, três-quartos, perfil, costas):
**A** captura (BVH), **B** esqueleto retargetado no Blender, **C** GLB exportado e reimportado, **D** o jogo sem
camadas procedurais (`--motion-raw`), **E** o jogo com todas, **F** a malha vestida de perto.

| Etapa | O que se viu | Veredito |
|---|---|---|
| A → B | Direções dos membros idênticas à captura (flexão do cotovelo 63,4° na fonte, 64,7° no alvo; plano do cotovelo igual em ±1°). **Tronco, pescoço, cabeça e clavículas não**: cada um era apontado pelo menor arco para onde o esqueleto de origem coloca a junta seguinte. | **Causa 1** (abaixo) |
| B → C | GLB reimportado = pose do Blender (mesmos ângulos). | Exportação fiel |
| C → D | `--motion-raw` mostra o mesmo corpo que o Blender. | Importação e skinning fiéis |
| D → E | Inclinação, warping e IK dos pés quase não mexem no tronco e nos braços ([09](releases/evidence/agi-motion-m6.1/capturas/09_jogo_cru_x_final_m61.jpg)). | Camadas não são a causa |
| F | Cotovelos e antebraços entravam no tronco vestido; mãos fechadas; na axila, a cavidade da manga (IMP-M21). | **Causas 3 e 4** |

**Causa 1 — postura importada das convenções do esqueleto, não da pessoa.** O alinhamento por direção é certo para
membros (A-pose contra T-pose), mas a pelve, a coluna, o pescoço, a cabeça e as clavículas de cada base de dados
põem as juntas em lugares diferentes (a clavícula do CMU sai do meio da coluna; a do MakeHuman, do esterno). Giro de
alinhamento que isso impunha, por fonte (log `ALIGN`): CMU 16 pescoço e cabeça 25°, clavículas 25–29°, pelve 13°;
CMU 9 pescoço 16°, clavículas 33–35°; 100STYLE pescoço 16°, pelve 20°; UAL pelve 35°. Efeito visível: **cabeça
inclinada para trás** em toda corrida CMU, **ombros levantados** (clavícula a +14…+23° na corrida contra cerca de −9°
no repouso do MakeHuman) e uma postura diferente para cada base (idle 100STYLE → corrida CMU levantava os ombros
~25°). [01](releases/evidence/agi-motion-m6.1/capturas/01_m6_corrida_argila_4vistas.jpg) é a corrida da M6 em quatro vistas.

**Causa 2 — a captura da corrida e o recorte do ciclo.** A corrida (CMU 16_46) é um trote compacto: braço sempre
atrás do tronco (balanço 9–47° e 7–55°), cotovelo alto e fechado (42–81°), abdução 2–3°, mãos à altura do esterno.
O recorte 46–126 tinha 1,2 passada: a emenda de 14,4° (dedo, pé, panturrilha) era espalhada pelo ciclo. O sprint
era a mesma corrida amplificada 1,3× e inclinada (adaptação autoral), herdando a silhueta.

**Causa 3 — proporções do corpo.** O aldeão é mais largo que as pessoas capturadas (articulações do quadril a 0,236 m
contra 0,17–0,19 m no CMU) e veste túnica. Os mesmos ângulos de braço põem cotovelo e antebraço 1–7 cm **dentro** do
tronco vestido (idle 2,1 cm, caminhada 2,4, trote 4,0, salto em corrida 6,7, medidos na malha deformada): é o
"braço colado".

**Causa 4 — a mão.** Dedos sem dados (CMU) recebiam o punho fechado do `Idle_Loop` da UAL em todo clipe.

## 2. Correções (todas offline)

1. **Postura neutra por pessoa** (`REST_MATCH`, `"neutral"` no manifesto). Pelve, coluna, pescoço, cabeça e
   clavículas não são mais apontados: a referência é a **caminhada média da mesma pessoa** (CMU 16 → `16_15`,
   CMU 35 → `35_05`, CMU 127 → trecho andando de `127_04`, 100STYLE → `Neutral_FW`, UAL → seu `Walk_Loop`), que
   passa a mostrar o repouso do MakeHuman (tronco ereto, cabeça nivelada, ombros baixos). Cada clipe guarda só o
   quanto a pessoa se afasta disso: a inclinação da corrida, o balanço dos ombros, a contrarrotação. Clavícula na
   corrida agora −13…−4° (o repouso ±3°), cabeça nivelada. Sem caminhada da mesma pessoa (CMU 9), vale o repouso
   do esqueleto.
2. **Mão relaxada** entre a aberta (`A_TPose` da UAL) e o punho, por clipe (idle e caminhada 0,4, trote 0,45,
   corrida 0,5, sprint 0,6), cada dedo um pouco mais fechado que o anterior, polegar menos.
3. **Braços fora do tronco** (`arm_clearance`). Onde, e só onde, o cotovelo ou o antebraço entraria no tronco
   vestido, o braço inteiro gira para fora no ombro (eixo frontal do peito) o mínimo para ficar 1,5 cm fora da
   superfície, medido na malha deformada quadro a quadro, suavizado no tempo (sem degrau; loops fecham). Cotovelo,
   balanço e tempo continuam os da captura. Giro médio/máximo por lado: idle 8/9°, caminhada 6–11/8–13°, trote
   8–14/10–17°, corrida 2–8/5–10°, sprint 5–8/12°, saltos 4–10/até 22° em poucos quadros. Não é abdução fixa:
   na corrida, com o braço atrás, cai a zero.
4. **Capturas novas** (licença e hashes no manifesto e em [LICENSES](../assets/LICENSES.md)), escolhidas à vista
   entre oito corridas retargetadas na mesma malha ([02](releases/evidence/agi-motion-m6.1/capturas/02_candidatas_corrida.jpg)),
   não só pela velocidade:

   | Clipe | M6 | M6.1 | Por quê |
   |---|---|---|---|
   | `Run_Loop` | CMU 16_46 46–126 (trote compacto, emenda 14,4°) | **CMU 09_10 15–107** (corrida ereta de 4,9 m/s; balanço 0–45°/3–48°, cotovelo 61–82°/64–110°, abdução 9–13°; emenda 5,9°) | corrida humana com braço que balança; um ciclo exato |
   | `Sprint_Loop` | 16_46 ×1,3 + inclinação autoral | **CMU 127_07 34–104** (pessoa em arrancada: inclinação, joelho alto, braço que bombeia; balanço até 79°, cotovelo 42–121°) | o esforço é da captura, não de um multiplicador |

   No jogo: corrida 3,89 m/s de solo (toca a 1,18× nos 4,6 m/s do controlador), sprint 4,73 m/s (1,6× nos 7,6 m/s,
   o teto `maxGaitRate`). Descartadas à vista: 16_35, 16_55 e 35_17 (trotes compactos), 127_06/08 (agachadas),
   141_01 e 143_01 (curtas demais para um ciclo), 100STYLE `Neutral_FR` (trajeto em curva).

## 3. Resultado, movimento a movimento (agente, não playtest)

| Movimento | O que mudou | Ainda não está bom |
|---|---|---|
| Idle | ombros baixos, braços soltos ao lado, mão entreaberta, cabeça nivelada; a oscilação leve da captura 100STYLE continua | — |
| Caminhada | postura ereta, braço que balança afastado do quadril, mão relaxada | só aparece ao arrancar ou parar (o teclado anda a 4,6 m/s) |
| Corrida | braços que balançam e se afastam do corpo, cotovelo que abre e fecha, tronco inclinado da captura, cabeça nivelada | IK dos pés corrige mais (p95 0,053 → 0,127 m): o pé apoiado da 09_10 desliza dentro da passada e a trava esconde; a julgar jogando |
| Sprint | inclinação e bombeio de braços de quem arranca | toca a 1,6× (cadência alta); outra pessoa que a corrida (a troca é um crossfade de 0,25 s) |
| Partida, parada, giros | mesmos mecanismos da M6; corpo novo | — |
| Salto parado | cabeça não vai mais para trás | — |
| Salto em corrida | idem; braços participam | a captura 127_21 é "salto e **parada**": a pessoa abre os braços até 76° para frear; parece teatral. Alternativa: 127_25–28 ("Run Jump Over") |
| Esquiva | o passo e os braços vêm da locomoção nova; regras, duração e física intactas | os pés ainda deslizam no burst (limite da M6) |
| Guarda | mesmos clipes 100STYLE com tronco calibrado, mão e folga; velocidades intactas | lateral/ré a 4,6 m/s (IMP-M23) |

## 4. Medições

Mesmo executável e mesmo roteiro; só o `villager.glb` troca ([probe-m6-mesmo-exe.txt](releases/evidence/agi-motion-m6.1/probe-m6-mesmo-exe.txt),
[probe-m61.txt](releases/evidence/agi-motion-m6.1/probe-m61.txt), `agi_motion_locomotion_tests --report`):

| Cenário | deslize mediano (M6 → M6.1) | profundidade máx. m | IK p95 m | pior passo por tick m |
|---|---|---|---|---|
| corrida (teclas) | 0 → 0 | 0 → 0 | 0,053 → 0,127 | 0,054 → 0,063 |
| sprint | 0 → 0 | 0 → 0 | 0,084 → 0,130 | 0,087 → 0,092 |
| giro 180° | 0 → 0 | 0 → 0 | 0,140 → 0,140 | 0,073 → 0,097 |
| degraus (sobe andando) | 0 → 0 | **0 → 0,056** (um tick: o dedo cruza a borda) | 0,035 → 0,036 | 0,107 → 0,110 |
| salto em sprint | 0 → 0 | 0 → 0 | 0,138 → 0,140 | 0,105 → 0,171 |

Pés travados e piso rígido continuam (deslize mediano 0; a profundidade fica abaixo do limite de 6 cm do probe).
As três pioras nas pernas vêm da geometria das passadas novas, não de código, e ficam registradas.

**Desempenho** (`agi_motion_skinning_bench --counts 1,8 --frames 600`, mesmo exe, GLB M6 e M6.1 intercalados,
3 rodadas): `animate` 39,0–40,9 µs (M6) e 38,7–39,2 µs (M6.1) por personagem; 8 personagens 263–270 e 263–271 µs.
Igual dentro do ruído; zero alocações por quadro (o runtime não mudou). A folga dos braços custa só na autoria
(rebuild do GLB ~140 s, eram ~85 s).

## 5. Testes

CTest `dev`, alvos de movimento, personagem, esquiva e vilarejo: **28/29**. Falha
`agi_motion_character_tests` §3 ("nenhum salto entre quadros"): o maior passo de uma junta na rampa com esquivas
foi 0,340 m contra o limite de 1,5 × o passo natural do sprint + 1 cm = 0,270 m. É a entrada do **`Roll` da UAL
usado como clipe de esquiva**, caminho do runtime que o jogo **não usa** (a esquiva do vilarejo é procedural e
passa nos seus testes); o pico é o último quadro do blend de 0,12 s para o rolamento. A M6 passava por 0,001 m
(0,277 contra 0,278). Medido: a rampa sem esquivas fica em 0,14 m; um blend de 0,16 s ainda dá 0,279 m; dar ao
`Roll` a mesma folga não muda nada. Não afrouxei o teste nem mexi no runtime para passar. **Decisão do
responsável** (ver o handoff).

## 6. Limitações

- Nenhum playtest. Tudo acima é captura automática e leitura de quadros pelo agente.
- Torção do antebraço: a pronação/supinação das capturas CMU (osso `LeftHand` do BVH) não é usada; a mão segue o
  antebraço com a torção da mão relaxada.
- Malha: com os braços afastados, a cavidade escura entre túnica e manga na axila (IMP-M21, herdada do encaixe
  MakeHuman) aparece mais em três-quartos ([13](releases/evidence/agi-motion-m6.1/capturas/13_close_axila_m6_x_m61.jpg));
  é da roupa, não do movimento.
- Emendas de loop herdadas da M6 nos clipes de guarda (100STYLE): 9,5–13° nas laterais, 29° no `Run_Bwd_Loop` (uma
  janela nova falhou na análise de passada do motor e foi revertida).
- A referência neutra do CMU 127 vem de 0,8 s de caminhada que já acelera; a do CMU 9 é o repouso do esqueleto.
- Salto em corrida teatral (captura de parada) e sprint de outra pessoa: ver §3.
- O teste §3 do personagem falha (§5).
