# AGI Engine — Baseline Oficial de Performance (`v0.2.0` & Validação `v0.2.1`)

Este documento comenta os dados históricos da suíte `agi_benchmarks`. Os arquivos
originais permanecem imutáveis. A [auditoria independente de 2026-11-27](audits/2026-11-27-engineering-audit.md)
restringe conclusões anteriores: snapshot CPU concorrente, observação parcial de
resultados e seleção de frames GPU ainda limitam a interpretação científica.

## Errata de interpretação — 2026-11-27

Não há evidência para declarar ausência geral de regressão ou explicar diferenças
como variabilidade térmica normal. Os JSON originais mostram OBB ×500 Profiling
**333,55→384,20 µs (+15,19%)**, Distribution **299,70→366,00 µs (+22,12%)** e
Release **412,35→393,05 µs (−4,68%)**. Submissão/gravação de 256 entidades em
Profiling passou de **112,90→136,25 µs (+20,68%)**, enquanto 2000 entidades passou
de **867,00→849,05 µs (−2,07%)**. São diferenças observadas, não causas isoladas.
Fontes: [v0.2.0](../benchmarks/baselines/v0.2.0/ryzen5800x-rx7700xt/README.md)
e [v0.2.1](../benchmarks/baselines/v0.2.1/ryzen5800x-rx7700xt/README.md).

O histórico não alterou harness/narrowphase/renderer entre a fundação e a correção
do profiler para esses workloads. Distribution também varia sem profiler ativo;
não atribuir toda a diferença a atomics. Faltam A/B histórico recompilado,
repetições e logs de clocks/temperaturas para distinguir causas. Dividir deltas
entre perfis por chamadas new/delete não mede custo unitário exato dos hooks.

As [novas execuções de auditoria](../benchmarks/audits/2026-11-27/README.md)
usam o working tree corrigido, com cinco processos por perfil. Não substituem
baselines nem provam melhoria causada por uma correção específica. Tabelas abaixo
preservam números históricos; throughput de matriz completa depende ainda de
inspeção de assembly, e GPU P95 cobre a amostra coletada com as limitações da
[metodologia](BENCHMARK_METHODOLOGY.md), não uma distribuição completa garantida.

> [!IMPORTANT]
> **Classificação Epistêmica Estrita:** Este documento separa explicitamente quatro categorias distintas de afirmação técnica:
> 1. **Medições Diretas:** Valores brutos coletados pelos cronômetros de hardware (`QueryPerformanceCounter`, `D3D12_QUERY_HEAP_TYPE_TIMESTAMP`) e contadores (`MemoryTracker`, `GraphicsMemoryStats`) nos artefatos preservados.
> 2. **Estimativas Analíticas e Extrapolações:** Cálculos derivados pela combinação aritmética de benchmarks distintos (sujeitos a diferenças de *working set* de cache, inlining e paralelismo em nível de instrução).
> 3. **Hipóteses Técnicas:** Explicações microarquiteturais ou de escalonamento CPU–GPU que exigem validação adicional (ex.: captura de *timeline* em PIX/RGP ou experimento A/B isolado).
> 4. **Conclusões Validadas:** Inferências diretamente suportadas pelas medições diretas sem extrapolação.

### Artefatos Brutos Preservados no Repositório
- **Baseline Histórica Imutável (`v0.2.0`):** [../benchmarks/baselines/v0.2.0/ryzen5800x-rx7700xt/](../benchmarks/baselines/v0.2.0/ryzen5800x-rx7700xt/README.md)
- **Validação Pós-Correção do Profiler (`v0.2.1`):** [../benchmarks/baselines/v0.2.1/ryzen5800x-rx7700xt/](../benchmarks/baselines/v0.2.1/ryzen5800x-rx7700xt/README.md)

---

## 1. Ambiente de Hardware e Software Medido

