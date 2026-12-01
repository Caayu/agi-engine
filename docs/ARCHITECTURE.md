# AGI Engine — Auditoria e Documentação de Arquitetura (`v0.2.1`)

Este documento descreve a arquitetura real implementada na **AGI Engine `v0.2.1`** (*Foundation Validation & Project Vision*), consolidando a auditoria técnica dos subsistemas de núcleo, matemática, cena, física 3D e renderização Direct3D 12. Para a arquitetura conceitual de longo prazo (21 subsistemas planejados), consulte [vision/TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md).

> [!IMPORTANT]
> Em conformidade com os princípios da engine, este documento diferencia rigorosamente **Funcionalidades Existentes**, **Problemas Comprovados** (com localização exata no código e confirmação empírica), **Estimativas Extrapoladas**, **Hipóteses Técnicas** e **Propostas Futuras**.

A revisão corrente está na [auditoria independente de 2026-11-27](audits/2026-11-27-engineering-audit.md). Ela distingue correções locais, problemas ainda abertos e validação executada. Links de linhas abaixo são referências históricas; prefira o símbolo nomeado ao navegar após mudanças.

---

## 1. Visão Geral dos Módulos Implementados

```mermaid
flowchart TD
    App["agi::Application (Loop Principal, Clock, Eventos)"]
    Win["agi::Window + InputSystem (Win32)"]
    Scene["agi::Scene (Entities, Camera, Lights, Transform)"]
    Phys["agi::PhysicsWorld + Narrowphase (6-DOF SI Solver, SAT/SH, CCD)"]
    Ren["agi::Renderer (2-Pass Forward: ShadowMap 2048 + LitForward ACES)"]
    Dev["agi::GraphicsDevice (D3D12 Queue, Upload Arenas, Heaps, Deferred GC)"]
    Prof["agi::CpuProfiler (Lock-Free Atomic TLS) + MemoryTracker + D3D12 GPU Timestamps"]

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

### Subsistemas Implementados em `v0.2.1`
- **`agi::core`** ([Application.hpp](../engine/include/agi/core/Application.hpp), [Profiler.hpp](../engine/include/agi/core/Profiler.hpp), [MemoryStats.hpp](../engine/include/agi/core/MemoryStats.hpp), [Time.hpp](../engine/include/agi/core/Time.hpp), [Log.hpp](../engine/include/agi/core/Log.hpp)):
  - Ciclo de vida da aplicação, relógio monotônico com clamp de `deltaTime` (`100 ms`), logging thread-safe, profiler RAII `thread_local` de 11 zonas com publicação atômica lock-free (`AtomicZoneAccumulator` alinhado em `64 B`) e macros de instrumentação desativadas em `Distribution`, além de rastreador atômico de alocações via `operator new`/`delete`.
- **`agi::math`** ([Vec2.hpp](../engine/include/agi/math/Vec2.hpp), [Vec3.hpp](../engine/include/agi/math/Vec3.hpp), [Vec4.hpp](../engine/include/agi/math/Vec4.hpp), [Mat3.hpp](../engine/include/agi/math/Mat3.hpp), [Mat4.hpp](../engine/include/agi/math/Mat4.hpp), [Quat.hpp](../engine/include/agi/math/Quat.hpp)):
  - Álgebra linear escalar `float` (*row-major*, convenção de vetor-coluna compatível sem transposição com HLSL `row_major float4x4`), projeções *left-handed* Direct3D (`z` em `[0, 1]`) e quaternions.
- **`agi::scene`** ([Scene.hpp](../engine/include/agi/scene/Scene.hpp), [Entity.hpp](../engine/include/agi/scene/Entity.hpp), [Transform.hpp](../engine/include/agi/scene/Transform.hpp), [Camera.hpp](../engine/include/agi/scene/Camera.hpp)):
  - Contêiner plano `std::vector<Entity>`, câmera perspectiva orbital/livre, luz direcional com parâmetros ortográficos de sombra, luz pontual e neblina atmosférica.
- **`agi::physics`** ([PhysicsWorld.hpp](../engine/include/agi/physics/PhysicsWorld.hpp), [Narrowphase.hpp](../engine/include/agi/physics/Narrowphase.hpp), [RigidBody.hpp](../engine/include/agi/physics/RigidBody.hpp)):
  - Simulação em passo fixo, reproduzível no mesmo build e ordem de execução (`120 Hz`) com sub-passos adaptativos de CCD (até `16` sub-passos), detecção em ponto flutuante Esfera-Esfera, Esfera-OBB e OBB-OBB (SAT de 15 eixos + recorte Sutherland-Hodgman com redução para 4 contatos), solver iterativo Sequential Impulse (`16` iterações de velocidade + `5` iterações posicionais Split-Impulse NGS), cone de atrito estático/dinâmico de Coulomb, *warm-starting* e *sleeping* por ilhas (v0.5.1: corpos que se tocam dormem e acordam juntos; um corpo adormecido não gera par, contato nem trabalho de solver, e acorda quando o que o sustenta muda — contrato em `PhysicsWorld.hpp`, seção *Sleeping*).
- **`agi::renderer`** ([GraphicsDevice.hpp](../engine/include/agi/renderer/GraphicsDevice.hpp), [Renderer.hpp](../engine/include/agi/renderer/Renderer.hpp), [D3D12Internal.hpp](../engine/src/renderer/D3D12Internal.hpp)):
  - Backend explícito Direct3D 12 com suporte *windowed* (`DXGI_SWAP_EFFECT_FLIP_DISCARD` + `DXGI_PRESENT_ALLOW_TEARING` quando VSync desligado) e *headless/offscreen*, `kFrameCount = 2` frames em voo, arenas de upload multi-página alinhadas em `256 B`, fila de destruição diferida por fence, timestamp queries assíncronas de GPU e pipeline forward de 2 passagens (`ShadowDepth` + `LitForward`).

### Atualização Consolidada — Módulos e Capacidades Implementados até `v0.6.0`

As seções originais abaixo preservam a auditoria histórica da `v0.2.1` com anotações da `v0.3.0`–`v0.5.1`. Desde então, a árvore `main` incorporou e testou os seguintes módulos reais:
- **Armazenamento Geracional (`agi::core::SlotMap`, `v0.3.0`):** handles geracionais de 64 bits (`EntityHandle`, `BodyHandle`) com acesso $O(1)$ e invalidação segura em remoções e `clear()` ([ADR 0003](adr/0003-generational-slot-storage.md)).
- **Broadphase e Consultas Espaciais (`agi::physics::DynamicAabbTree`, `SpatialQuery`, `v0.4.0`):** duas árvores AABB dinâmicas (estáticos + móveis) com reconstrução SAH e consultas `raycast`, `overlapAabb/Sphere/Box/Capsule`, `sphereCast` e `capsuleCast` ([ADR 0007](adr/0007-dynamic-aabb-tree-broadphase.md)).
- **Movimento, Câmeras e Input por Eventos (`agi::motion`, `agi::input`, `agi::platform`, `v0.5.0`–`v0.5.3` + `0c46522`):** `CharacterController` por cápsula varrida a `120 Hz` (degraus, rampas, bordas, sonda multi-corpo junto a obstáculos baixos, *coyote/jump buffer*, interface de forças/gravidade), `CharacterCamera` em 1ª e 3ª pessoa interpoladas, `Gamepad` (XInput) e `InputSystem::frameEvents()` + `InputMap` preservando toques curtos de teclado/mouse que começam e terminam dentro do mesmo frame.
- **Pipeline de Assets, Culling e Sombras Estáveis (`agi::assets`, `agi::renderer`, `v0.5.2`–`v0.5.3`):** importador `glTF 2.0 / GLB` (`GltfAsset` sobre `cgltf` + `stb_image`), `AssetCache` deduplicado, `SceneManifest` declarativo (`.scene`) com colisores ajustados aos limites do modelo, *frustum culling* por câmera/luz e sombras direcionais alinhadas à grade de texels com bias em unidades de mundo.
- **Executáveis Jogáveis, Diagnóstico e Agent Skills (`sandbox/`, `.agents/`):** `agi_physics_demo`, `agi_playground`, `agi_village` (*Nordic Living Village* com recarga a quente `F5` e `CollisionDebugView` `F3`) e as *Agent Skills* canônicas em `.agents/skills/`.
- **Arcana e Combate (`agi::arcana`, `agi::combat`, `v0.6.0`):** primeiros módulos de gameplay da engine, sem dependência de janela ou renderer. `ArcanaWorld` guarda manifestações mágicas num `SlotMap` e as avança por tick fixo (telecinese por mola amortecida com ganhos implícitos, campos gravitacionais sobre `RigidBody::gravityOverride`, corte de energia por *shape cast*, aprimoramento por `CharacterModifiers`) e aplica três artefatos de antimagia; `SwordFighter` dá as fases do golpe e a varredura da lâmina. A camada jogável do vilarejo fica em `sandbox/src/arcana/` ([v0.6 — Arcana & Combat](V0_6_ARCANA_AND_COMBAT.md)).
- **Elements (`agi::elements`, `v0.6.2`):** a matéria. `ElementWorld` depende só da física: cada corpo tem uma `Substance` no seu `PhysicsMaterial` e, enquanto está fora do equilíbrio, um registro num `SlotMap` (temperatura, água e gelo, combustível, chama); o chão guarda água localizada que congela num corpo estático de gelo. Fontes (calor ou frio como condutância para uma temperatura, pulsos de carga, água, vento como arrasto) agem sobre essas propriedades; os corpos são alcançados por consultas espaciais em torno do que está ativo, nunca por varredura. A Arcana passa a depender dele para as manifestações elementais; o RPG Core continua sem conhecer nenhum dos dois, e a conversão de exposição e carga em dano fica em `sandbox/src/arcana/ArcanaGame.cpp` ([v0.6.2 — AGI Elements](V0_6_2_ELEMENTS.md)).
- **Organic Progression (`agi::progression`, `v0.6.3`):** como um personagem se desenvolve. `ProgressionWorld` depende só do `core` e do `rpg::RpgWorld`. As definições (`Catalog`: perícias, o que se pode conhecer, capacidades únicas, fontes) ficam separadas do estado, que pertence a um personagem de identidade estável (`CharacterId`) e não ao combatente que o joga: valores permanentes como origem mais crescimento, pontos de prática por perícia, conhecimento, desbloqueios e usos de fonte. Só a progressão escreve a base do combatente vinculado, a partir desses valores e nunca de um valor efetivo; o `RpgWorld` continua sendo a autoridade sobre o que é efetivo. A prática entra por relato do jogo e é respondida na chamada; `advance` só move um relógio, e nada varre o mundo. O estado é serializado com ids estáveis e restaurado por inteiro ou recusado. O conteúdo experimental e a ligação com Arcana, Elements e a espada ficam em `sandbox/src/arcana/` ([v0.6.3 — Organic Progression](V0_6_3_ORGANIC_PROGRESSION.md)).
- **UI em espaço de tela (`agi::ui`, `v0.6.3.1`):** `ui::Canvas` (`engine/include/agi/ui/Ui.hpp`) depende só do `core` e da matemática: guarda, por frame, vértices e lotes por textura em coordenadas lógicas (retângulos, molduras, imagens, texto Latin-1 com quebra de linha, clipping na CPU), sem árvore de widgets. `ui::Renderer` (`engine/src/renderer/UiRenderer.cpp`) é o único ponto que conhece o D3D12: um atlas de fonte rasterizado por GDI na inicialização, uma PSO alpha e o passe `UiPass`, submetido depois de `Renderer::renderScene` com a arena de upload e as fences do device; nada do `Renderer` de cena foi alterado. O que o jogo desenha com isso (HUD, menus de magia, favoritos, armas, laboratório, pausa), a identidade persistente de seleção (`SelectionId`) e o isolamento de input (`UiInputGate`) ficam em `sandbox/src/ui/PlayerUi.cpp`; a pausa por menu é do laço do `agi_village`. A interface lê `ArcanaGame`, `RpgWorld` e `ProgressionWorld` e não decide regra alguma. A plataforma ganhou `Window::setClientSize` e `Window::setDeviceInputEnabled` ([v0.6.3.1 — Player Experience Foundation](V0_6_3_1_PLAYER_EXPERIENCE.md)).
- **Physics Advanced (`agi::physics`, `v0.6.6`):** a física cresceu por unidades próprias, cada uma com um ponto de encaixe pequeno em `PhysicsWorld::stepSingleInternal`, e custo zero quando o recurso não é usado. `Joints.cpp` (`JointHandle` num `SlotMap`; distância, fixa, dobradiça, corrediça; resolvidas antes dos contatos na velocidade e depois na posição; ilhas, sono e wake-up atravessam juntas). `Sensors.cpp` e `PairTracker.hpp` (sensores numa árvore AABB própria, fora das de colisão; entrada e saída de sensor e início e fim de contato saem de um conjunto ordenado e persistente de pares, uma vez por passo). `CollisionShapes.cpp` (registro por processo de cascos convexos e compostos; o `Collider` guarda índice e geração nos bytes que eram preenchimento) e `ConvexPolytope.cpp` (SAT com poda pelo mapa de Gauss, recorte de faces, feições mais próximas); caixa e esfera continuam nos caminhos especializados da `Narrowphase`. `ContinuousCollision.cpp` (avanço conservativo por corpo com `RigidBody::sweptCcd`; o CCD por subpassos segue sendo o padrão). A gravidade efetiva do corpo decide suporte, sono e guarda de emenda. A *Bancada de colisão* é um módulo do sandbox (`sandbox/src/lab/CollisionLab`) hospedado pelo `agi_village` por ganchos ([v0.6.6 — Physics Advanced](V0_6_6_PHYSICS_ADVANCED.md)).
- **Directional Gravity (`agi` motion e scene, `v0.6.7B`):** o referencial do personagem. `CharacterController` tem três camadas de gravidade com um dono cada (própria, do lugar, do mundo) e o seu `up` gira para o oposto da que vale, com taxa limitada e validado por colisão; chão é o que sustenta o peso. `CharacterCamera` mede guinada e arfagem num referencial levado com esse `up` (`Camera::setFrame` para a vista), e o jogo recebe o mesmo referencial em `AimFrame::frame`. Nenhum sistema ganhou caso por orientação, e a física não foi tocada. A *Bancada de gravidade* é outro módulo do sandbox (`sandbox/src/lab/GravityLab`), que só escolhe a gravidade do visitante; o `VillageApp` a liga por ganchos ([v0.6.7B — gravidade direcional](V0_6_7B_DIRECTIONAL_GRAVITY.md)).
- **Blade Collision (`agi::combat`, `agi::physics`, `v0.6.7A`):** a espada sólida, em três camadas que não se conhecem para cima. A física ganhou consultas genéricas num arquivo próprio (`RodMotionCast.cpp`: uma haste com seções em movimento geral por avanço conservativo, distância com sinal, e dois campos em `QueryFilter`), sem tocar o passo. `combat::BladeResolver` transforma uma pose pedida numa pose mantida (parar, ceder, fallbacks explícitos) e não sabe de onde a pose vem nem o que se faz com o contato: é o ponto de encaixe de animação esquelética, IK e combate cinético. `SwordFighter` continua dono das fases e dos golpes e decide a resposta ao contato (hoje, terminar o corte). O jogo liga por dois ganchos (`ArcanaGame::lateTick`, `ArcanaVisuals::drawSword`) e a *Bancada da lâmina* é outro módulo do sandbox (`sandbox/src/lab/BladeLab`) ([v0.6.7A — a lâmina e o que é sólido](V0_6_7_BLADE_COLLISION.md)).

---

## 2. Auditoria de Complexidade Algorítmica (Comprovada)

Seja $E$ o número de entidades na `Scene`, $B$ o número total de `RigidBody`, $P$ o número de pares candidatos da broadphase, $M$ o número de manifolds de contato ativos, $I_v = 16$ as iterações de velocidade e $I_p = 5$ as iterações de posição:

| Subsistema / Operação | Localização | Complexidade Tempo | Complexidade Espaço Auxiliar | Observação Técnica |
| :--- | :--- | :---: | :---: | :--- |
| `Scene::createEntity` / `destroyEntity` (v0.3) | [Scene.cpp](../engine/src/scene/Scene.cpp), [SlotMap.hpp](../engine/include/agi/core/SlotMap.hpp) | $O(1)$ amortizado / $O(1)$ | $O(1)$ | Slot map geracional; remoção swap-and-pop ([ADR 0003](adr/0003-generational-slot-storage.md)). |
| `Scene::get(handle)` (v0.3; antes `findEntity(id)` $O(E)$) | [Scene.hpp](../engine/include/agi/scene/Scene.hpp) | $O(1)$ | $O(1)$ | Duas leituras dependentes (slot + denso); handle obsoleto devolve `nullptr`. |
| `Scene::findEntityByName` | [Scene.cpp](../engine/src/scene/Scene.cpp) | $O(E cdot L)$ | $O(1)$ | Comparação de strings linear (campo frio; uso de ferramenta). |
| `PhysicsWorld::getBody` / `removeBody` (v0.3; antes $O(B)$) | [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp) | $O(1)$ | $O(1)$ | Slot map; remoção move um elemento. |
| `PhysicsWorld::computeBroadphasePairs` | [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp), [DynamicAabbTree.hpp](../engine/include/agi/physics/DynamicAabbTree.hpp) | v0.4: típico $O(B_d log B + P log P)$ ($B_d$ = corpos cinemáticos/dinâmicos, inclusive dormindo; descida árvore × árvore) + $O(B_m log B)$ de reinserções ($B_m$ = corpos que saíram da caixa gorda); $O(B^2)$ abaixo de 256 corpos (`Auto`) e no pior caso de sobreposição total | $O(B)$ (2 nós por proxy + registro por slot) | [ADR 0007](adr/0007-dynamic-aabb-tree-broadphase.md); mesma lista e ordem da v0.3 (`computeBroadphasePairsReference`). Dentro de `stepFixed` (v0.5.1): com menos de um quarto dos corpos móveis ativos, uma consulta por corpo ativo, $O(B_a log B)$ ($B_a$ = dinâmicos acordados + cinemáticos em movimento), listando só os pares que contêm um corpo ativo; sem nenhum corpo ativo, nenhuma broadphase. |
| `PhysicsWorld::detectCollisions` (Narrowphase) | [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp) | $O(P log M)$ | $O(M)$ | Cache de warm start em vetor ordenado com gerações (v0.3); clipping em scratch fixo, zero alocação. |
| `PhysicsWorld` Constraint Solver | [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp) | $O(M cdot (I_v + I_p))$ | $O(M)$ | 16 iterações de velocidade + 5 iterações NGS sobre até 4 pontos/manifold. $M$ conta só contatos com um corpo dinâmico acordado (v0.5.1); as velocidades de impacto são lidas antes de qualquer warm start e o warm start é integral. |
| `PhysicsWorld::syncToScene` (v0.3; antes **$O(B cdot E)$**) | [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp) | $O(D)$, $D$ = corpos alterados | $O(B)$ | Lista de mudanças ([ADR 0004](adr/0004-change-driven-physics-sync.md)); `syncToSceneFull` é $O(B)$. |
| `PhysicsWorld::raycast` e consultas | [PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp), [SpatialQuery.cpp](../engine/src/physics/SpatialQuery.cpp) | v0.4: $O(log B + k)$ típico pela árvore (+ corpos pendentes na fila) | $O(1)$ (pilha fixa) | Raycast, sobreposição AABB/esfera/cápsula/caixa, casts de esfera/cápsula, com filtros. |
| `Renderer::renderScene` | [Renderer.cpp](../engine/src/renderer/Renderer.cpp) | $O(E)$ preparação + $O(E_v)$ por passe | $O(E)$ | v0.3: world/normal e upload 1× por objeto, compartilhados pelos passes ([ADR 0005](adr/0005-direct-trs-and-per-frame-object-constants.md)); v0.5.2–v0.5.3: *frustum culling* ($E_v$ visíveis) e sombras direcionais alinhadas à grade de texels. |

---

## 3. Defeitos Corrigidos e Problemas Comprovados na Arquitetura Atual

> [!WARNING]
> Os itens 3.1 e 3.2 foram corrigidos na `v0.2.0` e o item 3.3 (concorrência no `CpuProfiler`) foi corrigido na `v0.2.1`. Os gargalos algorítmicos e de layout (itens 3.4 a 3.8) foram mantidos intencionalmente sem otimização prematura para guiar o ciclo `v0.3.0+` (ver [PERFORMANCE_BASELINE.md](PERFORMANCE_BASELINE.md)).

### 3.1. [CORRIGIDO EM `v0.2.0`] Overflow Corruptivo na `FrameUploadArena`
- **Problema original (`v0.1.0`):** `FrameUploadArena::allocateConstant` possuía capacidade fixa única de `512 KB` (`2.048` blocos de `256 B`) e retornava `gpuBase` (offset `0`) em overflow, corrompendo matrizes de objetos excedentes.
- **Correção aplicada** ([D3D12Internal.hpp](../engine/src/renderer/D3D12Internal.hpp#L112-L382), [Renderer.cpp](../engine/src/renderer/Renderer.cpp#L375-L469)):
  - `FrameUploadArena` retorna `FrameUploadAllocation` explícito (`gpuAddress == 0` em falha, jamais `gpuBase`), cresce por páginas encadeadas até teto configurável (`64 MB`) e contabiliza `RenderStats::droppedDraws` com log limitado a uma vez por frame.

### 3.2. [CORRIGIDO EM `v0.2.0`] Destruição Prematura de Recursos e Descriptors D3D12 em Voo
- **Problema original (`v0.1.0`):** Destrutores de `Mesh`, `Texture2D` e `ShadowMap` liberavam imediatamente recursos e slots SRV/DSV referenciados por listas de comando ainda em voo na GPU.
- **Correção aplicada** ([D3D12Internal.hpp](../engine/src/renderer/D3D12Internal.hpp#L396-L681)):
  - Referências `std::weak_ptr<GraphicsDevice::Impl>` e fila `deferredDeletions` governada assincronamente por `ID3D12Fence::GetCompletedValue()`.

### 3.3. [CORRIGIDO EM `v0.2.1`] Data Race em `ThreadLocalProfilerState` durante `beginFrame()` / `endFrame()`
- **Problema identificado na revisão da `v0.2.0`:** Embora `ProfilerRegistry::mutex` serializasse o vetor `activeThreads`, `CpuProfiler::beginFrame()` e `endFrame()` liam e zeravam diretamente acumuladores não-atômicos (`RawZoneAccumulator`) enquanto as threads proprietárias podiam executar `enterZone()`/`exitZone()` sem lock, configurando *data race* (UB em C++20) e risco de corrupção de `recursionDepth` e perda de contagens.
- **Correção aplicada em `v0.2.1`** ([Profiler.hpp](../engine/include/agi/core/Profiler.hpp#L67-L98), [Profiler.cpp](../engine/src/core/Profiler.cpp#L40-L280)):
  - Separação estrita entre estado hierárquico exclusivo da thread (`localActiveZone` e `localRecursionDepth`, nunca tocados por `beginFrame`/`endFrame`) e publicação lock-free em acumuladores atômicos alinhados em linha de cache (`alignas(64) AtomicZoneAccumulator`).
  - `endFrame()` e `~ThreadLocalProfilerState()` colhem métricas via `exchange()` atômico (`acquire`/`release` em `callCount`), eliminando a race original nesses campos sem mutex por escopo após registro. O registro, carryover e histórico ainda usam mutex; não há transação entre campos.
  - **Limitações conhecidas e documentadas:** Threads assíncronas não têm atribuição coerente de amostras ao frame de término. Saídas durante a coleta podem separar contagem, duração e extremos; `beginFrame()` pode descartar acúmulos. Recursão mútua também pode subcontar tempo exclusivo. Exigir quiescência dos produtores e seguir o [ADR 0002](adr/0002-profiler-publication.md) antes de jobs.
- **Substituído na `v0.2.2`:** os acumuladores atômicos por campo descritos acima não existem mais. O profiler publica bancos privados por epoch com acknowledgment e pilha por instância (CPU-01/CPU-02); contrato e limites no [ADR 0002](adr/0002-profiler-publication.md). O backend DX12 passou a falhar fechado em erros de sincronização (GPU-01/GPU-02); ver [GPU_LIFETIME.md](GPU_LIFETIME.md). O restante deste documento descreve a `v0.2.1` e não foi reauditado linha a linha.

### 3.4. [RESOLVIDO na `v0.3.0`] Alocações Dinâmicas de Heap nos Hot Paths da Física
> v0.3.0: clipping com 2 polígonos fixos de 19 vértices (limite provado), bounds/âncoras em scratch e cache ordenado; 0 alocações em regime estacionário de `physics.narrowphase_obb_obb_500` e `physics.world_*`. Texto abaixo é o diagnóstico histórico.
1. **`Narrowphase::collideBoxBox` ([Narrowphase.cpp](../engine/src/physics/Narrowphase.cpp#L44-L82), [L487-L501](../engine/src/physics/Narrowphase.cpp#L487-L501)):**
   - Apesar de `noexcept`, aloca até 6 instâncias de `std::vector` no heap por par OBB-OBB em colisão face-face (`2.532` alocações medidas em `physics.narrowphase_obb_obb_500`), quando o polígono recortado tem no máximo 8 vértices e cabe na stack.
2. **`PhysicsWorld::computeBroadphasePairs` ([PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp#L324)):**
   - Aloca e destrói `std::vector<AABB> worldBounds(count)` no heap a cada substep.
3. **`PhysicsWorld::stepSingleInternal` ([PhysicsWorld.cpp](../engine/src/physics/PhysicsWorld.cpp#L186-L209)):**
   - Executa `m_manifoldCache.clear()` + reinserções em `std::unordered_map` e aloca `std::vector<LocalSurfaceAnchor>` a cada substep (`379,2` alocações / `36.349 B` por step em `physics.world_pyramid_stack_66`).

### 3.5. [RESOLVIDO na `v0.3.0` (itens 1–3)] Trabalho Matemático Redundante em `Transform` e `Renderer`
> v0.3.0: TRS direta e um build/upload por objeto por frame ([ADR 0005](adr/0005-direct-trs-and-per-frame-object-constants.md)); no fechamento, a TRS passou a linhas SSE2 inline em `Transform.hpp` e o `PerObjectCB` é escrito direto na arena ([ADR 0006](adr/0006-store-forwarding-and-redundant-state.md)). O item 4 (inércia) segue aberto: um `Mat3::fromQuat` direto foi medido e **rejeitado** (−0,7% no OBB, +5% a +12% na broadphase). Texto abaixo é o diagnóstico histórico; os links de linha apontam para o código da época.
1. **`Transform::worldMatrix()` ([Transform.cpp](../engine/src/scene/Transform.cpp#L5-L10)):** Constrói três matrizes `Mat4` e executa duas multiplicações $4 \times 4$ completas em vez de composição afim TRS direta.
2. **`Transform::normalMatrix()` ([Transform.cpp](../engine/src/scene/Transform.cpp#L12-L14)):** Recalcula `worldMatrix()` e executa inversão geral $4 \times 4$ por cofatores (`Mat4::inverse()`) + transposição, em vez de $\mathbf{R} \cdot \text{diag}(s_x^{-1}, s_y^{-1}, s_z^{-1})$.
3. **Duplicação entre `ShadowPass` e `ForwardPass` ([Renderer.cpp](../engine/src/renderer/Renderer.cpp#L410-L416), [L448-L454](../engine/src/renderer/Renderer.cpp#L448-L454)):**
   - Recalcula `worldMatrix()` e `normalMatrix()` no `ShadowPass` (embora [ShadowDepth.hlsl](../shaders/ShadowDepth.hlsl) não leia `uNormalMatrix`) e repete ambos no `ForwardPass`. Por extrapolação linear do microbenchmark `math.transform_world_and_normal_1k` (`110,57 µs` / `1.000` pares), essas `3.000` avaliações em `1.500` entidades são estimadas em `~331,7 µs` (`~49,8%` do tempo de CPU do frame, estimativa que será verificada diretamente por teste A/B na `v0.3.0`).
4. **Inércia e Rotações na Física ([Mat3.hpp](../engine/include/agi/math/Mat3.hpp#L38-L47), [RigidBody.cpp](../engine/src/physics/RigidBody.cpp#L51-L60)):** `Mat3::fromQuat` passa por `Mat4` intermediário e `updateWorldInertia()` é recalculado redundantemente.

### 3.6. [LAYOUT OBSERVADO; IMPACTO A MEDIR] Cache Locality (AoS e Indireções)
- **`Entity` (`~144 B` em x64)** e **`RigidBody` (`~240 B` em x64)** misturam dados quentes (transformações, velocidades, tensores) com metadados frios (`std::string name`, smart pointers), aumentando o volume percorrido. O custo efetivo em misses/banda requer contadores de hardware; os tamanhos devem ser reconfirmados no ABI alvo antes de decisões SoA.
- **`entity.mesh->draw(device)`** atravessa `shared_ptr<Mesh>` $\rightarrow$ `unique_ptr<Mesh::Impl>` e reemitia topologia e buffers IA a cada objeto. **Resolvido no fechamento da v0.3.0:** o device espelha o estado IA da command list do frame e envia só o que muda ([ADR 0006](adr/0006-store-forwarding-and-redundant-state.md)).
- **Medido no fechamento da v0.3.0** ([evidência](releases/evidence/v0.3.0/closure/dense-iteration.md)): em regime, iterar 32.768 registros custa 28,2 µs com 112 B (sem `name`), 28,8 µs com 144 B (atual) e 31,0 µs com 152 B (v0.2); o piso do laço escalar é 21,9 µs. A separação hot/cold de `Entity` renderia ~2% e **não foi feita**.

### 3.7. [COMPROVADO — Alvo `v0.4.0`] Upload Síncrono de Assets e Limites Fixos D3D12
- **`GraphicsDevice::Impl::executeUpload` ([D3D12Internal.hpp](../engine/src/renderer/D3D12Internal.hpp#L872-L890)):** Submete na fila `DIRECT` e chama `waitForGpuIdle()` bloqueante.
- **Limites fixos de Descriptor Heaps ([D3D12Internal.hpp](../engine/src/renderer/D3D12Internal.hpp#L29-L33)):** `kMaxRtvDescriptors = 8`, `kMaxDsvDescriptors = 8`, `kMaxSrvDescriptors = 256`.
- **Fragmentação interna de VRAM por `CreateCommittedResource`:** Alinhamento mínimo de `64 KB` por buffer (`128 KB` físicos para VB+IB de um cubo de `1.296 B` lógicos).

### 3.8. [RESOLVIDO na `v0.3.0`] Estabilidade de Referências em `Scene` e `PhysicsWorld`
> v0.3.0: criação devolve handles geracionais; ponteiros continuam instáveis por contrato ([ADR 0003](adr/0003-generational-slot-storage.md)).
- `Scene::createEntity` e `PhysicsWorld::createBody` retornam referências diretas a elementos de `std::vector` sujeitas a invalidação em realocações ou remoções.

- **Identity & Karma (`agi::identity`, `agi::social`, `v0.6.5`):** `identity::Registry` (só `core`) guarda quem um personagem é enquanto o jogo existir (`CharacterId`, o mesmo número da progressão e do portador de inventário), seus grupos, estado de vida e o ator que o joga agora. `social::SocialWorld` (`core`, matemática, identidade e as consultas da física) separa o registro objetivo de acontecimentos, a percepção (decidida quando um acontecimento é registrado, por uma `overlapSphere` e raios), o conhecimento por mente com fontes, a crença derivada, a opinião pelos valores de cada mente, a lei por região e os rumores; nada roda por tick além de um relógio. A ligação com combate, inventário e interface fica em `sandbox/src/social/` (`VillageSociety` integra, `SocialText` apresenta, `SocialBench` são as ações do laboratório, `SocialContent` é o conteúdo); o `ArcanaGame` só chama ganchos onde os resultados são decididos ([v0.6.5 — Identity & Karma](V0_6_5_IDENTITY_AND_KARMA.md)).

---

## 4. Hipóteses Técnicas (A Validar em Ciclos Futuros)

1. **Hipótese H1 (Custo residual de submissão D3D12 pós-TRS):** Após eliminar a recomputação de matrizes em `v0.3.0`, o custo remanescente de gravação na CPU deverá ser dominado por bindings individuais de Root CBV / Descriptor Table / IA e chamadas ao driver, reduzível via ordenação de estado e `StructuredBuffer`/instancing.
2. **Hipótese H2 (Ponto de cruzamento Broadphase SAP vs BVH):** Para `100 < B < 2.000` com alta fração de corpos estáticos/adormecidos, *Sweep-and-Prune* com cache de AABBs estáticas pode competir com BVH dinâmica devido à varredura linear em L1d.
3. **Hipótese H3 (Contenção de cache no Solver SI):** Extrair um array contíguo `SolverBody` (`64 B`) deve reduzir *cache misses* nas `16` iterações do solver em pilhas densas.

---

## 5. Oportunidades arquiteturais registradas (não executadas)

Registradas na v0.6.5 a pedido do responsável, depois de uma revisão independente que apontou a concentração de responsabilidades na camada de jogo do sandbox. Não são plano aprovado: entram numa milestone quando um requisito ou uma mudança naquela área o justificar. A v0.6.5 não as executou; só evitou agravá-las (o domínio social ficou em módulos próprios e o `ArcanaGame` ganhou apenas ganchos).

| Id | Onde | O que se observa | Direção possível |
| --- | --- | --- | --- |
| A1 | `sandbox/src/arcana/ArcanaGame.cpp` (~3.650 linhas) | um arquivo decide fixtures por prefixo de nome, golpes e corte, Elements, prática de progressão, itens e a arma em mãos | extrair, quando cada área for tocada de novo, o que já tem fronteira clara: ligação das fixtures do `.scene`, ligação do inventário (como foi feito com `VillageSociety`) |
| A2 | `sandbox/src/village/VillageApp.cpp` (~2.380 linhas) | três pares quase iguais de salvar/carregar arquivo (progressão, inventário, social) e um `switch` de ~50 ações de laboratório | um auxiliar de arquivo de bancada e uma tabela de ações do laboratório |
| A3 | cabeçalhos do sandbox (`ArcanaGame.hpp`, `InventoryContent.hpp`, `ProgressionContent.hpp`) | incluem `agi/Engine.hpp`: qualquer cabeçalho do motor recompila toda a camada de jogo | includes específicos, aos poucos (os arquivos novos de `sandbox/src/social/` já os usam) |
| A4 | persistência | três saves independentes do jogador (progressão, inventário, social); o inventário dos NPCs e o que está no chão não são salvos | um save de mundo que componha os três e o estado dos portadores, quando houver simulação persistente |
| A5 | percepção | a percepção das pessoas é fixada no `bind`; `setPerception` existe para quem se mover, e reindexa os corpos (ordenação) só quando o corpo muda | quando NPCs andarem: atualizar a percepção por movimento, nunca por tick |

Registradas na v0.6.6, com o mesmo estatuto (não executadas, sem marco):

| Id | Onde | O que se observa | Direção possível |
| --- | --- | --- | --- |
| A6 | `engine/src/physics/PhysicsWorld.cpp` (~2.090 linhas) | o passo, a detecção, o solver de contatos, o sono por ilha, o cache de *warm start* e a edição de corpos num arquivo; a v0.6.6 pôs juntas, sensores, formas e varredura em arquivos próprios e acrescentou só os pontos de encaixe (~260 linhas) | quando o solver de contatos ou o sono forem tocados de novo: extraí-los como foi feito com `Joints.cpp`, sem mudar a ordem das operações (os golden dependem dela) |
| A7 | `CollisionShapes` | registro por processo, sem dono nem contagem de uso: quem cria a forma a destrói, e um colisor de forma destruída vira vazio (geração) | quando formas vierem de assets: dar o dono ao `AssetCache`, junto com o item A8 |
| A8 | `.scene`, save | juntas, sensores, cápsulas, cascos e compostos só existem em código; nenhum é declarado em `.scene` nem salvo | declarar no `.scene` quando houver o primeiro conteúdo que precise (porta do vilarejo, gatilho de área); salvar junto com o save de mundo (A4) |
| A9 | volumes de gameplay | os campos da Arcana e as zonas de Elements consultam a forma a cada tick; sensores dariam entrada e saída sem consulta | migrar um volume quando ele for tocado por outro motivo, medindo antes e depois |
| A10 | lâmina | a linha de visada da espada é por raios (ombro e base da lâmina até o ponto), não pelo volume da lâmina | **gate obrigatório da `v0.6.7`** (2026-11-29): resolvedor da lâmina com volume sólido próprio, varredura linear e angular e parada em pose de contato — [a lâmina e o que é sólido](V0_6_7_BLADE_COLLISION.md) |
| A11 | personagem | o controlador não usa as formas novas como degrau (um tronco redondo barra). *O `+Y` da câmera saiu na `v0.6.7B`; o salto continua decolando com a gravidade do mundo por decisão registrada. O contato por triângulo com malha estática foi movido para o First Playable em 2026-11-30* | *First Playable* (terreno real) |
| A12 | gravidade | *v0.6.7C:* a magia de reorientação é a manifestação `GravityShift` de `ArcanaWorld`, que escreve a camada própria do controlador; a bancada também a escreve, uma de cada vez. Antimagia de terceiros não a alcança (regra do aprimoramento). Os campos são esferas: um volume em caixa pede forma nova em `GravityFieldDesc` | quando a magia de reorientação ou um cenário com sala gravitacional for aberto |

## 6. Planos Evolutivos Relacionados

- Curto/médio prazo de performance (`v0.3.0`–`v0.5.0+`): [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md)
- Visão integrada de 16 fases e RPG sistêmico: [MASTER_ROADMAP.md](MASTER_ROADMAP.md) e [vision/TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md)
