# v0.4 — Scalable Physics: plano técnico

**Status: proposta; nada desta fase foi implementado na v0.3.0.** Começa a
partir do encerramento da [v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md) e da
campanha de fechamento
[`benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/final/`](../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/README.md)
(commit `9277781`). Revisado no fechamento da v0.3.0 (seções 1, 4, 5 e 7).

## 1. Problema medido

Depois da v0.3, identidade, sync, alocações e transformações deixaram de ser
gargalos. O custo dominante da física passa a ser a **broadphase quadrática**
(`computeBroadphasePairs` testa todos os pares i < j):

| Workload (Release, campanha de fechamento) | Pares testados | Mediana |
| --- | ---: | ---: |
| `physics.broadphase_128` | 8.128 | 8,2 µs |
| `physics.broadphase_512` | 130.816 | 98,5 µs |
| `physics.broadphase_1024` | 523.776 | 0,38 ms |

≈ 0,74 ns por par. O fechamento da v0.3.0 manteve o algoritmo O(N²) e trocou
só o teste de AABB por comparações empacotadas (ADR 0006, Decisão 6): antes
eram ≈ 2,7 ns por par (1,41 ms a 1.024 corpos). A narrowphase caiu para
175,2 µs por 500 pares OBB e 24,7 µs por 500 pares esfera–esfera. O custo
continua quadrático: é o constante que mudou, não a escala. **Extrapolação (hipótese, não medida):** 8.192 corpos ⇒
33,5 M pares ⇒ ~25 ms por step, inviável para mundo aberto. O solver e a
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

0. **Instrumentação antes de estruturas.** A v0.3 foi fechada sem contadores
   de hardware (ETW/WPR e AMD uProf exigem administrador). Estruturas de
   broadphase são limitadas por cache; escolher entre SAP, grade e BVH sem
   contagem de misses repete a limitação. Providenciar uProf ou uma sessão WPR
   elevada é pré-requisito recomendado (decisão do responsável; não bloqueia os
   passos 1–2).
1. **Workloads primeiro** (como na v0.3): `physics.broadphase_open_world_{N}_v1`
   com N = 2.048/8.192/32.768, 90% estáticos, distribuição em células de terreno;
   `physics.world_open_world_{N}_v1` (step completo). Medir antes de mudar.
   Protocolo estacionário desde o início: warmup em tempo (milissegundos), não
   em poucas iterações, e ≥ 1.000 amostras por processo nos workloads que
   servirão de gate de cauda ([metodologia, seção 7](BENCHMARK_METHODOLOGY.md)).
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
- **Sensibilidade a layout de código.** No fechamento da v0.3.0, reescrever
  `Mat3::fromQuat` (cabeçalho usado pela física) deixou `physics.broadphase_*`
  de 5% a 12% mais lento sem tocar na broadphase, e o binário de `0f20e6a`
  mostrou +6% a +14% com a função idêntica deslocada 32 bytes
  ([evidência](releases/evidence/v0.3.0/closure/code-layout.md)); na v0.3 um
  scratch membro custou 10% por aliasing. O laço foi reescrito sem a cadeia de
  desvios, mas laços curtos com desvios dependentes de dado continuam sujeitos
  a isso (ver `scene.lookup_missing_*`).
  Cada passo da v0.4 precisa de A/B intercalado com controle A/A, e mudanças em
  cabeçalhos de matemática devem ser medidas contra toda a família `physics.*`.
- **Cópias de agregados.** `PhysicsWorld` ainda constrói `ContactManifold{}`
  por par e copia cada manifold (≈ 350 B) para `m_manifolds`; proxies e nós da
  nova broadphase devem ser PODs pequenos escritos no destino (regra da
  [ADR 0006](adr/0006-store-forwarding-and-redundant-state.md)).

## 6. Critérios de aceitação

Superset verificado, golden/oráculo atualizado com justificativa, zero alocação
estacionária, ≥ 5 repetições, P95/P99 investigados **contra um controle A/A**,
nenhuma regressão > 5% em `physics.world_*` existentes e relatório com curva
de escala por N.

## 7. Ordem de trabalho proposta e o que fica fora

| Ordem | Entrega | Critério de saída |
| ---: | --- | --- |
| 1 | Workloads de mundo aberto + oráculo quadrático como teste | Números "antes" arquivados com amostras brutas |
| 2 | Proxies com fat AABB alimentados pela lista de mudanças (ADR 0004) | Superset do oráculo em seeds registradas; zero alocação |
| 3 | SAP incremental | Curva por N; comparação com o oráculo em tempo |
| 4 | Árvore para estáticos (ou grade), se o SAP degradar nos workloads de mundo aberto | Idem; descartar a que perder |
| 5 | Ordem canônica de pares e regeneração documentada dos golden hashes | Trajetórias determinísticas entre execuções |
| 6 | Ilhas e sono por ilha | Nenhum despertar global em mundo majoritariamente parado |
| 7 | Raycast/consultas de volume sobre a estrutura | Paridade com o raycast O(N) atual |

Fora da v0.4: job system, SIMD de solver, CCD contínuo novo, gameplay, NPCs e
recursos gráficos. Oportunidades de CPU de render registradas no fechamento da
v0.3.0 (lista compacta de draws, ordenação por estado) pertencem à fase do
renderer, não a esta.