| Parâmetro | Valor Real Capturado |
| :--- | :--- |
| **Sistema Operacional** | `Windows 10.0.26300` (x64) |
| **CPU** | `AMD Ryzen 7 5800X 8-Core Processor` (`8` núcleos físicos / `16` threads lógicas, Zen 3) |
| **Hierarquia de Cache da CPU** | L1d `32 KB` (por núcleo) \| L2 `512 KB` (por núcleo) \| L3 `32.768 KB` (`32 MB` unificado) |
| **Memória RAM Física** | `32.692 MB` (`~32 GB`) |
| **Frequência do Timer CPU (QPC)** | `10.000.000 Hz` (`100 ns` por tick) |
| **GPU Dedicada (D3D12)** | `AMD Radeon RX 7700 XT` (Hardware, Feature Level 11_0+) |
| **Memória de Vídeo (DXGI)** | VRAM Dedicada: `12.080 MB` \| Orçamento DXGI (`Budget`): `11.312 MB` \| Memória Compartilhada: `16.346 MB` |
| **Frequência GPU Timestamp** | `100.000.000 Hz` (`10 ns` por tick na fila `DIRECT`) |
| **Compilador & Flags** | `MSVC 19.44.35228` (VS 2022) — `Profiling` (`/Zi /O2 /Ob2 /Oy- /DNDEBUG`) e `Distribution` (`/O2 /Ob2 /DNDEBUG`, `AGI_ENABLE_PROFILING=0`) |
| **Condições de Teste** | `Seed = 0xA61E0200` (`2786984448`) \| Offscreen `1280x720` \| `VSync = OFF` \| `LTO = OFF` \| `PGO = OFF` |

---

## 2. Medições Diretas — CPU & Alocações Registradas

### 2.1. Tabela Principal (`v0.2.0` Histórica — Perfil `Profiling`)

Fonte direta: [profiling_v0_2_0.json](../benchmarks/baselines/v0.2.0/ryzen5800x-rx7700xt/profiling_v0_2_0.json). Todos os tempos estão expressos em **microssegundos (`µs`)**:

