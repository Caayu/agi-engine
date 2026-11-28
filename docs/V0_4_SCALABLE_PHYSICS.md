# v0.4 — Scalable Physics

**Status: implementada em 2026-11-28** (branch `claude/v0.3.0-data-foundation`,
código nos commits `13e2484`…`d61094c`, versão declarada 0.4.0, sem tag e sem push).
Este documento descreve o que foi entregue (seções A–H). O plano técnico
escrito no fechamento da v0.3.0 segue **preservado** no fim ("Plano original").
Decisão de arquitetura: [ADR 0007](adr/0007-dynamic-aabb-tree-broadphase.md).
Continuidade: [handoff v0.4](handoffs/v0.4.0.md). Pendências medidas:
[Performance Backlog](PERFORMANCE_BACKLOG.md).

## A. O que mudou

| Área | Entrega |
| --- | --- |
| Estrutura espacial | `DynamicAabbTree` (BVH incremental: inserção SAH, rotações por altura, reconstrução SAH por limiar, consultas com pilha fixa e teste empacotado). Duas instâncias no `PhysicsWorld`: estáticos (caixa + 2 cm) e móveis (caixa gorda + previsão de velocidade) |
| Broadphase | Pares por descida árvore × árvore (móvel × móvel, móvel × estática); `BroadphaseMode::Auto` usa o laço quadrático empacotado abaixo de 256 corpos. Mesma lista e mesma ordem de pares da v0.3 |
| Consultas | `raycast` (com filtro), `overlapAabb`, `overlapSphere`, `overlapCapsule`, `overlapBox`, `sphereCast`, `capsuleCast`; predicados exatos públicos em `SpatialQuery` |
| Filtragem | `CollisionFilter` (categoria/máscara) em `RigidBody`, aplicado a pares e consultas; `QueryFilter` (tipos de corpo, corpo ignorado) |
| Integração | Fila de proxies por slot alimentada por criação, `getBodyMut`, `teleportBody`, `setCollisionFilter` e integração; remoção destrói a folha na hora; `updateBroadphase()` explícito |
| Validação | `agi_spatial_physics_tests` (oráculo quadrático e referências brute-force); modos da broadphase cruzados no teste de oráculo existente |
| Benchmarks | Workloads de mundo aberto (2.048/8.192/32.768), aglomerado denso, passo completo, consultas e streaming, todos com referência no mesmo binário |
| Demonstração | `agi_physics_demo` (seção E) |

## B. Escolha da estrutura

Árvore AABB dinâmica, separada em estática e móvel (justificativa e
alternativas na ADR 0007). Características do mundo que decidiram:

- **Maioria estática carregada em lote** (células): fica numa árvore que só
  muda quando o streaming muda; estática × estática nunca é examinado.
- **Tamanhos heterogêneos** (lajes de 32 m, casas, pedras de 20 cm): uma BVH
  se adapta; grade uniforme exigiria multi-célula ou hierarquia.
- **Distribuição irregular** (vilas densas, natureza esparsa): SAH concentra
  nós onde há objetos; SAP degrada quando muitos objetos se alinham num eixo.
- **Criação/destruição frequente**: inserção e remoção O(log N) sem
  reconstrução global; reconstrução SAH só após ¼ da árvore mudar.
- **Consultas** (raycast, áreas de magia, varreduras do character
  controller): a mesma estrutura atende pares e consultas.

## C. API e contratos

```cpp
PhysicsWorld world;                               // config().broadphaseMode = Auto
world.computeBroadphasePairs(pairs);              // == computeBroadphasePairsReference(pairs)
world.updateBroadphase();                         // aplica a fila (o passo já faz)
world.setCollisionFilter(body, {kCatPlayer, ~kCatGhost});

RaycastHit r  = world.raycast(origin, dir, 100.0f, QueryFilter{.ignoreBody = self});
usize n       = world.overlapSphere(center, 6.0f, results);          // exato, saída do chamador
ShapeCastHit h = world.capsuleCast(Capsule::upright(feet + up, 0.6f, 0.35f), move, dist,
                                   QueryFilter{.ignoreBody = self});  // distance, normal, point
```

