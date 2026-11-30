# AGI Motion — M4A.1 Rotation Blend Continuity

Base P0: `7bb5455903e5db89d68af232ba21b59b5a195f8f`. Implementação: `896efe0f4a812a1dfd50aeb80c7cc19dd8e3791a`. Branch/worktree isolada: `codex/agi-motion-m0`. Escopo restrito ao blending ponderado de rotações; `PoseBlender::two` mantém SLERP.

## Decisão matemática e contratos

- A âncora anterior (pose de maior peso) trocava de hemisfério quando os pesos cruzavam. Um referencial fixo na bind pose eliminaria a troca, mas poderia levar +170° e -170° artificialmente à identidade. A média por matriz de Markley usa a covariância simétrica `A = Σ (w_i / Σw) q_i q_iᵀ`. O autovetor do maior autovalor minimiza a soma ponderada dos erros quadráticos de quatérnions, independe do sinal `q/-q` e da ordem matemática das poses.
- Diagonalização escalar de Jacobi 4×4, pivô máximo, até 32 passos e resíduo fora da diagonal até `1e-10`. Sem alocação; buffers na pilha. O sinal da saída é canonizado, portanto a continuidade garantida é da **rotação**, não dos quatro componentes assinados do quatérnion.
- Se a lacuna entre os dois maiores autovalores normalizados for `≤ 1e-6`, retorna `DegenerateRotation` e invalida a pose inteira. Nessa região não existe orientação principal estável e unívoca; pequenas variações podem cruzar a fronteira de validade. A convergência insuficiente também invalida. A escolha evita emitir uma pose aparentemente válida após falha parcial.
- Os contratos anteriores de pesos finitos/não negativos, soma positiva, entradas válidas, compatibilidade de rig e escalas não singulares permanecem. Entrada positiva única e extremos de peso preservam cópia exata. Desvios residuais de ordem são limitados ao arredondamento de ponto flutuante; não se promete resultado bit a bit idêntico em permutações ou arquiteturas.

Referência: Markley, Cheng, Crassidis e Oshman, *Averaging Quaternions*, Journal of Guidance, Control, and Dynamics 30(4), 2007; https://ntrs.nasa.gov/citations/20070017872 . A unicidade exige maior autovalor simples. Uma média globalmente contínua e unívoca para conjuntos arbitrários de rotações não é assumida.

## Evidência direcionada

- Correção de unidade M4A.2: a regressão original +170°, -170° e identidade media a **distância euclidiana entre vetores unitários**, não ângulo em radianos. Os valores brutos históricos permanecem **0,440735** (P0) e **0,0000883354** (M4A.1) para pesos `(.4501,.4499,.10)` versus `(.4499,.4501,.10)`; o passo máximo da varredura de 121 pesos era **0,000220845**, também distância euclidiana. Um teste adicional M4A.2 mede a orientação completa via `2 atan2(‖q₁∧q₂‖, |q₁·q₂|)`, independente de qualquer vetor escolhido: **0,0000883354 rad** entre os dois pesos e **0,000220845 rad** como passo máximo da varredura. A medição de P0 por ângulo de quatérnions não foi feita. Testes cobrem `q/-q`, permutações determinísticas, pesos extremos, rigs incompatíveis e empate/entorno degenerado identidade versus 180°.
- Testes direcionados de math, skeleton, sampling, blending e continuidade: **5/5 passaram** em Release. O teste dedicado de continuidade também passou após recompilação. Nenhum gate global foi executado.
- Benchmark A/B: 5 processos pareados por variante, ordem alternada, 120 amostras/caso, warmup de 25 ms, prioridade alta e afinidade CPU lógico 2; somente blend de quatro poses × 1000 personagens. Medianas e P95 abaixo em µs/personagem; números agregados são medianas dos cinco processos. P95 é descritivo com esta amostragem curta.

| Joints | Tracks | P0 mediana / P95 | M4A.1 mediana / P95 | Custo |
|---:|---|---:|---:|---:|
| 77 | esparsas | 5,6783 / 5,8379 | 8,6812 / 8,8937 | 1,529× |
| 77 | densas | 5,6101 / 5,9359 | 10,1936 / 10,6747 | 1,817× |
| 128 | esparsas | 9,4458 / 9,7356 | 14,4397 / 15,2649 | 1,529× |
| 128 | densas | 9,2957 / 9,6942 | 16,9843 / 17,6619 | 1,827× |

Alocações medidas no hot path: **zero** em todos os casos. O custo de 1,53–1,83× é material e fica registrado para uma futura otimização baseada em perfil; não foi ampliada a campanha P0 de 80 casos/24.000 amostras. Arquivos brutos, checksums, comandos e ambiente: `benchmarks/baselines/agi-motion-m4a1/ryzen-5800x-msvc-19.44/README.md`.

## Handoff M4A.2

Após aprovação, projetar transições interrompíveis, máscaras por joint e animações aditivas sem alterar a identidade/validade do rig e sem alocações no hot path. Definir política explícita do chamador para `DegenerateRotation` (por exemplo, preservar último resultado válido), pois nenhuma média por frame elimina a ambiguidade intrínseca. Preservar o caminho escalar como oráculo. Compressão, SIMD, paralelismo e integrações permanecem fora deste marco.