| Benchmark | Amostras (Warmup) | Média (`µs`) | Mediana (`µs`) | P95 (`µs`) | P99 (`µs`) | IQR (`µs`) | CV (`%`) | Alocações `new` / Amostra | Bytes CRT / Amostra | Throughput Medido |
| :--- | :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `math.mat4_multiply_1k` | 120 (25) | 8,44 | 8,30 | 8,40 | 11,15 | 0,10 | 9,97% | 0,0 | 0 B | 118,45 M muls/s |
| `math.mat4_inverse_1k` | 120 (25) | 23,48 | 23,10 | 24,65 | 32,02 | 0,10 | 7,44% | 0,0 | 0 B | 42,60 M invs/s |
| `math.quat_rotate_and_mat3_1k` | 120 (25) | 6,55 | 6,50 | 6,60 | 7,82 | 0,00 | 4,98% | 0,0 | 0 B | 152,67 M ops/s |
| `math.transform_world_and_normal_1k` | 120 (25) | 110,57 | 109,50 | 115,10 | 121,09 | 1,10 | 3,27% | 0,0 | 0 B | 9,04 M trs/s |
| `scene.find_entity_by_id_256` | 120 (25) | 9,40 | 8,90 | 14,77 | 16,81 | 0,10 | 19,17% | 0,0 | 0 B | 27,25 M lookups/s |
| `scene.find_entity_by_id_2048` | 100 (20) | 916,76 | 912,05 | 952,31 | 964,91 | 10,98 | 1,58% | 0,0 | 0 B | 2,23 M lookups/s |
| `scene.find_entity_by_name_512` | 100 (20) | 542,80 | 535,50 | 570,46 | 690,46 | 6,05 | 5,16% | 0,0 | 0 B | 0,94 M lookups/s |
| `scene.physics_sync_1024` | 100 (20) | 194,55 | 192,40 | 197,51 | 236,50 | 2,63 | 4,19% | 0,0 | 0 B | 5,26 M bodies/s |
| `physics.broadphase_128` | 120 (25) | 15,37 | 15,10 | 16,02 | 18,76 | 0,10 | 10,40% | 1,0 | 3.072 B | 528,97 M pairs/s |
| `physics.broadphase_512` | 100 (20) | 418,24 | 412,30 | 453,93 | 523,70 | 4,80 | 5,99% | 1,0 | 12.327 B | 312,78 M pairs/s |
| `physics.broadphase_1024` | 80 (15) | 1.733,08 | 1.724,75 | 1.758,47 | 1.979,90 | 18,55 | 3,32% | 1,0 | 24.615 B | 302,22 M pairs/s |
| `physics.narrowphase_sphere_sphere_500` | 120 (25) | 33,55 | 33,00 | 39,41 | 39,60 | 0,10 | 5,06% | 0,0 | 0 B | 14,90 M tests/s |
| `physics.narrowphase_sphere_obb_500` | 120 (25) | 53,27 | 53,00 | 55,23 | 56,48 | 0,50 | 2,06% | 0,0 | 0 B | 9,39 M tests/s |
| `physics.narrowphase_obb_obb_500` | 120 (25) | 339,19 | 333,55 | 359,04 | 461,75 | 9,95 | 6,29% | 2.532,0 | 188.560 B | 1,47 M tests/s |
| `physics.world_pyramid_stack_66` | 100 (30) | 183,92 | 179,25 | 225,55 | 232,51 | 38,13 | 13,93% | 379,2 | 36.349 B | 5.437 steps/s |
| `physics.world_mixed_arena_160` | 90 (25) | 88,81 | 82,45 | 120,65 | 134,04 | 27,75 | 21,53% | 93,1 | 14.471 B | 11.260 steps/s |
| `physics.world_ccd_barrage_48` | 60 (15) | 28,47 | 27,45 | 33,51 | 52,17 | 5,23 | 25,27% | 6,3 | 5.414 B | 35.131 steps/s |
| `render.submission_cpu_256_entities` | 80 (15) | 115,34 | 112,90 | 126,33 | 152,75 | 1,93 | 6,74% | 0,0 | 0 B | 4,44 M draws/s |
| `render.submission_cpu_2000_entities` | 60 (15) | 867,75 | 867,00 | 889,49 | 907,47 | 12,33 | 1,44% | 0,0 | 0 B | 4,61 M draws/s |
| `render.offscreen_frame_256_entities` | 100 (20) | 138,03 | 137,40 | 150,34 | 202,94 | 9,35 | 9,61% | 0,0 | 0 B | 7.245 FPS |
| `render.offscreen_frame_1500_entities` | 80 (20) | 665,89 | 665,80 | 678,07 | 690,23 | 12,60 | 1,27% | 0,0 | 0 B | 1.502 FPS |

### 2.2. Reexecução de Validação em `v0.2.1` (Após Publicação Lock-Free no `CpuProfiler`)

Fonte direta: [profiling_v0_2_1.json](../benchmarks/baselines/v0.2.1/ryzen5800x-rx7700xt/profiling_v0_2_1.json) e [distribution_v0_2_1.json](../benchmarks/baselines/v0.2.1/ryzen5800x-rx7700xt/distribution_v0_2_1.json). Esses registros não isolam o efeito dos atomics nem demonstram que as diferenças sejam térmicas. A seleção abaixo deve ser lida junto à errata quantitativa ao final deste documento:

| Benchmark Selecionado | `v0.2.0` Mediana `Profiling` (`µs`) | `v0.2.1` Mediana `Profiling` (`µs`) | `v0.2.1` Mediana `Distribution` (`µs`) | Alocações `new` (`v0.2.1` `Profiling`) |
| :--- | ---: | ---: | ---: | ---: |
| `math.transform_world_and_normal_1k` | 109,50 | 108,80 | 107,40 | 0,0 |
| `scene.find_entity_by_id_2048` | 912,05 | 893,45 | 900,55 | 0,0 |
| `physics.broadphase_1024` | 1.724,75 | 1.594,40 | 1.705,75 | 1,0 |
| `physics.world_pyramid_stack_66` | 179,25 | 179,75 | 180,85 | 379,2 |
| `render.submission_cpu_2000_entities` | 867,00 | 849,05 | 809,15 | 0,0 |
| `render.offscreen_frame_1500_entities` | 665,80 | 655,90 | 630,10 | 0,0 |