- **Pares:** todo par cujas AABBs (intervalos fechados) se sobrepõem, com pelo
  menos um corpo de massa finita, aceito pelos dois filtros; ordenado por
  `(indexA, indexB)` densos. É a definição da v0.3 mais o filtro (que aceita
  tudo por padrão).
- **Consultas** veem o mundo no estado atual: corpos alterados desde o último
  `updateBroadphase()` são testados diretamente (custo linear na fila);
  removidos somem na hora; handles reutilizados nunca devolvem o ocupante
  antigo. Entradas inválidas (NaN, distância/raio negativo, direção nula,
  `maxDistance` infinito em casts) devolvem "sem resultado". Ordem da saída de
  sobreposição não especificada (determinística para a mesma sequência de
  operações).
- **Desempate:** raycast e casts escolhem a menor distância e, em empate
  exato, o maior índice denso (regra do laço linear da v0.3).
- **Casts:** só translação; a distância devolvida fica até ~0,1 mm (escala
  com as coordenadas) antes do contato; já encostado ⇒ distância 0
  (`startPenetrating` se sobrepondo, normal aproximada). Sem cast de caixa
  nesta versão (cápsula e esfera atendem o character controller).
- **Thread única**, como o resto da física. `noexcept` mantidos;
  `updateBroadphase()`/`computeBroadphasePairs()`/consultas de sobreposição
  podem alocar (crescimento), as demais não.

## D. Contratos preservados e diferenças

| Contrato | Situação |
| --- | --- |
| Golden hashes da v0.2.2 (narrowphase + 4 trajetórias, 4 perfis) | **Bit a bit iguais**, sem regeneração |
| Handles geracionais, remoção swap-and-pop | Preservados; o registro do proxy acompanha o índice denso |
| CCD (subpassos discretos), solver, narrowphase, warm start | Sem mudança de código; recebem a mesma lista de pares |
| Sono | Igual: corpos dormindo continuam formando pares/manifolds contra estáticos |
| Dirty state / sync com a cena (ADR 0004) | Igual; a fila de proxies é independente da lista de sync |
| Zero alocação estacionária | Preservada no passo e nas consultas (teste dedicado) |
| `raycast(origin, dir, max, ignore)` | Mesma assinatura e resultados; **diferença:** um corpo com `maskBits == 0` deixa de ser atingido pela consulta padrão |
| `PhysicsConfig` | Novo campo `broadphaseMode` (padrão `Auto`). Com `Auto` em mundos < 256 corpos as árvores ficam preguiçosas (nenhum passo as atualiza; consultas testam a fila, ≤ 256 corpos) |
| `RigidBody` | +8 B (`filter`): 248 B |

## E. Demonstração executável

```powershell
.\build\v040\sandbox\Release\agi_physics_demo.exe                      # 8x8 células, 800 dinâmicos
.\build\v040\sandbox\Release\agi_physics_demo.exe --cells 16 --props 150 --dynamic 4000 --no-vsync
.\build\v040\sandbox\Release\agi_physics_demo.exe --headless-steps 1200   # tempos por passo, sem janela
```

(Com outro diretório de build, troque `build\v040`.) Controles:

| Tecla | Ação |
| --- | --- |
| Botão direito + mouse, WASD, Espaço/Ctrl, Shift | Câmera livre (olhar, mover, subir/descer, rápido) |
| Clique esquerdo | Raycast do cursor: corpo atingido em amarelo, normal em laranja |
| 1 / 2 / 3 / 4 | Sonda no cursor: esfera, caixa orientada, cast de cápsula a partir da câmera, nenhuma (resultados em magenta / ciano) |
| Scroll | Raio da sonda (ou velocidade da câmera sem sonda) |
| F | Impulso radial nos corpos da sonda (acorda e empurra) |
| N / M | Modo de estresse: +N corpos caindo no cursor (`--stress-batch`, padrão 1000) / remover os lotes |
| T | Alternar broadphase árvores (Auto) ↔ força bruta O(N²), ao vivo |
| F1, Z / X | Mostrar árvore móvel / estática / nada; profundidade exibida (acima da altura: folhas próximas) |
| P, G, H, Home, Esc | Pausar, sombras, overlay, recriar mundo, sair |

