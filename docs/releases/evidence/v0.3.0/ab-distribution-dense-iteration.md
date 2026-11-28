# A/B Distribution — iteração densa e busca por nome (v0.3.0, `e7fbff1`)

Motivo: no before/after sequencial, `scene.iterate_dense_8192/32768` e
`scene.find_entity_by_name_512` pioraram > 5% em Distribution, mas não no A/B
intercalado Release. Cinco rodadas intercaladas (ABBA), mediana por processo, µs:

| Workload | Perfil | before (5 processos) | after (5 processos) | Mediana before → after |
| --- | --- | --- | --- | ---: |
| `find_entity_by_name_512` | Distribution | 490,35 / 509,80 / 507,25 / 504,95 / 519,95 | 519,55 / 537,80 / 529,20 / 539,90 / 535,95 | 507,25 → 535,95 (**+5,7%**) |
| `find_entity_by_name_512` | Release | 522,40 / 553,25 / 521,05 / 536,10 / 536,40 | 535,90 / 539,10 / 524,95 / 520,60 / 534,10 | 536,10 → 534,10 (−0,4%) |
| `iterate_dense_8192_v1` | Distribution | 10,70 / 11,35 / 12,60 / 12,05 / 11,30 | 10,70 / 13,00 / 11,20 / 12,10 / 12,80 | 11,35 → 12,10 (+6,6%) |
| `iterate_dense_8192_v1` | Release | 14,30 / 13,35 / 10,40 / 11,80 / 10,80 | 9,10 / 10,10 / 9,50 / 10,10 / 7,30 | 11,80 → 9,50 (−19,5%) |
| `iterate_dense_32768_v1` | Distribution | 45,90 / 31,70 / 33,35 / 34,10 / 31,50 | 46,20 / 45,10 / 51,30 / 43,35 / 47,30 | 33,35 → 46,20 (**+38,5%**) |
| `iterate_dense_32768_v1` | Release | 36,10 / 42,15 / 30,50 / 44,05 / 44,90 | 43,20 / 42,95 / 48,05 / 39,30 / 43,85 | 42,15 → 43,20 (+2,5%) |

Leitura: as duas pioras de Distribution são consistentes; em Release não se
reproduzem (ou se invertem). As duas percorrem o array denso de `Entity`
(144 B na v0.3, 152 B na v0.2). Distribution não tem os hooks de alocação
(alocador CRT direto) e o `SlotMap` cresce ×2 (o `std::vector` do MSVC, ×1,5),
então o bloco denso fica em outro lugar e outro alinhamento.
**Hipótese não comprovada:** posicionamento/alinhamento do bloco denso. Não
foram medidos endereços nem contadores de cache. Valor absoluto: +13 µs por
32.768 entidades (+0,4 ns/entidade); a 131.072 a iteração não piora.
Proposta (não implementada): alocar o denso alinhado a 64 B e medir de novo.