---

## 3. Medições Diretas — Decomposição Interna de Física (`CpuProfiler`)

Tempos médios medidos diretamente pelas zonas internas de `PhysicsWorld::stepFixed(1/120)` em modo `Profiling` (`v0.2.0` / `v0.2.1`):

| Workload de Física | Versão | Step Total (`µs`) | `PhysicsBroadphase` (`µs`) | `PhysicsNarrowphase` (`µs`) | `PhysicsSolver` (`µs`) | Restante do Step (`µs`) | Alocações `new` / Step |
| :--- | :---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `world_pyramid_stack_66` | `v0.2.0` | 183,92 | 5,13 (`2,8%`) | 45,32 (`24,6%`) | 125,62 (`68,3%`) | 7,85 (`4,3%`) | 379,2 |
| `world_pyramid_stack_66` | `v0.2.1` | 184,56 | 4,37 (`2,4%`) | 50,64 (`27,4%`) | 121,81 (`66,0%`) | 7,74 (`4,2%`) | 379,2 |
| `world_mixed_arena_160` | `v0.2.0` | 88,81 | 26,85 (`30,2%`) | 12,44 (`14,0%`) | 36,56 (`41,2%`) | 12,96 (`14,6%`) | 93,1 |
| `world_ccd_barrage_48` | `v0.2.0` | 28,47 | 12,36 (`43,4%`) | 0,24 (`0,8%`) | 1,49 (`5,2%`) | 14,38 (`50,5%`) | 6,3 |

*Nota:* A coluna "Restante do Step" é a diferença aritmética `Step Total - (Broadphase + Narrowphase + Solver)`, abrangendo integração simplética de velocidades/posições, limpeza/atualização de estruturas auxiliares e o próprio custo residual dos escopos.

---

## 4. Medições Diretas — CPU vs GPU em Direct3D 12 (`1280x720` Offscreen)

Valores medidos diretamente em `render.offscreen_frame_*` (`v0.2.0` [profiling_v0_2_0.json](../benchmarks/baselines/v0.2.0/ryzen5800x-rx7700xt/profiling_v0_2_0.json), confirmados em `v0.2.1`):

| Métrica Medida Diretamente | `256` Entidades (`512` Draws / `41,5k` Tris) | `1.500` Entidades (`3.000` Draws / `240k` Tris) | Fonte do Dado |
| :--- | :--- | :--- | :--- |
| **Período de Frame na CPU (Média / Mediana)** | `138,03 µs` / `137,40 µs` (`v0.2.1`: `133,21` / `134,15 µs`) | `665,89 µs` / `665,80 µs` (`v0.2.1`: `662,03` / `655,90 µs`) | `QPC` ao redor de `beginFrame`..`endFrame` |
| **Duração `TotalFrame` na GPU (Média / Mediana / P95)** | `52,77 µs` / `52,52 µs` / `54,68 µs` | `172,31 µs` / `172,30 µs` / `173,84 µs` (`v0.2.1`: `172,22 µs`) | `D3D12_QUERY_HEAP_TYPE_TIMESTAMP` (`t_end - t_start` na command list) |
| **`ShadowPass` — Gravação CPU vs Execução GPU** | CPU `56,70 µs` vs GPU `21,40 µs` | CPU `313,60 µs` vs GPU `79,64 µs` | `QPC` (`beginGpuPass`..`endGpuPass`) vs Timestamp D3D12 |
| **`ForwardPass` — Gravação CPU vs Execução GPU** | CPU `60,81 µs` vs GPU `20,45 µs` | CPU `332,85 µs` vs GPU `81,26 µs` | `QPC` (`beginGpuPass`..`endGpuPass`) vs Timestamp D3D12 |
| **Uso da `FrameUploadArena` (Slot Ativo)** | `131.328 B` / `1.048.576 B` (`12,5%`) | `768.256 B` / `1.048.576 B` (`73,3%`) | Contadores determinísticos de `FrameUploadArena` |
| **Consumo / Orçamento DXGI Local (VRAM)** | `37,66 MB` / `11.312 MB` | `37,66 MB` / `11.312 MB` | `IDXGIAdapter3::QueryVideoMemoryInfo` |
| **Descriptors Utilizados** | `RTV: 2/8` \| `DSV: 2/8` \| `SRV: 4/256` | `RTV: 2/8` \| `DSV: 2/8` \| `SRV: 4/256` | Alocadores internos de heaps D3D12 |
| **Alocações `operator new` na CPU durante o Frame** | `0,0` (`0 B`) | `0,0` (`0 B`) | `MemoryTracker` (após warm-up inicial da arena) |