O overlay (janela Win32 sobre a área da cena) mostra FPS, corpos por estado,
pares, candidatos, proxies atualizados/reinseridos, altura das árvores, tempo
do passo e de cada fase (perfis com profiler), tempo das consultas e o
resultado da sonda. Plataformas cinemáticas ficam acima dos props: perto do
chão elas prensam corpos contra estáticos (ver backlog P3).

## F. Resultados de performance

Comparação consolidada em
[`benchmarks/baselines/v0.4.0/`](../benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md):
Release, 5 processos por variante, `9277781` (antes) × `d61094c` (v0.4) ×
controle A/A; medianas das medianas por processo.

| Cenário | Antes / referência | v0.4 | Razão |
| --- | ---: | ---: | ---: |
| Broadphase uniforme densa, 1.024 corpos (workload da v0.3) | 375,5 µs | 149,3 µs | 2,5× |
| idem, 512 / 128 corpos | 97,8 / 8,1 µs | 68,3 / 8,2 µs | 1,4× / 1,0× |
| Mundo aberto, 2.048 corpos (10% dinâmicos em movimento) | 1,49 ms | 70,9 µs | 21× |
| Mundo aberto, 8.192 | 23,3 ms | 359 µs | 65× |
| Mundo aberto, 32.768 | 370 ms | 1,61 ms | 231× |
| Aglomerado denso, 4.096 (tudo se sobrepõe; custo segue K) | 5,99 ms | 2,94 ms | 2,0× |
| Passo completo, mundo aberto 8.192 (sem sono) | 24,9 ms | 4,56 ms | 5,5× |
| Passo completo, mundo aberto 32.768 | 1,13 s | 37,7 ms | 30× |
| 1.000 raycasts, 8.192 corpos | 255 ms | 1,01 ms | 252× |
| 1.000 sobreposições de esfera (r 5 m) / casts de cápsula (10 m) | — | 1,62 / 1,40 ms | — |
| Streaming: 256 props removidos + 256 criados + atualização | — | 151 µs (P95 1,79 ms) | — |

Escala da broadphase de mundo aberto: ×4 corpos ⇒ ×5,1 (2.048 → 8.192) e
×4,5 (8.192 → 32.768), contra ×16 da força bruta. Os mundos pequenos não
mudaram (`physics.world_*` existentes: −0,0% a +1,3%; narrowphase −0,5% a
−1,2%). Regressão registrada: `physics.body_churn_*` +3,6% a +31% (registro de
proxy por slot; backlog P9). Na demonstração (11,7 mil estáticos, 800
dinâmicos em repouso, 8 acordados), o passo fica em ~2,0 ms; dormir ainda
não remove trabalho da broadphase/solver (backlog P1).

**Medição, extrapolação, hipótese.** Os números acima são medidos nesta
máquina. "O(N + K)" é a característica do algoritmo, não uma garantia: num
aglomerado onde tudo se sobrepõe o custo segue K (≈ N²). A explicação do
solver mais lento no modo árvore (cache frio) é hipótese sem contadores.

## G. Validação

- `agi_spatial_physics_tests` (novo): árvore com 20 mil operações aleatórias,
  validação estrutural, consultas e segmentos contra força bruta,
  reconstrução SAH, inserção ordenada (limite AVL), caixas infinitas;
  broadphase contra o oráculo quadrático sob movimento, teletransporte
  grande, remoção + reutilização de slot, troca de tipo/colisor/filtro, NaN,
  ±inf e coordenadas ~3·10³⁸; mundo aberto de 21 mil corpos; trajetórias
  bit a bit iguais nos três modos; filtragem; todas as consultas contra
  laços brute-force (antes e depois de `updateBroadphase`, com edições
  pendentes); teletransporte/destruição/reutilização em consultas; entradas
  inválidas; distância segmento–caixa contra amostragem densa; SAT contra a
  narrowphase; geometria dos casts (chão, esfera, parede fina, partida
  penetrando, repouso); zero alocação estacionária em passo e consultas.
