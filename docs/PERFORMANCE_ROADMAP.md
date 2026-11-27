# AGI Engine — Roadmap de Performance Orientado por Dados

**Base de evidência:** Medições reais documentadas em [PERFORMANCE_BASELINE.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/PERFORMANCE_BASELINE.md) (`v0.2.0` em `AMD Ryzen 7 5800X` + `AMD Radeon RX 7700 XT`).

> [!NOTE]
> Nenhuma das propostas abaixo foi aplicada especulativamente na v0.2.0. Cada fase possui justificativa empírica direta nos gargalos medidos, critérios quantitativos de aceitação e escopo delimitado para commits auditáveis.

---

## Visão Geral das Fases

```mermaid
flowchart LR
    V02["v0.2.0 (Concluída)\nPerformance Foundation:\nProfilers CPU/GPU, Memória,\nUpload Arena & Fence GC,\nagi_benchmarks"]
    V03["v0.3.0 (Próximo Passo)\nZero-Alloc Hot Paths,\nTRS Direta & Cache por Frame,\nHandles O(1) Scene/Physics"]
    V04["v0.4.0\nBroadphase Espacial (BVH/SAP),\nFrustum Culling & Draw Sorting,\nD3D12 Heap Suballocation & Async Copy"]
    V05["v0.5.0+\nLayouts SoA + SIMD AVX2,\nJob System Multi-Core,\nBindless & GPU-Driven Rendering"]

    V02 --> V03 --> V04 --> V05
```

---

## Fase 1 — `v0.3.0`: Eliminação de Alocações no Hot Path, Matemática TRS Direta e Indexação $O(1)$

**Prioridade Máxima — Maior retorno por linha de código, zero quebra de modelo mental.**

### 1.1. Zero Alocações Dinâmicas na Física (`Narrowphase` e `PhysicsWorld`)
- **Problema comprovado:** `physics.narrowphase_obb_obb_500` realiza `2.532` alocações de heap (`188,5 KB`); `physics.world_pyramid_stack_66` realiza `379,2` alocações (`36,3 KB`) por substep.
- **Mudança proposta:**
  1. Substituir `std::vector<math::Vec3>` e `std::vector<CandidateContact>` em `clipPolygonAgainstPlane` / `collideBoxBox` ([Narrowphase.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/Narrowphase.cpp)) por buffers fixos na stack (`FixedPolygon<12>`, double-buffered ping-pong). Como um quadrilátero recortado por 4 planos gera no máximo `8` vértices, a alocação dinâmica cai exatamente para **zero** e torna o contrato `noexcept` genuinamente seguro.
  2. Persistir `m_worldBounds` e `m_localAnchors` como membros reutilizados em `PhysicsWorld` (`clear()` mantém `capacity()`).
  3. Substituir `std::unordered_map<u64, CachedManifold>` (que desaloca nós em `clear()` todo substep) por tabela hash aberta plana pré-alocada (ou vetor ordenado com `std::lower_bound` / *double-buffered flat map*).
- **Meta mensurável no `agi_benchmarks`:**
  - `avgHeapAllocs == 0.0` em regime estacionário para `narrowphase_obb_obb_500`, `world_pyramid_stack_66`, `world_mixed_arena_160` e `broadphase_*`.
  - Redução de `>= 35%` na mediana de `physics.narrowphase_obb_obb_500` (`333,5 µs` $\rightarrow$ `< 215 µs`).

### 1.2. Composição Direta TRS + Cache de Matrizes por Frame no Renderer
- **Problema comprovado:** `math.transform_world_and_normal_1k` custa `110,57 µs` e é executado **duas vezes por entidade por frame** (`ShadowPass` + `ForwardPass`), consumindo `~331,7 µs` (`49,8%`) dos `665,89 µs` de CPU em `render.offscreen_frame_1500_entities`.
- **Mudança proposta:**
  1. Reescrever `Transform::worldMatrix()` compondo diretamente a matriz $3 \times 3$ escalada do quaternion + coluna de translação (eliminando `3` construções `Mat4` e `2` multiplicações $4 \times 4$).
  2. Reescrever `Transform::normalMatrix()` analiticamente a partir da rotação e escala inversa $\mathbf{R} \cdot \text{diag}(s_x^{-1}, s_y^{-1}, s_z^{-1})$ (eliminando a chamada duplicada a `worldMatrix()` e a inversão $4 \times 4$ por cofatores).
  3. No `Renderer::renderScene`, pré-computar o buffer `PerObjectCBData` (ou um `ShadowCBData` enxuto apenas com `uWorld`) **uma única vez por entidade visível por frame** em `RenderPrep`, reutilizando o endereço `gpuAddress` da `FrameUploadArena` tanto no `ShadowPass` quanto no `ForwardPass`!
