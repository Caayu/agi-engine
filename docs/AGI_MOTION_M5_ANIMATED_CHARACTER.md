# AGI Motion M5 — personagem animado no jogo

Branch isolada `claude/agi-motion-rigged-import-61bd9b`, a partir de `codex/agi-motion-m0` (`ded7fe8`, M0–M4B.3) com a `main` atual fundida (`cb5ae6e`: v0.6.7D, R1, R2). Nada integrado à `main`; aguarda revisão independente e aprovação manual. Handoff compacto: [AGI_MOTION_M5](handoffs/AGI_MOTION_M5.md). Evidências: [evidence/agi-motion](releases/evidence/agi-motion/README.md).

**Sensação de movimento, naturalidade e combate só se validam jogando: nenhum playtest humano foi feito.** O que segue é o que o código faz e o que foi medido.

## 1. O que existe

| Etapa | Peça | Onde |
| :-- | :-- | :-- |
| 1. Importação | glTF 2.0/GLB com pele: hierarquia, `JOINTS_0`/`WEIGHTS_0`, inverse bind, TRS, clipes LINEAR, várias malhas e materiais, RH→LH, recusa explícita do que não é suportado | `engine/include/agi/assets/GltfSkinnedModel.hpp`, `engine/src/assets/GltfSkinnedModel.cpp` |
| 2. Skinning | referência escalar (paleta, matriz misturada, normal por cofator, bounds conservadores) e kernel de compute D3D12 equivalente | `engine/include/agi/motion/Skinning.hpp`, `shaders/Skinning.hlsl`, `engine/src/renderer/SkinnedMesh.cpp`, `Renderer::renderScene(..., skinned)` |
| 3. Runtime | `CharacterAnimator`: idle, caminhada, trote, corrida, troca de andadura, taxa de reprodução pela velocidade do controller, continuidade, esquiva pelo relógio do gameplay | `engine/include/agi/motion/CharacterAnimator.hpp` |
| 4. Jogo | o jogador em 3ª pessoa é um humano MakeHuman vestido e texturizado, animado; vitrine de quatro habitantes no mesmo asset | `sandbox/src/motion/AnimatedCharacter.*`, `sandbox/src/motion/VillageMotion.*`, ganchos no `VillageApp` |
| 5. Contratos | locomoção, combate, esquiva, defesa, conjuração, camadas, equipamento, proporções, LOD | §6 abaixo |

Reaproveitado sem mudar: `Skeleton`, `Pose`, `AnimationClip::sample`, `PoseBlender::two`, `AnimationTransition` (o comentário do contrato agora diz que o destino pode ser reconstruído entre `advance()`s, o que o código já fazia). Não foram tocados: compressão (AMQ2), `JointMask`, aditivos. O commit de recorte alfa `0013a81` do First Playable foi trazido por cherry-pick (`b73fc7b`), sem tocar aquela branch: cabelo, barba e cílios do MakeHuman precisam dele.

## 2. Importação (Etapa 1)

- **Semântica glTF 2.0:** o transform do nó da malha skinned é ignorado; paleta = `skeletonRoot × model[j] × inverseBind[j]`, com `skeletonRoot` = transform global dos ancestrais não-junta das raízes (todas as raízes precisam compartilhá-lo).
- **Coordenadas:** glTF é destro (+Y cima, +Z frente do modelo, +X a esquerda dele); a engine é canhota (+X direita). A importação espelha X (`x → −x`, `q → (x, −y, −z, w)`, `M → S·M·S`) e troca dois índices de cada triângulo: a mão direita continua direita e textos não saem espelhados. Unidade: metro. **O importador estático (`loadGltfModelData`) não converte e por isso desenha glTF espelhado** — registrado no backlog; não foi alterado aqui.
- **Recusados com mensagem** (nunca aproximados): `JOINTS_1`/`WEIGHTS_1`, morph targets, acessores esparsos, `STEP` e `CUBICSPLINE`, ancestral do esqueleto animado, nó não-junta entre juntas, malha estática no arquivo com pele, segunda pele, extensão obrigatória que não seja `KHR_texture_transform`, peso negativo/não finito/fora do intervalo de juntas, soma de pesos fora de 1 ± 1 % (dentro disso: renormalizada e contada), inverse bind singular, projetivo ou não finito, matriz de nó com cisalhamento, tempos não crescentes, duração zero.
- **Relatório** (`SkinnedImportReport`): vértices renormalizados, maior |Σw − 1|, slots de peso zero, e o desvio da pose de repouso contra a bind pose (CesiumMan e RiggedFigure: 2,1–2,2 m, porque o COLLADA2GLTF exporta repouso ≠ bind; o habitante: 0).
- **Asset imutável compartilhado × estado individual:** `SkinnedModelData` (e `CharacterAsset`, `SkinnedMesh`) são imutáveis e compartilhados; `Pose`, `CharacterAnimator`, paleta e `SkinnedMeshInstance` são de cada personagem.