- Teste de oráculo da v0.3 roda agora nos três modos; golden hashes da
  v0.2.2 inalterados nos quatro perfis.
- Builds Debug/Release/Profiling/Distribution sem warnings e CTest 11/11 em
  cada perfil; ASan (Release, profiling OFF) sobre a suíte — ver
  [handoff](handoffs/v0.4.0.md) para o commit e a evidência.

## H. Limitações e próximos passos

- Sono por corpo, não por ilha: corpos dormindo ainda custam pares e
  manifolds contra estáticos (P1).
- Reconstrução SAH da árvore estática causa picos durante streaming (P2).
- Cinemático prensando dinâmico contra estático gera velocidades absurdas
  (P3, comportamento do solver, anterior à v0.4) — relevante para o
  character controller.
- Sem cast de caixa; casts só por translação; sem consultas em lote.
- Thread única (jobs e ADR 0002 antes de paralelizar).

**Para o personagem jogável (próxima etapa):** `capsuleCast` com
`QueryFilter{.ignoreBody = corpo}` para varrer o movimento, `sphereCast`
curto para detectar chão (`distance == 0` e `!startPenetrating` quando
apoiado), `overlapCapsule` para recuperar de penetração, `CollisionFilter`
para camadas (personagem, gatilhos, projéteis). Resolver P3 antes de usar um
corpo cinemático como cápsula do personagem.

---

# Plano original (proposta do fechamento da v0.3.0, preservada)


**Status: proposta; nada desta fase foi implementado na v0.3.0.** Começa a
partir do encerramento da [v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md) e da
campanha de fechamento
[`benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/final/`](../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/README.md)
(commit `9277781`). Revisado no fechamento da v0.3.0 (seções 1, 4, 5 e 7).

### 1. Problema medido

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

### 2. Objetivos

1. Broadphase com custo ~O(N + K) (K = pares sobrepostos) para N até 32.768
   corpos com distribuição de mundo aberto (maioria estática/adormecida).
2. **Superset exato** do oráculo quadrático: nenhuma colisão perdida em
   teleportes, remoções, mudança de tamanho, corpos acordando e CCD.
3. Determinismo: mesma sequência de operações ⇒ mesma lista de pares na mesma
   ordem (a ordem afeta Gauss-Seidel); documentar a ordem canônica.
4. Zero alocação em regime estacionário (manter o ganho da v0.3).
5. Ilhas de simulação para sono por grupo (evitar acordar o mundo).

### 3. Candidatos (avaliar experimentalmente; não escolher antes de medir)

| Estrutura | Prós | Contras | Hipótese a testar |
| --- | --- | --- | --- |
| Sweep-and-Prune (1 eixo, ordenação incremental) | Simples, cache-friendly, coerência temporal | Degrada com aglomeração no eixo escolhido | Bom até ~10⁴ corpos com estáticos separados |
| Grade uniforme / hash espacial | O(1) por inserção, ótimo para tamanhos parecidos | Tamanhos heterogêneos (terreno × projétil) | Bom para corpos dinâmicos pequenos |
| BVH dinâmica (AABB tree com fat AABBs) | Robusta a tamanhos variados, consultas de raio/volume | Rebalanceamento, mais código | Necessária para raycasts e magia de área |
| Árvore estática + dinâmica separadas | Estáticos (maioria) reconstruídos raramente | Duas estruturas | Combinação provável para TNV |

A v0.3 deixou pronto o que essas estruturas precisam: handles estáveis
(proxies podem guardar `BodyHandle`), lista de mudanças de pose (atualizar só
proxies que se moveram) e scratch reutilizável.

### 4. Passos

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

### 5. Riscos e perguntas abertas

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

### 6. Critérios de aceitação

Superset verificado, golden/oráculo atualizado com justificativa, zero alocação
estacionária, ≥ 5 repetições, P95/P99 investigados **contra um controle A/A**,
nenhuma regressão > 5% em `physics.world_*` existentes e relatório com curva
de escala por N.

### 7. Ordem de trabalho proposta e o que fica fora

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
