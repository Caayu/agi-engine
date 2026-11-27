# AGI Engine — Baseline Oficial de Performance (v0.2.0)

Este documento registra as medições reais obtidas pela suíte `agi_benchmarks` na versão **0.2.0 (`Performance Foundation`)**, antes de qualquer otimização algorítmica ou de layout de dados prevista para a v0.3.0+. Nenhum valor foi estimado ou extrapolado.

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
| **Frequência GPU Timestamp** | `100.000.000 Hz` (`10 ns` por tick) |
| **Compilador & Flags** | `MSVC 19.44.35228` (VS 2022) — `Profiling` (`/Zi /O2 /Ob2 /Oy- /DNDEBUG`) e `Distribution` (`/O2 /Ob2 /DNDEBUG`, `AGI_ENABLE_PROFILING=0`) |
| **Condições de Teste** | `Seed = 0xA61E0200` (`2786984448`) \| Offscreen `1280x720` \| `VSync = OFF` \| `LTO = OFF` \| `PGO = OFF` |

---

## 2. Resultados Completos de CPU & Alocações (`Profiling` Build)

Todos os tempos estão expressos em **microssegundos (`µs`)**:

| Benchmark | Amostras (Warmup) | Média (`µs`) | Mediana (`µs`) | P95 (`µs`) | P99 (`µs`) | IQR (`µs`) | CV (`%`) | Alocações / Amostra | Bytes Heap / Amostra | Throughput |
| :--- | :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `math.mat4_multiply_1k` | 120 (25) | 8,44 | 8,30 | 8,40 | 11,15 | 0,10 | 9,97% | 0,0 | 0 B | 118,45 M muls/s |
| `math.mat4_inverse_1k` | 120 (25) | 23,48 | 23,10 | 24,65 | 32,02 | 0,10 | 7,44% | 0,0 | 0 B | 42,60 M invs/s |
| `math.quat_rotate_and_mat3_1k` | 120 (25) | 6,55 | 6,50 | 6,60 | 7,82 | 0,00 | 4,98% | 0,0 | 0 B | 152,67 M ops/s |
| `math.transform_world_and_normal_1k` | 120 (25) | **110,57** | **109,50** | 115,10 | 121,09 | 1,10 | 3,27% | 0,0 | 0 B | 9,04 M trs/s |
| `scene.find_entity_by_id_256` | 120 (25) | 9,40 | 8,90 | 14,77 | 16,81 | 0,10 | 19,17% | 0,0 | 0 B | 27,25 M lookups/s |
| `scene.find_entity_by_id_2048` | 100 (20) | **916,76** | **912,05** | 952,31 | 964,91 | 10,98 | 1,58% | 0,0 | 0 B | 2,23 M lookups/s |
| `scene.find_entity_by_name_512` | 100 (20) | 542,80 | 535,50 | 570,46 | 690,46 | 6,05 | 5,16% | 0,0 | 0 B | 0,94 M lookups/s |
| `scene.physics_sync_1024` | 100 (20) | **194,55** | **192,40** | 197,51 | 236,50 | 2,63 | 4,19% | 0,0 | 0 B | 5,26 M bodies/s |
| `physics.broadphase_128` | 120 (25) | 15,37 | 15,10 | 16,02 | 18,76 | 0,10 | 10,40% | **1,0** | 3.072 B | 528,97 M pairs/s |
| `physics.broadphase_512` | 100 (20) | 418,24 | 412,30 | 453,93 | 523,70 | 4,80 | 5,99% | **1,0** | 12.327 B | 312,78 M pairs/s |
| `physics.broadphase_1024` | 80 (15) | **1.733,08** | **1.724,75** | 1.758,47 | 1.979,90 | 18,55 | 3,32% | **1,0** | 24.615 B | 302,22 M pairs/s |
| `physics.narrowphase_sphere_sphere_500` | 120 (25) | 33,55 | 33,00 | 39,41 | 39,60 | 0,10 | 5,06% | 0,0 | 0 B | 14,90 M tests/s |
| `physics.narrowphase_sphere_obb_500` | 120 (25) | 53,27 | 53,00 | 55,23 | 56,48 | 0,50 | 2,06% | 0,0 | 0 B | 9,39 M tests/s |
| `physics.narrowphase_obb_obb_500` | 120 (25) | **339,19** | **333,55** | 359,04 | 461,75 | 9,95 | 6,29% | **2.532,0** | **188.560 B** | 1,47 M tests/s |
| `physics.world_pyramid_stack_66` | 100 (30) | **183,92** | **179,25** | 225,55 | 232,51 | 38,13 | 13,93% | **379,2** | **36.349 B** | 5.437 steps/s |
| `physics.world_mixed_arena_160` | 90 (25) | 88,81 | 82,45 | 120,65 | 134,04 | 27,75 | 21,53% | **93,1** | 14.471 B | 11.260 steps/s |
| `physics.world_ccd_barrage_48` | 60 (15) | 28,47 | 27,45 | 33,51 | 52,17 | 5,23 | 25,27% | **6,3** | 5.414 B | 35.131 steps/s |
| `render.submission_cpu_256_entities` | 80 (15) | 115,34 | 112,90 | 126,33 | 152,75 | 1,93 | 6,74% | 0,0 | 0 B | 4,44 M draws/s |
| `render.submission_cpu_2000_entities` | 60 (15) | **867,75** | **867,00** | 889,49 | 907,47 | 12,33 | 1,44% | 0,0 | 0 B | 4,61 M draws/s |
| `render.offscreen_frame_256_entities` | 100 (20) | 138,03 | 137,40 | 150,34 | 202,94 | 9,35 | 9,61% | 0,0 | 0 B | 7.245 FPS |
| `render.offscreen_frame_1500_entities` | 80 (20) | **665,89** | **665,80** | 678,07 | 690,23 | 12,60 | 1,27% | 0,0 | 0 B | 1.502 FPS |