## 3. Skinning (Etapa 2)

- **Referência CPU** (`motion::skinVertex`): matriz misturada `Σ wᵢ·Pᵢ` (sempre os quatro termos, em ordem), posição = matriz × ponto, normal = cofator(M)·n normalizada (exata sob escala não uniforme; coerente com o winding sob espelho; mistura degenerada mantém a normal de bind).
- **GPU** (`shaders/Skinning.hlsl`, cópia idêntica em `BuiltinShaders.hpp`, conferida por teste): uma thread por vértice, mesma aritmética, saída no layout `Vertex` de 48 B, então os passes de sombra e de cor usam os shaders de sempre e **o mesmo buffer deformado** (sombra coerente por construção).
- **Recursos:** `SkinnedMesh` (bind, influências, índices; upload bloqueante só na carga) compartilhado; `SkinnedMeshInstance` = um VB de saída por personagem (UAV + vertex buffer). Paleta na arena de upload do quadro. **Nenhum descritor de heap** (SRV/UAV de raiz), nenhum recurso criado por quadro, nenhum `waitForGpuIdle` no caminho de animação. Um único buffer por personagem é seguro com uma fila: a transição para `UNORDERED_ACCESS` ordena a escrita deste quadro depois das leituras do anterior. Destruição pela fila de retirada guardada por fence.
- **Culling antes de deformar:** personagem fora dos dois frustos não é deformado. Bounds: caixas por junta no espaço de bind, transformadas pela paleta (envolvem a malha deformada; folga medida 0,23–0,64 m).
- **Caminho estático preservado:** a lista skinned é desenhada depois das entidades, com o recorte alfa por material igual ao delas. `agi_tests`, `agi_asset_scene_tests` e o restante da suíte passam.

## 4. Runtime (Etapa 3)

`CharacterAnimator` (um por personagem, `update()` sem alocação):

- **Autoridade:** recebe do `CharacterController` só velocidade sobre o chão, se está no chão, se está esquivando e o progresso da esquiva. Nunca move o personagem, não atrasa nem enfileira comando; a esquiva aparece no quadro em que o gameplay a começa e some no quadro em que ele a encerra (cancelamento permitido = cancelamento na tela).
- **Pés plantados:** cada andadura é medida uma vez (`analyseGait`): a frente do modelo é deduzida do clipe (o pé apoiado desliza para trás num ciclo no lugar) e a velocidade de solo é a mediana do deslize do dedo apoiado. A taxa de reprodução é `velocidade / velocidade de solo`.
- **Uma andadura por vez:** a troca acontece no ponto de cadência equilibrada entre duas andaduras (média geométrica das velocidades de solo, histerese de 6 %), por crossfade de 0,25 s com fase sincronizada no contato do pé esquerdo. Misturas sustentadas de andaduras com tempos de apoio diferentes deslizavam até 32 % (medido) e foram abandonadas.
- **Abaixo da caminhada:** taxa mínima 0,55; abaixo disso a caminhada se dissolve no idle. Acima da corrida: taxa até 1,6, depois desliza.
- **No ar:** as pernas mantêm a passada (sem clipe de salto ainda).
- **Transições:** `AnimationTransition` com destino vivo (origem congelada → destino reconstruído a cada quadro). Falha em qualquer etapa mantém a última pose válida e conta em `debug().failures`.

### Velocidades dos clipes UAL (medidas no habitante)

| Clipe | Velocidade de solo | Passada por ciclo | Controller |
| :-- | --: | --: | :-- |
| `Walk_Loop` | 1,23 m/s | 1,65 m | — |
| `Jog_Fwd_Loop` | 6,82 m/s | 6,37 m | 4,6 m/s (padrão) → trote a 0,67× |
| `Sprint_Loop` | 10,54 m/s | 7,03 m | 7,6 m/s (Shift) → ainda trote, 1,11× |

Os clipes UAL são estilizados: o trote tem apoio de ~0,1 s e varre 0,63 m. Com as velocidades atuais do controller o jogador mostra o trote desacelerado (pés plantados, cadência menor que a natural) e a corrida aparece só acima de ~8,9 m/s (esquiva). **Julgar no playtest**; a alternativa é um clipe de corrida mais lento (UAL 2 ou autoria), nunca mudar a velocidade do gameplay pela animação.

### Esquiva

