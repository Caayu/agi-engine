# Performance — v0.6.6 contra v0.6.5 nos cenários que já existiam

Comparação de fechamento, com controle A/A. Pergunta: os cenários que **não**
usam nada da v0.6.6 (caixas e esferas, sem juntas, sensores, formas novas nem
varredura) ficaram mais lentos? Resposta curta: ficaram, em dois pontos, e
foram corrigidos antes da integração; o que restou está dentro do controle,
exceto uma zona registrada no backlog (P34).

## Método

- Binário: `agi_benchmarks`, preset `bench` (Profiling, MSVC 19.44.35228, sem
  LTO nem PGO). **Base** = `ee49e84` (v0.6.5) compilada num worktree temporário
  com o mesmo preset; **antes das correções** = `7ee6b2c` (último commit de
  código de física da milestone); **final** = o código integrado.
- Um processo por carga e por variante, intercalados e com a ordem girando a
  cada rodada; 9 rodadas (11 na segunda tabela). Estatística: mediana, entre
  processos, da mediana de cada processo. *Warmup*, amostras e semente são os
  padrões de cada carga.
- **Controle A/A:** a base roda duas vezes como variantes independentes. Uma
  diferença só é atribuída ao código se passar da diferença base × base da
  mesma carga na mesma rodada.
- Ambiente: Ryzen 7 5800X (8 núcleos, 16 threads), 32 GB, Windows 10.0.26300.
  Cada processo fixado nos processadores lógicos 14 e 15 com prioridade alta
  (`start /high /affinity C000`). Não controlado: frequência, temperatura,
  outros programas do responsável abertos (navegador). Durante parte da sessão
  outro trabalho ocupou cerca de 7 núcleos; as rodadas desse período tiveram
  A/A de até 13% e **não** são usadas aqui.

## Resultado consolidado (9 rodadas)

| Carga | Base (µs) | A/A | Antes das correções | Final |
| --- | ---: | ---: | ---: | ---: |
| `physics.narrowphase_sphere_sphere_500` | 26,10 | −3,1% | **+15,7%** | +2,3% |
| `physics.narrowphase_sphere_obb_500` | 53,70 | −2,2% | −1,1% | −2,8% |
| `physics.narrowphase_obb_obb_500` | 193,6 | −2,3% | +0,5% | +0,3% |
| `physics.broadphase_1024` | 161,7 | −0,4% | +3,2% | −3,5% |
| `physics.query_raycast_8192_x1000_v1` | 1110,7 | −2,5% | −0,4% | 0,0% |
| `physics.query_capsule_cast_8192_x1000_v1` | 1557,5 | −0,3% | +0,9% | +3,1% |
| `physics.query_overlap_sphere_8192_x1000_v1` | 1879,9 | −3,3% | −1,7% | −1,8% |
| `physics.world_open_world_8192_v1` | 5036,9 | +1,9% | +1,7% | −0,4% |
| `physics.world_pyramid_stack_66` | 444,4 | +5,8% | +4,4% | +2,5% |
| `physics.world_mixed_arena_160` | 87,45 | −15,2% | −10,7% | −17,7% |
| `physics.world_ccd_barrage_48` | 23,65 | −8,7% | **+15,6%** | −5,1% |

Nas três últimas linhas o próprio controle se moveu (5,8% a 15,2%): algo
perturbou a primeira variante naquele trecho. Contra a segunda execução da
base, o final fica em −3,1% (pirâmide), −2,9% (arena) e +3,9% (barragem), tudo
dentro do controle. A barragem e a narrowphase foram medidas de novo numa
rodada limpa:

| Carga (11 rodadas) | Base (µs) | A/A | Antes das correções | Final¹ |
| --- | ---: | ---: | ---: | ---: |
| `physics.world_ccd_barrage_48` | 22,00 | −1,6% | **+23,0%** | −4,8% |
| `physics.narrowphase_sphere_sphere_500` | 25,10 | −0,4% | **+15,9%** | +5,2% |
| `physics.narrowphase_sphere_obb_500` | 52,50 | −0,2% | −3,0% | +4,4% |
| `physics.narrowphase_obb_obb_500` | 188,9 | −0,9% | −0,6% | +2,2% |