---

## 5. Medições Diretas — Overhead de Instrumentação (`Profiling` vs `Distribution`)

Comparação direta das medianas (`P50`) na baseline `v0.2.0` entre `Profiling` (`AGI_ENABLE_PROFILING=1`, `/Oy-`) e `Distribution` (`AGI_ENABLE_PROFILING=0`):

| Workload | Mediana `Profiling` (`µs`) | Mediana `Distribution` (`µs`) | Delta Medido | Causa Observável no Código |
| :--- | ---: | ---: | ---: | :--- |
| `math.mat4_multiply_1k` | 8,30 | 8,30 | `0,0%` | Nenhum escopo `ProfileScope` nem chamada a `operator new` dentro do loop. |
| `math.transform_world_and_normal_1k` | 109,50 | 108,80 | `+0,6%` | Sem escopos internos; diferença de `0,70 µs` sem causa isolada; flags, layout e ambiente variam. |
| `physics.broadphase_1024` | 1.724,75 | 1.691,85 | `+1,9%` | 1 par `new`/`delete` do `std::vector<AABB>` por amostra + `/Oy-`. |
| `render.submission_cpu_2000_entities` | 867,00 | 840,95 | `+3,1%` | 3 escopos RAII CPU + gravação de `EndQuery` D3D12 por passagem. |
| `render.offscreen_frame_1500_entities` | 665,80 | 648,80 | `+2,6%` | Escopos CPU + `EndQuery` + `ResolveQueryData` + leitura `READBACK`. |
| `physics.narrowphase_obb_obb_500` | 333,55 | 299,70 | `+11,3%` (`+33,85 µs`) | Efeito observador dos hooks globais de memória sobre `5.064` chamadas (`2.532 new` + `2.532 delete`). |

---

## 6. Cobertura e Limitações dos Hooks de Alocação (`MemoryTracker`)

A telemetria de memória de CPU reportada nas tabelas acima ([MemoryHooks.cpp](../engine/src/core/MemoryHooks.cpp) e [MemoryStats.cpp](../engine/src/core/MemoryStats.cpp)) possui escopo técnico preciso que deve ser considerado ao interpretar `Allocs == 0.0` ou bytes alocados:

### 6.1. O que é Rastreado
1. **Operadores globais substituíveis do C++ no módulo executável (`AGI_ENABLE_PROFILING=1`):** Todas as 20 sobrecargas padrão de `operator new`, `operator new[]`, `operator delete` e `operator delete[]` (com exceção, `std::nothrow_t`, *sized delete* e alinhamento explícito `std::align_val_t` do C++17) vinculadas estaticamente aos binários `agi_sandbox`, `agi_benchmarks` e `agi_tests`.
2. **Contêineres STL e smart pointers da engine/aplicação:** Realocações de `std::vector`, nós de `std::unordered_map`, `std::make_shared`/`std::make_unique` e `std::string` acima do limite de *Small String Optimization* (`> 15` bytes em `MSVC x64`).
3. **Tamanho de bloco reportado pelo CRT:** No Windows, os hooks consultam `_msize` e `_aligned_msize`, contabilizando o tamanho útil arredondado da classe de alocação da CRT (ex.: uma requisição de `20 B` pode reportar `24 B` ou `32 B`), porém **sem** incluir metadados internos privados dos cabeçalhos do *Windows Segment/NT Heap*.