O runtime aceita um clipe de esquiva dirigido pelo progresso do gameplay (testado com `Roll`). No vilarejo ele está **desligado**: a esquiva dura 0,32 s e o `Roll` do UAL 1,47 s (4,6× acelerado seria falso). O traço curto aparece como a própria locomoção à velocidade do traço.

## 5. Jogo (Etapa 4)

- `agi_village` carrega `assets/characters/villager.glb` (53 juntas, 31 213 vértices, 49 652 triângulos, 9 submalhas, 1,94 m) e troca a cápsula pelo humano animado em 3ª pessoa. Arquivo ausente ou recusado: volta a cápsula, com aviso no log.
- **Frente visual:** para onde o corpo anda (locomoção livre); para onde a espada mira enquanto ela age (`SwordPhase` ≠ `Idle`); onde parou por último quando para. Giro visual rápido (~0,1 s para meia volta), sem atraso de input: a orientação e a mira do gameplay não mudam.
- **Vitrine:** à frente da chegada, um habitante parado e três em círculos, cada um na velocidade de solo da sua andadura (caminhada, trote, corrida), todos no mesmo asset, com GPU skinning. Só visual (sem corpo físico, sem regra).
- **Opções:** `--character ARQ`, `--no-character`, `--no-motion-showcase`, `--cpu-skinning`, `--capture-every N` (gravação). O painel `F1` ganhou a linha *AGI Motion* (estado, velocidade, andadura, fase, taxa, custo, caminho de skinning, falhas).
- **Asset:** `tools/art/mh_skinned.py` reaproveita `tools/art/mh_build.py` do First Playable sem modificá-lo (cópia byte a byte) e exporta o mesmo tipo de habitante **com esqueleto e pele**, mais os clipes do UAL retargetados offline (transferência de rotação no espaço do mundo entre posturas de referência alinhadas por direção dos ossos; só a pelve translada, escalada pela razão de altura do quadril). Como refazer: [tools/art/README_motion.md](../tools/art/README_motion.md). Licenças: [assets/LICENSES.md](../assets/LICENSES.md), seção AGI Motion.

## 6. Contratos para o RPG (Etapa 5)

Decisões que não fecham portas; nada disto está implementado além do que se diz.

1. **Locomoção.** `AnimatorInput` é o contrato: o gameplay dá velocidade, chão, ações e o relógio delas. Próximo: direção relativa à frente (strafe e ré) com clipes direcionais; inclinação do chão. A frente de cada asset é medida, não suposta.
2. **Ações de combate, defesa e conjuração.** Camadas por `JointMask` + `PoseBlender::maskedTwo`/`maskedWeighted` sobre a locomoção (tronco e braços na ação, pernas andando), e `AdditiveDelta` para reações. Cada ação é dirigida pelo relógio da regra que a possui (`SwordFighter`: fase e progresso de preparo/ativo/recuperação; conjuração: a fase do `ArcanaGame`), com janelas de clipe `[entrada, saída]` mapeadas a essas fases. O gameplay cancela; o animador sai no mesmo quadro (`AnimationTransition` a partir da pose visível).
3. **Esquiva.** Clipe com duração compatível (0,32 s) ou janela marcada do clipe mapeada ao progresso; o caminho já existe e está testado.
4. **Equipamento no esqueleto.** Anexo = junta + offset local; mundo = `mundo do personagem × modelToCharacter × skeletonRoot × model[junta] × offset`. Conflito a resolver com o dono: hoje a espada que colide (`BladeResolver`) é a que se desenha, no ponto de mira; prendê-la à mão exige que a pose da lâmina do gameplay venha da mão, ou IK da mão até a lâmina (fora do escopo).
5. **Proporções diferentes.** Mesma topologia (`game_engine`), repouso por personagem (cada habitante tem o seu). Hoje os clipes são retargetados offline por proporção; contrato futuro em runtime: canais de translação das juntas não-raiz substituídos pelo repouso do alvo e translação da raiz escalada pela altura do quadril (adaptação de proporção na mesma topologia, não retarget universal).
6. **Os cinco habitantes.** `mh_skinned.py` com a especificação de cada um gera o mesmo tipo de GLB; cada um vira um `AnimatedCharacter` com idle (e, quando andarem, locomoção). Os GLB posados do First Playable saem.
7. **AGI Forge.** Entregar GLB dentro do subconjunto aceito, com os nomes que `CharacterAssetConfig` procura (clipes de idle e andaduras; juntas de contato dos pés). Esse struct é a interface.
8. **LOD de animação.** Já: culling antes do skinning. O animador aceita `dt` arbitrário com continuidade (testado: 2×1/120 s = 1×1/60 s), então atualizar personagens distantes a cada N quadros é só acumular `dt`. Próximos: skinning só de visíveis (feito), máscara de juntas para dedos e rosto ao longe, dispatch único para várias instâncias.

