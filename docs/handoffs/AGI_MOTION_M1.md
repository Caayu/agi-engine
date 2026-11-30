# AGI Motion — fundação esquelética (M1)

Base: M0 `803930d` na worktree isolada `codex/agi-motion-m0`. Sem integração
à `main`, versão declarada, push ou tag.

## Contratos

- `Skeleton::build` recebe joints em qualquer ordem, com pais referidos por
  índice da entrada. `kNoParent` marca raiz. Múltiplas raízes formam uma
  floresta válida, útil para criaturas e modelos articulados. Índices inválidos,
  ciclos e transforms inválidos são recusados; a construção só publica o
  esqueleto completo.
- O armazenamento runtime é contíguo e reordenado em largura: pai antes de
  filho, raízes primeiro, `levelOffsets` para delimitar níveis. `sourceIndices`
  mapeia índice runtime para índice da entrada. A pose usa exclusivamente a
  ordem runtime; o chamador faz a conversão na borda.
- `LocalTransform` é joint → pai, com `T * R * S` e vetor-coluna. Em cada raiz,
  pai é o espaço do esqueleto. `Pose::evaluate` compõe
  `model[j] = model[parent] * local[j]`; `model` mapeia joint → esqueleto.
- `bindLocal` é imutável no esqueleto. `inverseBind[j]` é a inversa do `model`
  da bind pose e mapeia esqueleto → joint de bind. Assim,
  `bindModel[j] * inverseBind[j]` é identidade. Não há matriz de mundo da entidade
  nem inverse bind importada nesta etapa.
- Cada `Pose` possui vetores contíguos separados de transforms locais (40 B/joint)
  e matrizes modelo (48 B/joint). `evaluate` é o caminho escalar de referência,
  sem alocações, com acesso sequencial e leitura de pai anterior. O esqueleto
  guarda pais (4 B), bind locals (40 B), inverse bind (48 B) e mapa de índices
  (4 B) por joint, mais offsets de nível. Dados são compartilháveis por leitura;
  cada instância tem sua própria pose.

## Limitações e M2

O limiar absoluto de determinante `1e-8` de `Affine3x4::tryInverse` é uma
limitação numérica a investigar: pode rejeitar rigs em escalas muito pequenas
mesmo quando matematicamente inversíveis. A checagem local também o usa. Não
alterar esse contrato global sem análise de escala e erro. O modelo afim retém
cisalhamento produzido por escala não uniforme e rotação; não é decomposto.
`evaluate` rejeita locals inválidos antes de escrever, mas overflow durante a
composição pode deixar modelos parciais; após `false`, nenhum modelo deve ser
consumido. Pose e esqueleto de mesmo tamanho, porém de rigs diferentes, não
são distinguidos por identidade: o chamador deve manter o pareamento.

M2 deve definir assets de clip e amostragem de tracks por índice runtime,
com tempos validados, gaps preenchidos pela bind pose e um oráculo escalar.
Medir rigs variados antes de escolher SoA/SIMD ou execução paralela por nível.
Sem sampling, blending, skinning, IK ou integração com a engine em M1.

## Verificação

`tools/agi.ps1 -Target agi_motion_math_tests,agi_motion_skeleton_tests -Test
'^agi_motion_(math|skeleton)_tests$'` no preset `dev` (Release): **2/2 passaram**.
`agi_motion_skeleton_tests` contém oráculos analíticos de hierarquia,
bind/inverse bind, escala assinada e não uniforme, cisalhamento, entradas
inválidas e contador de alocações durante `evaluate`. O teste do M0 permanece.
Sem campanha de benchmark, teste ARM64 ou gates globais.