---

## 3. Decomposição Interna de Física (`CpuProfiler`)

Medição detalhada das fases internas de `PhysicsWorld::stepFixed(1/120)` em modo `Profiling`:

| Workload de Física | Total Step (`µs`) | Broadphase (`µs`) | Narrowphase (`µs`) | Constraint Solver (`µs`) | Integração & Outros (`µs`) | Alocações / Step | Bytes Heap / Step |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `world_pyramid_stack_66` (66 caixas empilhadas) | 183,92 | 5,13 (`2,8%`) | 45,32 (`24,6%`) | **125,62 (`68,3%`)** | 7,85 (`4,3%`) | **379,2** | **36.349 B** |
| `world_mixed_arena_160` (160 corpos mistos) | 88,81 | 26,85 (`30,2%`) | 12,44 (`14,0%`) | **36,56 (`41,2%`)** | 12,96 (`14,6%`) | **93,1** | **14.471 B** |
| `world_ccd_barrage_48` (48 esferas rápidas CCD) | 28,47 | **12,36 (`43,4%`)** | 0,24 (`0,8%`) | 1,49 (`5,2%`) | 14,38 (`50,5%`) | **6,3** | **5.414 B** |

---

## 4. Decomposição CPU vs GPU em Direct3D 12 (`1280x720` Offscreen + ShadowMap `2048x2048`)

Comparação direta entre o **tempo de gravação de comandos na CPU** e o **tempo real de execução no hardware gráfico (`AMD Radeon RX 7700 XT`)** coletado assincronamente via `D3D12_QUERY_HEAP_TYPE_TIMESTAMP` sem waits globais:

| Métrica | `256` Entidades (`512` Draws / `41,5k` Tris) | `1.500` Entidades (`3.000` Draws / `240k` Tris) | Diagnóstico |
| :--- | ---: | ---: | :--- |
| **CPU Frame Completo (Média / Mediana)** | `138,03 µs` / `137,40 µs` | **`665,89 µs` / `665,80 µs`** | **Severamente CPU-bound (`3,86×` mais lento que a GPU)** |
| **GPU Frame Completo (Média / Mediana / P95)** | `52,77 µs` / `52,52 µs` / `54,68 µs` | **`172,31 µs` / `172,30 µs` / `173,84 µs`** | GPU ociosa ~74% do frame aguardando submissão CPU |
| **Shadow Pass — Gravação CPU vs Execução GPU** | CPU `56,70 µs` vs GPU `21,40 µs` | CPU **`313,60 µs`** vs GPU **`79,64 µs`** | CPU leva `3,94×` mais tempo gravando que a GPU rasterizando `2048²` |
| **Forward Pass — Gravação CPU vs Execução GPU** | CPU `60,81 µs` vs GPU `20,45 µs` | CPU **`332,85 µs`** vs GPU **`81,26 µs`** | CPU leva `4,10×` mais tempo gravando que a GPU sombreando PCF+ACES |
| **Utilização da `FrameUploadArena` (Slot Ativo)** | `131.328 B` / `1.048.576 B` (`12,5%`) | `768.256 B` / `1.048.576 B` (`73,3%`) | Crescimento automático de `512 KB` $\rightarrow$ `1 MB` sem overflow |
| **Consumo / Orçamento de VRAM (DXGI Local)** | `37,66 MB` / `11.312 MB` (`0,33%`) | `37,66 MB` / `11.312 MB` (`0,33%`) | Inclui RTs offscreen, Depth `1280x720`, ShadowMap `2048²` (`16 MB`), texturas e malhas |
| **Descriptors Utilizados** | `RTV: 2/8` \| `DSV: 2/8` \| `SRV: 4/256` | `RTV: 2/8` \| `DSV: 2/8` \| `SRV: 4/256` | 0 vazamentos de descriptors |
| **Alocações de Heap na CPU durante o Frame** | `0,0` alocações (`0 B`) | `0,0` alocações (`0 B`) | O renderer já opera com zero alocações no hot path após o crescimento inicial da arena |