### 6.2. O que NÃO é Rastreado (Limitações Conhecidas)
1. **Chamadas diretas a APIs C e do Sistema Operacional:** Alocações diretas via `std::malloc`, `std::calloc`, `std::realloc`, `_aligned_malloc`, `HeapAlloc`, `VirtualAlloc`, `MapViewOfFile` ou pilha (`_alloca`) não passam por `operator new` e são invisíveis ao `MemoryTracker`.
2. **Isolamento de Fronteira de DLLs no Windows (PE/COFF):** No modelo de vinculação dinâmica de DLLs do Windows, substituir `operator new` no `.exe` intercepta apenas o código compilado dentro daquele módulo executável. Alocações internas realizadas dentro de DLLs do sistema e do driver de vídeo — como `d3d12.dll`, `dxgi.dll`, `d3d12sdklayers.dll`, `d3dcompiler_47.dll` e o *User-Mode Driver* (UMD) da GPU — utilizam os alocadores próprios dessas DLLs (`HeapAlloc`/CRT própria) e **não** aparecem em `avgHeapAllocs`. Portanto, `avgHeapAllocs == 0.0` em `render.*` comprova zero alocações via `operator new` no código da engine, e não ausência absoluta de alocações internas dentro do driver D3D12.
3. **Memória de Vídeo e Heaps WDDM (`DEFAULT`, `UPLOAD`, `READBACK`):** `ID3D12Device::CreateCommittedResource` aloca memória gerenciada pelo kernel gráfico/DXGI, monitorada separadamente por `GraphicsMemoryStats` (e não por `MemoryTracker`).
4. **Não-atomicidade transacional de `captureSnapshot()`:** Os 6 contadores de `AtomicMemoryCounters` são lidos individualmente com `std::memory_order_relaxed`. Sob concorrência intensa entre múltiplas threads alocando simultaneamente, leituras instantâneas podem exibir leve defasagem transitória entre `totalBytesAllocated - totalBytesFreed` e `liveBytes`. Além disso, `MemoryTracker::beginFrame()` e `endFrame()` assumem chamada sequencial por uma única thread coordenadora de frame e agregam o processo inteiro (sem particionamento por subsistema ou por thread).
5. **Efeito Observador em Workloads com Churn Intenso:** Cada par `new`/`delete` executa duas consultas `_msize` e atualizações atômicas RMW em linha de cache global compartilhada (custo unitário não isolado por este experimento; contenção multi-thread requer medição própria).

---

## 7. Separação entre Conclusões Validadas, Extrapolações e Hipóteses

### 7.1. Conclusões Validadas Diretamente pelos Dados
1. **Gargalo de submissão na CPU em `1.500` entidades (`Validado`):** Em `render.offscreen_frame_1500_entities` (`3.000` draw calls totais entre `ShadowPass` e `ForwardPass`), o período médio de frame medido na CPU (`665,89 µs` em `v0.2.0`; `662,03 µs` em `v0.2.1`) é **`3,86×` maior** que o intervalo `TotalFrame` medido por timestamps na GPU (`172,31 µs`). No regime deste benchmark (`VSync = OFF`, *offscreen*), a taxa de quadros (`~1.502 FPS`) é limitada pelo tempo de preparação e gravação na CPU (`ShadowPass` CPU `313,60 µs` + `ForwardPass` CPU `332,85 µs`).
2. **Alocações recorrentes de heap na Física (`Validado`):** A inspeção direta de [Narrowphase.cpp](../engine/src/physics/Narrowphase.cpp) e [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp) combinada ao `MemoryTracker` comprova `2.532` chamadas a `operator new` (`188.560 B`) a cada `500` pares OBB-OBB em `physics.narrowphase_obb_obb_500` e `379,2` alocações (`36.349 B`) por passo de `1/120 s` em `physics.world_pyramid_stack_66`.
3. **Crescimento quadrático da Broadphase $O(B^2)$ (`Validado`):** Multiplicar os corpos por `8×` (`128` $\rightarrow$ `1.024`, elevando os pares testados de `8.128` para `523.776`, fator `64,4×`) eleva a mediana de `physics.broadphase` em `114×` (`15,10 µs` $\rightarrow$ `1.724,75 µs` em `v0.2.0`), superando a razão puramente aritmética de pares. Ultrapassar L1d é hipótese explicativa; faltam contadores de cache para atribuir causalidade.
4. **Custo quadrático de busca linear e sincronização Física $\rightarrow$ Cena (`Validado`):** `scene.find_entity_by_id_2048` demanda `912,05 µs` (`v0.2.0`) para `2.048` buscas lineares sobre `std::vector<Entity>` AoS (`~295 KB`), e `PhysicsWorld::syncToScene` (`scene.physics_sync_1024`) consome `192,40 µs` (`v0.2.0`) por invocar `Scene::findEntity` repetidamente para `1.024` corpos.

