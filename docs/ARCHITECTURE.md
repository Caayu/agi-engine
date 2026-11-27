# AGI Engine — Auditoria e Documentação de Arquitetura (v0.2.0)

Este documento descreve a arquitetura real da **AGI Engine v0.2.0**, consolidando a auditoria técnica completa dos subsistemas de núcleo, matemática, cena, física 3D e renderização Direct3D 12.

> [!IMPORTANT]
> Em conformidade com os princípios da engine, este documento diferencia rigorosamente **Funcionalidades Existentes**, **Problemas Comprovados** (com localização exata no código e confirmação empírica), **Hipóteses Técnicas** e **Propostas Futuras**.

---

## 1. Visão Geral dos Módulos (Funcionalidades Existentes)

```mermaid
flowchart TD
    App["agi::Application (Loop Principal, Clock, Eventos)"]
    Win["agi::Window + InputSystem (Win32)"]
    Scene["agi::Scene (Entities, Camera, Lights, Transform)"]
    Phys["agi::PhysicsWorld + Narrowphase (6-DOF SI Solver, SAT/SH, CCD)"]
    Ren["agi::Renderer (2-Pass Forward: ShadowMap 2048 + LitForward ACES)"]
    Dev["agi::GraphicsDevice (D3D12 Queue, Upload Arenas, Heaps, Deferred GC)"]
    Prof["agi::CpuProfiler + MemoryTracker + D3D12 GPU Timestamps"]

    App --> Win
    App --> Scene
    App --> Phys
    App --> Ren
    App --> Dev
    Phys -->|syncToScene| Scene
    Ren -->|Grava CommandList + Upload CBVs| Dev
    Ren -->|Lê Entities| Scene
    App -.-> Prof
    Phys -.-> Prof
    Ren -.-> Prof
    Dev -.-> Prof
```

### Subsistemas Implementados em v0.2.0
- **`agi::core`** ([Application.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/core/Application.hpp), [Profiler.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/core/Profiler.hpp), [MemoryStats.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/core/MemoryStats.hpp), [Time.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/core/Time.hpp), [Log.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/core/Log.hpp)):
  - Ciclo de vida da aplicação, relógio monotônico com clamp de `deltaTime` (`100 ms`), logging thread-safe, profiler RAII `thread_local` de 11 zonas com custo zero em `Distribution`, e rastreador atômico de alocações de heap por frame.
- **`agi::math`** ([Vec2.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Vec2.hpp), [Vec3.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Vec3.hpp), [Vec4.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Vec4.hpp), [Mat3.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Mat3.hpp), [Mat4.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Mat4.hpp), [Quat.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Quat.hpp)):
  - Álgebra linear escalar `float` (*row-major*, convenção de vetor-coluna compatível sem transposição com HLSL `row_major float4x4`), projeções *left-handed* Direct3D (`z` em `[0, 1]`) e quaternions.
- **`agi::scene`** ([Scene.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/scene/Scene.hpp), [Entity.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/scene/Entity.hpp), [Transform.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/scene/Transform.hpp), [Camera.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/scene/Camera.hpp)):
  - Contêiner plano `std::vector<Entity>`, câmera perspectiva orbital/livre, luz direcional com parâmetros ortográficos de sombra, luz pontual e neblina atmosférica.
- **`agi::physics`** ([PhysicsWorld.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/physics/PhysicsWorld.hpp), [Narrowphase.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/physics/Narrowphase.hpp), [RigidBody.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/physics/RigidBody.hpp)):
  - Simulação determinística em passo fixo (`120 Hz`) com sub-passos adaptativos de CCD (até `16` sub-passos), detecção exata Esfera-Esfera, Esfera-OBB e OBB-OBB (SAT de 15 eixos + recorte Sutherland-Hodgman com redução para 4 contatos), solver iterativo Sequential Impulse (`16` iterações de velocidade + `5` iterações posicionais Split-Impulse NGS), cone de atrito estático/dinâmico de Coulomb, *warm-starting* e *sleeping*.