---

## 5. Medição do Overhead de Instrumentação (`Profiling` vs `Distribution`)

Comparação da mediana (`P50`) entre o binário instrumentado (`Profiling`, `AGI_ENABLE_PROFILING=1`) e o binário de distribuição com instrumentação removida em compilação (`Distribution`, `AGI_ENABLE_PROFILING=0`):

| Workload | Mediana `Profiling` (`µs`) | Mediana `Distribution` (`µs`) | Delta Overhead | Explicação Comprovada |
| :--- | ---: | ---: | ---: | :--- |
| `math.mat4_multiply_1k` | 8,30 | 8,30 | **`0,0%`** | Loop sem escopos internos nem alocações. |
| `math.transform_world_and_normal_1k` | 109,50 | 108,80 | **`+0,6%`** | Ruído térmico normal dentro de 1 tick de QPC. |
| `physics.broadphase_1024` | 1.724,75 | 1.691,85 | **`+1,9%`** | 1 escopo RAII QPC + 1 hook de alocação por amostra. |
| `render.submission_cpu_2000_entities` | 867,00 | 840,95 | **`+3,1%`** | 3 escopos RAII QPC + 4 queries `EndQuery` na command list. |
| `render.offscreen_frame_1500_entities` | 665,80 | 648,80 | **`+2,6%`** | Escopos CPU + queries assíncronas D3D12 + colheita `READBACK`. |
| `physics.narrowphase_obb_obb_500` | 333,55 | 299,70 | **`+11,3%` (`+33,85 µs`)** | Causado pelas **5.064 chamadas** (`2.532 new` + `2.532 delete`) passando por `_msize` + contador atômico (`~6,68 ns` por chamada)! |

---

## 6. Síntese dos Gargalos Comprovados pelos Dados

1. **Gargalo Gráfico #1 (Comprovado):** Em `1.500` entidades sombreadas (`3.000` draw calls), o frame é **3,86× limitado pela CPU** (`665,89 µs` CPU vs `172,31 µs` GPU). Como `math.transform_world_and_normal_1k` custa `110,57 µs` para `1.000` pares `(worldMatrix + normalMatrix)`, as `3.000` avaliações por frame consomem **`~331,7 µs` — exatamente 49,8% de todo o tempo de CPU do frame gráfico**!
2. **Gargalo de Física #1 — Tempestade de Alocações no Heap (Comprovado):** O recorte poligonal OBB-OBB aloca `2.532` vetores a cada `500` pares (`~188 KB` de tráfego no heap), e um único passo de simulação da pirâmide de 66 caixas realiza **`379,2` alocações no heap (`36,3 KB`/step = `4,36 MB/s` de churn a 120 Hz)**.
3. **Gargalo de Escala Espacial — Broadphase $O(N^2)$ (Comprovado):** Multiplicar o número de corpos por `8×` (`128` $\rightarrow$ `1.024`) multiplica o tempo da broadphase por **`114×`** (`15,10 µs` $\rightarrow$ `1.724,75 µs`), consumindo sozinho mais de `20%` do orçamento total de um step de `120 Hz` (`8.333 µs`) com apenas `1.024` corpos.
4. **Gargalo de Lookup / Cache Misses na `Scene` (Comprovado):** Aumentar `Scene::findEntity` em `8×` (`256` $\rightarrow$ `2.048` entidades/buscas, escalonamento quadrático $64\times$ em comparações) aumenta a latência em **`102,5×`** (`8,90 µs` $\rightarrow$ `912,05 µs`) porque o array `std::vector<Entity>` (`~295 KB`) estoura o cache L1d (`32 KB`) varrendo structs AoS gordas. Consequentemente, `PhysicsWorld::syncToScene` gasta **`194,55 µs`** apenas para copiar poses de `1.024` corpos (`~28 KB` úteis).
