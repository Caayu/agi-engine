# AGI Engine — Roadmap de Performance Orientado por Dados (`v0.3.0` – `v0.5.0+`)

## PERF-01 — observação antes de otimização (2026-11-29)

O [Performance Observatory](PERF_01_OBSERVATORY.md) fixa o protocolo do cenário
jogável e as metas aspiracionais: referência 5800X / RX 7700 XT 12 GB / 32 GB,
4K de saída Ultra com RT e 60 FPS reais (reconstrução temporal permitida, sem
depender de FG), objetivo adicional de 120 FPS e modo estável de 30 FPS para
hardware antigo. Não são capacidades entregues do renderer atual. A PERF-01
mede a fundação raster existente, sem otimizações nem RT/upscaling; a PERF-02
deverá selecionar intervenções pelo caminho crítico medido, qualidade
perceptível por milissegundo e risco, não pela utilização isolada de hardware.

As fases abaixo preservam a proposta histórica; não substituem o diagnóstico
atual nem autorizam antecipar jobs, GPU-driven ou dependências.

**Base de evidência:** Medições diretas e estimativas documentadas em [PERFORMANCE_BASELINE.md](PERFORMANCE_BASELINE.md) (`v0.2.0` / `v0.2.1` em `AMD Ryzen 7 5800X` + `AMD Radeon RX 7700 XT`).  
**Integração de Longo Prazo:** Este documento detalha as entregas técnicas imediatas que compõem as Fases 1–6 do [MASTER_ROADMAP.md](MASTER_ROADMAP.md).

> [!NOTE]
> Nenhuma das propostas abaixo foi iniciada na `v0.2.0` ou na `v0.2.1`. Cada fase possui justificativa empírica nos gargalos medidos, critérios quantitativos de aceitação e escopo delimitado para commits auditáveis após a revisão independente da `v0.2.1`.

---

## Pré-condições da próxima entrega

A `v0.2.2` executou as correções abaixo; os gates ainda abertos e a nova referência de medição (`*_v2`, janela GPU completa) estão no [encerramento v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md), e a ordem executável da Fase 1 tática está em [V0_3_DATA_ORIENTED_FOUNDATION.md](V0_3_DATA_ORIENTED_FOUNDATION.md). Os números `math.*_1k` citados abaixo são IDs históricos sem sufixo, não comparáveis com `_v2`. A [auditoria de 2026-11-27](audits/2026-11-27-engineering-audit.md) precede as otimizações: fechar tratamento de falhas/fences DX12, definir publicação coerente do profiler antes de jobs e corrigir a identidade/amostragem dos benchmarks. Aplicar os [Quality Gates](QUALITY_GATES.md). Metas abaixo são hipóteses de orçamento, não garantias de ganho; zero-alloc deve especificar capacidade reservada, warmup e comportamento de overflow. Broadphase espacial requer oracle exaustivo sem falsos negativos, inclusive em teleportes e mudanças de tamanho/campo.

## Visão Geral das Fases Táticas

```mermaid
flowchart LR
    V02["v0.2.0 / v0.2.1 (Entregues; gates pendentes)\nPerformance Foundation:\nProfilers CPU/GPU,\nUpload Arena, Fence GC & Baselines"]
    V03["v0.3.0 (Próximo Passo)\nZero-Alloc Hot Paths,\nTRS Direta & Cache por Frame,\nHandles O(1) Scene/Physics"]
    V04["v0.4.0\nBroadphase Espacial (BVH/SAP),\nFrustum Culling & Draw Sorting,\nD3D12 Heap Suballocation & Async Copy"]
    V05["v0.5.0+\nLayouts SoA + SIMD AVX2,\nJob System Multi-Core,\nBindless & GPU-Driven Rendering"]

    V02 --> V03 --> V04 --> V05
```

---

## Fase 1 Tática — `v0.3.0`: Eliminação de Alocações no Hot Path, Matemática TRS Direta e Indexação $O(1)$

> **Status (2026-11-28):** fase entregue e encerrada com exceção explícita para o gate de cauda — resultados, metas e decisões no [encerramento v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md), seção 11. O texto abaixo é a proposta original, preservada; os valores dela são da v0.2.x.

**Prioridade Máxima — Maior retorno por linha de código, zero quebra de modelo mental.**

### 1.1. Zero Alocações Dinâmicas na Física (`Narrowphase` e `PhysicsWorld`)
- **Problema comprovado (medição direta):** `physics.narrowphase_obb_obb_500` realiza `2.532` alocações via `operator new` (`188,5 KB`); `physics.world_pyramid_stack_66` realiza `379,2` alocações (`36,3 KB`) por substep.
- **Mudança proposta:**
   1. Substituir `std::vector<math::Vec3>` e `std::vector<CandidateContact>` em `clipPolygonAgainstPlane` / `collideBoxBox` ([../engine/src/physics/Narrowphase.cpp](../engine/src/physics/Narrowphase.cpp)) por buffers fixos na stack (`FixedPolygon<12>`, *ping-pong*). Como um quadrilátero recortado por 4 planos gera no máximo `8` vértices, a alocação dinâmica cai para **zero** e torna o contrato `noexcept` genuinamente seguro.
  2. Persistir `m_worldBounds` e `m_localAnchors` como membros reutilizados em `PhysicsWorld` (`clear()` mantém `capacity()`).
  3. Substituir `std::unordered_map<u64, CachedManifold>` (que desaloca nós em `clear()` todo substep) por tabela hash aberta plana pré-alocada (ou vetor ordenado com busca binária).