- **`agi::renderer`** ([GraphicsDevice.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/renderer/GraphicsDevice.hpp), [Renderer.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/renderer/Renderer.hpp), [D3D12Internal.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/D3D12Internal.hpp)):
  - Backend explícito Direct3D 12 com suporte *windowed* (`DXGI_SWAP_EFFECT_FLIP_DISCARD` + `DXGI_PRESENT_ALLOW_TEARING` quando VSync desligado) e *headless/offscreen*, `kFrameCount = 2` frames em voo, arenas de upload multi-página alinhadas em `256 B`, fila de destruição diferida por fence, timestamp queries assíncronas de GPU e pipeline forward de 2 passagens (`ShadowDepth` + `LitForward`).

---

## 2. Auditoria de Complexidade Algorítmica (Comprovada)

Seja $E$ o número de entidades na `Scene`, $B$ o número total de `RigidBody`, $P$ o número de pares candidatos da broadphase, $M$ o número de manifolds de contato ativos, $I_v = 16$ as iterações de velocidade e $I_p = 5$ as iterações de posição:

| Subsistema / Operação | Localização | Complexidade Tempo | Complexidade Espaço Auxiliar | Observação Técnica |
| :--- | :--- | :---: | :---: | :--- |
| `Scene::createEntity` | [Scene.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/scene/Scene.cpp#L5-L11) | $O(1)$ amortizado | $O(1)$ | Realoca `std::vector<Entity>` ao crescer. |
| `Scene::findEntity(id)` | [Scene.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/scene/Scene.cpp#L13-L29) | $O(E)$ | $O(1)$ | Busca linear sequencial em struct AoS gorda. |
| `Scene::findEntityByName` | [Scene.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/scene/Scene.cpp#L31-L38) | $O(E \cdot L)$ | $O(1)$ | Comparação de strings linear sobre todas as entidades. |
| `PhysicsWorld::findBody` / `removeBody` | [PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L85-L101) | $O(B)$ | $O(1)$ | `std::erase_if` desloca elementos subsequentes. |
| `PhysicsWorld::computeBroadphasePairs` | [PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L315-L344) | $O(B^2)$ | $O(B + P)$ | Calcula `B` AABBs e testa $\frac{B(B-1)}{2}$ pares. |
| `PhysicsWorld::detectCollisions` (Narrowphase) | [PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L346-L407) | $O(P)$ | $O(M)$ | Avalia SAT/clipping e consulta `m_manifoldCache` ($O(1)$ médio). |
| `PhysicsWorld` Constraint Solver | [PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L175-L291) | $O(M \cdot (I_v + I_p))$ | $O(M)$ | 16 iterações de velocidade + 5 iterações NGS sobre até 4 pontos/manifold. |
| `PhysicsWorld::syncToScene` | [PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L584-L595) | **$O(B \cdot E)$** | $O(1)$ | **Quadrático:** chama `scene.findEntity` ($O(E)$) para cada corpo vinculado! |
| `PhysicsWorld::raycast` | [PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L615-L642) | $O(B)$ | $O(1)$ | Testa interseção analítica contra todos os corpos sem filtro AABB/BVH. |
| `Renderer::renderScene` | [Renderer.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/Renderer.cpp#L339-L473) | $O(2E)$ | $O(1)$ | Duas varreduras lineares completas sem *frustum culling* nem ordenação de estado. |

---

## 3. Problemas Comprovados na Arquitetura Atual

> [!WARNING]
> Os problemas listados abaixo foram verificados diretamente no código-fonte e quantificados pela suíte `agi_benchmarks` (ver [PERFORMANCE_BASELINE.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/PERFORMANCE_BASELINE.md)). As falhas críticas de corrupção/segurança de memória D3D12 (itens 3.1 e 3.2) **foram corrigidas na v0.2.0**; os gargalos algorítmicos e de layout (itens 3.3 a 3.7) foram preservados sem otimização especulativa para guiar o ciclo v0.3.0.

### 3.1. [CORRIGIDO EM v0.2.0] Overflow Corruptivo na `FrameUploadArena`
- **Problema original (v0.1.0):** `FrameUploadArena::allocateConstant` possuia capacidade fixa única de `512 KB` (`2.048` blocos de `256 B`). Ao atingir `> 1.023` entidades com sombra (`1 PerFrameCB + 1024 Shadow + 1024 Forward = 2049` alocações), retornava `gpuBase` (offset `0`), vinculando o `PerFrameCBData` como matriz de mundo (`PerObjectCB`) dos objetos excedentes e disparando `AGI_LOG_ERROR` com lock de mutex a cada draw call.
- **Correção aplicada em v0.2.0** ([D3D12Internal.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/D3D12Internal.hpp#L105-L378), [Renderer.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/Renderer.cpp#L373-L469)):
  - `FrameUploadArena` agora retorna `FrameUploadAllocation` explícito (`gpuAddress == 0` em falha, **jamais** `gpuBase`).
  - Suporta crescimento dinâmico por páginas encadeadas (`D3D12_HEAP_TYPE_UPLOAD`) até um teto configurável (`64 MB` padrão), mantendo todas as páginas anteriores mapeadas e intactas até o fence do frame completar.
  - Em caso de limite rígido atingido, o `Renderer` descarta o draw excedente de forma limpa (`RenderStats::droppedDraws`) e limita o log de erro a uma única mensagem por frame.

### 3.2. [CORRIGIDO EM v0.2.0] Destruição Prematura de Recursos e Descriptors D3D12 em Voo
- **Problema original (v0.1.0):** Destrutores e métodos de recriação de `Mesh`, `Texture2D` e `ShadowMap` liberavam imediatamente `ID3D12Resource` e devolviam índices SRV/DSV para `freeSrvSlots`/`freeDsvSlots` enquanto listas de comando ainda estavam abertas ou em execução na GPU, além de reterem ponteiro cru `GraphicsDevice::Impl*` sujeito a *dangling pointer* se o recurso sobrevivesse ao `GraphicsDevice`.
- **Correção aplicada em v0.2.0** ([D3D12Internal.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/D3D12Internal.hpp#L393-L775)):
  - `Mesh`, `Texture2D`, `ShadowMap` e `Renderer` utilizam `std::weak_ptr<GraphicsDevice::Impl>`.
  - Recursos e descriptors liberados entram na fila `deferredDeletions` marcada com o valor de `ID3D12Fence` da submissão correspondente (`kPendingOpenFrameFence` enquanto o frame está aberto, convertido no `fenceValue` exato em `endFrame()`), sendo reciclados somente quando `fence->GetCompletedValue() >= retireFenceValue`.

### 3.3. [COMPROVADO — Alvo v0.3.0] Alocações Dinâmicas de Heap nos Hot Paths da Física
1. **`Narrowphase::collideBoxBox` ([Narrowphase.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/Narrowphase.cpp#L44-L82), [L487-L501](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/Narrowphase.cpp#L487-L501)):**
   - Apesar de marcada `noexcept` (risco de `std::terminate` em `std::bad_alloc`), aloca **6 instâncias de `std::vector` no heap por par OBB-OBB em colisão face-face** (`poly` inicial + 4 chamadas a `clipPolygonAgainstPlane` + `surviving`). Medição real em `physics.narrowphase_obb_obb_500`: **2.532 alocações de heap** a cada 500 pares! Um polígono convexo de 4 vértices recortado por 4 planos possui no máximo **8 vértices** e cabe inteiramente na stack (`std::array<Vec3, 12>`).
2. **`PhysicsWorld::computeBroadphasePairs` ([PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L324)):**
   - Aloca e destrói `std::vector<AABB> worldBounds(count)` no heap **a cada substep**.
3. **`PhysicsWorld::stepSingleInternal` ([PhysicsWorld.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/PhysicsWorld.cpp#L186-L209)):**
   - Executa `m_manifoldCache.clear()` seguido de reinserções em `std::unordered_map<u64, CachedManifold>` **a cada substep** (desalocando e realocando nós de lista encadeada de buckets no heap!), além de alocar `std::vector<LocalSurfaceAnchor> anchors(m_manifolds.size())` por substep. Na pirâmide de 66 caixas (`physics.world_pyramid_stack_66`), isso gera **379,2 alocações (`36.349 B`) por único step** (`~45.500 alocações/s` a 120 Hz).

### 3.4. [COMPROVADO — Alvo v0.3.0] Trabalho Matemático Redundante severo em `Transform` e `Renderer`
1. **`Transform::worldMatrix()` ([Transform.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/scene/Transform.cpp#L5-L10)):**
   - Constrói três matrizes `Mat4` completas (`translate`, `rotation.toMat4()` com `std::sqrt`, `scale`) e executa duas multiplicações completas $4 \times 4$ (`t * r * s`), em vez de compor diretamente os 12 coeficientes afins TRS.
2. **`Transform::normalMatrix()` ([Transform.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/scene/Transform.cpp#L12-L14)):**
   - Invoca `worldMatrix()` **novamente do zero** e calcula a inversa geral $4 \times 4$ por cofatores (`Mat4::inverse()`, ~200 FLOPs) + `transpose()`, quando para uma transformação TRS a matriz normal $3 \times 3$ é simplesmente $\mathbf{R} \cdot \text{diag}(s_x^{-1}, s_y^{-1}, s_z^{-1})$.
3. **Duplicação entre `ShadowPass` e `ForwardPass` ([Renderer.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/Renderer.cpp#L406-L407), [L445-L446](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/Renderer.cpp#L445-L446)):**
   - O `Renderer` recalcula `worldMatrix()` **e** `normalMatrix()` no `ShadowPass` (onde [ShadowDepth.hlsl](file:///C:/Users/kaio-/workspace/ag-engine/shaders/ShadowDepth.hlsl#L38-L44) **sequer lê `uNormalMatrix`**!) e recalcula ambos **pela segunda vez** no `ForwardPass` para a mesma entidade estática no frame. Em `1.500` entidades, essa matemática redundante consome **`~331,7 µs` (~50% de todo o tempo de CPU do frame!)**.
4. **Inércia e Rotações na Física ([Mat3.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/include/agi/math/Mat3.hpp#L38-L47), [RigidBody.cpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/physics/RigidBody.cpp#L51-L60)):**
   - `Mat3::fromQuat` constrói um `Mat4` intermediário; `RigidBody::updateWorldInertia()` multiplica duas matrizes $3 \times 3$ completas contra uma matriz diagonal e é chamado inclusive para corpos adormecidos na Fase 1 e dentro do loop interno por ponto de contato do solver NGS.

### 3.5. [COMPROVADO — Alvo v0.3.0/v0.4.0] Cache Locality (AoS Gordo e Indireções)
- **`Entity` (~144 bytes em x64):** Mistura `EntityId` (`4 B`), `std::string name` (`32 B`), `Transform` (`40 B`), `std::shared_ptr<Mesh>` (`16 B`), `Material` (`48 B` contendo `std::shared_ptr<Texture2D>`) e flags (`2 B`). Em buscas por ID (`findEntity`) ou no `ShadowPass` (que só precisa de flags, `Transform` e `Mesh`), mais de 60% de cada linha de cache trazida para o L1d (`32 KB`) contém dados frios inutilizados.
- **`RigidBody` (~240 bytes em x64):** Embute `PhysicsMaterial` completo por valor — incluindo `std::string name` (`32 B`) — junto às velocidades e massas efetivas lidas 16 vezes por substep no solver.
- **Cadeia de indireção por draw call:** `entity.mesh->draw(device)` atravessa `shared_ptr<Mesh>` $\rightarrow$ `unique_ptr<Mesh::Impl>` $\rightarrow$ `D3D12_VERTEX_BUFFER_VIEW`, além de reemitir `IASetPrimitiveTopology` a cada objeto.

### 3.6. [COMPROVADO — Alvo v0.4.0] Sincronização Síncrona de Upload de Assets e Limites Fixos D3D12
- **Upload de assets bloqueante:** `GraphicsDevice::Impl::executeUpload` ([D3D12Internal.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/D3D12Internal.hpp#L862-L880)) submete na fila `DIRECT` e chama imediatamente `waitForGpuIdle()`, serializando o carregamento de malhas/texturas e impedindo *streaming* assíncrono em background.
- **Limites fixos de Descriptor Heaps ([D3D12Internal.hpp](file:///C:/Users/kaio-/workspace/ag-engine/engine/src/renderer/D3D12Internal.hpp#L25-L28)):**
  - `kFrameCount = 2` frames em voo.
  - `kMaxRtvDescriptors = 8` (2 usados pelo SwapChain/offscreen).
  - `kMaxDsvDescriptors = 8` (1 main depth + 1 shadow map = 2 usados).
  - `kMaxSrvDescriptors = 256` (teto rígido de 256 texturas/SRVs simultâneas).
- **Fragmentação interna de VRAM por `CreateCommittedResource`:** Cada `Mesh` faz duas chamadas independentes a `CreateCommittedResource` (VB + IB). Como o D3D12 alinha recursos *committed* em múltiplos de `64 KB`, um cubo de `1.152 B` (VB) + `144 B` (IB) consome **`131.072 B` (`128 KB`)** físicos de VRAM (~99% de *internal padding* confirmado por `liveBufferPlacedBytes` vs `liveBufferLogicalBytes`!).

### 3.7. [COMPROVADO — Alvo v0.3.0] Estabilidade de Referências na API de `Scene` e `PhysicsWorld`
- `Scene::createEntity` retorna `Entity&` e `PhysicsWorld::createBody` retorna `RigidBody&` apontando diretamente para `std::vector::back()`. Qualquer criação subsequente que realoque o vetor (ou `PhysicsWorld::removeBody` via `std::erase_if`) invalida silenciosamente ponteiros e referências retidos pelo chamador.

---

## 4. Hipóteses Técnicas (A Validar em Ciclos Futuros)

1. **Hipótese H1 (Gargalo secundário de submissão D3D12):** Após eliminar a recomputação de `Transform` no `Renderer`, estima-se que o tempo restante de gravação na CPU (`~330 µs` para `3.000` draws) seja dominado por mudanças redundantes de Root CBV / Descriptor Table / IA bindings por objeto e indireções `Mesh::Impl`, reduzível em >50% via ordenação por chave (`PSO -> Texture -> Mesh`) e *instancing* ou `StructuredBuffer` por frame.
2. **Hipótese H2 (Ponto de cruzamento Broadphase SAP vs BVH):** Para cenas com `100 < B < 2.000` onde >70% dos corpos são estáticos ou adormecidos, um *Sweep-and-Prune* 1D/3D com cache de AABBs estáticas pode superar uma árvore AABB dinâmica devido à melhor localidade sequencial em L1d, devendo ser comparado experimentalmente no `agi_benchmarks`.
3. **Hipótese H3 (Contenção de cache no Solver SI):** Separar um array paralelo compacto `SolverBody` (`64 bytes` alinhado à linha de cache contendo apenas `v`, `w`, `invMass`, `worldInvInertia`) deve reduzir significativamente o tempo de `PhysicsSolver` em pilhas grandes (`> 200` contatos) frente ao acesso aleatório atual em `RigidBody` (`~240 bytes`).

---

## 5. Propostas Futuras (Fora do Escopo da v0.2.0)

Consulte [PERFORMANCE_ROADMAP.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/PERFORMANCE_ROADMAP.md) para o plano sequenciado de engenharia das versões `v0.3.0`, `v0.4.0` e `v0.5.0+` (incluindo estruturas SoA/handles geracionais, broadphase espacial, *frustum culling*, subalocação de heaps D3D12, SIMD, Job System e renderização *GPU-driven*).
