# AGI Motion — Animation Blending (M3)

Base: M2 `66ff55f`, na mesma worktree/branch isolada `codex/agi-motion-m0`.
Sem merge, push, tag ou alteração da árvore principal.

## Contratos e decisões

- `PoseBlender::two` aceita peso B finito em `[0,1]`, sem extrapolação.
  Translação e escala são interpoladas linearmente; rotação usa `slerp` pelo
  hemisfério curto. Pesos `0` e `1` copiam exatamente o local correspondente.
- `PoseBlender::weighted` aceita lista não vazia de poses com pesos finitos e
  não negativos. A soma deve ser positiva; pesos nulos não contribuem, mas
  todas as entradas precisam ser válidas e compatíveis. Divide cada peso pela
  soma, então multiplicar todos os pesos pela mesma constante não muda o
  resultado além do arredondamento. Uma única entrada positiva é copiada
  exatamente. Entradas duplicadas são permitidas e somam influência.
- Para múltiplas rotações, escolhe como âncora a orientação de maior peso;
  empate usa quatérnio com sinal canônico e ordem lexicográfica. Normaliza
  cada entrada, alinha o hemisfério com a âncora, soma os quatérnios ponderados
  e normaliza o resultado. Essa média é simétrica na matemática real, mas a
  soma em ponto flutuante ainda pode variar ligeiramente com a ordem. Não é
  média geodésica e não equivale a `slerp` sequencial. O teste com rotações
  em três eixos mostra que mudar a ordem do `slerp` sequencial muda o resultado;
  a API ponderada usa o mesmo critério de âncora sob permutações.
- Dois `Pose` e o `Skeleton` precisam ter a mesma identidade de processo do
  M2. Inputs falhos ou locals inválidos são recusados, inclusive com peso
  zero. O destino deve ser uma `Pose` pré-alocada do mesmo rig; pode coincidir
  com uma entrada. Em erro, destino perde validade mesmo se for entrada.
- Escala interpolada cujo produto é singular pelo contrato M0 (`|det| <=
  1e-8`) é recusada. Não há clamp, mudança de sinal automática nem escolha de
  lado. Um vetor de quatérnios ponderados degenerado é recusado. O retorno
  distingue peso inválido/nulo, rig incompatível, input inválido, rotação e
  escala degeneradas e resultado não finito.
- Blend não aloca. Os buffers locais/modelo continuam pertencendo à pose de
  destino; `models()` permanece vazio até `evaluate` concluir. O blend marca
  falha antes de escrever o primeiro joint; mesmo após erro tardio, os locals
  parciais não podem ser avaliados nem expostos como modelos válidos. Uma nova
  operação bem-sucedida ou `resetToBind` recupera a pose. Leitura dos inputs
  e escrita do destino avançam por joint em ordem contígua.

## Limitações e M4

O caminho escalar é o oráculo para qualquer backend futuro. `weighted` usa
duas passagens sobre entradas por joint para escolher âncora e acumular, sem
scratch ou alocação; medir rigs e número de camadas reais antes de mudar o
layout. A média de quaterniões depende da escolha de âncora quando as
orientações estão amplamente separadas; uma média intrínseca requer decisão
matemática e custos próprios. O limiar absoluto `1e-8` herdado ainda deve ser
investigado em escalas extremas.

Para M4 (transições interrompíveis, máscaras e aditivos), preservar fontes
imutáveis durante cada blend; ao interromper uma transição, capturar a pose
local de saída em uma `Pose` separada antes de reutilizar o destino. Definir
se a máscara modifica pesos por joint antes da normalização e qual pose de
referência define o delta aditivo. Essas APIs e mecanismos não fazem parte de
M3. Também não há graph, state machine, compressão, SIMD, skinning, IK,
Motion Matching ou integração com a engine principal.

## Verificação

`agi_motion_blending_tests` cobre oráculos analíticos, extremos, continuidade,
antípodas, permutação de entradas, ordem de `slerp` sequencial, pesos nulos e
inválidos, rig incompatível, escala singular, recuperação e contador de
alocações. `tools/agi.ps1 -Target
agi_motion_math_tests,agi_motion_skeleton_tests,agi_motion_sampling_tests,agi_motion_blending_tests
-Test '^agi_motion_(math|skeleton|sampling|blending)_tests$'` no preset `dev`
(Release): **4/4 passaram**. Sem campanha de benchmark, teste ARM64 ou gates
globais.