### 7.2. Estimativas Analíticas e Extrapolações (Não Medições Diretas)
1. **Estimativa extrapolada do peso de `worldMatrix()` + `normalMatrix()` no frame gráfico (`~331,7 µs` / `~49,8%` — *Extrapolação de Microbenchmark*):**
   - **Como o número foi obtido:** Em [Renderer.cpp](../engine/src/renderer/Renderer.cpp), cada entidade visível com sombra avalia `worldMatrix()` e `normalMatrix()` no `ShadowPass` e novamente no `ForwardPass` (`2 × 1.500 = 3.000` pares de chamadas por frame). Multiplicando `3 × 110,57 µs` (média do microbenchmark isolado `math.transform_world_and_normal_1k`) obtém-se `~331,7 µs`, o que corresponde aritmeticamente a `49,8%` dos `665,89 µs` do frame CPU.
   - **Por que NÃO é uma medição direta daquele trecho:** Não há um escopo `ProfileZoneId` isolando exclusivamente o cálculo matricial dentro de `Renderer::renderScene` (inviável com QPC de `100 ns` por objeto individual sem distorcer o próprio loop). O microbenchmark `math.transform_world_and_normal_1k` opera sobre um `std::vector<Transform>` contíguo de `40 KB` quente em L1d/L2, enquanto `renderScene` percorre `std::vector<Entity>` AoS (`~216 KB`), escreve em memória Write-Combined (`D3D12_HEAP_TYPE_UPLOAD`) e intercala chamadas ao driver D3D12 (onde execução fora de ordem da CPU pode tanto sofrer mais *cache misses* quanto sobrepor instruções ALU com latências de memória).
   - **Como será validado na `v0.3.0`:** Pela redução direta observada em `render.submission_cpu_2000_entities` e `render.offscreen_frame_1500_entities` antes e depois da otimização TRS + cache por frame (teste A/B direto no frame completo).

### 7.3. Hipóteses Dependentes de Validação por Timeline
1. **Hipótese de Ociosidade da GPU entre Submissões (Estimativa ingênua `1 - 172,31 / 665,89 ≈ 74%` — *Pendente de Validação por Timeline*):**
   - **Por que NÃO é uma porcentagem comprovada de ociosidade:** `gpuDurationUs = 172,31 µs` mede apenas a diferença `t_end - t_start` entre duas queries `TIMESTAMP` dentro da mesma lista de comandos na fila `DIRECT`. Esse número **não** inclui:
     - Calibração cruzada entre os domínios de clock da CPU e da GPU (`ID3D12CommandQueue::GetClockCalibration`);
     - Custos de preâmbulo/pós-âmbulo do *Command Processor*, transições do agendador WDDM ou eventuais bolhas entre listas de comandos consecutivas;
     - Variação dinâmica de frequência (*downclocking* de estados P-state/GFXCLK da Radeon RX 7700 XT quando submetida a cargas curtas de `< 0,2 ms`, o que altera a duração aparente em microssegundos frente ao clock máximo).
   - **Validação necessária:** Captura de *timeline* sincronizada de hardware (Microsoft PIX *Timing Capture*, Radeon GPU Profiler ou ETW/GPUView) antes de afirmar qualquer percentual exato de ociosidade das unidades computacionais da GPU.