¹ Binário com as quatro correções abaixo; o final difere dele só por um
`constexpr` sem efeito no código gerado.

## As duas regressões, como foram achadas e o que eram

Bisseção por commit de código (7 rodadas por variante, mediana em µs):

| Carga | v0.6.5 | 6.6A | 6.6B | 6.6C | 6.6D | 6.6E |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `narrowphase_sphere_sphere_500` | 26,4 | 27,7 | 27,6 | 27,7 | **31,5** | 31,6 |
| `world_ccd_barrage_48` | 23,2 | 23,1 | 23,6 | 23,1 | **26,4** | 28,0 |
| `world_mixed_arena_160` | 76,8 | 76,9 | 76,1 | 76,4 | 78,7 | 81,6 |

1. **Esfera × esfera, +16%.** `Narrowphase::collide` ganhou, no ramo do
   composto, um vetor local de 16 `ContactManifold` (≈ 6 KB). O quadro da
   função passou de uma página e toda chamada pagava uma sonda de pilha,
   também a de duas esferas. **Correção:** o ramo virou a função
   `collideDeepest`, fora de linha; o corpo comum das duas sobrecargas é
   embutido em cada uma.
2. **Barragem de CCD, +16% a +23%** (48 esferas rápidas, ≈ 4 subpassos por passo). Os
   três µs a mais estavam fora das zonas do profiler. Contadores de ciclo por
   fase, num worktree descartável, apontaram os dois laços por corpo
   (integração de forças +15,6%, integração de poses +12,0%); os dois chamam
   `RigidBody::updateWorldInertia`. O assembly mostrou a causa: na v0.6.5
   `Mat3::fromQuat` era embutida ali; a 6.6D pôs um segundo uso dela no mesmo
   arquivo (o caminho de casco e composto) e o compilador passou a chamá-la,
   com as matrizes indo e voltando pela memória, para todo corpo.
   **Correção:** o caminho das formas foi para `CollisionShapes::worldInvInertia`,
   noutro arquivo; `updateWorldInertia` voltou a ter as mesmas três chamadas
   da v0.6.5 (`sqrtf` e dois produtos), conferido por `dumpbin /disasm`.
3. De passagem: os casos de cápsula saíram das funções inline de
   `Collider.hpp` (`computeWorldAABB`, `minCharacteristicRadius`,
   `computeVolume`), que voltaram ao tamanho que tinham com dois tipos.

Nenhuma das correções muda um valor calculado: os cinco golden hashes
continuam os da v0.6.5 e a matriz de fechamento foi refeita depois delas.

## O que restou (backlog P34)

- **Zona de narrowphase dentro do passo, cenas de caixas:** +5% a +15%
  conforme a rodada (arena 9,2 a 9,6 → 10,1 a 10,7 µs; mundo aberto de 8.192
  corpos 721 a 746 → 787 µs; pirâmide 46 a 50 → 50 a 51 µs). No tempo total do passo fica
  dentro do controle. Hipótese, não medida: a direção de suporte da guarda de
  emenda é normalizada a cada par de caixas (6.6A) e `addManifold` deixou de
  ser embutida (6.6D).
- **Esfera × esfera:** +2% a +5% (≈ 1 a 3 ns por par), no limite do controle;
  apareceu na 6.6A (+4,5% a +4,9% na bisseção), com o parâmetro de gravidade
  da narrowphase.

Sem campanha de cauda (P95/P99): só medianas. O gate de cauda continua adiado
por exceção desde a v0.3.

## Reprodução

```powershell
git worktree add --detach build/worktrees/base-v065 ee49e84
```

Em cada árvore, `.\tools\agi.ps1 -Preset bench -Target agi_benchmarks`; depois
um processo por carga e variante, por exemplo:

```powershell
cmd /c start "" /b /wait /high /affinity C000 build\bench\benchmarks\agi_benchmarks.exe --filter physics.world_ccd_barrage_48 --json build\results\run.json
```

Lê-se `medianUs` de cada JSON; a tabela é a mediana entre processos.
