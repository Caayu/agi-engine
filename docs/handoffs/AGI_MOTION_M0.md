# AGI Motion — fundação matemática (M0)

Base: `58ff410` (`main` no início). Trabalho isolado em `codex/agi-motion-m0`;
não integrado à `main` nem declarado como versão da engine.

## Decisões

- Reutilizar `Vec3`, `Quat` e `Mat4`. `Affine3x4` guarda três linhas de quatro
  floats (48 bytes) e a última linha implícita; multiplica pai × filho sem
  materializar matrizes 4×4. A conversão para `Mat4` ocorre só na borda.
- `fromTrs` usa a convenção existente: armazenamento row-major, vetor-coluna,
  `T * R * S`. A inversa afim devolve falha para singularidade ou resultado
  não finito e preserva a saída nessa condição. Não decompõe matriz composta:
  escala não uniforme sob rotação pode produzir cisalhamento.
- `Quat::nlerp` escolhe o hemisfério curto e normaliza o resultado. É uma opção
  barata para chaves unitárias quando velocidade angular variável é aceitável;
  `Quat::slerp` continua disponível para velocidade angular uniforme.
- O código novo usa C++ escalar sem intrínsecos x86. A `scene::Transform`
  existente usa SSE2 e não foi alterada; portar a engine inteira a ARM64 é
  trabalho separado. Ozz orienta a futura organização de dados e medição,
  sem dependência ou cópia de sua implementação nesta etapa.

## Limites e M1

Não há skeleton, pose buffer, clip, sampling, blend de múltiplas poses, skinning,
renderer, IK ou integração de IA. Chaves não finitas ou quaterniões não unitários
não são entradas suportadas para `nlerp`; `fromTrs` normaliza a rotação por meio
de `Quat::toMat4`. A inversa usa limiar absoluto de determinante `1e-8`.

M1 deve definir a representação de joints e pais em ordem topológica, layout
contíguo de transforms locais e modelos afins, invariantes de importação de
bind pose e inverse bind, e um caminho escalar de referência antes de avaliar
SoA/SIMD por x86-64 e ARM64 com workloads de rigs representativos.

## Verificação

`tools/agi.ps1 -Target agi_motion_math_tests -Test '^agi_motion_math_tests$'`
no preset `dev` (Release): 1/1 passou. O teste compara TRS, composição e
inversa com `Mat4` em 64 configurações determinísticas e cobre rotação
antipodal. A primeira configuração CMake falhou com MSVC `C1902` no teste
do compilador; configurar `CMAKE_CXX_FLAGS_DEBUG=/Z7 /Ob0 /Od /RTC1` no
diretório de build isolado resolveu. Não houve campanha de benchmark, teste
ARM64 ou validação global.
