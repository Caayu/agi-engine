# AGI Motion — Animation Sampling (M2)

Base: M1 `e3d28aa`, branch/worktree isolada `codex/agi-motion-m0`. Sem merge,
push, tag ou alteração da árvore principal.

## Contratos

- `AnimationClip` é construído para um `Skeleton` e depois expõe apenas leitura.
  Tracks usam **índices runtime** do esqueleto, não índices do arquivo original.
  Translação, rotação e escala têm arrays contíguos de chaves por canal e
  intervalos por joint; canais ausentes usam o valor correspondente da bind
  pose. Um clip pode ser compartilhado por várias `Pose`.
- Duração: segundos finitos e estritamente positivos. Timestamps de cada
  canal: finitos, em `[0, duração]`, estritamente crescentes. Uma chave é
  constante em toda a duração; zero chaves significa bind. Antes da primeira
  chave e depois da última, mantém-se o valor da ponta. Chaves não precisam
  existir em `0` ou na duração.
- `Clamp` limita o tempo a `[0, duração]`. `Loop` usa módulo em `[0, duração)`:
  tempo exatamente igual à duração volta a zero; tempo negativo também se
  repete. Tempo não finito é recusado. Translação e escala usam interpolação
  linear; rotação usa `Quat::slerp` pelo caminho curto, com chaves normalizadas
  ao construir o asset. Não há interpolação cíclica entre a última e a primeira
  chave: a descontinuidade no wrap fica explícita para o autor do clip.
- Valores não finitos, quatérnions nulos, escalas singulares e chaves
  repetidas/fora de ordem são recusados na construção. Se uma escala
  interpolada cruzar singularidade (inclusive troca de sinal), `sample`
  retorna `InvalidResult`; não corrige ou salta a escala. O chamador pode
  escolher outro tempo ou clip.
- Cada esqueleto construído recebe uma identidade de processo. Cópias do
  mesmo esqueleto preservam essa identidade. `Pose` e `AnimationClip` guardam
  esse valor; `sample` confere clip/esqueleto/pose uma vez na entrada e
  `evaluate` confere pose/esqueleto. Rigs diferentes de mesmo tamanho são
  recusados. A identidade não é formato de arquivo nem persiste entre execuções.
- `Pose::models()` devolve vazio até uma avaliação bem-sucedida. `setLocal`,
  `resetToBind` e `sample` invalidam modelos anteriores. Falha durante
  composição pode deixar bytes parciais internos, inacessíveis por `models()`;
  spans obtidos antes de editar a pose não podem ser retidos após edição.

## Limitações e M3

O caminho escalar é a referência para futuras otimizações. `sample` e
`evaluate` não alocam. Sampling valida cada local uma vez; `evaluate` aproveita
essa validação quando a pose não foi editada depois. Edições por `setLocal`
exigem nova validação. Tracks
esparsas ainda percorrem todos os joints para preencher bind; medir workloads
reais antes de mudar o layout. O limiar absoluto `1e-8` do M0/M1 continua
como limitação numérica a investigar para rigs com escala extrema.

M3 pode introduzir avaliação de múltiplas poses e blending com pesos validados,
mantendo o sampler e o avaliador escalar como oráculos. Definir primeiro o
contrato de extrapolação de peso, normalização de rotações e recuperação de
escalas singulares. Nenhum blending, compressão, SIMD, skinning, IK, importador
ou integração com a engine foi implementado no M2.

## Verificação

`agi_motion_sampling_tests` cobre casos analíticos, ordem runtime, tracks
ausentes e de uma chave, slerp antipodal, clamp, loop, tempos inválidos,
incompatibilidade de rigs, escala interpolada singular e ausência de alocação
em sample/evaluate. `tools/agi.ps1 -Target
agi_motion_math_tests,agi_motion_skeleton_tests,agi_motion_sampling_tests
-Test '^agi_motion_(math|skeleton|sampling)_tests$'` no preset `dev`
(Release): **3/3 passaram**. Sem campanha de benchmark, teste ARM64 ou gates
globais.