- **Meta mensurável no `agi_benchmarks`:**
  - `avgHeapAllocs == 0.0` em regime estacionário para `narrowphase_obb_obb_500`, `world_pyramid_stack_66`, `world_mixed_arena_160` e `broadphase_*`.
  - Redução expressiva na mediana de `physics.narrowphase_obb_obb_500` frente à baseline (`333,55 µs` em `v0.2.0` / `384,20 µs` em `v0.2.1`).

### 1.2. Composição Direta TRS + Cache de Matrizes por Frame no Renderer
- **Problema comprovado + estimativa extrapolada:** O microbenchmark isolado `math.transform_world_and_normal_1k` mede `110,57 µs` (`109,50 µs` mediana em `v0.2.0`), e `Renderer::renderScene` executa esse par **duas vezes por entidade por frame** (`ShadowPass` + `ForwardPass`). Por extrapolação linear desse microbenchmark (`3 × 110,57 µs ≈ 331,7 µs`), estima-se que o cálculo redundante represente cerca da metade dos `665,89 µs` de CPU medidos em `render.offscreen_frame_1500_entities` — hipótese que será testada diretamente por comparação A/B do frame completo na `v0.3.0`.
- **Mudança proposta:**
  1. Reescrever `Transform::worldMatrix()` compondo diretamente a matriz $3 \times 3$ escalada do quaternion + translação (eliminando `3` construções `Mat4` e `2` multiplicações $4 \times 4`).
  2. Reescrever `Transform::normalMatrix()` analiticamente a partir da rotação e escala inversa $\mathbf{R} \cdot \text{diag}(s_x^{-1}, s_y^{-1}, s_z^{-1})$ (eliminando a chamada duplicada a `worldMatrix()` e a inversão $4 \times 4$ por cofatores).
  3. No `Renderer::renderScene`, pré-computar `PerObjectCBData` **uma única vez por entidade visível por frame**, reutilizando o `gpuAddress` da `FrameUploadArena` tanto no `ShadowPass` quanto no `ForwardPass` (reduzindo também em `~50%` os bytes consumidos na upload arena por objeto sombreado).
- **Meta mensurável no `agi_benchmarks`:**
  - Redução drástica medida diretamente em `math.transform_world_and_normal_1k`, `render.submission_cpu_2000_entities` e `render.offscreen_frame_1500_entities`.

### 1.3. Tabelas Esparsas $O(1)$ e Handles Geracionais em `Scene` e `PhysicsWorld`
- **Problema comprovado (medição direta):** `scene.find_entity_by_id_2048` leva `912,05 µs` (`v0.2.0`) e `scene.physics_sync_1024` leva `192,40 µs` (`v0.2.0`) devido à busca linear $O(E)$ em structs AoS gordas; além disso, `createEntity`/`createBody` retornam referências instáveis.
- **Mudança proposta:**
  1. Adicionar índice esparso `id -> denseIndex` com geração para validação de handles obsoletos em `Scene` e `PhysicsWorld`.
  2. Em `PhysicsWorld::syncToScene`, iterar apenas corpos dinâmicos/cinemáticos acordados fazendo acesso $O(1)$ ao transform correspondente.
- **Meta mensurável no `agi_benchmarks`:**
  - Queda de ordens de grandeza na latência de `scene.find_entity_by_id_2048` e `scene.physics_sync_1024`.

---

## Fase 2 Tática — `v0.4.0`: Aceleração Espacial, Culling, Batching e Memória D3D12

1. **Broadphase Espacial Dinâmica (BVH Dinâmica com AABBs Expandidas vs Sweep-and-Prune):**
   - Cachear AABBs de corpos estáticos e adormecidos; eliminar o escalonamento $O(B^2)$ (`1.724,75 µs` em `1.024` corpos) e acelerar `PhysicsWorld::raycast` de $O(B)$ para $O(\log B)$.
2. **Frustum Culling (Câmera + Ortográfico de Sombra) e Ordenação de Draw Packets:**
   - Testar volumes delimitadores contra os 6 planos do frustum em lote e ordenar draws sobreviventes por chave de 64 bits (`PSO | SRV | MeshId`) para reduzir trocas redundantes de estado D3D12.
3. **Subalocador de VRAM (`ID3D12Heap` + `CreatePlacedResource`) e Fila `COPY` Assíncrona:**
   - Eliminar o desperdício de alinhamento de `64 KB` por buffer pequeno (`CreateCommittedResource` por `Mesh`) e realizar uploads em `D3D12_COMMAND_LIST_TYPE_COPY` sem `waitForGpuIdle()` bloqueante.
4. **Expansão Configurável de Descriptor Heaps:**
   - Tornar capacidades `kMaxSrvDescriptors` / `kMaxDsvDescriptors` configuráveis em `GraphicsDeviceDesc`.

---

## Fase 3 Tática — `v0.5.0+`: Especialização em Hardware, Paralelismo Multi-Core e Pipeline GPU-Driven

1. **Separação Quente/Frio (SoA) & Vetorização SIMD (`AVX2` / `FMA`):**
   - Processar blocos de 8 transformações/AABBs em registradores YMM de 256 bits e isolar `SolverBody` (`64 B`) para reduzir *cache misses* nas `16` iterações do solver SI.
2. **Job System Leve Baseado em Work-Stealing:**
   - Paralelizar narrowphase, resolução de ilhas independentes de contatos (*island splitting*) e gravação paralela de `ID3D12GraphicsCommandList` aproveitando os acumuladores atômicos `thread_local` do `CpuProfiler`.
3. **Bindless Rendering (`SM 6.6`) & GPU-Driven Submission (`ExecuteIndirect`):**
   - Substituir Root CBVs individuais por `StructuredBuffer` indexado e *indirect draws* filtrados em compute shader na GPU.
