# Investigação — regressões > 5% na primeira medição "after" (`4951999`)

Triagem da metodologia: mediana > 5% pior. A/B intercalado Release (5 rodadas,
`ab_comparison.csv` em `superseded-4951999/`) apontou:

| Workload | before | `4951999` | Hipótese |
| --- | ---: | ---: | --- |
| `physics.broadphase_128` | 12,20 µs | 13,20 µs (+8,2%) | Laço interno reindexa `bodies[i]` e `worldBounds[i]` (o v0.2 também; diferença de geração de código após trocar `std::vector` por `std::span`/ponteiro de scratch) |
| `physics.world_ccd_barrage_48` | 24,20 µs | 25,50 µs (+5,4%) | `markPoseDirtyAt` monta o handle (2 leituras: `denseToSlot` + geração) antes de olhar a flag, por corpo e por substep de CCD (até 16) |

Correções (sem mudar resultados — golden test bit-exato continua passando):
1. Broadphase: `hasFiniteMass()` e a AABB de `i` içados para fora do laço `j`;
   mesmos pares na mesma ordem.
2. `markPoseDirtyAt`: lê `slotIndexAt(i)` e testa a flag antes de construir o handle.

Três processos intercalados por variante (mediana, µs):

| Variante | `broadphase_128` | `ccd_barrage_48` | `broadphase_512` | `broadphase_1024` |
| --- | --- | --- | --- | --- |
| before (`f349e3c`) | 11,80 / 12,10 / 12,20 | 24,00 / 24,30 / 24,40 | — | — |
| `4951999` | 13,20 / 13,10 / 13,30 | 24,90 / 25,10 / 36,30¹ | 378,60 / 382,05 | 1.572,40 / 1.573,15 |
| candidata | 10,80 / 10,90 / 11,10 | 23,45 / 23,90 / 23,75 | 336,55 / 334,75 | 1.406,80 / 1.405,05 |

¹ amostra isolada lenta (interferência do ambiente; não atribuída).

As duas hipóteses são compatíveis com os resultados, mas o assembly não foi
comparado; não se alega causalidade além do A/B. `scene.find_entity_by_name_512`
(+9,4% só em Distribution sequencial; −1,2% no A/B Release) foi reexaminado no
A/B final (ver encerramento).