- **Bônus imediato:** Reutilizar o mesmo `PerObjectCB` da `FrameUploadArena` entre `ShadowPass` e `ForwardPass` também **corta pela metade (`-50%`) o consumo de banda e memória da `FrameUploadArena`** (`768 KB` $\rightarrow$ `384 KB` para `1.500` entidades)!
- **Meta mensurável no `agi_benchmarks`:**
  - `math.transform_world_and_normal_1k`: `109,5 µs` $\rightarrow$ `< 18 µs` (`> 6×` mais rápido).
  - `render.offscreen_frame_1500_entities` (CPU): `665,8 µs` $\rightarrow$ `< 340 µs` (`~2×` mais rápido).

### 1.3. Tabelas Esparsas $O(1)$ e Handles Geracionais em `Scene` e `PhysicsWorld`
- **Problema comprovado:** `scene.find_entity_by_id_2048` leva `912,05 µs` e `scene.physics_sync_1024` leva `192,40 µs` devido à busca linear $O(E)$ em structs AoS gordas; além disso, `createEntity`/`createBody` retornam referências instáveis.
- **Mudança proposta:**
  1. Adicionar vetor esparso `id -> denseIndex` (com geração opcional para detectar IDs obsoletos) em `Scene` e `PhysicsWorld`.
  2. Em `PhysicsWorld::syncToScene`, iterar apenas corpos dinâmicos/cinemáticos acordados (`!isSleeping`) fazendo acesso $O(1)$ ao transform correspondente.
- **Meta mensurável no `agi_benchmarks`:**
  - `scene.find_entity_by_id_2048`: `912,05 µs` $\rightarrow$ `< 8 µs` (`> 100×` mais rápido).
  - `scene.physics_sync_1024`: `192,40 µs` $\rightarrow$ `< 6 µs` (`> 30×` mais rápido).

---

## Fase 2 — `v0.4.0`: Aceleração Espacial, Culling, Batching e Gerenciamento Avançado de Memória D3D12

1. **Broadphase Espacial Dinâmica (BVH Dinâmica com AABBs Expandidas ou Sweep-and-Prune):**
   - Cachear AABBs de corpos estáticos e adormecidos; reduzir `physics.broadphase_1024` de `1.724,75 µs` para `< 80 µs` e acelerar `PhysicsWorld::raycast` de $O(B)$ para $O(\log B)$.
2. **Frustum Culling (Câmera + Ortográfico de Sombra) e Ordenação de Draw Packets:**
   - Extrair os 6 planos do frustum em `RenderPrep`, testar esferas/AABBs delimitadoras das malhas em lote e ordenar draws sobreviventes por chave de 64 bits (`PSO | SRV | MeshId`) para eliminar trocas redundantes de `IASetVertexBuffers`, `IASetIndexBuffer` e `SetGraphicsRootDescriptorTable`.
3. **Subalocador de VRAM (`ID3D12Heap` + `CreatePlacedResource`) e Fila `COPY` Assíncrona:**
   - Eliminar o desperdício de alinhamento de `64 KB` por buffer pequeno (`CreateCommittedResource` por `Mesh`) agrupando geometrias estáticas em blocos maiores de `ID3D12Heap` + `ExecuteUpload` assíncrono em `D3D12_COMMAND_LIST_TYPE_COPY` sem `waitForGpuIdle()` bloqueante.
4. **Expansão Configurável de Descriptor Heaps:**
   - Tornar capacidades `kMaxSrvDescriptors` / `kMaxDsvDescriptors` configuráveis em `GraphicsDeviceDesc` com validação explícita.

---

## Fase 3 — `v0.5.0+`: Especialização em Hardware, Paralelismo Multi-Core e Pipeline GPU-Driven

1. ** Separação Quente/Frio (SoA) & Vetorização SIMD (`AVX2` / `FMA`):**
   - Processar blocos de 8 transformações/AABBs simultaneamente em registradores YMM de 256 bits e separar um array compacto `SolverBody` (`64 B`) para reduzir *cache misses* nas `16` iterações do solver SI (`125,6 µs` na pirâmide de 66 caixas).
2. **Job System Leve Baseado em Work-Stealing:**
   - Paralelizar narrowphase, resolução de ilhas independentes de contatos (*island splitting*) e gravação paralela de `ID3D12GraphicsCommandList` nos 8 núcleos / 16 threads do processador, aproveitando os acumuladores `thread_local` já prontos no `CpuProfiler`.
3. **Bindless Rendering (SM 6.6) & GPU-Driven Submission (`ExecuteIndirect`):**
   - Substituir Root CBVs individuais por `StructuredBuffer` indexado por `SV_InstanceID` / Root Constants e *indirect draws* filtrados por compute shader na GPU.