## 7. Medições

Ryzen 7 5800X (8C/16T), AMD Radeon RX 7700 XT, Windows 11, MSVC 19.44, preset `dev` (Release, contador de alocações ligado). `agi_motion_skinning_bench --frames 300`, duas execuções; mediana por quadro (faixa das duas execuções quando diferem). Saída bruta: [bench-run1](releases/evidence/agi-motion/bench-run1.txt), [bench-run2](releases/evidence/agi-motion/bench-run2.txt). Cena vazia além dos personagens, culling desligado. Uma máquina, sem A/A formal: indicativo, não baseline.

| Personagens (mesmo asset, 31 213 vértices) | 1 | 8 | 32 |
| :-- | --: | --: | --: |
| Amostragem (2 clipes por personagem), µs | 11–18 | 79–148 | 467–528 |
| Mistura de poses, µs | 2,6 | 21–27 | 108–111 |
| Hierarquia (`Pose::evaluate`), µs | 2,5 | 21–28 | 113–117 |
| Paleta, µs | 0,9 | 7–11 | 42–44 |
| Animação completa do personagem (`update`), µs | 26–45 | 199–200 | 773–1 287 |
| Skinning **GPU** (dispatches), µs GPU | **6,2** | **27** | **98–101** |
| Skinning **CPU** (referência), µs CPU | 1 009 | 9 338 | 37 737 |
| `renderScene` CPU, caminho GPU (paletas + dispatches + gravação), µs | 13,5 | 56 | 302 |
| Passe de sombra / de cor, caminho GPU, µs GPU | 25 / 20 | 110 / 132 | 412 / 437 |
| Passe de sombra / de cor, caminho CPU, µs GPU | 72 / 43 | 480 / 462 | 1 804 / 1 837 |
| Upload por quadro, caminho GPU / CPU | 2,5 KB / 1,5 MB | 20 KB / 12 MB | 80 KB / 48 MB |
| Alocações no `update` + `renderScene` | 0 | 0 | 0 |

Memória: asset compartilhado 24,2 MB de RAM (≈18 MB são as imagens decodificadas, mantidas depois do upload) e 22,8 MB de VRAM (malha de bind + texturas RGBA8); por personagem 41 KB de RAM (animador, poses, paleta) e 1,43 MB de VRAM (VB deformado). Leitura: o skinning GPU custa ~160× menos que a referência CPU e não engorda os passes; o caminho CPU lê os vértices da memória de upload e deixa a sombra ~3× mais lenta. O custo dominante na CPU é a amostragem escalar (`AnimationClip::sample`, busca binária por canal), não a GPU.

Corretude medida: paridade CPU×GPU 2,5e-7 m (posição) e 2,2e-7 (normal); a mesma cena com `--cpu-skinning` difere em 4 de 921 600 pixels (máx. 10/255); bind pose reconstruída das inverse bind a 5e-7 m; espelho RH→LH comuta com o skinning exatamente; bounds nunca excedidos (folga 0,23–0,64 m).

## 8. Limites, problemas e oportunidades

- **Espada flutuante** em 3ª pessoa: o corpo é animado, a lâmina continua no ponto de mira (ver contrato 4).
- **Trote estilizado** a 0,67× nas velocidades do controller (ver §4). Corrida só aparece acima de ~8,9 m/s.
- **Deslize residual** medido: mediana ≤ 8 % da velocidade (caminhada), 6 % (trote), 3 % (corrida); p95 alto nos instantes de contato e saída do pé. Sem IK de pé.
- **Sem agachar, saltar, cair, nadar** (o UAL tem clipes para alguns; não importados).
- **Sem strafe nem ré:** o corpo vira para onde anda.
- **Esquiva sem clipe próprio** (ver §4).
- **Costura do ombro** (pequeno furo escuro onde túnica e manga se encontram), herdada do encaixe MakeHuman do First Playable.
- **Torção dos ossos** não alinhada no retarget (só direção); antebraços e pulsos vêm do UAL como estão.
- **Importador estático espelha glTF** (§2): os habitantes estáticos do First Playable e qualquer GLB estático aparecem espelhados.
- **ASan:** o preset `asan` padrão (`/fsanitize=address /Zi /EHsc`) configurou e compilou nesta worktree sem C1902, e a suíte inteira passou (68/68; os 13 testes Motion também isolados). O C1902 relatado pelo Codex **não se reproduziu**, mas a causa não foi identificada: continua pendência até alguém mostrar o porquê.
- **Fonte dos dados de arte temporária:** os dados MakeHuman e o UAL estão em scratchpads; refazer o GLB exige baixá-los de novo (URLs no README de arte).
