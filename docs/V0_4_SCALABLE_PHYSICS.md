# v0.4 — Scalable Physics: plano técnico

**Status: proposta; nada desta fase foi implementado na v0.3.0.** Começa a
partir do encerramento da [v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md) e da
baseline `benchmarks/baselines/v0.3.0/ryzen5800x-rx7700xt/after/`.

## 1. Problema medido

Depois da v0.3, identidade, sync, alocações e transformações deixaram de ser
gargalos. O custo dominante da física passa a ser a **broadphase quadrática**
(`computeBroadphasePairs` testa todos os pares i < j):

| Workload (Release, v0.3.0 "after") | Pares testados | Mediana |
| --- | ---: | ---: |
| `physics.broadphase_128` | 8.128 | ~12 µs |
| `physics.broadphase_512` | 130.816 | ~380 µs |
| `physics.broadphase_1024` | 523.776 | ~1,55 ms |

≈ 3 ns por par. **Extrapolação (hipótese, não medida):** 8.192 corpos ⇒
33,5 M pares ⇒ ~100 ms por step, inviável para mundo aberto. O solver e a
narrowphase escalam com o número de **contatos**, não de corpos.

## 2. Objetivos

1. Broadphase com custo ~O(N + K) (K = pares sobrepostos) para N até 32.768
   corpos com distribuição de mundo aberto (maioria estática/adormecida).
2. **Superset exato** do oráculo quadrático: nenhuma colisão perdida em
   teleportes, remoções, mudança de tamanho, corpos acordando e CCD.
3. Determinismo: mesma sequência de operações ⇒ mesma lista de pares na mesma
   ordem (a ordem afeta Gauss-Seidel); documentar a ordem canônica.
4. Zero alocação em regime estacionário (manter o ganho da v0.3).
5. Ilhas de simulação para sono por grupo (evitar acordar o mundo).

## 3. Candidatos (avaliar experimentalmente; não escolher antes de medir)

| Estrutura | Prós | Contras | Hipótese a testar |
| --- | --- | --- | --- |
| Sweep-and-Prune (1 eixo, ordenação incremental) | Simples, cache-friendly, coerência temporal | Degrada com aglomeração no eixo escolhido | Bom até ~10⁴ corpos com estáticos separados |
| Grade uniforme / hash espacial | O(1) por inserção, ótimo para tamanhos parecidos | Tamanhos heterogêneos (terreno × projétil) | Bom para corpos dinâmicos pequenos |
| BVH dinâmica (AABB tree com fat AABBs) | Robusta a tamanhos variados, consultas de raio/volume | Rebalanceamento, mais código | Necessária para raycasts e magia de área |
| Árvore estática + dinâmica separadas | Estáticos (maioria) reconstruídos raramente | Duas estruturas | Combinação provável para TNV |

A v0.3 deixou pronto o que essas estruturas precisam: handles estáveis
(proxies podem guardar `BodyHandle`), lista de mudanças de pose (atualizar só
proxies que se moveram) e scratch reutilizável.

## 4. Passos

1. **Workloads primeiro** (como na v0.3): `physics.broadphase_open_world_{N}_v1`
   com N = 2.048/8.192/32.768, 90% estáticos, distribuição em células de terreno;
   `physics.world_open_world_{N}_v1` (step completo). Medir antes de mudar.
2. **Oráculo:** manter a broadphase quadrática como referência de teste; para
   seeds registradas exigir `pares(nova) ⊇ pares(oráculo)` e igualdade após o
   filtro AABB exato.
3. Implementar SAP incremental; medir; depois BVH dinâmica para estáticos; medir.
   Descartar a que não vencer nos workloads de mundo aberto.
4. Proxies atualizados pela lista de mudanças da v0.3 (ADR 0004); fat AABB com
   margem proporcional à velocidade × dt (cobre CCD discreto).
5. Ilhas: union-find sobre contatos persistentes; dormir/acordar por ilha.
6. Raycast e consultas de volume sobre a mesma estrutura (hoje O(N)).

## 5. Riscos e perguntas abertas

- Ordem dos pares muda ⇒ resultados do solver mudam; os golden hashes da v0.3
  precisarão de nova geração **documentada** (não silenciosa) ou de uma ordem
  canônica compatível.
- Teleportes grandes e criação em massa (streaming de células) podem custar
  reinserções em rajada; medir P99, não só mediana.
- Threads: a v0.4 continua com thread única; jobs ficam para a fase de runtime
  paralelo ([ADR 0002](adr/0002-profiler-publication.md) antes de jobs).

## 6. Critérios de aceitação

Superset verificado, golden/oráculo atualizado com justificativa, zero alocação
estacionária, ≥ 5 repetições, P95/P99 investigados, nenhuma regressão > 5% em
`physics.world_*` existentes e relatório com curva de escala por N.
