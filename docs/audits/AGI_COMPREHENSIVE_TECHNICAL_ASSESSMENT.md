# AGI Engine — Comprehensive Technical Assessment & Architecture Review

> **Status do Documento:** Auditoria Arquitetural e Avaliação Técnica Independente (Autocontida)
> **Versão Analisada:** `0.5.0` (`CMakeLists.txt` e `engine/include/agi/Engine.hpp`)
> **Branch / Commit Analisado:** `main` @ `18cdc00015d511ea30b9d07548831024439e4870` (`18cdc00`, último commit de código `4c701bf`)
> **Data da Análise:** 2026-11-28
> **Hardware Alvo de Referência:** AMD Ryzen 7 5800X (8C/16T, 32 MiB L3), AMD Radeon RX 7700 XT 12 GB, 32 GB RAM, Windows 11 x64, DirectX 12

---

## 1. Resumo Executivo

A **AGI Engine** é uma engine C++20/Win32/Direct3D 12 construída do zero, sem dependências externas de terceiros além da biblioteca padrão do C++20 e do Windows SDK (`d3d12`, `dxgi`, `d3dcompiler`, `user32`, `gdi32`, `xinput`). Seu propósito não é competir com engines generalistas (Unreal, Unity), mas fornecer a fundação tecnológica sob medida para um RPG sistêmico de mundo aberto de fantasia nórdica (*The Northern Valley*), com foco em simulação offline persistente, física integrada ao gameplay, magia sistêmica (*Arcana*), manipulação de gravidade, telecinese, antimagia (*Veil*) e eficiência determinística no hardware de referência (**Ryzen 7 5800X + Radeon RX 7700 XT**).

No estado real do código em **`v0.5.0` (`18cdc00`)**, o projeto soma **11.981 linhas físicas de código próprio na biblioteca `agi_engine`** (**10.483 linhas não vazias** distribuídas em 38 headers públicos, 30 arquivos de implementação `.cpp` e 2 headers privados do renderer), apoiadas por **222 linhas de shaders HLSL**, **3.364 linhas em 3 executáveis de sandbox/demo**, **6.525 linhas em 13 executáveis de teste** (15 alvos CTest) e **2.642 linhas na suíte de benchmarks `agi_benchmarks`**.

### Maturidade Real vs. Visão Planejada

A avaliação rigorosa do código-fonte revela uma dualidade clara que deve orientar todas as decisões de engenharia:

1. **A fundação implementada (`v0.1` a `v0.5`) possui qualidade de engenharia excepcional para seu escopo atual:**
   - **Armazenamento e Identidade (`v0.3`):** `SlotMap<T, Tag>` implementa um sparse set geracional de 64 bits (`u32 index`, `u32 generation` ímpar quando vivo, par quando livre/aposentado, sem wrap/ABA até $2^{31}$ ciclos por slot), com busca $O(1)$ ($\sim 1{,}1\text{ ns}$), remoção swap-and-pop $O(1)$ e sincronização física-cena guiada por lista limpa de índices sujos ($696\times$ mais rápida quando 0% dos corpos se movem).
   - **Matemática e Transformações (`v0.3`):** Composição direta TRS em SSE2 (`Transform::worldAndNormalMatrices`) bit-idêntica à árvore escalar IEEE-754, gravando linhas de 16 bytes diretamente na memória de destino (incluindo páginas Write-Combined de upload GPU) sem releitura, eliminando stalls de store-to-load forwarding e reduzindo o erro numérico da matriz normal em até $32.000\times$.
   - **Backend Direct3D 12 e Telemetria (`v0.2.2` / `v0.3`):** Máquina de estados fail-closed (`Uninitialized -> Ready -> Failed/Stopped`), reciclagem de recursos e descritores governada por fence com geração monotônica de dispositivo (`ownerGeneration`, zero `weak_ptr::lock()` no hot path), quarentena terminal caso o teardown falhe em confirmar conclusão da GPU, injeção determinística de falhas (`GraphicsFault`), validação D3D12 Debug Layer + GPU-Based Validation (GBV) sem erros, e `CpuProfiler` multi-thread baseado em bancos privados por época ($\sim 47\text{ ns/escopo}$).
   - **Física Escalável e Consultas Espaciais (`v0.4`):** Duas árvores `DynamicAabbTree` (estática e móvel) balanceadas por rotações AVL com heurística de área superficial (SAH), predicado SSE2 empacotado, reconstrução top-down de 12 bins sem alocação, descida simultânea árvore-contra-árvore (`queryPairs`, $231\times$ mais rápida em mundo aberto com 32.768 corpos) e suíte completa de consultas (`raycast` $252\times$ mais rápido, `overlapAabb/Sphere/Capsule/Box`, `sphereCast`, `capsuleCast` por avanço conservativo exato).
   - **Experiência do Jogador e Movimento (`v0.5`):** `CharacterController` cinemático em cápsula (1.165 linhas) com sweep-and-slide sem skin-width, classificação geométrica de superfícies (plano vs. quina/degrau via par de raycasts), subida de escadas, transporte e rotação sobre plataformas móveis (`rideGround`), empurrão limitado de corpos dinâmicos, 4 esferas cinemáticas de proxy, integração exata de salto pelo ponto médio, além de API pronta para forças, impulsos, gravidade customizada e vetor `up` arbitrário. Acompanhado de `InputMap`, `GamepadState` (XInput com deadzones radiais/axiais), `CharacterCamera` (1ª/3ª pessoa com recuo de braço por `sphereCast`) e o nível jogável `agi_playground` validado também sem janela por `agi_playground_level_tests`.

2. **A distância até o primeiro Vertical Slice comercial (*Living Village*) ainda é substancial e concentrada em sistemas estruturais ausentes:**
   - Dos **21 subsistemas conceituais** descritos na Bíblia Visual (`docs/vision/AGI_Master_Roadmap.html`), apenas **5 existem parcialmente em C++** (`Core/Memory/Profiler`, `Platform/Input`, `Scene/SlotMap`, `Physics/SpatialQueries`, `Motion/CharacterController`, `D3D12 Forward Renderer básico`). Os outros **16 subsistemas** (Streaming de mundo, Terreno/Vegetação, Atmosfera/Clima, Áudio, Animação Esquelética, IA/NPCs/GOAP/HTN, Economia, Combate, *Arcana/Veil*, UI in-engine, Save/Load, Ferramentas/Assets, Scripting/Dados) estão **100% ausentes do código C++** (existindo apenas como documentação ou simulações JavaScript 2D dentro do arquivo HTML).
   - **O Renderer e o Pipeline de Assets são hoje a maior barreira para o Vertical Slice:** Não há carregador de malhas ou texturas de disco (tudo é cubo/esfera/plano procedural e textura checkerboard RGBA8 em CPU); cada `Mesh` e `Texture2D` faz `CreateCommittedResource` individual e **bloqueia a GPU inteira com `waitForGpuIdle()` no upload**; o heap de SRVs tem limite fixo de **256 descritores**; não há frustum culling, ordenação de draws, instancing, skybox, iluminação PBR, mapas de normais, Cascaded Shadow Maps (apenas 1 shadow map ortográfico fixo $2048^2$), HDR/bloom, nem renderização 2D/UI/texto dentro do D3D12 (o HUD usa uma janela popup Win32 separada e as linhas de debug instanciam até 9.000 `Entity` de cubos esticados na `Scene`).
   - **Na Física Computacional**, corpos dinâmicos adormecidos sobre o chão estático continuam executando broadphase, narrowphase e 16+5 iterações do solver a cada passo (**Achado P0-01 / Backlog P1**), e o problema de esmagamento cinemático (*kinematic crush*), embora mitigado na `v0.5` para prensas diretas (`limitKinematicPush`), permanece aberto em cadeias comprimidas devido à avaliação de restituição após aplicação parcial de warm start na mesma passada (**Achado P1-01 / Backlog P11**) e em velocidades ultra-lentas $< 2\text{ cm/s}$ (**Achado P2-02 / Backlog P12**).

---

## 2. Metodologia e Limitações

### 2.1 Metodologia Empregada

Esta avaliação foi conduzida seguindo o princípio de **código-fonte como fonte primária única de verdade**:

1. **Inspeção Integral do Código Próprio:** Todos os **70 arquivos de código-fonte da biblioteca `agi_engine`** (38 headers públicos em `engine/include/agi/`, 2 headers internos em `engine/src/renderer/` e 30 unidades de tradução `.cpp` em `engine/src/`), os **2 shaders HLSL** (`shaders/`), os **11 arquivos das 3 aplicações de sandbox** (`sandbox/src/`), os **13 arquivos da suíte de testes** (`tests/`), os **3 arquivos do runner de benchmarks** (`benchmarks/src/`) e todos os arquivos `CMakeLists.txt` / `CMakePresets.json` foram lidos e confrontados linha a linha.
2. **Confronto Documental Cruzado:** As afirmações de `README.md`, `AGENTS.md`, `docs/ARCHITECTURE.md`, `docs/MASTER_ROADMAP.md`, `docs/PERFORMANCE_ROADMAP.md`, `docs/PERFORMANCE_BACKLOG.md`, `docs/RESEARCH_BACKLOG.md`, `docs/QUALITY_GATES.md`, ADRs `0001` a `0007`, documentos de versão (`V0_3`, `V0_4`, `V0_5`), handoffs (`v0.2.2` a `v0.5.0`), relatórios de fechamento (`v0.2.1` a `v0.3.0`), documentos de visão (`GAME_DESIGN.md`, `TECHNICAL_VISION.md`, `AGI_Master_Roadmap.html`) e sumários de baselines de benchmark (`v0.2.0` a `v0.4.0`) foram contrastados com a implementação real.
3. **Disciplina Epistêmica:** Em todo o documento, distinguimos explicitamente:
   - **[MEDIÇÃO DIRETA]:** Valores extraídos de campanhas de benchmark registradas e auditadas no hardware de referência (`ryzen5800x-rx7700xt`).
   - **[INSPEÇÃO DE CÓDIGO]:** Fatos estruturais, tamanhos de estruturas (`sizeof`), complexidade assintótica e bugs comprovados diretamente pelo código C++20/HLSL.
   - **[EXTRAPOLAÇÃO ANALÍTICA]:** Cálculos de consumo de memória, largura de banda ou custo por frame derivados matematicamente do código atual.
   - **[HIPÓTESE TÉCNICA]:** Explicações microarquiteturais (ex.: aquecimento de cache L2/L3, alinhamento de laços no DSB/uop cache do Zen 3) que requerem contadores de hardware (PMC/uProf) para confirmação definitiva.

### 2.2 Limitações da Análise

- **Restrição Operacional de Não-Execução:** Conforme as regras absolutas desta avaliação, **nenhum código-fonte foi modificado e nenhum novo benchmark ou campanha extensiva de testes foi executado**. Todas as análises de performance baseiam-se nas medições históricas válidas versionadas no repositório (`benchmarks/baselines/v0.2.0`, `v0.2.1`, `v0.2.2`, `v0.3.0`, `v0.3.0-closure` e `v0.4.0`) e na análise estática das mudanças da `v0.5.0`.
- **Ausência de Baseline Formal para `v0.5.0`:** O repositório contém baselines gravadas até `v0.4.0` (`d61094c`). A milestone `v0.5.0` (`CharacterController`, `InputMap`, `CharacterCamera`, `Playground` e `limitKinematicPush`) não adicionou diretório em `benchmarks/baselines/v0.5.0/` nem relatório `docs/releases/v0.4.0_CLOSURE_REPORT.md` ou `v0.5.0_CLOSURE_REPORT.md`.
- **Ausência de Contadores de Hardware (PMC) e Sensores nas Baselines:** Todas as baselines existentes foram coletadas em sessão de usuário sem privilégios de administrador (`clocksAndTemperatures: "unavailable: no sensor collector configured"`), sem ETW/WPR ou AMD uProf.

---

## 3. Identificação do Commit Analisado

| Atributo | Valor Verificado no Repositório |
| :--- | :--- |
| **Branch Atual** | `main` (fonte única de verdade conforme Git Workflow) |
| **Commit `HEAD` (SHA-1 Completo)** | `18cdc00015d511ea30b9d07548831024439e4870` (`18cdc00`) |
| **Mensagem do `HEAD`** | `docs(git): make main the single source of truth and add the Git Workflow` |
| **Último Commit de Código C++** | `4c701bf987c259b2d3072ee55e65e4e2a028cb77` (`4c701bf` — `fix(sandbox,platform): clicks reach the game while the mouse is captured`) |
| **Versão Declarada no Build/Código** | `0.5.0` (`CMakeLists.txt:2` `project(agi_engine VERSION 0.5.0)` e `engine/include/agi/Engine.hpp:72` `kEngineVersion = "0.5.0"`) |
| **Worktrees Git Ativas** | 1. `C:/Users/kaio-/workspace/ag-engine` (`main` @ `18cdc00`)<br>2. `C:/Users/kaio-/workspace/ag-engine-golden-v022` (detached `HEAD` @ `f349e3c`, worktree auxiliar marcada como `prunable`) |
| **Branches Locais / Remotas** | Apenas `main` e `remotes/origin/main` (`19100a2`). Branches temporárias antigas (`codex/v0.2.2-hardening`, `claude/v0.3.0-data-foundation`) já foram integradas por fast-forward e removidas. |
| **Alterações Não Commitadas (`git status`)** | 1 arquivo modificado localmente: `docs/vision/AGI_Master_Roadmap.html` (`+6 / -6` linhas — ajuste de CSS `.brand-mark` e remoção de 1 linha de subtítulo no header da Bíblia Visual, preservado intacto). |

### Histórico Recente Relevante (`v0.2.2` → `v0.5.0`)

- **`f349e3c` (`v0.2.2`):** Fechamento do endurecimento pós-auditoria (máquina de estados D3D12 fail-closed, `CpuProfiler` por época, quarentena de teardown, suíte `agi_gpu_failure_tests` e `agi_profiler_publication_tests`).
- **`33dbff8` .. `9277781` (`v0.3.0`):** *Data-Oriented Foundation* — `SlotMap` geracional (`EntityHandle`, `BodyHandle`), `syncToScene` incremental guiado por `m_dirtyPoseIndices`, composição TRS direta em SSE2 (`worldAndNormalMatrices`), filtragem de bindings redundantes de geometria/textura e eliminação de `weak_ptr::lock()` por `ownerGeneration`.
- **`367aa55` .. `cb86a87` (`v0.4.0`):** *Scalable Physics* — `DynamicAabbTree` dupla (estática e móvel), `BroadphaseMode::Auto`, `SpatialQuery` (`raycast`, `overlap*`, `sphereCast`, `capsuleCast`) e `agi_physics_demo`.
- **`1052358` .. `18cdc00` (`v0.5.0`):** *Character & Playground* — `limitKinematicPush` (mitigação do backlog P3), `CharacterController`, `GamepadState` (XInput) + `InputMap`, `CharacterCamera` (1ª/3ª pessoa), `agi_playground` + `agi_playground_level_tests`.

---

## 4. Inventário Real do Projeto

### 4.1 Método de Contabilização

Para garantir reprodutibilidade exata e evitar a ambiguidade do comando `Measure-Object -Line` do PowerShell (que ignora linhas em branco quando alimentado por pipeline de strings), todos os arquivos do repositório foram contabilizados via `[System.IO.File]::ReadAllLines(path)`, separando:
- **Linhas Físicas Totais:** Quantidade total de quebras de linha no arquivo (`all.Count`).
- **Linhas Não Vazias:** Linhas com ao menos um caractere não branco (`Trim().Length > 0`).
- **Separação Estrita:** Código próprio da engine (`engine/`), shaders (`shaders/`), aplicações de demonstração (`sandbox/`), testes automatizados (`tests/`), runner de benchmarks (`benchmarks/src/`), scripts de build (`CMake`), documentação técnica (`docs/`), Bíblia HTML interativa (`docs/vision/AGI_Master_Roadmap.html`) e artefatos de evidência/baselines (`benchmarks/baselines/` e `docs/*/evidence/`). Não há código C++ gerado ou bibliotecas vendorizadas no repositório.

### 4.2 Contagem de Arquivos e Linhas por Subsistema

| Categoria / Subsistema | Arquivos (`.hpp` / `.cpp` / outros) | Linhas Físicas Totais | Linhas Não Vazias | Participação na Engine (`agi_engine`) |
| :--- | :---: | ---: | ---: | ---: |
| **`engine` — Raiz (`Engine.hpp`)** | 1 `.hpp` | 78 | 65 | 0,65% |
| **`engine/core`** (`Types`, `BuildConfig`, `NonCopyable`, `Time`, `Log`, `MemoryStats`, `MemoryHooks`, `Profiler`, `SlotMap`, `Application`) | 9 `.hpp` + 6 `.cpp` = **15** | 1.498 | 1.305 | 12,50% |
| **`engine/math`** (`Math`, `Vec2`, `Vec3`, `Vec4`, `Quat`, `Mat3`, `Mat4`) | 7 `.hpp` (header-only) = **7** | 642 | 524 | 5,36% |
| **`engine/scene`** (`Transform`, `Camera`, `Light`, `Entity`, `Scene`) | 5 `.hpp` + 3 `.cpp` = **8** | 505 | 421 | 4,21% |
| **`engine/platform`** (`Window`, `Input`, `KeyCodes`, `Gamepad`) | 4 `.hpp` + 3 `.cpp` = **7** | 869 | 744 | 7,25% |
| **`engine/input`** (`InputMap`) | 1 `.hpp` + 1 `.cpp` = **2** | 319 | 282 | 2,66% |
| **`engine/physics`** (`Collider`, `CollisionFilter`, `PhysicsMaterial`, `RigidBody`, `Contact`, `DynamicAabbTree`, `Narrowphase`, `SpatialQuery`, `PhysicsWorld`) | 9 `.hpp` + 6 `.cpp` = **15** | 4.254 | 3.796 | 35,51% |
| **`engine/motion`** (`CharacterController`, `CharacterCamera`) | 2 `.hpp` + 2 `.cpp` = **4** | 1.799 | 1.660 | 15,02% |
| **`engine/renderer`** (`GraphicsDevice`, `D3D12Internal`, `Renderer`, `Shader`, `BuiltinShaders`, `Mesh`, `Texture2D`, `ShadowMap`, `Material`, `Vertex`, `Primitives`) | 9 `.hpp` pub + 2 `.hpp` priv + 8 `.cpp` = **19** | 4.233 | 3.661 | 35,33% *(Nota: soma total abaixo)* |
| **Subtotal — Biblioteca `agi_engine` (`engine/`)** | **38 `.hpp` pub + 2 `.hpp` priv + 29 `.cpp` + 1 `.cpp` hook = 70** | **11.981** | **10.483** | **100,00%** |
| **Shaders HLSL (`shaders/`)** (`LitForward.hlsl`, `ShadowDepth.hlsl`) | 2 `.hlsl` | 222 | 191 | — |
| **Demos & Sandboxes (`sandbox/src/`)** (`agi_sandbox`, `agi_physics_demo`, `agi_playground`) | 5 `.hpp` + 6 `.cpp` = **11** | 3.364 | 3.037 | — |
| **Suíte de Testes (`tests/`)** (13 executáveis) | 13 `.cpp` | 6.525 | 6.016 | — |
| **Runner de Benchmarks (`benchmarks/src/`)** (`main.cpp`, `MathWorkloads.hpp/.cpp`) | 1 `.hpp` + 2 `.cpp` = **3** | 2.642 | 2.444 | — |
| **Subtotal — Todo o Código C++20 & HLSL do Repositório** | **99 arquivos** | **24.734** | **22.171** | — |
| **Configuração de Build (`CMakeLists.txt`, `CMakePresets.json`)** | 5 `CMakeLists.txt` + 1 `.json` = **6** | 574 | 517 | — |
| **Documentação Markdown (`docs/*.md`, `README.md`, `AGENTS.md`, ADRs, Handoffs, Releases, Learning, Vision MD)** | 38 `.md` | 6.666 | 5.443 | — |
| **Bíblia Interativa HTML/CSS/JS (`docs/vision/AGI_Master_Roadmap.html`)** | 1 `.html` | 4.539 | 4.020 | — |
| **Logs de Evidência e Scripts Auxiliares em `docs/`** | 95 arquivos (`.txt`, `.log`, `.csv`, `.ps1`, `.cpp`) | 4.544 | 4.416 | — |

*(Nota metodológica: como especificado, linhas de código medem superfície de manutenção e distribuição de esforço entre subsistemas, não qualidade intrínseca).*

### 4.3 Linguagens, Dependências e Targets de Build

- **Linguagens Utilizadas:**
  - **C++20** (`/std:c++20` no MSVC, `CMAKE_CXX_STANDARD 20`, sem extensões GNU/MSVC) para toda a engine, sandboxes, testes e benchmarks.
  - **HLSL (Shader Model 5.1 — `vs_5_1` / `ps_5_1`)** em `shaders/LitForward.hlsl` e `shaders/ShadowDepth.hlsl` (com cópia embutida em `engine/src/renderer/BuiltinShaders.hpp`).
  - **CMake (3.20+ / Presets 3.25+)** para definição declarativa do build.
  - **PowerShell (`.ps1`) e Node.js CommonJS (`.cjs`)** exclusivamente para automação de campanhas de benchmark (`run_campaign.ps1`, `summarize.cjs`) e validação (`validate.ps1`, `asan.ps1`).
  - **HTML5 / CSS3 / JavaScript ES6** apenas no documento visual autocontido `docs/vision/AGI_Master_Roadmap.html`.
- **Dependências Externas:** **Zero bibliotecas de terceiros.** A engine vincula exclusivamente bibliotecas de sistema do Windows SDK: `d3d12.lib`, `dxgi.lib`, `d3dcompiler.lib`, `user32.lib`, `gdi32.lib` e `xinput.lib`.
- **Bibliotecas Internas (CMake Targets):**
  1. `agi_project_warnings` (`INTERFACE`): Configura `/W4 /permissive- /Zc:__cplusplus /Zc:preprocessor /EHsc /utf-8`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX` e flags por configuração.
  2. `agi_memory_hooks` (`OBJECT`): Compila `engine/src/core/MemoryHooks.cpp` (os 20 overloads globais de `operator new`/`delete`) e é injetado via `target_sources(agi_engine INTERFACE $<TARGET_OBJECTS:agi_memory_hooks>)` nos executáveis que linkam `agi_engine`.
  3. `agi_engine` (`STATIC`): Biblioteca estática principal contendo todos os 29 arquivos `.cpp` da engine.
- **Configurações de Compilação (`CMAKE_CONFIGURATION_TYPES`):**
  1. **`Debug`**: `/Od /Zi /RTC1`, `AGI_BUILD_DEBUG=1`, `AGI_ENABLE_PROFILING=1`.
  2. **`Release`**: `/O2 /Ob2 /DNDEBUG`, `AGI_BUILD_RELEASE=1`, `AGI_ENABLE_PROFILING=1`.
  3. **`Profiling`**: `/Zi /O2 /Ob2 /Oy- /DNDEBUG` (frame pointers preservados para stack walks de profilers externos), `AGI_BUILD_PROFILING=1`, `AGI_ENABLE_PROFILING=1`.
  4. **`Distribution`**: `/O2 /Ob2 /DNDEBUG`, `AGI_BUILD_DISTRIBUTION=1`, `AGI_ENABLE_PROFILING=0` (remove em tempo de compilação todos os escopos de `CpuProfiler`, hooks de `MemoryTracker` e queries de timestamp GPU).
  - *Opções globais adicionais:* `AGI_ENABLE_LTO` (`/GL` + `/LTCG`) e `AGI_PGO_MODE` (`OFF`, `INSTRUMENT` `/GENPROFILE`, `OPTIMIZE` `/USEPROFILE`).

### 4.4 Executáveis, Testes e Benchmarks Disponíveis

#### Executáveis de Aplicação / Sandbox (3)
1. **`agi_sandbox`** (`sandbox/src/main.cpp`, `CubeSandboxApp.cpp`): Sandbox original (`v0.1`–`v0.3`) com cena de cubos/esferas empilhados, luz direcional + pontual, sombras, telemetria de console e testes visuais de física básica.
2. **`agi_physics_demo`** (`sandbox/src/physics_demo/`): Demonstração interativa e headless (`--headless-steps N --preset 1..3`) da `v0.4` com 3 cenários (Vale 900 corpos, Empilhamento & Barragem CCD 140 corpos, Mundo Aberto 2.500 corpos), arremesso de objetos, feixe de 25 raycasts, `capsuleCast`, pulso radial (`overlapSphere`), alternância de broadphase (`Auto`/`Tree`/`BruteForce`), visualização de AABBs por hastes 3D e overlay Win32 (`DemoOverlay`).
3. **`agi_playground`** (`sandbox/src/playground/`): Ambiente jogável da `v0.5` para o `CharacterController` e `CharacterCamera` (1ª/3ª pessoa, teclado/mouse + gamepad XInput), com pista de obstáculos calibrados por cor (`PlaygroundLevel`: barreiras, rampas de $15^\circ$ a $70^\circ$, escadarias, plataformas móveis, carrossel rotativo, túnel de agachamento, corredor estreito, 46 caixas/esferas dinâmicas), poderes de teste (impulso radial, vento, gravidade baixa/invertida, feixe de `capsuleCast`) e modo automatizado `--smoke-frames N --screenshot arquivo.bmp`.

#### Executáveis de Teste (13 binários → 15 testes CTest)

| Executável CMake | Nome(s) no CTest | Linhas (`.cpp`) | Escopo Validado |
| :--- | :--- | ---: | :--- |
| `agi_tests` | `agi_engine_tests` | 1.448 | Matemática (`Vec3`, `Quat`, `Mat4`), primitivas, materiais físicos, colisão, CCD, sleeping, `CpuProfiler`, `MemoryTracker`, `FrameUploadArena`, `GraphicsDevice` offscreen, screenshot e paridade de shaders externos vs. builtin. |
| `agi_tests_dist_strip` | `agi_dist_strip_tests` | 29 | Compilado com `AGI_ENABLE_PROFILING=0` sem linkar `agi_engine`; garante via `static_assert` que macros e profilers viram no-ops sem símbolos externos. |
| `agi_audit_tests` | `agi_audit_tests` | 75 | Regressões da auditoria `v0.2.2`: preservação de força/torque sob múltiplos substeps CCD, rejeição de `dt` inválido (`0`, `<0`, `NaN`, `Inf`) e inversão geral de `Mat4`. |
| `agi_gpu_failure_tests` | `agi_gpu_failure_tests`<br>`agi_gpu_diagnostics` | 124 | Injeção determinística de 12 falhas D3D12 (`GraphicsFault`), transição fail-closed, retenção de upload sob falha de fence, rejeição de wrappers de geração antiga (`ownerGeneration`) e exigência de Debug Layer + InfoQueue + GBV (`--require-diagnostics`, retorno `77` se ausente). |
| `agi_profiler_publication_tests` | `agi_profiler_publication_tests` | 183 | Publicação por época do `CpuProfiler`, recursão mútua `A -> B -> A`, workers atrasados (`lateData`), exaustão de bancos/produtores (`kMaxProducers = 64`), zero alocações e expiração de épocas antigas. |
| `agi_golden_physics_tests` | `agi_golden_physics_tests` | 248 | Oráculo bit-exato FNV-1a (`v0.2.2` @ `f349e3c`) para 20.000 pares de narrowphase e 4 mundos completos (`pyramidAwake`, `pyramidSleep`, `mixedArena`, `ccdBarrage`) nas 4 configurações de build. |
| `agi_data_foundation_tests` | `agi_data_foundation_tests` | 1.115 | `SlotMap` geracional (paridade de geração, invalidação, aposentadoria sem wrap em `kMaxGeneration`, fuzzing contra modelo de referência), identidade `Scene`/`PhysicsWorld`, `syncToScene` incremental e `Transform::worldAndNormalMatrices`. |
| `agi_gpu_validation_tests` | `agi_gpu_validation` | 255 | Renderização D3D12 sob Debug Layer + GPU-Based Validation (steady-state 300 draws, crescimento/reuso de páginas da upload arena, corte seguro com arena limitada, destruição mid-frame de `Mesh`/`Texture2D`, resize + readback e reinit). |
| `agi_spatial_physics_tests` | `agi_spatial_physics_tests` | 909 | `DynamicAabbTree` (20.000 ops aleatórias, invariante AVL $\le 1$, `rebuild` SAH, inserção ordenada, bounds infinitos), paridade bit-exata com oráculo quadrático, todas as queries espaciais contra força bruta, filtros de colisão e 600 frames D3D12 com mundo dinâmico. |
| `agi_kinematic_contact_tests` | `agi_kinematic_contact_tests` | 307 | Regressão de esmagamento cinemático (`testHorizontalCrush`, `testVerticalCrush`, `testChainCrush`, `testSweepThroughClutter`, `testCarryAndPushStillWork`), validando velocidade máxima $< 25\text{ m/s}$ e `ccdSubSteps <= 4`. |
| `agi_character_tests` | `agi_character_tests` | 1.036 | 19 baterias cobrindo repouso ($\text{drift} < 0{,}1\text{ mm}$), walk/sprint/crouch, deslize em paredes, cantos internos/externos, corredor estreito (+6 cm), rampas ($15^\circ$–$75^\circ$), escadas, snap/ledge, salto (ápice exato, coyote, jump buffer, salto variável), teto, esmagamento por plataforma, plataformas móveis/rotativas, interação com dinâmicos e forças/gravidade/up arbitrários. |
| `agi_input_camera_tests` | `agi_input_camera_tests` | 464 | Deadzones radiais/axiais monotônicas, `InputMap` (teclado + mouse + gamepad, bordas, buffer temporal `consumePress`, perda de foco) e `CharacterCamera` (1ª/3ª pessoa, transição suave, colisão de boom por `sphereCast` e independência de frame rate). |
| `agi_playground_level_tests` | `agi_playground_level_tests` | 332 | Compila `PlaygroundLevel.cpp` diretamente e percorre com o `CharacterController` real todas as pistas do nível sem abrir janela (barreiras, rampas, escadas, túnel, plataformas móveis, carrossel, caixas e esmagamento sob o elevador). |

*(Além dos 14 testes acima, `benchmarks/CMakeLists.txt` registra o 15º teste CTest: `agi_benchmarks_smoke`, que executa `agi_benchmarks --warmup 2 --samples 5 --prefer-warp`).*

#### Suíte de Benchmarks (`agi_benchmarks` — 91 workloads registrados)
O executável `agi_benchmarks` (`benchmarks/src/main.cpp`, 2.600 linhas) coleta metadados completos de CPU (CPUID, topologia de núcleos físicos/lógicos, caches L1d/L2/L3, RAM, frequência QPC) e GPU (DXGI adapter, VRAM dedicada/compartilhada/budget, frequência de timestamps), exportando relatórios JSON (`schemaVersion: 4` com todas as amostras brutas `cpuSamples` e `gpuSamples` + `observabilityChecksum`) e CSV:
- **`profiler` (8 workloads):** `profiler.scopes_1k_{1,2,4,8}w_{on,off}_v1`.
- **`math` (6 workloads):** `math.mat4_multiply_1k_v2`, `math.mat4_inverse_1k_v2`, `math.quat_rotate_and_mat3_1k_v2`, `math.transform_world_and_normal_1k_v2`, `math.transform_world_only_1k_v1`, `math.transform_world_and_normal_combined_1k_v1`.
- **`scene` & `scene_sync` (14 workloads):** `scene.find_entity_by_id_{256,2048}`, `scene.find_entity_by_name_512`, `scene.physics_sync_1024`, `scene.physics_sync_{1024,8192}_dirty{000,001,010,050,100}_v1`.
- **`storage` (49 workloads — 7 escalas $N \in \{128, 512, 2048, 8192, 32768, 131072, 524288\} \times 7$ operações):** `scene.lookup_{random,sequential,missing}_{N}_v1`, `scene.iterate_dense_{N}_{v1,v2}`, `scene.create_{N}_v1`, `scene.destroy_{N}_v1`, `scene.churn_{N}_v1`, `physics.body_lookup_random_{N}_v1`, `physics.body_churn_{N}_v1`. *(Nota: 8 sub-workloads por escala incluindo `iterate_dense_v2`, totalizando 56 variações de storage).*
- **`broadphase`, `narrowphase`, `physics_full` & `query` (25 workloads):** `physics.broadphase_{128,512,1024}`, `physics.broadphase_reference_{128,512,1024}`, `physics.broadphase_open_world_{2048,8192,32768}_v1` (e `_reference_`), `physics.broadphase_dense_cluster_{4096,reference_4096}_v1`, `physics.broadphase_stream_cells_8192_v1`, `physics.narrowphase_{sphere_sphere,sphere_obb,obb_obb}_500`, `physics.world_{pyramid_stack_66,mixed_arena_160,ccd_barrage_48}`, `physics.world_open_world_{8192,32768}_v1` (e `_bruteforce_`), `physics.query_{raycast,raycast_reference,overlap_sphere,capsule_cast}_8192_x1000_v1`.
- **`render_submission` & `render_offscreen` (4 workloads):** `render.submission_cpu_{256,2000}_entities`, `render.offscreen_frame_{256,1500}_entities`.

---

## 5. Mapa Arquitetural

### 5.1 Arquitetura Real da Engine (Extraída do Código)

A AGI Engine é organizada em **8 módulos internos** dentro do namespace `agi` (com sub-namespaces apenas para `agi::math` e `agi::core::detail`), compilados em uma única biblioteca estática monolítica (`agi_engine`). Não há DLLs internas, sistema de plugins, reflection runtime, ou grafo de tarefas assíncronas.

#### Diagrama 1: Dependências Reais entre Módulos (Código `v0.5.0`)

```mermaid
flowchart TD
    subgraph AppLayer["Camada de Aplicação (Executáveis)"]
        SB["agi_sandbox<br/>(CubeSandboxApp)"]
        PD["agi_physics_demo<br/>(PhysicsDemoApp + DemoOverlay)"]
        PG["agi_playground<br/>(PlaygroundApp + PlaygroundLevel)"]
    end

    subgraph EngineLib["Biblioteca Estática agi_engine (namespace agi)"]
        APP["core::Application<br/>(Game Loop & Lifecycle)"]
        MOT["motion<br/>(CharacterController, CharacterCamera)"]
        INP["input<br/>(InputMap)"]
        PHY["physics<br/>(PhysicsWorld, DynamicAabbTree,<br/>Narrowphase, SpatialQuery)"]
        REN["renderer<br/>(Renderer, GraphicsDevice, D3D12Internal,<br/>Mesh, Texture2D, ShadowMap, Shader)"]
        SCN["scene<br/>(Scene, Entity, Camera, Light, Transform)"]
        PLT["platform<br/>(WindowWin32, InputSystem, GamepadXInput)"]
        MTH["math<br/>(Vec2/3/4, Quat, Mat3/4)"]
        COR["core<br/>(Types, SlotMap, Profiler,<br/>MemoryStats/Hooks, Time, Log)"]
    end

    subgraph WinSDK["Windows SDK / Hardware"]
        D3D["d3d12.lib / dxgi.lib / d3dcompiler.lib"]
        W32["user32.lib / gdi32.lib / xinput.lib"]
    end

    SB --> APP
    PD --> APP
    PG --> APP
    PG --> MOT
    PG --> INP

    APP --> PLT
    APP --> REN
    APP --> COR

    MOT --> PHY
    MOT --> SCN
    MOT --> MTH
    MOT --> COR

    INP --> PLT
    INP --> MTH
    INP --> COR

    PHY --> SCN
    PHY --> MTH
    PHY --> COR

    REN --> SCN
    REN --> MTH
    REN --> COR
    REN --> D3D

    SCN --> REN
    SCN --> MTH
    SCN --> COR

    PLT --> COR
    PLT --> W32

    MTH --> COR
```

### 5.2 Acoplamentos, Dependências Circulares e Fronteiras Frágeis Identificadas

A inspeção dos headers públicos em `engine/include/agi/` revelou quatro problemas estruturais de fronteira entre módulos:

1. **Dependência Circular entre `scene` e `renderer` [INSPEÇÃO DE CÓDIGO]:**
   - `engine/include/agi/scene/Entity.hpp` inclui `agi/renderer/Material.hpp` e `agi/renderer/Mesh.hpp`, armazenando diretamente `std::shared_ptr<Mesh> mesh` e `Material material` (que por sua vez contém `std::shared_ptr<Texture2D> albedoTexture`) dentro de `agi::Entity`.
   - Simultaneamente, `engine/include/agi/renderer/Renderer.hpp` inclui `agi/scene/Scene.hpp`.
   - **Consequência:** `Scene` não pode existir nem ser compilada de forma independente do subsistema de renderização D3D12, e `Entity` mistura estado espacial (`Transform`) com ponteiros compartilhados (`std::shared_ptr`) para wrappers de recursos GPU.
2. **Acoplamento Direto de `PhysicsWorld` com `Scene` e `EntityHandle` [INSPEÇÃO DE CÓDIGO]:**
   - `engine/include/agi/physics/RigidBody.hpp:6` inclui `agi/scene/Entity.hpp` para armazenar `EntityHandle linkedEntity{}` dentro de cada `RigidBody`.
   - `engine/include/agi/physics/PhysicsWorld.hpp:9` inclui `agi/scene/Scene.hpp` e implementa `PhysicsWorld::syncToScene(Scene&)` diretamente dentro do módulo de física (`PhysicsWorld.cpp:1138–1168`).
   - **Consequência:** O módulo `physics` depende de `scene` (e transitivamente dos headers de `renderer` incluídos por `Entity.hpp`), invertendo a separação ideal onde uma camada de integração/jogo sincronizaria poses da física para a cena visual.
3. **Duplicação de Loop Fixo e Acumulador Fora de `Application` [INSPEÇÃO DE CÓDIGO]:**
   - `Application::run()` (`Application.cpp:74–129`) executa apenas um loop de timestep variável (`onUpdate(dt)` seguido de `onRender()`).
   - Não há hook `onFixedUpdate(fixedDt)` nem interpolação de estado em `Application`. Como resultado, cada aplicação implementa sua própria lógica de acumulador:
     - `CubeSandboxApp` chama `m_physics.step(dt)` (que usa o acumulador interno de `PhysicsWorld`, truncando a sobra quando atinge `maxSubStepsPerFrame = 8`).
     - `PhysicsDemoApp` gerencia seu próprio `m_stepAccumulator` (`PhysicsDemoApp.cpp:414–431`) para avançar plataformas cinemáticas antes de `m_physics.stepFixed(fixedDt)`.
     - `PlaygroundApp` também gerencia seu próprio `m_accumulator` (`PlaygroundApp.cpp:587–603`, com clamp em $0{,}1\text{ s}$ e máximo de 8 ticks) para rodar `m_level.update` $\to$ `m_character->update` $\to$ `m_physics.stepFixed` na ordem correta.
4. **Renderização de Linhas de Debug Poluindo a `Scene` com Milhares de `Entity` [INSPEÇÃO DE CÓDIGO]:**
   - Como `Renderer` não possui pipeline de linhas (`D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE`), tanto `PhysicsDemoApp` (`PhysicsDemoApp.cpp:544–616`, `kMaxLines = 9000`) quanto `PlaygroundApp` (`PlaygroundApp.cpp:855–914`, `kMaxDebugRods = 320`) criam milhares de `Entity` reais dentro da `Scene` usando a malha de cubo escalada em hastes finas ($1{,}8\text{ cm}$), marcando `castsShadow = false`. Isso infla o `SlotMap<Entity>` da cena, consome slots da `FrameUploadArena` (256 B por haste) e submete até 9.000 `DrawIndexedInstanced` extras no Forward Pass.

### 5.3 Diagramas Arquiteturais do Sistema Atual

#### Diagrama 2: Fluxo de Execução de um Frame (`Application::run` + `PlaygroundApp`)

```mermaid
sequenceDiagram
    autonumber
    participant App as Application::run()
    participant Mem as MemoryTracker / CpuProfiler
    participant Win as WindowWin32 / InputSystem
    participant Game as PlaygroundApp::onUpdate(dt)
    participant Phys as PlaygroundLevel / CharacterController / PhysicsWorld
    participant Scn as Scene (SlotMap<Entity>)
    participant Ren as Renderer::renderScene()
    participant Dev as GraphicsDevice (D3D12)

    App->>Mem: MemoryTracker::beginFrame() & CpuProfiler::beginFrame()
    App->>Win: InputSystem::beginFrame() (zera deltas/edges)
    App->>Win: Window::pollEvents() (PeekMessageW, WM_INPUT/KEY/MOUSE)
    Win-->>App: Eventos encaminhados via WindowEventCallback
    App->>App: Clock::tick() -> dt (clamped <= 0.25s)
    App->>Game: onUpdate(dt) [Zone: SceneUpdate]
    Game->>Game: GamepadState::poll(0) -> shapeGamepadState() -> InputMap::update()
    Game->>Game: Acumulador fixo: m_accumulator += min(dt, 0.1s)
    loop Enquanto m_accumulator >= 1/120s (máx 8 ticks)
        Game->>Phys: PlaygroundLevel::update(world, time, fixedDt) (plataformas cinemáticas)
        Game->>Phys: CharacterController::update(charInput, fixedDt) (sweep, slide, proxies)
        Game->>Phys: PhysicsWorld::stepFixed(fixedDt) [Broadphase -> Narrowphase -> Solver]
    end
    Game->>Phys: PhysicsWorld::syncToScene(scene) [Zone: PhysicsSync]
    Phys->>Scn: Copia posição/rotação apenas de m_dirtyPoseIndices
    Game->>Scn: Atualiza pose visual do personagem, câmera (CharacterCamera::update) e hastes de debug
    App->>Game: onRender()
    Game->>Dev: GraphicsDevice::beginFrame(clearColor) [Zone: FenceWait]
    Dev->>Dev: waitForFence(frameSlot.fenceValue) + Reset Allocator/CmdList + Reset UploadArena
    Game->>Ren: Renderer::renderScene(device, scene)
    Ren->>Dev: Pass 1: ShadowPass (2048x2048 D32_FLOAT, aloca ObjectConstants 256B por entidade)
    Ren->>Dev: Barrier DEPTH_WRITE -> PIXEL_SHADER_RESOURCE
    Ren->>Dev: Pass 2: ForwardPass (reutiliza gpuAddress de ObjectConstants em m_drawScratch)
    Game->>Dev: GraphicsDevice::endFrame() [Zone: CommandSubmission]
    Dev->>Dev: Barrier RENDER_TARGET -> PRESENT, Close, ExecuteCommandLists, Present, Signal(fence)
    App->>Mem: CpuProfiler::endFrame() (collect banks) & MemoryTracker::endFrame()
```

#### Diagrama 3: Fluxo de Dados da Física para o Renderer (`v0.3`–`v0.5`)

```mermaid
flowchart LR
    subgraph Physics["PhysicsWorld (SlotMap<RigidBody>)"]
        RB["RigidBody (248 B)<br/>position, rotation,<br/>linkedEntity (EntityHandle),<br/>poseDirty (u8)"]
        DIRTY["m_dirtyPoseIndices<br/>(std::vector<u32>)"]
    end

    subgraph SceneData["Scene (SlotMap<Entity>)"]
        ENT["Entity (144 B)<br/>Transform (pos, rot, scale),<br/>shared_ptr<Mesh>, Material"]
    end

    subgraph RenderPrep["Renderer::renderScene (CPU)"]
        TRS["Transform::worldAndNormalMatrices()<br/>(SSE2 _mm_storeu_ps direto)"]
        SCR["m_drawScratch<br/>(vector<RecordedEntityDraw>)<br/>index + objectCbGpuAddress"]
    end

    subgraph UploadHeap["FrameUploadArena (D3D12_HEAP_TYPE_UPLOAD)"]
        FC["FrameConstants (256 B)<br/>viewProj, lightViewProj, luzes"]
        OC["ObjectConstants (256 B / entidade)<br/>world, normalMatrix, baseColor, uv"]
    end

    subgraph GPU["GPU Pipeline (Radeon RX 7700 XT)"]
        SP["ShadowDepth.hlsl (VS)<br/>b0=FrameConstants, b1=ObjectConstants"]
        FP["LitForward.hlsl (VS+PS)<br/>b0=FrameConstants, b1=ObjectConstants,<br/>t0=Albedo, t1=ShadowMap"]
    end

    RB -- "markIndexDirty(denseIdx)" --> DIRTY
    DIRTY -- "syncToScene(): O(K) onde K = sujos" --> ENT
    ENT -- "Pass 1 (ou Pass 2 se !castsShadow)" --> TRS
    TRS -- "Escrita direta 256B alinhada" --> OC
    OC -- "Grava CBV gpuAddress" --> SCR
    FC --> SP
    OC --> SP
    SCR -- "Reutiliza gpuAddress no ForwardPass" --> FP
    FC --> FP
    OC --> FP
```

#### Diagrama 4: Lifetime dos Principais Recursos CPU e GPU

```mermaid
stateDiagram-v2
    state "GraphicsDevice::Impl (shared_ptr + generation u64)" as DevImpl {
        Uninitialized --> Ready : initialize() OK
        Uninitialized --> Failed : initialize() falhou -> shutdown()
        Ready --> Ready : beginFrame() / endFrame() / resize()
        Ready --> Failed : recordFailure(op, hr) [Fail-Closed]
        Ready --> Stopped : shutdown() (waitForGpuIdle OK)
        Failed --> Stopped : shutdown() (dreno confirmado ou device removed)
        Failed --> Quarantined : shutdown() (wait falhou e device NÃO removido\nm_impl->quarantine = m_impl)
    }

    state "Wrappers GPU (Mesh, Texture2D, ShadowMap, Renderer)" as Wrapper {
        Created : owner = weak_ptr<Device::Impl>\nownerGeneration = dev->generation
        ActiveInFrame : Bound na CommandList aberta\n(validado por ownerGeneration == dev->generation)
        DestroyedDuringOpenFrame : ~Mesh() / shutdown() com frameRecording=true\ndeferResource(comPtr, kPendingOpenFrameFence)
        DeferredWaitingFence : endFrame() substitui kPendingOpenFrameFence\npor nextFenceValue sinalizado na fila
        Reclaimed : reclaimCompletedResources(completedFence)\nComPtr liberado e slot SRV/DSV devolvido à free-list

        Created --> ActiveInFrame : renderScene()
        ActiveInFrame --> DestroyedDuringOpenFrame : reset() / destroyEntity()
        Created --> DeferredWaitingFence : reset() fora de frame (lastSignaledFence)
        DestroyedDuringOpenFrame --> DeferredWaitingFence : endFrame() -> signal()
        DeferredWaitingFence --> Reclaimed : fence.GetCompletedValue() >= fenceValue
    }
```

#### Diagrama 5: Sincronização entre CPU e GPU (2 Frames in Flight)

```mermaid
sequenceDiagram
    participant CPU as Thread Coordenadora (CPU)
    participant Slot0 as FrameSlot[0] (Allocator 0, Arena 0)
    participant Slot1 as FrameSlot[1] (Allocator 1, Arena 1)
    participant Queue as ID3D12CommandQueue (DIRECT)
    participant Fence as ID3D12Fence (fenceValue)

    Note over CPU,Fence: Frame N (usa Slot 0, backBufferIndex = 0)
    CPU->>Fence: waitForFence(Slot0.fenceValue = N-2)
    Fence-->>CPU: GPU concluiu Frame N-2 (GetCompletedValue >= N-2)
    CPU->>Slot0: reclaimCompletedResources(completedFence) + harvestGpuQueries(Slot0)
    CPU->>Slot0: commandAllocator->Reset() & uploadArena.reset()
    CPU->>Slot0: Grava ShadowPass + ForwardPass + Timestamp Queries (Slot 0)
    CPU->>Queue: ExecuteCommandLists() + Present()
    CPU->>Queue: Signal(Fence, N) -> Slot0.fenceValue = N

    Note over CPU,Fence: Frame N+1 (usa Slot 1, backBufferIndex = 1) — paralelo ao Frame N na GPU
    CPU->>Fence: waitForFence(Slot1.fenceValue = N-1)
    Fence-->>CPU: GPU concluiu Frame N-1
    CPU->>Slot1: reclaimCompletedResources(completedFence) + harvestGpuQueries(Slot1)
    CPU->>Slot1: commandAllocator->Reset() & uploadArena.reset()
    CPU->>Slot1: Grava ShadowPass + ForwardPass + Timestamp Queries (Slot 1)
    CPU->>Queue: ExecuteCommandLists() + Present()
    CPU->>Queue: Signal(Fence, N+1) -> Slot1.fenceValue = N+1
```

---

## 6. Fluxo de Execução Detalhado

### 6.1 Entry Points e Inicialização (`Application::run`)

Todos os três executáveis gráficos (`agi_sandbox`, `agi_physics_demo`, `agi_playground`) instanciam uma subclasse de `agi::Application` em `main()` e invocam `app.run()` (`engine/src/core/Application.cpp:35–138`):

1. **Log de Boot:** `AGI_LOG_INFO` imprime nome da aplicação, `kEngineVersion` (`0.5.0`), configuração de build e status de `kProfilingEnabled`.
2. **Criação da Janela Win32 (`Window::create`, `WindowWin32.cpp:179–266`):**
   - Registra a classe `AGI_Engine_WindowClass_v01`, calcula o retângulo ajustado para `WS_OVERLAPPEDWINDOW`, cria o `HWND` Unicode e registra `RAWINPUTDEVICE` (`HID_USAGE_PAGE_GENERIC`, `HID_USAGE_GENERIC_MOUSE`) para leitura de movimento bruto do mouse (`WM_INPUT`).
   - Conecta o callback de eventos de `Application::onWindowEvent`, que encaminha teclado, botões do mouse, roda, delta raw de mouse, perda de foco (`InputSystem::resetAll()`), fechamento e redimensionamento (`m_device.resize` + `onResize`).
3. **Inicialização do Backend Direct3D 12 (`GraphicsDevice::initialize`, `GraphicsDevice.cpp:259–445`):**
   - Se `enableDebugLayer` ou `enableGpuValidation` estiverem ativos, habilita `ID3D12Debug` e `ID3D12Debug1::SetEnableGPUBasedValidation(TRUE)` antes de criar o device.
   - Cria `IDXGIFactory6`, seleciona o adaptador de alta performance (`DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE`) que suporte `D3D_FEATURE_LEVEL_11_0` (com fallback para software rasterizer `WARP12` se `preferWarp` ou se não houver GPU física).
   - Cria `ID3D12Device`, configura `ID3D12InfoQueue`, verifica `DXGI_FEATURE_PRESENT_ALLOW_TEARING`, cria a fila única `D3D12_COMMAND_LIST_TYPE_DIRECT`, os descriptor heaps fixos (`RTV = 8`, `DSV = 8`, `SRV = 256` shader-visible), o swap chain flip-model (`2` buffers `R8G8B8A8_UNORM`) ou render targets offscreen quando `hwnd == nullptr`, o depth buffer principal (`D32_FLOAT`), os 2 `FrameContext` (cada um com `ID3D12CommandAllocator` e `FrameUploadArena` de 512 KiB expansível até 64 MiB), a `ID3D12GraphicsCommandList`, os recursos dedicados de upload síncrono (`uploadAllocator`, `uploadList`, `uploadFence`), a textura fallback 1×1 branca (no slot SRV `0`), a `ID3D12Fence` de frame e o `ID3D12QueryHeap` de timestamps GPU (12 queries: 2 slots $\times$ 6 timestamps).
   - Em caso de qualquer erro, chama `shutdown()` imediatamente e transiciona para `GraphicsBackendState::Failed`.
4. **Inicialização do Renderer (`Renderer::initialize`, `Renderer.cpp:74–276`):**
   - Compila `ShadowDepth.hlsl` (`VSMain`) e `LitForward.hlsl` (`VSMain`, `PSMain`) em tempo de execução via `D3DCompile` (tentando primeiro o arquivo em disco sob `AGI_SHADER_SOURCE_DIR` e fazendo fallback para as strings em `BuiltinShaders.hpp`).
   - Serializa e cria a `ID3D12RootSignature` única compartilhada por ambos os passes (2 Root CBVs `b0` e `b1`, 2 tabelas de 1 SRV `t0` e `t1`, e 2 static samplers `s0` anisotrópico wrap e `s1` comparison linear border).
   - Cria os 2 `ID3D12PipelineState` (`shadowPso` depth-only com depth bias `1500` / slope `1.75f`, e `forwardPso` com input layout `POSITION/NORMAL/TEXCOORD` de 32 B) e aloca o `ShadowMap` $2048 \times 2048$ (`D32_FLOAT` + SRV `R32_FLOAT`).
5. **Inicialização do Jogo (`onInit()`) e Reset do Relógio (`m_clock.reset()`):**
   - A aplicação cria malhas procedurais (`Primitives::createCube/Sphere/Plane`), texturas (`Texture2D::createCheckerboard`), popula `Scene` e `PhysicsWorld`, e instancia `CharacterController`, `CharacterCamera` e `DemoOverlay`.

### 6.2 Loop de Frame e Shutdown

Durante o loop `while (m_running && !m_window.shouldClose())`:
- Cada iteração abre `MemoryTracker::beginFrame()`, `CpuProfiler::beginFrame()`, `InputSystem::beginFrame()` e processa mensagens Win32 via `Window::pollEvents()`.
- Calcula `dt = m_clock.tick()` (com clamp em `0.25f` para evitar espiral da morte após pausa em breakpoint ou arrasto de janela).
- Executa `onUpdate(dt)` sob `AGI_PROFILE_SCOPE(ProfileZoneId::SceneUpdate)` e `onRender()`.
- Verifica se `m_device.state() == GraphicsBackendState::Failed`; caso positivo, aborta o loop de imediato.
- Ao sair do loop, executa `onShutdown()`, `m_device.waitIdle()`, `m_renderer.shutdown()`, `m_device.shutdown()` e `m_window.destroy()`.

---

## 7. Análise Profunda de Cada Subsistema

### 7.1 Análise de C++20 e Engenharia de Software (Seção 4 do Escopo)

#### Ownership, RAII, Lifetime e Handles Geracionais
- **Decisões Sólidas:**
  - `NonCopyable` (`engine/include/agi/core/NonCopyable.hpp`) é usado consistentemente em recursos de sistema (`Application`, `Window`, `GraphicsDevice`, `Renderer`, `Mesh`, `Texture2D`, `ShadowMap`, `CharacterController`).
  - O padrão **Pimpl (`struct Impl`)** é bem aplicado em `GraphicsDevice`, `Renderer`, `Mesh`, `Texture2D` e `ShadowMap`, isolando completamente `<d3d12.h>`, `<dxgi1_6.h>` e `Microsoft::WRL::ComPtr` em `engine/src/renderer/D3D12Internal.hpp`. Nenhum header público vaza tipos COM ou `<Windows.h>`.
  - `Handle<Tag>` e `SlotMap<T, Tag, kMaxGeneration>` (`engine/include/agi/core/SlotMap.hpp`) eliminam o risco clássico de *dangling pointers* após realocação de `std::vector` ou remoção swap-and-pop. O uso de gerações ímpares para slots vivos e pares para slots livres/aposentados impede que um handle forjado com geração par leia o ponteiro intrusivo da free-list (`slot.dense`) como se fosse índice do array denso (`SlotMap.hpp:135–147`).
  - A substituição de `weak_ptr::lock()` no hot path de `Renderer::renderScene` por uma comparação inteira de 64 bits (`m_impl->ownerGeneration != dev->generation`, `Mesh.cpp:200`, `Texture2D.cpp:277`) resolveu com elegância o overhead atômico de contagem de referência sem perder segurança contra uso de recursos de uma geração anterior do `GraphicsDevice`.

#### Problemas Reais de C++ e Engenharia Identificados no Código

1. **Invalidação Silenciosa de Ponteiros Brutos na API Pública (`Scene::get` e `PhysicsWorld::getBodyMut`) [INSPEÇÃO DE CÓDIGO]:**
   - Embora `Scene::createEntity` e `PhysicsWorld::createBody` retornem `EntityHandle` e `BodyHandle`, os métodos de acesso `Scene::get(EntityHandle)` (`Scene.hpp:29`) e `PhysicsWorld::getBodyMut(BodyHandle)` (`PhysicsWorld.hpp:150`) retornam ponteiros brutos (`Entity*`, `RigidBody*`) para dentro do `std::vector<T> m_dense` do `SlotMap`.
   - Qualquer chamada subsequente a `createEntity`/`createBody` (que realoque `m_dense`) ou `destroyEntity`/`removeBody` (que executa swap-and-pop no último elemento) invalida imediatamente esses ponteiros.
   - Além disso, `PhysicsWorld::getBodyMut(BodyHandle)` **marca preventivamente o corpo como `poseDirty = 1` e acorda o corpo (`isSleeping = false`) no momento em que o ponteiro é obtido** (`PhysicsWorld.cpp:124–131`), mesmo que o chamador apenas modifique `linearVelocity` ou leia um campo, e **não atualiza nem enfileira o proxy da broadphase (`m_proxyQueue`)** caso o chamador altere `position`, `rotation` ou `collider` através do ponteiro retornado! (Documentado em comentário no header `PhysicsWorld.hpp:147–149`, mas facilmente violável: ex. `PlaygroundLevel.cpp:365–397` modifica `b->linearVelocity` e `b->angularVelocity` via `getBodyMut` a cada tick).
2. **`CharacterController` Mantém Referência Bruta `PhysicsWorld& m_world` Sem Notificação de `world.clear()` [INSPEÇÃO DE CÓDIGO]:**
   - `CharacterController` (`CharacterController.hpp:220`, `CharacterController.cpp:360–400`) armazena `PhysicsWorld& m_world` e um array `std::array<BodyHandle, 4> m_proxyBodies` criados no mundo físico.
   - Se `m_world.clear()` for chamado enquanto `CharacterController` está vivo, `PhysicsWorld::clear()` limpa o `SlotMap` de corpos (resetando as gerações dos slots para `1`!). Na próxima chamada a `CharacterController::syncProxyBodies()`, se novos corpos tiverem sido criados nos mesmos índices `0..3` com geração `1`, `m_proxyBodies[i]` colidirá em `(index, generation == 1)` com corpos recém-criados de outros sistemas (**aliasing de geração pós-`clear()`**)!
   - **Causa raiz:** `SlotMap::clear()` (`SlotMap.hpp:189–194`) faz `m_slots.clear()`, reiniciando todas as gerações para `1` em vez de preservar e incrementar as gerações dos slots existentes.
3. **Ausência de `noexcept` Condicional e Terminação Abrupta sob OOM em Funções `noexcept` [INSPEÇÃO DE CÓDIGO]:**
   - `MemoryTracker::recordAllocation` e `CpuProfiler::enterZone` (que chama `tlsSlot()`, `Profiler.cpp:89`, onde um `std::lock_guard<std::mutex>` é adquirido no primeiro acesso da thread) são marcados `noexcept`. Isso é seguro para o profiler, mas exige disciplina contínua para nunca introduzir `std::vector::push_back` dentro de funções `noexcept`.
4. **Duplicação de Utilitários Matemáticos e de Superfície entre `Narrowphase`, `SpatialQuery` e `CharacterController` [INSPEÇÃO DE CÓDIGO]:**
   - A construção de base ortonormal a partir de uma normal (`buildOrthonormalBasis` em `Narrowphase.cpp:25`, `tangentBasis` em `SpatialQuery.cpp:28`, `horizontalNormal` / projeções em `CharacterController.cpp:47`) e o clamp/distância ponto-OBB (`Narrowphase.cpp:178`, `SpatialQuery.cpp:41`) estão duplicados em múltiplos arquivos `.cpp` em vez de residirem em `engine/include/agi/math/`.

---

### 7.2 Arquitetura de Dados e Memória (Seção 5 do Escopo)

#### Anatomia e Layout das Estruturas Principais (MSVC x64)

1. **`Handle<Tag>` (`8 bytes`, alinhamento `4 bytes`):**
   - `{ u32 index; u32 generation; }`. Cabe em um registrador de 64 bits (`RAX`/`RCX`), passado por valor sem indireção.
2. **`SlotMap<T, Tag>` (`engine/include/agi/core/SlotMap.hpp`):**
   - Contém três vetores paralelos:
     - `std::vector<T> m_dense`: elementos vivos empacotados contiguamente ($0 \dots N-1$).
     - `std::vector<u32> m_denseToSlot`: mapeia índice denso $\to$ índice do slot ($4\text{ B}$ por elemento).
     - `std::vector<Slot> m_slots`: onde `struct Slot { u32 dense; u32 generation; }` ($8\text{ B}$ por slot).
   - **Overhead de metadados por elemento:** exatamente **$12\text{ bytes}$** ($4\text{ B} + 8\text{ B}$) em regime estacionário sem buracos no array de slots.
   - **Política de crescimento:** `grow()` (`SlotMap.hpp:239–246`) dobra a capacidade geométrica (`16 -> 32 -> 64 -> ...`) de `m_dense` e `m_denseToSlot` simultaneamente, enquanto `m_slots` cresce sob demanda via `push_back` quando a free-list intrusiva LIFO (`m_freeHead`) está vazia.
3. **`Entity` (`144 bytes` no MSVC x64 Release/Profiling/Distribution):**
   - `std::string name` ($32\text{ B}$ no MSVC ABI com SSO buffer de 16 B)
   - `Transform transform` ($40\text{ B}$: `Vec3 position` 12 B + `Quat rotation` 16 B + `Vec3 scale` 12 B)
   - `std::shared_ptr<Mesh> mesh` ($16\text{ B}$: ponteiro + control block)
   - `Material material` ($48\text{ B}$: `Vec4 baseColor` 16 B + `std::shared_ptr<Texture2D> albedoTexture` 16 B + `Vec2 uvScale` 8 B + `f32 specularStrength` 4 B + `f32 shininess` 4 B)
   - `bool castsShadow` ($1\text{ B}$) + `bool visible` ($1\text{ B}$) + **$6\text{ bytes}$ de padding final** para alinhamento de 8 bytes.
   - **Análise Hot/Cold (AoS vs. SoA):** `Entity` é uma estrutura **AoS (Array of Structures)** pura de $144\text{ B}$ ($2{,}25$ cache lines de 64 B).
     - Durante `Scene::findEntityByName` (`Scene.cpp:25`), a CPU varre `Entity` saltando $144\text{ B}$ para ler apenas os $32\text{ B}$ de `name` (77% da largura de banda de cache desperdiçada).
     - Durante `PhysicsWorld::syncToScene`, a escrita toca apenas `transform.position` e `transform.rotation` ($28\text{ B}$ nos offsets `32..59`), trazendo a cache line `0..63` (que também contém `name`).
     - Durante `Renderer::renderScene`, o loop lê `visible`, `mesh`, `castsShadow`, `transform` e `material`, mas **jamais toca nos $32\text{ B}$ de `name`** (22% de cada `Entity` carregada no L1d durante o render loop é string morta de debug!).
4. **`RigidBody` (`248 bytes` no MSVC x64 em `v0.4`/`v0.5`):**
   - Na `v0.3` media $240\text{ B}$; na `v0.4` ganhou `CollisionFilter filter` ($4\text{ B}$) + padding, subindo para **$248\text{ B}$** ($\approx 3{,}875$ cache lines):
     - Tipo e colisor (`BodyType` 1 B + padding 3 B + `Collider` 20 B + `CollisionFilter` 4 B = $28\text{ B}$)
     - `PhysicsMaterial` ($24\text{ B}$)
     - Estado cinemático (`position` 12 B, `rotation` 16 B, `linearVelocity` 12 B, `angularVelocity` 12 B = $52\text{ B}$)
     - Acumuladores (`forceAccumulator` 12 B, `torqueAccumulator` 12 B = $24\text{ B}$)
     - Propriedades de massa (`mass` 4 B, `invMass` 4 B, `localInertia` 12 B, `localInvInertia` 12 B + padding 4 B = $36\text{ B}$)
     - `EntityHandle linkedEntity` ($8\text{ B}$)
     - Flags (`enableCcd`, `isSleeping`, `poseDirty` + padding, `sleepTimer` = $8\text{ B}$)
     - Cache derivado (`worldInvInertia` $36\text{ B}$ `Mat3` + `worldAabb` $24\text{ B}$ `AABB` + padding final = $68\text{ B}$).
   - **Análise Hot/Cold:** Quando o loop quadrático de referência (`computeBroadphasePairsReference`) ou o loop de integração/solver percorre `m_bodies.dense()`, ele carrega $248\text{ B}$ por corpo mesmo quando precisa apenas de `worldAabb` ($24\text{ B}$) + `type`/`isSleeping`/`filter` ($8\text{ B}$). A introdução da `DynamicAabbTree` na `v0.4` mitigou isso na broadphase porque os nós da árvore (`DynamicAabbTree::Node`) têm exatamente **$48\text{ bytes}$** (`AABB box` 24 B + 5 `u32` + `i32 height`) e guardam `filterBits` empacotados nas folhas!

#### Tabela de Complexidade e Consumo de Memória (Medido vs. Estimado)

| Operação / Estrutura | Complexidade Assintótica | Custo unitário / Memória Real (`sizeof`) | Memória para $N = 8.192$ | Memória para $N = 131.072$ | Memória para $N = 524.288$ |
| :--- | :---: | :---: | ---: | ---: | ---: |
| `Scene` (`SlotMap<Entity>`) | Lookup/Insert/Erase: $O(1)$<br>ByName: $O(N)$ | $144\text{ B} + 12\text{ B} = \mathbf{156\text{ B/ent}}$ | $1{,}28\text{ MiB}$ [MEDIÇÃO] | $20{,}45\text{ MiB}$ [MEDIÇÃO] | $81{,}79\text{ MiB}$ [MEDIÇÃO] |
| `PhysicsWorld` (`SlotMap<RigidBody>`) | Lookup/Insert: $O(1)$<br>Erase: $O(1) + O(\text{manifolds})$ | $248\text{ B} + 12\text{ B} + 4\text{ B (proxy)} = \mathbf{264\text{ B/body}}$ | $2{,}16\text{ MiB}$ [EXTRAPOLAÇÃO] | $34{,}60\text{ MiB}$ [EXTRAPOLAÇÃO] | $138{,}41\text{ MiB}$ [EXTRAPOLAÇÃO] |
| `DynamicAabbTree` ($2N-1$ nós) | Insert/Remove/Move: $O(\log N)$<br>Rebuild SAH: $O(N \log N)$ | $48\text{ B/nó} \approx \mathbf{96\text{ B/proxy}}$ | $0{,}79\text{ MiB}$ (capacidade $\sim 1{,}5\text{ MiB}$) | $12{,}58\text{ MiB}$ | $50{,}33\text{ MiB}$ |
| `PhysicsWorld::syncToScene` | $O(K)$ onde $K = \text{corpos sujos}$ | $4\text{ B/corpo sujo}$ em `m_dirtyPoseIndices` | $32\text{ KiB}$ (100% sujos) | $512\text{ KiB}$ | $2{,}00\text{ MiB}$ |
| `FrameUploadArena` (por slot GPU, 2 slots) | Alocação linear: $O(1)$<br>Reset no `beginFrame`: $O(\text{páginas})$ | $256\text{ B}$ por `FrameConstants` + $256\text{ B}$ por `Entity` visível | $2{,}00\text{ MiB/slot}$ ($4{,}00\text{ MiB}$ total) | $32{,}00\text{ MiB/slot}$ ($64{,}00\text{ MiB}$ total) | Excede cap padrão de $64\text{ MiB/slot}$ ($> 262.143$ draws descartados) |

---

### 7.3 Renderização e GPU Direct3D 12 (Seção 7 do Escopo)

#### Matriz de Status das Tecnologias Gráficas no Código Real (`v0.5.0`)

| Tecnologia / Subsistema Gráfico | Status Real | Evidência no Código (`engine/src/renderer/`) |
| :--- | :---: | :--- |
| **DirectX 12 Device & Adapter Selection** | **Implementada** | `GraphicsDevice.cpp:304–341`: `IDXGIFactory6::EnumAdapterByGpuPreference(HIGH_PERFORMANCE)`, Feature Level `11_0`, fallback `WARP12`. |
| **Command Queues** | **Implementada (Fila Única)** | `GraphicsDevice.cpp:355–363`: 1 fila `D3D12_COMMAND_LIST_TYPE_DIRECT`. Não há filas assíncronas `COMPUTE` ou `COPY`. |
| **Command Lists & Allocators** | **Implementada** | `D3D12Internal.hpp:518–529`: 1 `ID3D12CommandAllocator` por frame slot (`kFrameCount = 2`), 1 `ID3D12GraphicsCommandList` para render e 1 par dedicado (`uploadAllocator`/`uploadList`) para uploads síncronos. |
| **Fences & Sincronização CPU-GPU** | **Implementada** | `D3D12Internal.hpp:697–745`: `ID3D12Fence` com `WaitForSingleObject` (timeout 5.000 ms), detecção de `UINT64_MAX` (`DXGI_ERROR_DEVICE_REMOVED`) e reciclagem diferida por fence. |
| **Swap Chain & Tearing** | **Implementada** | `GraphicsDevice.cpp:378–410`: `IDXGISwapChain3`, `DXGI_SWAP_EFFECT_FLIP_DISCARD`, `R8G8B8A8_UNORM`, 2 buffers, `DXGI_PRESENT_ALLOW_TEARING` quando VSync OFF, mais modo headless offscreen (`hwnd == nullptr`). |
| **Descriptor Heaps** | **Parcialmente Implementada** | `D3D12Internal.hpp:198–244`: `FixedDescriptorAllocator` com free-list, mas com capacidades estáticas rígidas: **8 RTVs, 8 DSVs e 256 SRVs** (`kMaxSrvDescriptors = 256`). |
| **Root Signatures** | **Implementada (Única)** | `Renderer.cpp:89–162`: 1 Root Signature compartilhada (`b0` Frame CBV, `b1` Object CBV, `t0` Albedo SRV table, `t1` Shadow SRV table, `s0` Anisotropic 8x Wrap, `s1` Comparison Linear Border). |
| **Pipeline State Objects (PSOs)** | **Implementada (2 PSOs)** | `Renderer.cpp:164–253`: `shadowPso` (VS-only, `D32_FLOAT`, front-face culling OK, depth bias `1500` / slope `1.75`) e `forwardPso` (VS+PS, `R8G8B8A8_UNORM` + `D32_FLOAT`, back-face culling, opaque). |
| **Resource States & Barriers** | **Parcialmente Implementada** | Barreiras manuais fixas em `beginFrame`/`endFrame` (backbuffer `PRESENT <-> RENDER_TARGET`) e `Renderer.cpp` (shadow map `PIXEL_SHADER_RESOURCE <-> DEPTH_WRITE`). Sem rastreamento automático de estado por recurso. |
| **Upload Allocator (`FrameUploadArena`)** | **Implementada** | `D3D12Internal.hpp:250–389`: Arena linear multi-página por slot de frame (`512 KiB` inicial até `64 MiB`), alinhamento de 256 B, retenção de high-water mark e descarte seguro (`droppedDraws`) sem UB. |
| **Resource Lifetime & Device Removal** | **Implementada** | `D3D12Internal.hpp:615–840`: Fail-closed, `deferredDeletions` governada por fence, `kPendingOpenFrameFence` para destruição mid-frame, `ownerGeneration` e quarentena terminal (`m_impl->quarantine = m_impl`). |
| **Frames in Flight** | **Implementada** | `kFrameCount = 2` (`D3D12Internal.hpp:44`). |
| **Shadow Pass** | **Parcialmente Implementada** | `Renderer.cpp:378–425`, `ShadowMap.cpp`: 1 único shadow map ortográfico direcional $2048 \times 2048$ (`D32_FLOAT`) centrado na origem com PCF $3 \times 3$ em `LitForward.hlsl`. Sem Cascaded Shadow Maps (CSM), sem frustum snap para evitar shimmering e sem sombras de luzes pontuais/spot. |
| **Forward Pass & Iluminação** | **Parcialmente Implementada** | `Renderer.cpp:427–505`, `LitForward.hlsl`: Blinn-Phong com luz ambiente hemisférica (`skyAmbientColor`/`groundAmbientColor`), **1 luz direcional**, **1 única luz pontual**, neblina linear por distância (`fogStart`/`fogEnd`). |
| **Shaders & Compilação** | **Parcialmente Implementada** | `Shader.cpp:25–107`: Compilação em runtime via `D3DCompile` legado (`d3dcompiler.dll`, Shader Model 5.1) a partir de disco ou `BuiltinShaders.hpp`. Sem DXC (SM 6.0+) e sem cache offline de DXIL/DXBC. |
| **Materiais & Texturas** | **Parcialmente Implementada** | `Material.hpp`, `Texture2D.cpp`: Apenas `baseColor`, `albedoTexture` (RGBA8 descomprimido), `uvScale`, `specularStrength`, `shininess`. Mipmaps gerados na CPU em espaço não-linear. Sem PBR, normal map, roughness/metallic ou compressão BCn/DDS. |
| **Geometria & Gerenciamento de Meshes** | **Parcialmente Implementada** | `Mesh.cpp`, `Primitives.cpp`: `Vertex` fixo de 32 B (`pos`, `normal`, `uv`), índices `u32`. Apenas primitivas procedurais (`Cube`, `Sphere`, `Plane`). Cada `Mesh` cria 2 `CommittedResource` e bloqueia a GPU com `waitForGpuIdle()`. |
| **Render Submission & State Filtering** | **Implementada (Escopo Atual)** | `Renderer.cpp:365–505`: Reuso do endereço GPU de `ObjectConstants` entre Shadow e Forward (`m_drawScratch`), filtro de VB/IB/topologia (`bindTriangleGeometry`) e filtro de SRV de albedo (`boundAlbedo`). |
| **Frustum / Occlusion Culling** | **Ausente** | `Renderer.cpp:395–496`: Todas as entidades com `visible && mesh` são submetidas em ambos os passes sem teste de frustum da câmera ou da luz. |
| **Draw Sorting & Batching** | **Ausente** | `Renderer.cpp`: Entidades são desenhadas na ordem arbitrária do `SlotMap::dense()`, que muda a cada remoção swap-and-pop, causando trocas desnecessárias de malha/textura e overdraw. |
| **Hardware Instancing / Indirect Draw** | **Ausente** | Cada entidade chama `DrawIndexedInstanced(indexCount, 1, 0, 0, 0)` individualmente com seu próprio CBV de 256 B. |
| **HDR, Tone Mapping & Color Space** | **Parcialmente Implementada** | `LitForward.hlsl:164–176`: Aplica curva ACES (`acesFilm`) e aproximação `pow(color, 1/2.2)` diretamente no Pixel Shader para o backbuffer `R8G8B8A8_UNORM` (sem render target HDR `R16G16B16A16_FLOAT` intermediário e sem RTV `_SRGB`). |
| **MSAA / TAA / Antialiasing** | **Ausente** | `SampleDesc.Count = 1` fixo em todos os PSOs e render targets. |
| **Pós-Processamento (Bloom, SSAO, DoF)** | **Ausente** | Nenhum passe de pós-processamento ou compute shader implementado. |
| **Renderização 2D / UI / Texto / Debug Lines** | **Ausente no D3D12** | HUD usa janela popup Win32 GDI (`DemoOverlay.cpp`) e linhas de debug instanciam milhares de `Entity` de cubos esticados na `Scene`. |

#### Análise Crítica das Limitações Visuais e Arquiteturais do Renderer

1. **Upload Síncrono Bloqueante (`executeUpload` $\to$ `waitForGpuIdle()`) [INSPEÇÃO DE CÓDIGO]:**
   - Em `D3D12Internal.hpp:783–819`, sempre que `Mesh::create` (duas vezes: VB e IB!) ou `Texture2D::createRGBA8` é chamado, `executeUpload()` reseta `uploadAllocator`/`uploadList`, grava `CopyBufferRegion` ou `CopyTextureRegion`, submete na fila `DIRECT` principal e chama `waitForGpuIdle()`, bloqueando a CPU até que **toda a fila gráfica da GPU esvazie completamente**.
   - Criar 100 malhas no carregamento executa **200 stalls completos de CPU-GPU** (`waitForGpuIdle()`). Além disso, se um `Mesh` ou `Texture2D` for criado enquanto o mundo está rodando (streaming de células!), causará um hitch severo de vários milissegundos no frame time.
2. **Fragmentação de VRAM por `CreateCommittedResource` Individual [INSPEÇÃO DE CÓDIGO]:**
   - No Direct3D 12, todo `CreateCommittedResource` aloca um heap implícito alinhado a **64 KiB** (para buffers e texturas pequenas). Um cubo (`24` vértices = $768\text{ B}$ de VB + `36` índices = $144\text{ B}$ de IB) cria dois `CommittedResource` separados (`Mesh.cpp:42–92`), consumindo **$128\text{ KiB}$ de VRAM física** para armazenar $912\text{ bytes}$ ($99{,}3\%$ de desperdício interno de página!).
3. **Sombra Direcional Estática na Origem (`computeLightViewProj`) [INSPEÇÃO DE CÓDIGO]:**
   - Em `Renderer.cpp:25–58`, o frustum ortográfico do shadow map é sempre centrado na origem do mundo `{0.0f, 0.0f, 0.0f}` (`lightPos = -lightDir * shadowDist`, `lookAt(lightPos, {0,0,0})`) com `shadowOrthoSize = 38..95 m`!
   - **Consequência crítica para Mundo Aberto:** Assim que o jogador caminhar mais de `shadowOrthoSize` ($\sim 40$–$95\text{ m}$) para longe da origem `(0, 0, 0)` (o que já é possível nas bordas do `agi_playground`!), **todas as sombras desaparecem completamente**, pois o shadow map continua filmando a origem `(0, 0, 0)` em vez de acompanhar o frustum da câmera!
4. **Cálculo de Luz e Fog em Espaço Não-Linear (Falta de Pipeline sRGB Correto) [INSPEÇÃO DE CÓDIGO]:**
   - `Texture2D::createRGBA8` cria texturas como `DXGI_FORMAT_R8G8B8A8_UNORM` (e não `_UNORM_SRGB`), e `LitForward.hlsl:122` lê `gAlbedoTex.Sample(...)` multiplicando diretamente por `input.color` sem decodificar sRGB para linear, mas ao final do shader (`LitForward.hlsl:173`) aplica `pow(finalColor, 1.0 / 2.2)`! Como resultado, cores de textura sofrem *double gamma brightening* ($\text{cor}^{1/2.2}$ sobre valores que já estavam em sRGB) e `buildMipChainRGBA8` (`Texture2D.cpp:54–95`) tira a média aritmética de bytes sRGB sem linearizar.
5. **Depth Buffer Standard `[0, 1]` em vez de Reversed-Z `[1, 0]` [INSPEÇÃO DE CÓDIGO]:**
   - `Mat4::perspectiveFovLH` (`Mat4.hpp:133–149`), `GraphicsDevice::beginFrame` (`ClearDepthStencilView(..., 1.0f, 0)`) e `forwardPso` (`D3D12_COMPARISON_FUNC_LESS`) usam mapeamento de profundidade tradicional $z_{\text{near}} \to 0$, $z_{\text{far}} \to 1$. Embora o depth buffer seja `D32_FLOAT`, em um mundo aberto com `nearZ = 0.1 m` e `farZ = 10.000+ m`, o mapeamento tradicional desperdiça quase toda a precisão de mantissa do `float32` perto de $1{,}0$, enquanto **Reversed-Z** ($z_{\text{near}} \to 1$, $z_{\text{far}} \to 0$ com `COMPARISON_FUNC_GREATER`) tem custo zero em D3D12 e distribui a precisão exponencial do IEEE-754 perfeitamente ao longo de quilômetros.

---

### 7.4 Física Computacional (Seção 8 do Escopo)

#### Arquitetura Interna do `PhysicsWorld`

1. **Representação e Formas de Colisão (`RigidBody`, `Collider`):**
   - Suporta três tipos de corpos (`BodyType::Static`, `Kinematic`, `Dynamic`) armazenados em um único `SlotMap<RigidBody, BodyTag> m_bodies`.
   - Apenas **duas formas de colisão existem em `RigidBody`**: `ColliderType::Sphere` (`radius`) e `ColliderType::Box` (`halfExtents`, tratado como OBB com `position` + `rotation`).
   - **Importante:** Não existem colisores `Capsule`, `Cylinder`, `ConvexHull`, `TriangleMesh` ou `Heightfield` em `RigidBody`! A forma `Capsule` (`SpatialQuery.hpp:13–29`) existe exclusivamente como primitiva geométrica de consulta em `SpatialQuery` e como volume do `CharacterController` (que se representa para os corpos dinâmicos do `PhysicsWorld` por 4 esferas cinemáticas de proxy!).
2. **Broadphase (`DynamicAabbTree` Dupla e `BroadphaseMode::Auto`, `v0.4`):**
   - `PhysicsWorld` mantém duas árvores BVH incrementais: `m_staticTree` (corpos `Static`) e `m_movableTree` (corpos `Dynamic` e `Kinematic`).
   - **Estratégia de atualização de proxies:** `m_bodyProxies` indexa por `slot.index` do `SlotMap` (`ProxyRecord { u32 proxy; u8 tree; }`). Corpos criados, removidos, teleportados ou com colisor/filtro alterado entram em `m_proxyQueue` (deduplicada por `m_proxyQueued` bit/byte array). Em `updateBroadphase()`, os pendentes da fila são aplicados e, em seguida, todos os corpos móveis acordados têm seu `worldAabb` atualizado; se o novo AABB sair do `fatAabb` da folha (margem `kAabbExtension = 0.12 m`, multiplicador de deslocamento `2.0x`), `moveProxy` remove e reinsere a folha com rotações de altura AVL (`|hL - hR| <= 1`).
   - **Reconstrução SAH (`rebuild()`):** Quando `m_pendingRebuildOps * 4 >= proxyCount` ($\ge 25\%$ da árvore alterada e $\ge 64$ folhas), `updateBroadphase()` reconstrói a árvore top-down por particionamento SAH de 12 bins sobre os centróides (`0.5f * lo + 0.5f * hi`), reutilizando os mesmos índices de folha e nós internos sem alocar no heap.
   - **Geração de Pares:** Em `BroadphaseMode::Auto`, se `bodyCount < 256` (`kAutoTreeMinBodies`), as árvores não são tocadas (`m_treesDirty = true`) e executa-se o laço quadrático SSE2 empacotado (`overlapsPacked`), que custa apenas $8{,}2\ \mu\text{s}$ para 128 corpos. Para $\ge 256$ corpos, executa `m_movableTree.queryPairs(m_movableTree, ...)` e `m_movableTree.queryPairs(m_staticTree, ...)` (descida simultânea com pilha explícita de 256 pares, podando subárvores inteiras e testando `CollisionFilter` nas folhas), ordenando ao final por `(indexA, indexB)` para preservar a ordem canônica e os golden hashes da `v0.2.2`.
3. **Narrowphase (`Narrowphase.cpp`):**
   - **Sphere-Sphere e Sphere-OBB:** Soluções analíticas diretas (clamp do centro da esfera no frame local do OBB, com tratamento de penetração profunda quando o centro está dentro da caixa).
   - **OBB-OBB (`collideBoxBox`, `Narrowphase.cpp:259–615`):** Teste de Eixo Separador (SAT) completo nos **15 eixos** (6 normais de face + 9 produtos vetoriais aresta-aresta), com viés de preferência para eixos de face (`kFaceAxisBias = 0.96f` + `0.002f` absoluto) para evitar saltos espúrios para contatos aresta-aresta em caixas empilhadas.
   - **Guarda de Costuras Coplanares (`Narrowphase.cpp:421–437`):** Se um par envolve exatamente um corpo `Static` embaixo e um não-estático em cima cuja penetração na face superior (`+Y`) do estático é rasa ($< 1{,}5\text{ cm}$), força a escolha do eixo `+Y` da face superior para evitar que o personagem ou uma caixa tropece na borda interna entre duas lajes de piso coplanares.
   - **Geração de Manifold:** Para contatos face-face, recorta os 4 vértices da face incidente contra os 4 planos laterais da face de referência via **Sutherland-Hodgman** usando buffers de pilha fixos (`ClipPolygon` com `kMaxClipVerts = 19`, provado matematicamente intransponível para $4 + 4$ cortes e monitorado por `g_clipCapacityOverflows == 0`, zero alocação de heap!). Se restarem $> 4$ pontos, `reduceContactsToFour` maximiza a área do quadrilátero de suporte preservando o ponto mais profundo.
4. **Solver, Warm-Starting, NGS, CCD e Sleeping (`PhysicsWorld.cpp`):**
   - **Cache de Warm-Starting (`m_cacheKeys`, `m_cacheEntries`):** Vetores paralelos ordenados por `PairKey { u32 loSlot, hiSlot; }` consultados por `std::lower_bound`, validando `genLo` e `genHi` para descartar impulsos se um slot foi reciclado no mesmo frame, e casando pontos de contato a até $4\text{ cm}$ (`distSq < 0.0016f`) com fator `warmStartFactor = 0.85f`.
   - **Sequential Impulse (16 iterações de velocidade):** Resolve impulso normal com clamp no impulso acumulado (`cp.normalImpulse = max(old + jn, 0)`), seguido de cone de atrito 2D radial de Coulomb (transição estático $\to$ dinâmico em `t1` e `t2` simultaneamente) e resistência ao rolamento para esferas (`applySphereRollingResistance`).
   - **Split-Impulse NGS (5 iterações de posição):** Corrige penetração acima de `penetrationSlop = 0.005 m` com `baumgarteBeta = 0.22f` e correção linear máxima de $8\text{ cm}$ por ponto/iteração (`kMaxLinearCorrection = 0.08f`), recalculando as âncoras no mundo a partir das âncoras locais (`m_ngsLocalAnchors`) a cada iteração para evitar distorção rotacional.
   - **CCD Adaptativo Discreto (`computeRequiredSubSteps`, `PhysicsWorld.cpp:740–770`):** Calcula `travel / minHalfExtent` sobre todos os corpos dinâmicos acordados com `enableCcd = true`; se a razão exceder `ccdMotionThreshold = 0.45f`, subdivide o `fixedDt` em até `maxCcdSubSteps = 16` substeps uniformes. (Não é CCD de tempo de impacto / TOI contínuo por sweep; é substepping global discreto).

#### Investigação Específica: Injeção de Energia e Esmagamento Cinemático (*Kinematic Crush*)

O problema reportado na `v0.4` (**Performance Backlog P3**) ocorria quando um corpo `Kinematic` (massa infinita, `invMass = 0`, cuja posição avança incondicionalmente por `b.position += b.linearVelocity * dt` em `integrateVelocities`) prensava um corpo `Dynamic` contra um corpo `Static` (também `invMass = 0`) ou outro `Kinematic`.

1. **Mecanismo Matemático da Explosão Original (`v0.4`):**
   - No par de restrições opostas `(Static <-> Dynamic <-> Kinematic)`, a massa efetiva normal em cada contato é a própria massa $m$ do corpo dinâmico.
   - A cada substep, o corpo cinemático avança $\Delta x = v_{\text{kin}} \Delta t$ para dentro do corpo dinâmico, enquanto o solver NGS empurra o corpo dinâmico de volta para fora do corpo estático.
   - Como o impulso normal `cp.normalImpulse` era persistido no `m_cacheEntries` e reaplicado por **warm-starting** (`0.85x`) no passo seguinte, os dois contatos opostos entravam em uma corrida de braço de ferro: para anular o warm-start do contato estático e ainda impor $v_{\text{dyn}} \ge v_{\text{kin}}$, o contato cinemático somava novo impulso a cada passo. Em poucas dezenas de frames, `cp.normalImpulse` acumulava **$13.000\text{ N}\cdot\text{s}$** de tensão interna!
   - Assim que o corpo dinâmico escorregava lateralmente por $1\text{ mm}$ ou rotacionava sob torque residual, os dois vetores normais deixavam de ser perfeitamente colineares (ou um dos contatos perdia 1 ponto no warm-start). O impulso de $13.000\text{ N}\cdot\text{s}$ do lado sobrevivente era aplicado sem oposição no `preStepConstraints`, ejetando a caixa de $1\text{ kg}$ a **$1.500\text{ a }2.000\text{ m/s}$** e forçando o CCD a rodar 16 substeps por tick (multiplicando o custo da física por $16\times$).
2. **O Que Foi Corrigido na `v0.5.0` (Commit `1052358`, `PhysicsWorld::limitKinematicPush`):**
   - A `v0.5` introduziu em `ContactManifold` o campo `f32 normalImpulseLimit{kUnlimitedImpulse}` e o parâmetro `PhysicsConfig::kinematicPushAcceleration = 250.0f` ($25g$).
   - Em `PhysicsWorld::limitKinematicPush` (`PhysicsWorld.cpp:898–938`), chamado em `preStepConstraints` **antes** da aplicação dos impulsos de warm-start, todo manifold entre um corpo `Kinematic` e um corpo `Dynamic` recebe um teto de impulso normal total compartilhado entre seus até 4 pontos de contato:
     $$J_{\max} = m_{\text{dyn}} \cdot \left( \max(0, -v_{\text{rel}, n}) \cdot (1 + e) + a_{\text{push}} \cdot \Delta t \right)$$
   - Durante `solveVelocityConstraints` (`PhysicsWorld.cpp:1022–1034`), a soma dos impulsos normais do manifold é limitada a $J_{\max}$ (`headroom = max(0, m.normalImpulseLimit - otherImpulse)`), e o mesmo teto já grampeia `cp.normalImpulse` durante o warm-start (`PhysicsWorld.cpp:969–979`).
   - Crucialmente, em `solvePositionConstraints` (`PhysicsWorld.cpp:1182–1186`), se o manifold atingiu seu limite de impulso (`total >= 0.999f * m.normalImpulseLimit`), **o solver NGS ignora completamente aquele manifold** e incrementa `m_lastStats.kinematicYields`. Isso permite que a plataforma cinemática atravesse (*yield*) o corpo dinâmico bloqueado, em vez de esmagá-lo para dentro do piso/parede estática!
   - **Resultado Medido:** Na prensa vertical (`testVerticalCrush`), a velocidade máxima caiu de $\sim 2.000\text{ m/s}$ para **$3{,}6\text{ m/s}$** e os substeps de CCD caíram de `16` para `1`.
3. **O Que Permanece Aberto no Código Atual (Achados P1-01 e P2-02 / Backlogs P11 e P12):**
   - **Bug Estrutural 1 — Ordem de Avaliação de `vRelN` / Restituição Durante o Warm-Start em Cadeias (`PhysicsWorld.cpp:940–1007`, Backlog P11):**
     - Examine o loop `for (ContactManifold& m : m_manifolds)` em `PhysicsWorld::preStepConstraints`:
       - Para o manifold `m[0]`, as linhas `963–966` lêem `a.linearVelocity` e `b.linearVelocity`, calculam `vRelN` e decidem se aplicam restituição (`if (vRelN < -m_config.restitutionVelocityThreshold) cp.velocityBias = -restitution * vRelN;`).
       - Logo abaixo, **dentro da mesma iteração do loop (`linhas 985–1006`)**, o código aplica o impulso de warm-start `warmImpulse` diretamente em `a.linearVelocity`, `a.angularVelocity`, `b.linearVelocity` e `b.angularVelocity`!
       - Quando o loop avança para o manifold `m[1]` (por exemplo, o contato `Caixa 1 <-> Caixa 2` em uma fila `Pusher Cinemático -> Caixa 1 -> Caixa 2 -> Caixa 3 -> Parede Estática`), a velocidade da `Caixa 1` **já foi alterada pelo warm-start do manifold `m[0]`** (`Pusher <-> Caixa 1`), mas a velocidade da `Caixa 2` ainda não recebeu o warm-start de `m[2]` (`Caixa 2 <-> Caixa 3`)!
       - Como consequência, o manifold `Caixa 1 <-> Caixa 2` enxerga uma velocidade relativa artificialmente alta (`vRelN < -1.0 m/s`) causada apenas pela aplicação assimétrica do warm-start, armando um **`cp.velocityBias` de restituição elástica espúria** em caixas que estavam apenas comprimidas em repouso! Além disso, como os contatos `Caixa 1 <-> Caixa 2` são `Dynamic-Dynamic`, `limitKinematicPush` retorna `kUnlimitedImpulse` para eles. Isso ejeta caixas da cadeia a até **$13{,}3\text{ m/s}$** ($5{,}3\times$ a velocidade do pusher de $2{,}5\text{ m/s}$).
     - **Solução Recomendada:** Separar `preStepConstraints` em **duas passadas independentes** sobre `m_manifolds`: a Passada 1 calcula `rA`, `rB`, massas efetivas, `vRelN`, `cp.velocityBias` e `limitKinematicPush` usando as velocidades reais pós-integração (antes de qualquer warm-start); a Passada 2 aplica os impulsos de warm-start em todos os corpos. Para cadeias multi-corpo comprimidas, propagar também um amortecimento/limite de choque quando um corpo dinâmico possui contatos opostos simultâneos ($\mathbf{n}_1 \cdot \mathbf{n}_2 < -0{,}5$).
   - **Bug Estrutural 2 — Prensa Cinemática Ultra-Lenta ($< 2\text{ cm/s}$, Backlog P12):**
     - Em `limitKinematicPush`, o termo `m_config.kinematicPushAcceleration * dt` com `250.0f` e `dt = 1/120 s` concede um orçamento mínimo de velocidade de **$2{,}083\text{ m/s}$ por substep** ($J_{\max} \ge m \cdot 2{,}083\text{ N}\cdot\text{s}$).
     - Quando uma plataforma cinemática avança muito devagar ($v_{\text{kin}} < 0{,}02\text{ m/s}$), o impulso normal necessário para vencer a reação no passo atual fica muito abaixo de $m \cdot 2{,}083\text{ N}\cdot\text{s}$. Assim, a condição `total >= 0.999f * m.normalImpulseLimit` em `solvePositionConstraints` (`PhysicsWorld.cpp:1185`) **nunca é satisfeita**, o contato cinemático **nunca cede (`yield`) no NGS**, e as 5 iterações de posição NGS empurram o corpo dinâmico lentamente para dentro do piso/parede estática!
     - **Solução Recomendada:** Detectar oposição geométrica direta no NGS (quando um corpo dinâmico possui contato simultâneo com um `Static` e um `Kinematic` com normais opostas $\mathbf{n}_{\text{kin}} \cdot \mathbf{n}_{\text{stat}} < -0{,}5$ e ambos em penetração além do `penetrationSlop`), fazendo o NGS do contato cinemático ceder independentemente de o impulso de velocidade ter saturado $25g \cdot \Delta t$.

#### Outros Três Problemas Importantes na Física Encontrados por Inspeção de Código

1. **Corpos Dinâmicos Adormecidos Sobre Geometria Estática Não São Ignorados na Detecção nem no Solver (Achado P0-01 / Backlog P1) [INSPEÇÃO DE CÓDIGO]:**
   - Em `PhysicsWorld::detectCollisions()` (`PhysicsWorld.cpp:784`):
     ```cpp
     if (a.isSleeping && b.isSleeping) {
         continue;
     }
     ```
   - Como corpos `BodyType::Static` **nunca** têm `isSleeping = true` (`updateSleeping` na linha `1245` faz `if (b.type != BodyType::Dynamic) { b.isSleeping = false; continue; }`), qualquer par entre um corpo `Dynamic` **adormecido** (`a.isSleeping == true`) e o chão/prédio `Static` (`b.isSleeping == false`) **não entra nesse `continue`!**
   - Pior: em `computeBroadphasePairs` (`PhysicsWorld.cpp:544`), `m_movableTree.queryPairs(m_staticTree, ...)` testa **todas** as folhas de `m_movableTree` (incluindo os dinâmicos adormecidos!) contra `m_staticTree`.
   - Em seguida, `Narrowphase::collide` roda SAT + clipping para cada caixa adormecida no chão, adiciona o manifold a `m_manifolds`, e `preStepConstraints`, `solveVelocityConstraints` (16 iterações!) e `solvePositionConstraints` (5 iterações!) processam todos esses manifolds (onde `a.invMass` do dinâmico adormecido **não é zerado**, então o solver aplica e resolve impulsos em corpos marcados como `isSleeping == true`, modificando suas velocidades durante o solver até que o próximo frame ou `updateSleeping` os mantenha dormindo!).
   - **Impacto Medido:** Em `agi_physics_demo` com 900 corpos após todos adormecerem, `stepFixed` continua gastando **$\sim 2{,}0\text{ ms}$ por passo** processando centenas de contatos `(Dynamic Sleeping, Static)` que não deveriam custar nada!
   - **Correção Direta:** Um corpo `Static` (ou `Kinematic` com velocidade linear e angular zero) é estacionário. Se todos os corpos `Dynamic` de um par estão `isSleeping == true` e o outro corpo do par é `Static` (ou `Kinematic` parado), o par deve ser ignorado na broadphase/narrowphase! (Melhor ainda: manter corpos dinâmicos adormecidos fora da consulta ativa contra `m_staticTree` ou filtrar `(!a.isResponsive() || a.isSleeping) && (!b.isResponsive() || b.isSleeping)` onde um `Kinematic` em movimento conta como ativo).
2. **Resistência ao Rolamento de Esferas Dependente do Número de Iterações do Solver (`PhysicsWorld.cpp:1101–1122`) [INSPEÇÃO DE CÓDIGO]:**
   - `applySphereRollingResistance(a, b, cp.normalImpulse, dt)` é chamada dentro do loop interno de pontos de contato em `solveVelocityConstraints()`, que executa `m_config.velocityIterations` (**16 vezes** por substep).
   - Em cada uma das 16 iterações, ela calcula `maxRollTorqueImp = rollCoeff * cp.normalImpulse` (usando o impulso normal **total acumulado** `cp.normalImpulse`, e não um acumulador limitado de impulso de rolamento!), subtraindo torque angular a cada iteração. Isso multiplica o coeficiente efetivo de resistência ao rolamento por até $16\times \text{pointCount}$.
3. **Eixo `+Y` Hardcoded na Guarda de Costura do Narrowphase e em `PhysicsWorld::isGrounded` [INSPEÇÃO DE CÓDIGO]:**
   - Enquanto `CharacterController` e `PhysicsConfig::gravity` suportam vetores de gravidade e `up` arbitrários (essencial para a magia de manipulação de gravidade de *The Northern Valley*), `Narrowphase.cpp:427` (`faceAxis(bestSlot).y < 0.95f`) e `PhysicsWorld::isGrounded` (`PhysicsWorld.cpp:1132`, `ny > minNormalY` lendo `m.normal.y`) assumem `+Y` fixo como cima.

#### Preparação da Física para *Arcana* (Telecinese, Gravidade, Antimagia e Gameplay Sistêmico)
- **O que já está pronto para prototipar *Arcana* hoje:**
  - `SpatialQuery` (`raycast`, `overlapSphere`, `overlapCapsule`, `overlapBox`, `sphereCast`, `capsuleCast`) com `CollisionFilter` por bits permite implementar imediatamente seleção de alvos de telecinese, feixes mágicos, ondas de choque radiais, zonas de gravidade e cúpulas de antimagia (*Veil*).
  - `RigidBody` já expõe `applyForce`, `applyForceAtPoint` (gera torque $\mathbf{r} \times \mathbf{F}$), `applyImpulse`, `applyImpulseAtPoint`, `linearVelocity`, `angularVelocity` e `PhysicsMaterial` por corpo.
  - `CharacterController` já possui `addImpulse`, `addForce`, `addVelocity`, `setGravityOverride`, `clearGravityOverride` e `setUpDirection` (validados em `CharacterControllerTests.cpp` e já demonstrados ao vivo em `PlaygroundApp` nas teclas `E`, `Q`, `G` e `R`!).
- **O que falta na física para o gameplay completo de *Arcana*:**
  - **Gravidade por corpo / por volume (`gravityScale` ou `customGravity` em `RigidBody`):** Hoje `PhysicsWorld::integrateForces` (`PhysicsWorld.cpp:873`) aplica `m_config.gravity` global a todos os corpos dinâmicos. Para criar um poço gravitacional local ou levitar apenas objetos dentro de uma esfera mantendo o resto do mundo em $-9{,}81\text{ m/s}^2$, `RigidBody` precisa de um `f32 gravityScale{1.0f}` ou de que a gravidade seja acumulada como força antes de `integrateForces`.
  - **Grafo de Contatos / Ilhas de Simulação (Wake-up Automático em Cascata):** Hoje não há grafo de ilhas. Se telecinese puxar a caixa da base de uma pilha adormecida (ou se uma zona de gravidade inverter a gravidade local), as caixas adormecidas que estavam apoiadas em cima dela **não acordam sozinhas** até que outro corpo ativo colida com elas!
  - **Callbacks / Eventos de Colisão e Volumes de Trigger (Sensores):** `PhysicsWorld` não emite eventos `onContactBegin/Persist/End` com magnitude de impulso normal (necessário para dano de impacto de objetos arremessados por telecinese e áudio físico) nem possui flag `isSensor / isTrigger` em `RigidBody` (volumes que detectam sobreposição na broadphase/narrowphase sem gerar resposta de impulso no solver).
  - **Colisores de Terreno (`Heightfield`) e Malha Estática (`TriangleMesh` / `ConvexHull`):** Todo o mundo atual precisa ser aproximado por caixas (`OBB`) e esferas.

---

### 7.5 Matemática e Precisão Numérica (Seção 9 do Escopo)

#### Convenções Matemáticas Implementadas (`engine/include/agi/math/`, `Transform.hpp`)
- **Sistema de Coordenadas:** Left-Handed (mão esquerda): `+X` direita, `+Y` cima, `+Z` frente (`Vec3::right/up/forward`).
- **Armazenamento de Matrizes e Convenção de Vetores:** `Mat3` (`36 B`) e `Mat4` (`64 B`) usam armazenamento **row-major** (`m[row][col]`), mas operam com **vetores-coluna à direita** ($\mathbf{v}' = \mathbf{M}\mathbf{v}$). A translação reside na **última coluna** (`m[0][3], m[1][3], m[2][3]`, `Mat4.hpp:76–83`).
- **Consistência C++ $\leftrightarrow$ HLSL:** Nos shaders (`LitForward.hlsl:3`, `ShadowDepth.hlsl:1`), as matrizes são declaradas `row_major float4x4` e multiplicadas com `mul(M, float4(pos, 1.0f))`. Como o layout na memória da CPU já é row-major com translação na última coluna, a cópia para `ObjectConstants` e `FrameConstants` **não requer transposição**, garantindo correspondência 1:1 sem bugs de convenção.
- **Projeção e Clip Space:** `Mat4::perspectiveFovLH` e `Mat4::orthographicLH` (`Mat4.hpp:133–170`) geram coordenadas NDC compatíveis com Direct3D ($x, y \in [-1, 1]$, $z \in [0, 1]$).
- **Composição TRS e Matriz Normal (`Transform::worldAndNormalMatrices`, ADR 0005 & 0006):**
  - Substituiu a sequência antiga de 3 multiplicações 4×4 + inversão geral por cofatores (`T * R * S` + `world.inverse().transposed()`) pela avaliação algébrica direta de $\mathbf{M} = \mathbf{T}\mathbf{R}\mathbf{S}$ e $\mathbf{N} = \mathbf{R}\cdot\text{diag}(s_x^{-1}, s_y^{-1}, s_z^{-1})$.
  - Em x64 (`AGI_TRANSFORM_SSE2`), reconstrói as três linhas $3 \times 3$ da rotação via `_mm_mul_ps`/`_mm_add_ps`/`_mm_sub_ps` seguindo **exatamente a mesma árvore de avaliação IEEE-754 do código escalar** (`/fp:precise`, sem FMA), produzindo saídas **bit-a-bit idênticas** às do caminho escalar e gravando diretamente nas linhas de destino (`_mm_storeu_ps(&world.m[row][0], ...)`).
  - Quando $|s_k| \le 10^{-8}$ (`kTransformScaleEpsilon`), a coluna correspondente da matriz normal é zerada sem produzir `NaN` ou `Inf`.
- **Quaternions e Rotações (`Quat.hpp`):**
  - Layout `{x, y, z, w}` (identidade `{0, 0, 0, 1}`).
  - `Quat::rotate(Vec3)` usa a fórmula vetorial rápida de Rodrigues $\mathbf{v} + 2w(\mathbf{u} \times \mathbf{v}) + 2(\mathbf{u} \times (\mathbf{u} \times \mathbf{v}))$ sem construir matriz.
  - `Quat::slerp` trata o hemisfério antipodal (`dot < 0` $\to$ inverte `b`) e faz fallback contínuo para `nlerp` quando `dot > 0.9995f`.
  - Integração angular na física (`PhysicsWorld.cpp:891`): atualiza $q_{t+\Delta t} = \text{normalize}\!\left(q_t + \frac{\Delta t}{2}(0, \boldsymbol{\omega}) \otimes q_t\right)$ a cada substep, impedindo deriva de norma.

#### Riscos Numéricos em Mundos Abertos Grandes e Sob `dt` Variável

1. **Perda de Precisão `float32` Longe da Origem (Jitter de Posição e Câmera a $> 4\text{ km}$) [EXTRAPOLAÇÃO ANALÍTICA]:**
   - Todas as posições em `Transform`, `RigidBody`, `Camera` e `CharacterController` usam `f32` (`Vec3`) em coordenadas absolutas de mundo.
   - Em IEEE-754 `binary32` (24 bits de mantissa):
     - A $1\text{ km}$ da origem ($1.000\text{ m}$): $1\text{ ULP} = 2^{-14}\text{ m} \approx \mathbf{0{,}061\text{ mm}}$.
     - A $8\text{ km}$ da origem ($8.192\text{ m}$): $1\text{ ULP} = 2^{-11}\text{ m} \approx \mathbf{0{,}488\text{ mm}}$ ($\sim 10\%$ do `penetrationSlop = 5 mm` da física e comparável à tolerância de sweep `1e-4f`!).
     - A $32\text{ km}$ da origem: $1\text{ ULP} \approx \mathbf{1{,}95\text{ mm}}$.
   - **Nota positiva no código atual:** `SpatialQuery::castCapsule` (`SpatialQuery.cpp:207–214`) já escala sua tolerância de convergência com a magnitude das coordenadas (`eps = max(1e-4f, 4e-7f * scale)`), e `DynamicAabbTree::rebuild` (`DynamicAabbTree.cpp:365`) calcula centróides como `0.5f * lo + 0.5f * hi` para não estourar `FLT_MAX`.
   - **Onde quebrará primeiro em mundo aberto:** Na multiplicação `world * viewProj` no Vertex Shader (`LitForward.hlsl:87–88`), onde a grande translação do objeto em `world` e a grande translação inversa da câmera em `view` se cancelam em `float32` (*catastrophic cancellation*), gerando tremor sub-pixel de vértices (*vertex jitter*). A solução padrão (sem custo de `f64` na GPU) é **Camera-Relative Rendering** (subtrair `camera.position()` de `transform.position` na CPU antes de gravar `world.m[0..2][3]` na `FrameUploadArena` e zerar a translação da matriz `view`).
2. **Falta de Interpolação Entre Ticks Fixos da Física e o Frame Rate de Renderização [INSPEÇÃO DE CÓDIGO]:**
   - O loop fixo da física roda a $120\text{ Hz}$ (`fixedDt = 1/120 s = 8,33 ms`), mas `syncToScene` copia apenas o estado final discreto `b.position` / `b.rotation`, e `PlaygroundApp` posiciona a câmera diretamente sobre `m_character->position()` sem interpolar entre a pose do tick anterior e a do tick atual pelo `alpha = m_accumulator / fixedDt`. Em monitores com taxas não divisoras exatas de 120 Hz (ex.: 144 Hz, 165 Hz ou quedas para 75–90 FPS), há micro-stuttering temporal de batimento (*beat aliasing*).

---

### 7.6 Concorrência e Paralelismo (Seção 10 do Escopo)

#### Modelo de Threading Atual
A AGI Engine em `v0.5.0` é **estritamente single-threaded na execução do frame** (**Thread Coordenadora Única**):
- `Window::pollEvents`, `InputMap::update`, `CharacterController::update`, `PhysicsWorld::stepFixed`, `PhysicsWorld::syncToScene`, `Renderer::renderScene` e `GraphicsDevice::beginFrame/endFrame` executam sequencialmente na thread principal.
- **Não existe Job System, Thread Pool, Task Graph ou geração paralela de Command Lists D3D12** no código atual.

#### Estado de Thread-Safety dos Subsistemas de Core

1. **`CpuProfiler` (`engine/src/core/Profiler.cpp`, ADR 0002) — Pronto para Multi-Threading:**
   - Reprojetado na `v0.2.2` com `kMaxProducers = 64` slots registrados sob mutex apenas no primeiro acesso de cada thread (`tlsSlot()`) e **`kBanksPerProducer = 3` bancos privados cache-aligned (`alignas(64)`)** por produtor.
   - Os workers escrevem em seu banco `BankState::Writing` sem nenhuma instrução atômica por escopo (`enterZone`/`exitZone` são puramente locais ao banco TLS, custando $\sim 47\text{ ns/escopo}$).
   - Ao final de um lote (`publishThread()` ou troca de época), o produtor publica o banco com `std::memory_order_release` (`BankState::Published`), e somente a thread coordenadora consome os bancos publicados em `collect()` (`endFrame()`) com `std::memory_order_acquire`, devolvendo-os a `BankState::Free`.
   - **Bug sutil identificado no `CpuProfiler` (Achado P2-01) [INSPEÇÃO DE CÓDIGO]:**
     - Em `Profiler.cpp:80`, `r.dropped` é um contador atômico **acumulado globalmente** desde o início do processo (só zerado por `CpuProfiler::resetHistory()`).
     - Em `Profiler.cpp:253–254`, `collect()` atribui a **todos** os frames da janela de histórico:
       ```cpp
       f.profile.droppedScopes = r.dropped.load(std::memory_order_relaxed);
       f.profile.complete = !f.pendingProducers && !f.profile.droppedScopes && !f.profile.expiredBatches;
       ```
     - Se **qualquer função instrumentada com `AGI_PROFILE_SCOPE`** for chamada durante `onInit()` (antes do primeiro `CpuProfiler::beginFrame()` do loop de `Application::run()`, quando `epoch == 0`), `enterZone` incrementa `r.dropped` (`Profiler.cpp:173`). Como `Application::run()` (`Application.cpp:69–76`) **não chama `CpuProfiler::resetHistory()` após `onInit()`**, `r.dropped` permanece $> 0$ para sempre, e **todos os frames de toda a execução da aplicação ficam permanentemente marcados com `complete = false` e `droppedScopes > 0`**! (Isso acontece hoje em `CubeSandboxApp::onInit()`, que chama `m_physics.syncToScene(m_scene)` — zona `PhysicsSync` — antes do loop de `Application::run()`!).
2. **`MemoryTracker` (`engine/src/core/MemoryStats.cpp`, `MemoryHooks.cpp`) — Thread-Safe, Porém com Contenção de Cache Line Sob Alta Concorrência:**
   - Todos os 20 overloads globais de `operator new`/`delete` atualizam uma única estrutura global `alignas(64) constinit AtomicMemoryCounters g_counters{}` via `fetch_add(relaxed)` e um loop CAS (`compare_exchange_weak`) em `peakLiveBytes` (`MemoryStats.cpp:15–22`).
   - Enquanto a engine tem apenas 1 thread coordenadora (e 0 alocações por frame em steady-state), o custo é zero. Quando um Job System multi-thread for introduzido, se qualquer job alocar no heap em paralelo, todas as threads disputarão a única cache line de `g_counters` (*MESI cache-line bouncing*). Além disso, `captureFrameSnapshot()` lê 5 atômicos separados sem lock (atomicidade por campo, não snapshot transacional).
3. **`Log` (`engine/src/core/Log.cpp`) — Thread-Safe:**
   - Protegido por `std::mutex g_logMutex` (`Log.cpp:12, 37`).

#### Onde o Paralelismo Trará Ganho Real vs. Complexidade Prematura
- **Onde paralelizar terá alto retorno (Futuro — `v0.9` / Pós-Vertical Slice ou quando $N_{\text{ativos}} > 1.000$):**
  1. **Narrowphase em Lote (`PhysicsWorld::detectCollisions`):** Uma vez que `computeBroadphasePairs` entrega `std::vector<BroadphasePair>` ordenado, cada chamada `Narrowphase::collide(a, b, manifold)` é **100% pura e livre de estado compartilhado** (apenas leitura de `RigidBody`). Dividir `m_broadphasePairs` em chunks de 64 pares entre workers e mesclar os manifolds na ordem do par preserva o determinismo bit-a-bit.
  2. **Solver por Ilhas Independentes (Island Decomposition + Graph Coloring):** Construir componentes conexos do grafo de contatos permite resolver ilhas disjuntas em threads separadas no Ryzen 7 5800X (8 núcleos físicos) sem corrida de dados sobre `linearVelocity`/`angularVelocity`.
  3. **Preparação de Culling, Animação Esquelética e Gravação de Command Lists por Pass (`ShadowPass` vs. `ForwardPass`):** Com 2 `ID3D12GraphicsCommandList` por frame slot, uma worker thread pode gravar o `ShadowPass` (ou cascata $k$) em paralelo com o `ForwardPass`.
- **Onde paralelizar agora seria erro prematuro:**
  - Com $< 300$ corpos ativos e $< 2.000$ entidades (o orçamento inteiro do `agi_playground` roda em $< 1\text{ ms}$ de CPU), introduzir um Job System antes de corrigir o custo de corpos adormecidos (**P0-01**), antes de ter frustum culling/instancing e antes de ter pipeline de assets atrasaria o Vertical Slice sem ganho perceptível.

---

### 7.7 Gameplay e Experiência do Jogador (Seção 11 do Escopo)

#### Análise das Implementações da `v0.5.0`

1. **`CharacterController` (`engine/include/agi/motion/CharacterController.hpp`, `engine/src/motion/CharacterController.cpp` — 1.492 linhas totais):**
   - **Geometria e Invariantes:** Cápsula vertical orientada por `m_up` (padrão `{0, 1, 0}`), raio `0.35 m`, altura em pé `1.80 m`, agachado `1.15 m`. Não usa *skin-width* inflado; em vez disso, o método `sweep()` (`CharacterController.cpp:414–485`) consulta `m_world.overlapAabb` na caixa varrida e chama `SpatialQuery::castCapsule` para cada candidato, filtrando contatos iniciais (`distance == 0`) cujo vetor de penetração aponte contra a direção do movimento (`dot(direction, pushOut) >= -1e-4f`). Para colisores convexos (caixas e esferas), essa condição direcional por corpo permite deslizar tangencialmente ao longo de uma parede já em contato ($t = 0$) sem travar na própria parede!
   - **Classificação de Superfície (`classifySurface`, linhas `487–533`):** Quando a calota inferior da cápsula toca uma quina ou borda de degrau, a normal do contato esférico aponta diagonalmente para cima, podendo parecer um piso caminhável falso. `classifySurface` lança dois raycasts curtos paralelos à direção da superfície; se a razão $|t_1 - t_0| / (2\delta)$ divergir de $\tan\theta$ ou se um raio perder a borda, classifica o impacto como quina/degrau (`walkable = false`, `flat = false`), impedindo que o personagem "escale" quinas pelo arredondamento da cápsula!
   - **Stepping (`tryStepUp`, linhas `638–693`) e Ground Snap (`snapToGround`, linhas `766–824`):** Sobe degraus até `maxStepHeight = 0.35 m` via sequência *up-sweep $\to$ forward-sweep $\to$ down-sweep*, validando que o patamar superior seja plano (`flat && walkable`), tenha profundidade mínima (`minStepDepth = 0.08 m`) e que o avanço horizontal supere o deslize normal. Ao descer rampas ou degraus, `snapToGround` mantém o personagem colado ao solo sem micro-saltos.
   - **Salto com Ápice Exato e Feel Responsivo (`updateAirVelocity`, linhas `974–1000`):** Integra o deslocamento vertical usando a velocidade no ponto médio do passo (`0.5f * (vBefore + vAfter)`), garantindo que $v_0 = \sqrt{2gh}$ alcance o ápice analítico exato (`jumpHeight = 1.25 m` em $120\text{ Hz}$ com erro $< 1\text{ mm}$), combinado com **Coyote Time** (`100 ms`), **Jump Buffer** (`120 ms`) e corte de salto variável (`jumpCutMultiplier = 0.5f`).
   - **Plataformas Móveis (`rideGround`, linhas `570–617`) e Empurrão de Dinâmicos (`pushDynamicBody`, linhas `619–636`):** Lê velocidade linear e angular da plataforma cinemática de suporte, transporta o personagem por `v * dt + rotate(arm, w * dt) - arm` via fórmula de Rodrigues, gira `groundTurnDelta` para a câmera acompanhar o carrossel e conserva o momento da plataforma ao saltar! Ao colidir com corpos dinâmicos, transfere impulso limitado por `maxPushForce` e `pushMassLimit`, aplica uma fração do peso do personagem sobre corpos abaixo dele e mantém 4 esferas cinemáticas de proxy recuadas em `kProxyInset = 0.04 m` para que corpos dinâmicos arremessados rebatam no jogador.
2. **`GamepadState` + `InputMap` (`GamepadXInput.cpp`, `InputMap.cpp`):**
   - `GamepadState::poll` carrega `xinput1_4.dll` / `xinput9_1_0.dll` / `xinput1_3.dll` dinamicamente via `LoadLibraryW`, normaliza sticks e gatilhos e aplica deadzone radial contínua nos sticks (`0.24` / `0.22`) e axial nos gatilhos (`0.12`).
   - `InputMap` unifica teclado, mouse e gamepad em ações discretas (com `isDown`, `wasPressed`, `wasReleased` e janela de buffer temporal `consumePress(action, windowSeconds)`) e eixos analógicos, limpando bordas e acumuladores automaticamente ao perder foco da janela.
3. **`CharacterCamera` (`CharacterCamera.cpp`):**
   - Suporta `FirstPerson` e `ThirdPerson` com transição exponencial suave (`1 - exp(-speed * dt)` para altura de olhos e blend de visão, independente de frame rate), âncora de ombro (`rightOffset = 0.42 m`, `distance = 3.8 m`), recuo instantâneo sem atravessar paredes via `PhysicsWorld::sphereCast` (`probeRadius = 0.22 m`, ignorando a categoria do personagem) e recuperação amortecida quando a obstrução desaparece.
4. **`agi_playground` (`PlaygroundApp.cpp`, `PlaygroundLevel.cpp`):**
   - Integra todos os componentes acima em um laboratório de movimento completo, auditável tanto visualmente quanto de forma determinística sem janela (`agi_playground_level_tests`).

#### O Que Já Permite Experimentar o "Feel" do Jogo vs. O Que Falta para o Core Loop
- **Já experimentável hoje:** Locomoção a pé (caminhada, corrida, agachamento), salto responsivo, travessia de obstáculos/escadas/rampas/plataformas, alternância 1ª/3ª pessoa com mouse ou controle XInput, e resposta do personagem a forças mágicas externas (vento, ondas de choque, inversão de gravidade).
- **O que falta para o Core Loop de Gameplay:**
  1. **Sistema de Interação / Foco no Mundo (`WorldInteraction`):** Raycast/cone a partir da câmera para destacar, segurar (telecinese/grab), inspecionar ou acionar objetos do mundo.
  2. **Combate Físico e Magia Ativa (*Arcana* & *Veil*):** Stamina, estados de ação (windup, active, recovery), hitboxes/hurtboxes por `capsuleCast`/`overlapCapsule`, arremesso telecinético de corpos dinâmicos com dano proporcional a $\frac{1}{2}mv^2$ ou impulso normal de contato, campos locais de gravidade e domo de antimagia (*Veil*).
  3. **Atores Não-Jogadores (NPCs) Controlados por `CharacterController`:** Instanciar múltiplos `CharacterController` (ou agentes simplificados) guiados por percepção e comportamento para validar combate e reação sistêmica.

#### Caminho Mais Curto para os 5 Protótipos de Gameplay Solicitados

| Protótipo | O Que Já Existe na `v0.5.0` | O Que Falta Construir (Caminho Mais Curto) | Esforço Estimado |
| :--- | :--- | :--- | :---: |
| **1. Telecinese** | `PhysicsWorld::raycast` / `sphereCast`, `RigidBody::applyForce/Impulse`, `CollisionFilter`, `CharacterCamera::forward()`. | Adicionar estado de *HeldBody* (mola amortecida PD `F = kp*(targetPos - bodyPos) - kd*bodyVel` + amortecimento angular, com limite de massa e quebra se obstruído, mais arremesso por `applyImpulse` ao soltar/disparar). | **Muito Baixo** (1–2 dias; prototipável direto sobre a API atual) |
| **2. Manipulação da Gravidade** | `PhysicsConfig::gravity`, `CharacterController::setGravityOverride` e `setUpDirection` (já funcionam no `PlaygroundApp` de forma global). | Adicionar `f32 gravityScale{1.0f}` e `Vec3 customGravityOffset` em `RigidBody` + estrutura `GravityVolume` (esfera/OBB testada por `overlapSphere`/`overlapBox` a cada tick que sobrescreve a gravidade dos corpos e do `CharacterController` dentro do volume). | **Baixo** (2–3 dias) |
| **3. Antimagia (*The Veil*)** | `SpatialQuery::overlapSphere`, `CharacterController::clearGravityOverride()`. | Definir objetos de efeito ativo (`ArcanaEffectVolume` / `TelekinesisHold` / `Projectile`) e um `VeilField` (esfera ao redor do conjurador ou projétil). A cada tick, o `VeilField` cancela/suprime todos os `ArcanaEffectVolume` que o intersectam, devolvendo imediatamente gravidade normal e derrubando objetos telecinéticos ao chão. | **Baixo** (2–3 dias após Telecinese e Gravidade) |
| **4. Combate Básico** | `CharacterController` (`addImpulse` para knockback), `SpatialQuery::capsuleCast` / `overlapSphere`, `InputMap` (buffer de ataque via `consumePress`). | Criar componente `HealthAndStamina` + máquina de estados de ataque melee/ranged (Light Attack, Heavy Attack, Dodge/Dash via `addVelocity`, Parry/Block) + detecção de impacto de armas via `capsuleCast` e dano por colisão física de objetos arremessados. | **Médio** (1 milestone focada) |
| **5. Interação com Objetos e NPCs** | `PhysicsWorld` + `CharacterController` (já suporta múltiplas instâncias no mesmo `PhysicsWorld`!). | Instanciar 3–5 dummy NPCs com `CharacterController` + FSM simples (patrulha, aproximação, ataque, stagger ao receber impulso ou impacto de caixa telecinética) + prompt de interação no HUD in-engine. | **Médio** (1 milestone focada) |

---

### 7.8 Escalabilidade para Mundo Aberto (Seção 12 do Escopo)

Avaliação da preparação da arquitetura atual (`v0.5.0`) frente aos requisitos de *The Northern Valley*:

| Requisito de Mundo Aberto | Estado Atual (`v0.5.0`) | Gargalo / Limite Arquitetural Atual | Preparação para Escalar |
| :--- | :--- | :--- | :--- |
| **Milhares de Entidades Renderizáveis** | Testado em benchmark até $2.000$ entidades (`render.submission_cpu_2000_entities` = $367\ \mu\text{s}$ CPU) e no `SlotMap` até $524.288$ entidades. | Sem **Frustum Culling** e sem **Instancing**, $10.000$ entidades geram $20.000$ draw calls (Shadow + Forward) e $\sim 3{,}7\text{ ms}$ só de gravação CPU na thread principal. | `SlotMap` está pronto; o renderer precisa de Frustum Culling (usando `DynamicAabbTree` ou grid SIMD) e Hardware Instancing. |
| **Milhares de Corpos Físicos** | Testado até $32.768$ corpos (`physics.broadphase_open_world_32768_v1` = $1{,}61\text{ ms}$). | **Achado P0-01 (Backlog P1):** Corpos dinâmicos adormecidos sobre o chão estático não são filtrados! Com $3.276$ dinâmicos acordados em $32.768$ corpos, o solver leva $20{,}8\text{ ms}$. | A `DynamicAabbTree` dupla já escala para dezenas de milhares de corpos estáticos; filtrar `(Dynamic Sleeping, Static)` destravará o solver para mundos grandes. |
| **Células / Particionamento Espacial e Streaming** | Testado em benchmark sintético (`broadphase_stream_cells_8192_v1`: 512 ops de proxy em $150{,}7\ \mu\text{s}$). | Não há conceito de `WorldCell` ou `Chunk` em `Scene`/`PhysicsWorld`, e o upload de `Mesh`/`Texture2D` chama `waitForGpuIdle()` síncrono! | A física (`DynamicAabbTree`) já suporta carga/descarga de células em $< 0{,}2\text{ ms}$, mas o renderer precisa de fila de upload assíncrona sem `waitForGpuIdle()`. |
| **Terreno, Vegetação e Clima** | **Ausente** (terreno atual são caixas OBB inclinadas em `PhysicsDemoApp`/`PlaygroundLevel`). | `RigidBody` não tem colisor `Heightfield`; `Renderer` não tem instancing para grama/árvores nem skybox/atmosfera. | Exige novo colisor `Heightfield` em `Narrowphase`/`SpatialQuery` e passe de terreno + instancing de folhagem no renderer. |
| **Simulação Fora da Tela (Off-Screen LOD)** | **Ausente.** | Tudo na `Scene` é renderizado e tudo no `PhysicsWorld` roda a $120\text{ Hz}$. | Exige separação entre dados de ator persistente (simulação lógica de baixa frequência) e presença física/visual instanciada apenas nas células ativas ao redor do jogador. |
| **Persistência (Save / Load)** | **Ausente.** | Não há serialização de `Scene`, `PhysicsWorld` ou handles (`Handle` muda ao recriar se a ordem variar). | A simplicidade POD de `Transform`, `RigidBody` e `SlotMap` facilita criar serialização binária determinística com IDs persistentes de entidade. |

---

### 7.9 Ferramentas e Produção de Conteúdo (Seção 13 do Escopo)

Atualmente, **todo o conteúdo da AGI Engine é construído em código C++ hardcoded** (`CubeSandboxApp.cpp`, `PhysicsDemoApp.cpp`, `PlaygroundLevel.cpp`).

- **O que existe hoje:**
  - Geradores procedurais de malhas (`Primitives::createCube`, `createSphere`, `createPlane`) e texturas (`Texture2D::createCheckerboard`, `createRGBA8`).
  - Exportador de screenshot BMP (`GraphicsDevice::saveBackbufferBMP`, `CubeSandboxApp::writeBmp24`) e modos de linha de comando headless (`--headless-steps`, `--smoke-frames`, `--screenshot`).
  - Overlay textual leve em janela popup Win32 (`DemoOverlay`).
  - Compilação em runtime de `.hlsl` com fallback para `BuiltinShaders.hpp` (permite editar `shaders/LitForward.hlsl` e reiniciar o executável sem recompilar o C++).
- **Lacunas Críticas para Produção de Conteúdo (O que é indispensável antes do Vertical Slice):**
  1. **Importador de Geometria e Texturas:** Não é possível construir um vilarejo nórdico orgânico apenas com cubos e esferas procedurais. A engine precisa de um formato binário próprio simples (`.agimesh`, `.agitex`) alimentado por um conversor offline (ou leitor enxuto de **glTF 2.0** + **DDS BC1–BC7**) sem inflar o runtime da engine.
  2. **Serialização de Cena / Nível (`.agilevel` / JSON ou binário):** `PlaygroundLevel.cpp` tem 404 linhas de chamadas C++ `addBox(...)`. Para iterar no mapa do Vertical Slice, é necessário carregar e salvar a lista de entidades/colisores/luzes de um arquivo de dados e permitir *hot-reload* com uma tecla (`F5`).
  3. **Renderização Nativa de Debug Draw (Linhas/Primitivas Wireframe) e HUD In-Engine no D3D12:** Substituir o truque de criar 9.000 `Entity` de cubos esticados por um PSO de linhas (`D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINELIST`) que consome vértices diretamente da `FrameUploadArena` em **1 único draw call**, e adicionar um passe simples de quads/fonte bitmap no D3D12 para que HUD, prompts de interação e telemetria funcionem em fullscreen e apareçam nos screenshots (`--screenshot`).

---

### 7.10 Testes, Qualidade, Governança e Proposta do *Performance Lab* (Seção 14 do Escopo)

#### Avaliação dos Testes e Quality Gates Existentes
A cobertura e o rigor dos testes das camadas `v0.1`–`v0.5` estão **muito acima da média da indústria de engines independentes**:
- **Oráculo Bit-Exato (`agi_golden_physics_tests`):** Garante que refatorações de containers (`SlotMap`), broadphase (`DynamicAabbTree`) e matemática (`Transform` SSE2) não alterem um único bit da simulação física (`0xe86d3f2c1b7f3304ULL`, etc.) nas 4 configurações (`Debug`, `Release`, `Profiling`, `Distribution`).
- **Oráculos de Referência Integrados:** `computeBroadphasePairsReference` e os testes de força bruta em `SpatialPhysicsTests.cpp` validam a árvore dinâmica contra o oráculo quadrático em 20.000 operações aleatórias e mundos em mutação.
- **Injeção de Falhas D3D12 (`agi_gpu_failure_tests`) e Validação GBV (`agi_gpu_validation_tests`):** Testam sistematicamente 12 pontos de falha da API D3D12, quarentena de teardown, destruição mid-frame e execução limpa sob Debug Layer + GPU-Based Validation.
- **Testes de Nível Jogável Headless (`agi_playground_level_tests`):** Executa o `CharacterController` real dentro da geometria real do `PlaygroundLevel` em CTest em menos de 1 segundo.

#### Gates Obrigatórios Pendentes e a Exceção Documentada da `v0.3.0`
1. **Exceção da `v0.3.0` (`docs/releases/v0.3.0_CLOSURE_REPORT.md`):**
   - A campanha de fechamento da `v0.3.0` (`benchmarks/baselines/v0.3.0-closure/`) executou **4 rodadas completas** por variante (248 processos, interrompida na 5ª rodada por instrução do usuário), ficando abaixo das 5 repetições exigidas pelos Quality Gates (compensada parcialmente pelas 7 rodadas da primeira execução em `superseded-0f20e6a/`).
   - Três regressões residuais em workloads pequenos (`scene.create_128_v1` $+9{,}7\%$, `physics.body_lookup_random_128_v1` $+8{,}9\%$, `physics.body_churn_512_v1` $+5{,}2\%$, da ordem de $+0{,}2\text{ a }+1{,}3\text{ ns/op}$) e uma anomalia de alinhamento de código no laço do harness em `scene.lookup_missing_131072_v1` ($+9{,}2\%$ em Release, ausente em Distribution) foram investigadas até o nível de disassembly e aceitas com exceção documentada.
2. **Fechamento Formal Pendente para `v0.4.0` e `v0.5.0`:**
   - Na `v0.4.0`, a campanha de benchmark rodou apenas para `--filter physics.` em `Release` (5 rodadas com controle A/A), sem matriz completa de fechamento (`Debug`/`Release`/`Profiling`/`Distribution` + ASan) registrada em `docs/releases/v0.4.0_CLOSURE_REPORT.md` e com regressão aberta de $+3{,}6\%$ a $+31\%$ em `physics.body_churn_*` (**Backlog P9**).
   - Na `v0.5.0`, os testes funcionais e de regressão (`agi_kinematic_contact_tests`, `agi_character_tests`, `agi_input_camera_tests`, `agi_playground_level_tests`) foram adicionados e passam, mas não há baseline de benchmark `v0.5.0` nem relatório `v0.5.0_CLOSURE_REPORT.md`.

#### Proposta de Governança: *Performance Lab* em 3 Níveis (`Quick`, `Validation`, `Release`)

Um problema concreto identificado na evolução `v0.2.2` $\to$ `v0.4.0` é a tensão entre o rigor estatístico de `docs/QUALITY_GATES.md` (que exige 5+ processos independentes $\times$ múltiplos perfis $\times$ protocolos de cauda de 1.000 amostras = **250+ processos e $> 45$ minutos de campanha**) e a diretriz de `AGENTS.md` (*"Benchmarks rápidos durante o trabalho; uma comparação consolidada com controle A/A no fechamento. Sem campanhas massivas por alteração"*). Além disso, adicionar 56 sub-workloads de `storage` na `v0.3` e 25 de `physics` na `v0.4` tornou uma única execução completa de `agi_benchmarks` sem filtro pesada ($\sim 91$ workloads, incluindo escalas de $524.288$ elementos).

Recomendamos formalizar o **Performance Lab** em três níveis explícitos no próprio CLI do `agi_benchmarks` (`--tier quick|validation|release`):

| Nível (*Tier*) | Quando Executar | Escopo de Workloads & Config | Protocolo Estatístico | Tempo Alvo | Critério de Aprovação / Bloqueio |
| :--- | :--- | :--- | :--- | :---: | :--- |
| **Tier 1: `Quick`<br>(Desenvolvimento Diário)** | Durante a implementação de uma feature ou otimização local (antes do commit na branch). | `Release` apenas; `--filter <subsistema>` (ou preset `--tier quick` com 12 workloads sentinela representativos em escala média $N \in \{1024, 8192\}$, excluindo $N = 131072$ e $524288$). | **1 processo** (ou 2 com A/B rápido), warmup e samples padrão. | **$< 15\text{ s}$** | Verificação de sanidade: zero alocações inesperadas (`avgHeapAllocs == 0` nos hot paths), `status == "ok"` e detecção imediata de regressões grosseiras ($> 15\%$). |
| **Tier 2: `Validation`<br>(Fechamento de Milestone Normal)** | Ao concluir uma milestone funcional (ex.: `v0.5`, `v0.6`) antes ou logo após integrar na `main`. | `Release` (e `Profiling` se zonas internas mudaram); suíte padrão (ou subsistemas afetados + sentinelas de frame completo `physics.world_*` e `render.*`). | **3 rodadas intercaladas** (`before`, `after`, `control` A/A) em ordem contrabalanceada ($3 \times 3 = 9$ processos). | **$\sim 2\text{ a }4\text{ min}$** | Nenhuma regressão de mediana $> 5\%$ simultaneamente acima de `before` **e** acima do ruído do `control` A/A (`MEDIAN>CONTROL` + `SEPARATED`). Qualquer regressão real mas aceita por tradeoff funcional entra no `PERFORMANCE_BACKLOG.md`. |
| **Tier 3: `Release`<br>(Fechamento de Versão Maior / Arquitetural)** | Apenas em marcos de fundação/arquitetura ou fechamento oficial de release (ex.: `v0.3`, `v0.6 Vertical Slice`, `v1.0`). | `Release`, `Profiling` e `Distribution` + validação D3D12 GBV + ASan + suíte completa incluindo escalas L3+ ($131072$, $524288$) e protocolos de cauda (`--samples 1000`). | **5 rodadas completas** contrabalanceadas com controle negativo A/A, verificação de `observabilityChecksum`, zero drops de GPU timestamps e hashes SHA-256. | **$\sim 25\text{ a }40\text{ min}$** | Critérios integrais de `docs/QUALITY_GATES.md` (mediana $\le 5\%$, P95/P99 por processo $\le 10\%$ contra `before` e `control`, 15/15 testes CTest aprovados sem skips). |

---

## 8. Estado da Performance (Seção 6 do Escopo)

### 8.1 Caminhos Críticos Atuais de CPU e GPU

1. **`PhysicsWorld::stepFixed` (CPU — Caminho Crítico #1 em Cenas Dinâmicas):**
   - Decomposto pelas zonas `PhysicsBroadphase`, `PhysicsNarrowphase` e `PhysicsSolver`.
   - Em mundo aberto com $8.192$ corpos ($10\%$ dinâmicos = $819$ corpos dinâmicos sem sleeping, `v0.4.0` Profiling):
     - `PhysicsBroadphase`: **$0{,}79\text{ ms}$** ($17\%$) — atualização de proxies móveis + `queryPairs` nas duas `DynamicAabbTree`.
     - `PhysicsNarrowphase`: **$0{,}71\text{ ms}$** ($16\%$) — SAT 15 eixos + clipping Sutherland-Hodgman em pilha.
     - `PhysicsSolver`: **$2{,}87\text{ ms}$** ($63\%$) — `preStepConstraints` (warm-start binary search) + 16 iterações de velocidade + 5 iterações de posição NGS.
   - **Gargalo dominante atual:** O **Solver Sequential Impulse + NGS** ($63\%$ do tempo de física) e o fato de que, mesmo com `enableSleeping = true`, corpos dinâmicos adormecidos sobre corpos estáticos continuam passando por narrowphase e solver (**Achado P0-01**).
2. **`Renderer::renderScene` (CPU — Caminho Crítico #2 em Submissão Gráfica):**
   - Para $2.000$ entidades com sombras ativas ($4.000$ draw calls totais: $2.000$ no `ShadowPass` + $2.000$ no `ForwardPass`), o tempo total de gravação na CPU (`render.submission_cpu_2000_entities`) caiu de **$834\ \mu\text{s}$** (`v0.2.2`) para **$367\ \mu\text{s}$** (`v0.3.0-closure`, ganho de **$2{,}27\times$**), equivalente a **$183\text{ ns}$ por entidade** (ou **$91{,}8\text{ ns}$ por draw call D3D12**).
   - Nesse caminho, o gargalo residual não é mais a matemática de `Transform` ($2.000 \times 12\text{ ns} \approx 24\ \mu\text{s}$, apenas $6{,}5\%$ da submissão!), mas as **4.000 chamadas à API do driver D3D12** (`SetGraphicsRootConstantBufferView` + `DrawIndexedInstanced` em loop serial sem culling e sem instancing).
3. **Execução GPU (`ShadowPass` + `ForwardPass` na Radeon RX 7700 XT):**
   - Em $1280 \times 720$ offscreen com $1.500$ entidades ($3.000$ draws, $103.680$ triângulos submetidos), o tempo total de GPU (`render.offscreen_frame_1500_entities`) é de apenas **$352\ \mu\text{s}$** ($0{,}35\text{ ms}$: `ShadowPass` $\approx 156\ \mu\text{s}$ em $2048^2$ + `ForwardPass` $\approx 196\ \mu\text{s}$), enquanto a CPU gasta $\sim 359\ \mu\text{s}$. Ou seja, na resolução e complexidade de shader atuais, **a RX 7700 XT está amplamente subutilizada ($\sim 4\%$ do orçamento de $8{,}33\text{ ms}$ de 120 FPS)** e limitada pela submissão serial de pequenos draws por entidade.

### 8.2 Tabela Consolidada da Evolução Histórica de Performance (`v0.2.0` → `v0.4.0`)

Todos os valores abaixo são **[MEDIÇÃO DIRETA]** extraídos dos arquivos `summary.csv` / `comparison.csv` / `reference.csv` auditados no hardware de referência (**AMD Ryzen 7 5800X + Radeon RX 7700 XT, Windows 11, MSVC 19.44, `/O2 /Ob2`, Seed `0xA61E0200`**, mediana das medianas em microssegundos $\mu\text{s}$, exceto quando indicado):

| Workload | Config | Elementos / Unidades | Baseline Inicial (`v0.2.2` / Ref) | `v0.3.0-closure` (`9277781`) | `v0.4.0` (`d61094c`) | Ganho / Delta Consolidado | Limitações e Notas de Comparabilidade |
| :--- | :---: | :---: | ---: | ---: | ---: | :---: | :--- |
| `profiler.scopes_1k_1w_on_v1` vs `off` | Release | $1.000$ escopos (1T) | $47{,}6\ \mu\text{s}$ (off: $0{,}5\ \mu\text{s}$) | $48{,}8\ \mu\text{s}$ | — | **$\sim 47\text{ ns/escopo}$** (`0` em Dist) | Substituiu profiler com lock global da `v0.2.0`/`v0.2.1`. |
| `profiler.scopes_1k_8w_on_v1` vs `off` | Release | $8.000$ escopos (8T) | $57{,}6\ \mu\text{s}$ (off: $0{,}7\ \mu\text{s}$) | $60{,}1\ \mu\text{s}$ | — | **$\sim 57\text{ ns/escopo}$** em 8 threads | Mede latência de lote em 8 workers simultâneos sem contenção. |
| `math.transform_world_and_normal_1k_v2` | Release | $1.000$ `Transform` (2 chamadas) | $82{,}9\ \mu\text{s}$ | $13{,}85\ \mu\text{s}$ | — | **$5{,}99\times$ mais rápido** ($-83{,}3\%$) | Composição TRS direta em SSE2 vs. $3\times$ `Mat4` mul + `inverse()`. |
| `math.transform_world_and_normal_combined_1k_v1` | Release | $1.000$ `Transform` (1 chamada) | $82{,}9\ \mu\text{s}$ (eq. v0.2.2) | $12{,}05\ \mu\text{s}$ | — | **$6{,}88\times$ mais rápido** ($12\text{ ns/TRS}$) | Caminho real usado pelo `Renderer` (1 normalização de `Quat`). |
| `scene.find_entity_by_id_2048` | Release | $2.048$ buscas aleatórias | $528{,}05\ \mu\text{s}$ ($O(N^2)$) | $2{,}30\ \mu\text{s}$ ($O(N)$) | — | **$229{,}6\times$ mais rápido** ($1{,}12\text{ ns/lookup}$) | `SlotMap` geracional $O(1)$ vs. varredura linear `v0.2.2`. |
| `scene.lookup_random_131072_v1` | Release | $4.096$ buscas em $131.072$ ($20\text{ MiB}$) | $227.326\ \mu\text{s}$ ($0{,}23\text{ s}$) | $19{,}25\ \mu\text{s}$ | — | **$11.809\times$ mais rápido** ($4{,}7\text{ ns/lookup}$) | Working set excede L2 ($512\text{ KiB}$) e reside no L3 ($32\text{ MiB}$). |
| `scene.lookup_random_524288_v1` | Release | $4.096$ buscas em $524.288$ ($82\text{ MiB}$) | Inviável ($\sim 1\text{ s}$) | $79{,}45\ \mu\text{s}$ | — | **$19{,}4\text{ ns/lookup}$ (DRAM)** | Working set excede os $32\text{ MiB}$ de L3 do Ryzen 7 5800X. |
| `scene.physics_sync_1024_dirty000_v1` | Release | $1.024$ corpos ($0\%$ movidos) | $278{,}35\ \mu\text{s}$ | $0{,}40\ \mu\text{s}$ | — | **$695{,}9\times$ mais rápido** | `m_dirtyPoseIndices` vazia: retorno imediato. |
| `scene.physics_sync_8192_dirty001_v1` | Release | $8.192$ corpos ($1\%$ movidos = 82) | $19.457\ \mu\text{s}$ ($19{,}5\text{ ms}$) | $2{,}80\ \mu\text{s}$ | — | **$6.949\times$ mais rápido** | Caso típico de mundo aberto (poucos corpos ativos por célula). |
| `scene.physics_sync_8192_dirty100_v1` | Release | $8.192$ corpos ($100\%$ movidos) | $19.459\ \mu\text{s}$ | $46{,}98\ \mu\text{s}$ | — | **$414{,}2\times$ mais rápido** | Mesmo com 100% sujos, lookup $O(1)$ elimina o custo $O(N^2)$. |
| `render.submission_cpu_256_entities` | Release | $256$ ents ($512$ draws) | $122{,}9\ \mu\text{s}$ | $47{,}60\ \mu\text{s}$ | — | **$2{,}58\times$ mais rápido** ($-61{,}3\%$) | TRS direto p/ upload arena + reuso de CBV + state filtering + `ownerGeneration`. |
| `render.submission_cpu_2000_entities` | Release | $2.000$ ents ($4.000$ draws) | $834{,}2\ \mu\text{s}$ | $367{,}25\ \mu\text{s}$ | — | **$2{,}27\times$ mais rápido** ($-56{,}0\%$) | `uploadAllocations` caiu de $4.001$ para $2.001$; `geometryBinds` de $4.000$ para $1.602$. |
| `render.offscreen_frame_1500_entities` | Release | $1.500$ ents ($3.000$ draws, 720p) | CPU $788\ \mu\text{s}$ / GPU $358\ \mu\text{s}$ | CPU $358{,}9\ \mu\text{s}$ / GPU $352{,}4\ \mu\text{s}$ | — | **CPU $2{,}20\times$ mais rápido** | GPU inalterada (mesmos shaders e geometria submetida). |
| `physics.broadphase_128` | Release | $128$ corpos ($8.128$ pares testados) | $8{,}10\ \mu\text{s}$ (`v0.3`) | $8{,}10\ \mu\text{s}$ | $8{,}20\ \mu\text{s}$ | **$1{,}00\times$ (neutro)** | `BroadphaseMode::Auto` usa o laço quadrático SSE2 para $N < 256$. |
| `physics.broadphase_1024` | Release | $1.024$ corpos (cubo denso) | $375{,}5\ \mu\text{s}$ (`v0.3`) | $375{,}5\ \mu\text{s}$ | $149{,}3\ \mu\text{s}$ | **$2{,}51\times$ mais rápido** | Duas `DynamicAabbTree` + `queryPairs`. |
| `physics.broadphase_open_world_2048_v1` | Release | $2.048$ corpos (10% dinâmicos) | $1.493\ \mu\text{s}$ (Ref $O(N^2)$) | — | $70{,}9\ \mu\text{s}$ | **$21{,}1\times$ mais rápido** | Layout de mundo aberto com células de 32 m e vilas. |
| `physics.broadphase_open_world_8192_v1` | Release | $8.192$ corpos (10% dinâmicos) | $23.350\ \mu\text{s}$ (Ref $O(N^2)$) | — | $358{,}8\ \mu\text{s}$ | **$65{,}1\times$ mais rápido** | Atualização incremental de proxies + `queryPairs`. |
| `physics.broadphase_open_world_32768_v1` | Release | $32.768$ corpos (10% dinâmicos) | $370.252\ \mu\text{s}$ (Ref $O(N^2)$) | — | $1.606\ \mu\text{s}$ | **$230{,}5\times$ mais rápido** | Reduz $370\text{ ms}$ para $1{,}6\text{ ms}$ em $32.768$ corpos. |
| `physics.world_open_world_8192_v1` | Release | $8.192$ corpos (passo completo) | $24.919\ \mu\text{s}$ (`BruteForce`) | — | $4.557\ \mu\text{s}$ | **$5{,}47\times$ mais rápido** | Com `enableSleeping = false` (819 dinâmicos ativos no solver). |
| `physics.world_open_world_32768_v1` | Release | $32.768$ corpos (passo completo) | $1.129.195\ \mu\text{s}$ (`BruteForce`) | — | $37.664\ \mu\text{s}$ | **$29{,}98\times$ mais rápido** | Com `enableSleeping = false` ($3.276$ dinâmicos ativos no solver). |
| `physics.query_raycast_8192_x1000_v1` | Release | $1.000$ raios de $100\text{ m}$ em $8.192$ corpos | $255.445\ \mu\text{s}$ (Ref linear) | — | $1.014\ \mu\text{s}$ | **$251{,}9\times$ mais rápido** ($\sim 1{,}0\ \mu\text{s/raio}$) | Descida slab-raycast nas duas `DynamicAabbTree` com poda por `closest.distance`. |
| `physics.query_capsule_cast_8192_x1000_v1` | Release | $1.000$ sweeps de cápsula ($10\text{ m}$) | — | — | $1.405\ \mu\text{s}$ | **$\sim 1{,}4\ \mu\text{s/sweep}$** | Base do `CharacterController` (`v0.5`). |

*(Nota sobre `v0.2.0`/`v0.2.1`: Conforme documentado na Auditoria de 2026-11-27, as baselines `v0.2.0` e `v0.2.1` continham 4 defeitos metodológicos no harness — dead-code elimination parcial em `math.*`, `CpuProfiler` dentro do intervalo cronometrado, ausência de `prepareFn` e leitura apenas do último sample GPU. Por isso, `v0.2.2` é a primeira baseline metodologicamente limpa para comparação direta).*

### 8.3 Classificação Estrita dos Gargalos e Oportunidades

1. **Gargalos Comprovados por Benchmark [MEDIÇÃO DIRETA]:**
   - **Custo do Solver/Narrowphase em Mundo Grande com Muitos Dinâmicos (`physics.world_open_world_32768_v1` = $37{,}7\text{ ms}$):** Quando milhares de corpos dinâmicos estão acordados simultaneamente, `PhysicsSolver` ($20{,}8\text{ ms}$) e `PhysicsNarrowphase` ($5{,}5\text{ ms}$) dominam o passo.
   - **Regressão de Churn de Corpos na `v0.4` (`physics.body_churn_32768_v1` $+31\%$ na mediana, Backlog P9):** Causada pelo registro e enfileiramento de proxy por slot (`m_bodyProxies`, `m_proxyQueue`) durante remoção/criação em massa mesmo quando as árvores ainda não foram construídas.
   - **Busca de Entidade por Nome (`scene.find_entity_by_name_512` = $666\ \mu\text{s}$ para 512 buscas):** Varredura linear $O(N)$ com `std::string::operator==` sobre stride de $144\text{ B}$.
2. **Gargalos Identificados por Inspeção de Código [INSPEÇÃO DE CÓDIGO]:**
   - **Corpos Dinâmicos Adormecidos Colidindo com Corpos Estáticos (Achado P0-01 / Backlog P1):** `if (a.isSleeping && b.isSleeping)` falha em pular pares `(Dynamic Sleeping, Static)` porque `Static.isSleeping == false`, custando $\sim 2{,}0\text{ ms/step}$ em cenas já estabilizadas.
   - **Ausência de Frustum Culling e Instancing em `Renderer::renderScene`:** Submete $100\%$ das entidades no Shadow Pass e no Forward Pass (`2N` draw calls).
   - **Stall Síncrono de GPU (`waitForGpuIdle()`) em Todo Upload de `Mesh` e `Texture2D` (`D3D12Internal.hpp:812`).**
3. **Hipóteses de Otimização [HIPÓTESE TÉCNICA]:**
   - **Esfriamento de Cache L2/L3 entre Broadphase em Árvore e Narrowphase/Solver (`v0.4`):** Em `physics.world_open_world_8192_v1`, a narrowphase ($0{,}71\text{ ms}$) e o solver ($2{,}87\text{ ms}$) no modo `DynamicTree` rodaram mais devagar do que no modo `BruteForce` ($0{,}41\text{ ms}$ e $1{,}42\text{ ms}$). A hipótese é que o laço quadrático `BruteForce` varre sequencialmente `m_bodies.dense()`, deixando os $8.192$ `RigidBody` ($2\text{ MiB}$) quentes no L3 antes da narrowphase, enquanto a `DynamicAabbTree` toca apenas os nós de $48\text{ B}$ e faz a narrowphase acessar `m_bodies` em ordem esparsa de folha. Requer medição de L2/L3 misses no AMD uProf.
4. **Problemas Futuros de Escalabilidade [EXTRAPOLAÇÃO ANALÍTICA]:**
   - **Limite Fixo de 256 SRVs (`kMaxSrvDescriptors = 256`):** Impedirá carregar mais de $\sim 250$ texturas no mundo.
   - **Contenção Atômica em `MemoryTracker` (`g_counters`):** Tornar-se-á gargalo de coerência de cache assim que worker threads alocarem memória em paralelo.
   - **Precisão `float32` Absoluta no Vertex Shader:** Causará jitter visual quando o mapa ultrapassar $4\text{ a }8\text{ km}$ da origem sem Camera-Relative Rendering.

---

## 9. Matriz de Capacidades Implementadas

### 9.1 Capacidades da Engine e dos 21 Subsistemas da Visão (`v0.5.0`)

| # | Subsistema (Visão `AGI_Master_Roadmap.html` & Arquitetura) | Status no Código C++ (`v0.5.0`) | Maturidade Real | O Que Está Implementado no Repositório |
| :---: | :--- | :---: | :---: | :--- |
| 01 | **Core Runtime, Memory & Profiler** | **Implementado** | **Alta (85%)** | `SlotMap` geracional 64-bit, `MemoryTracker` (20 hooks globais), `CpuProfiler` multi-thread por época, `Clock`, `Log`, `Application`. Falta Job System e arenas de frame para subsistemas de gameplay. |
| 02 | **Math & Transform Library** | **Implementado** | **Alta (90%)** | `Vec2/3/4`, `Quat` (`slerp`/`nlerp`), `Mat3`, `Mat4` (row-major, LH, `[0,1]` depth), `Transform::worldAndNormalMatrices` em SSE2 direto para WC memory. Falta Reversed-Z e câmera relativa. |
| 03 | **Platform Win32 & Input Action Layer** | **Implementado** | **Alta (85%)** | `WindowWin32` (Unicode, Raw Input mouse, captura de cursor, DPI-aware básico), `InputSystem`, `GamepadState` (XInput dinâmico + deadzones), `InputMap` (ações, eixos, buffer `consumePress`). |
| 04 | **Scene & Entity Storage** | **Parcial** | **Média (45%)** | `Scene` com `SlotMap<Entity>`, 1 `Camera`, 1 `DirectionalLight`, 1 `PointLight`, `EnvironmentSettings`. Sem hierarquia pai-filho, sem múltiplas luzes, sem culling/spatial index na cena, sem ECS/componentes de gameplay. |
| 05 | **DirectX 12 Backend (`GraphicsDevice`)** | **Implementado** | **Alta (80%)** | Device FL 11_0 + WARP12, swap chain flip-model + tearing + offscreen, 2 frames in flight, `FrameUploadArena` multi-página, deleção diferida por fence, `ownerGeneration`, fail-closed, quarentena, fault injection, GPU timestamps. Falta upload assíncrono, subalocação de buffers e SRV heap grande. |
| 06 | **Forward Renderer & Shaders** | **Parcial** | **Baixa-Média (30%)** | 2 passes (`ShadowDepth` $2048^2$ fixo na origem + `LitForward` Blinn-Phong + PCF 3×3 + fog linear + ACES). Sem culling, sorting, instancing, PBR, normal map, CSM, skybox, HDR RT, post-FX ou debug lines nativas. |
| 07 | **Physics Engine & Spatial Queries** | **Implementado** | **Média-Alta (75%)** | `PhysicsWorld` 120 Hz, `Sphere` e `Box` (OBB), `DynamicAabbTree` dupla + SAH rebuild + SSE2, SAT 15 eixos + clipping sem heap, SI 16× + NGS 5× + warm-start, `limitKinematicPush`, CCD discreto, `raycast`, `overlap*`, `sphereCast`, `capsuleCast`. Falta corrigir sleeping vs. static (P0-01), P11/P12, ilhas, triggers, callbacks e `Heightfield`/`TriangleMesh`. |
| 08 | **Character Motion & Camera (`v0.5`)** | **Implementado** | **Alta (85%)** | `CharacterController` (sweep-and-slide, surface classification, stairs, slopes, snap, salto exato, coyote/buffer, moving platforms, dynamic push, 4 proxies, forces/gravity/up override) + `CharacterCamera` (1P/3P, boom `sphereCast`). |
| 09 | **World Streaming & Spatial Partitioning** | **Ausente** | **0%** | Apenas benchmark sintético de proxy churn na `DynamicAabbTree`. Nenhum sistema de células, chunks ou carregamento assíncrono. |
| 10 | **Terrain, Foliage & Natural Biomes** | **Ausente** | **0%** | Nenhuma malha/colisor de heightfield, splatting de terreno ou instancing de vegetação. |
| 11 | **Atmosphere, Dynamic Weather & Seasons** | **Ausente** | **0%** | Apenas cor constante de clear/fog e ambient hemisférico estático em `EnvironmentSettings`. |
| 12 | **Skeletal Animation & Procedural Locomotion** | **Ausente** | **0%** | Personagem no `agi_playground` é uma pilha visual de 3 malhas rígidas (2 esferas + 1 cubo escalado). |
| 13 | **Combat System (Melee, Ranged, Stamina, Hitboxes)** | **Ausente** | **0%** | Não implementado em C++. |
| 14 | **Systemic Magic (*Arcana*, Telekinesis, Gravity)** | **Protótipo Inicial** | **10%** | API de forças/gravidade no `CharacterController` e poderes de teste no `PlaygroundApp` (`E` pulso radial, `Q` vento, `G` ciclo de gravidade). Sem sistema formal de magias, telecinese de segurar/arremessar ou interações elementais. |
| 15 | **Antimagic (*The Veil*)** | **Ausente** | **0%** | Apenas especificação no GDD e demo 2D JS no HTML. |
| 16 | **Autonomous NPCs, AI (HTN/GOAP/Utility) & Navigation** | **Ausente** | **0%** | Sem NavMesh, pathfinding A*, percepção ou árvore/planejador de comportamento em C++. |
| 17 | **Economy, Trade, Caravans & Social Simulation** | **Ausente** | **0%** | Apenas simulação conceitual em JavaScript dentro de `AGI_Master_Roadmap.html`. |
| 18 | **Reputation, Identity, Rumors & Narrative Consequences** | **Ausente** | **0%** | Não implementado em C++. |
| 19 | **Audio Engine & Physical Acoustics** | **Ausente** | **0%** | Nenhum backend de áudio (XAudio2/WASAPI) no projeto. |
| 20 | **In-Engine UI / HUD & Localization** | **Parcial (Win32 Popup)** | **5%** | Apenas `DemoOverlay` (janela popup Win32 `STATIC` fora do D3D12). Sem UI renderizada no backbuffer. |
| 21 | **Asset Pipeline, Serialization, Save/Load & Editor Tools** | **Ausente** | **0%** | Sem importador de modelos/texturas, sem formato de nível em disco e sem sistema de Save/Load. |

---

## 10. Pontos Fortes da Arquitetura Atual

As seguintes decisões arquiteturais do código atual são excelentes e **devem ser preservadas e protegidas** durante a evolução para o Vertical Slice:

1. **Zero Dependências Opacas e Compilação Autocontida (< 15 segundos do zero):**
   - O projeto compila inteiramente com MSVC + Windows SDK sem gerenciadores de pacotes frágeis, headers inchados ou conflitos de ABI. Qualquer engenheiro clona o repositório e compila as 4 configurações (`Debug`, `Release`, `Profiling`, `Distribution`) imediatamente.
2. **`SlotMap<T, Tag>` Geracional com Paridade Ímpar/Par e Aposentadoria Sem Wrap (`ADR 0003`):**
   - Resolve simultaneamente localidade de cache (iteração linear sobre `m_dense`), busca $O(1)$ ($\sim 1{,}1\text{ ns}$), remoção $O(1)$ e detecção determinística de handles obsoletos ou forjados com apenas $12\text{ B}$ de metadados por elemento. Deve continuar sendo o bloco construtivo padrão para novos subsistemas (luzes, materiais, volumes de *Arcana*, NPCs, sons).
3. **Máquina de Estados Direct3D 12 Fail-Closed com Geração Monotônica (`ownerGeneration`) e Quarentena Terminal (`GPU_LIFETIME.md`):**
   - O tratamento de erros de GPU em `GraphicsDevice` e `D3D12Internal.hpp` é exemplar: nenhuma falha de `HRESULT` é ignorada, recursos destruídos mid-frame aguardam o fence exato do frame aberto (`kPendingOpenFrameFence`), wrappers antigos são rejeitados em $O(1)$ por `ownerGeneration`, e falhas de fence no teardown colocam `Impl` em quarentena controlada em vez de causar *use-after-free* no driver de vídeo.
4. **Arquitetura da Broadphase `DynamicAabbTree` Dupla + `BroadphaseMode::Auto` + Oráculo Quadrático Preservado (`ADR 0007`):**
   - Manter `computeBroadphasePairsReference` no código de produção permitiu provar equivalência bit-a-bit da árvore dinâmica com a implementação anterior, mantendo os golden hashes da `v0.2.2` intactos enquanto entregou aceleração de $231\times$ em mundo aberto e $252\times$ em raycasts.
5. **Narrowphase Livre de Alocações de Heap (`ClipPolygon` com Limite Provado de 19 Vértices):**
   - Toda a geração de contatos OBB-OBB (SAT 15 eixos + recorte Sutherland-Hodgman + redução a 4 pontos) opera 100% na pilha com zero chamadas a `new`/`malloc`.
6. **Qualidade Geométrica e Responsividade do `CharacterController` (`v0.5`):**
   - A separação entre a cápsula geométrica varrida por `SpatialQuery::castCapsule` (para paredes, rampas, degraus e plataformas) e as 4 esferas cinemáticas de proxy (para interação bidirecional com corpos dinâmicos), somada ao classificador de quinas `classifySurface`, evita as patologias clássicas de controladores baseados em rigid-body dinâmico.
7. **Cultura de Engenharia Orientada a Evidências (ADRs, Controles Negativos A/A e Disassembly):**
   - A prática estabelecida na `v0.3` e `v0.4` de exigir controle negativo A/A (o mesmo binário medido em outro processo) e inspecionar o assembly gerado antes de aceitar ou rejeitar uma hipótese de performance evitou diversas falsas otimizações.

---

## 11. Achados Priorizados (`P0` a `P3`)

Abaixo estão todos os achados técnicos identificados na auditoria do código `v0.5.0` (`18cdc00`), estruturados com os **15 campos obrigatórios**:

### Resumo Quantitativo de Achados por Prioridade
- **`P0` (Críticos — Bloqueadores de Performance em Mundo Aberto ou Corretude Estrutural):** **3 achados** (`P0-01`, `P0-02`, `P0-03`)
- **`P1` (Altos — Bugs Físicos em Cadeia, Limites Rígidos de GPU/VRAM e Desaparecimento de Sombras):** **5 achados** (`P1-01`, `P1-02`, `P1-03`, `P1-04`, `P1-05`)
- **`P2` (Médios — Bugs de Telemetria, Física de Borda, Acoplamento e Precisão):** **5 achados** (`P2-01`, `P2-02`, `P2-03`, `P2-04`, `P2-05`)
- **`P3` (Baixos — Limpeza Arquitetural, Documentação Desatualizada e Ergonomia):** **3 achados** (`P3-01`, `P3-02`, `P3-03`)
- **Total:** **16 achados técnicos auditados.**

---

### Achados `P0` (Críticos)

#### `P0-01` — Corpos Dinâmicos Adormecidos Sobre Geometria Estática Executam Broadphase, Narrowphase e Solver Completos a Cada Substep
- **ID:** `P0-01` (corresponde ao item **P1** do `docs/PERFORMANCE_BACKLOG.md`)
- **Subsistema:** `engine/physics` (`PhysicsWorld`)
- **Descrição:** O sistema de sleeping marca corpos dinâmicos em repouso com `isSleeping = true` após `0.5 s` abaixo dos limiares de velocidade, pulando sua integração de forças e velocidades (`integrateForces`, `integrateVelocities`). Contudo, `computeBroadphasePairs` consulta toda a `m_movableTree` (incluindo dinâmicos adormecidos) contra `m_staticTree`, e `detectCollisions()` filtra apenas `if (a.isSleeping && b.isSleeping) continue;`. Como corpos `BodyType::Static` têm sempre `isSleeping == false`, **todos os pares `(Dynamic Sleeping, Static)` passam pelo filtro**, executam SAT de 15 eixos + clipping Sutherland-Hodgman na narrowphase, entram em `m_manifolds` e sofrem 16 iterações de velocidade + 5 iterações NGS de posição no solver (modificando inclusive velocidades de corpos marcados como `isSleeping`!).
- **Evidência:** Em `agi_physics_demo` (preset 1, ~900 corpos), mesmo depois que 100% dos corpos dinâmicos adormecem no chão estático, `stepFixed` continua consumindo $\sim 2{,}0\text{ ms}$ por passo para resolver contatos de corpos imóveis.
- **Arquivo e função/linha:** `engine/src/physics/PhysicsWorld.cpp` — `PhysicsWorld::computeBroadphasePairs` (linhas `528–550`), `PhysicsWorld::detectCollisions` (linha `784`), `PhysicsWorld::updateSleeping` (linha `1245`).
- **Impacto:** Impede que mundos abertos com centenas ou milhares de props físicos em repouso (barris, caixas, pedras empilhadas nas vilas) tenham custo zero de CPU quando inativos, consumindo 25% a 100% do orçamento de frame com trabalho redundante.
- **Probabilidade / Reprodutibilidade:** 100% reprodutível em qualquer cena com corpos dinâmicos repousando sobre piso/paredes estáticas com `enableSleeping = true`.
- **Severidade:** Crítica (`P0`).
- **Confiança:** Confirmada por inspeção direta do código e medição em `agi_physics_demo`.
- **Solução Recomendada:**
  1. Definir um helper inline `bool isBodyDormant(const RigidBody& b) noexcept`: retorna `true` para `BodyType::Static`, para `BodyType::Dynamic` com `b.isSleeping == true`, e para `BodyType::Kinematic` com `b.linearVelocity.lengthSquared() == 0.0f && b.angularVelocity.lengthSquared() == 0.0f`.
  2. Em `detectCollisions()` (e no predicado de emissão de pares da broadphase), pular qualquer par onde `isBodyDormant(a) && isBodyDormant(b)` (enquanto preserva o cache de warm-starting `m_cacheKeys`/`m_cacheEntries` de corpos adormecidos para que não seja descartado ao dormirem).
  3. No solver (`solveVelocityConstraints` e `solvePositionConstraints`), tratar um corpo `Dynamic` adormecido que colida com um corpo acordado acordando-o explicitamente (ou propagando wake-up por ilha antes do solver).
- **Alternativas:** Mover proxies de corpos dinâmicos que adormecem da `m_movableTree` para uma terceira árvore `m_sleepingTree` (ou para `m_staticTree`), de modo que `m_movableTree` contenha apenas corpos realmente ativos em movimento (reduzindo também o custo de `queryPairs` da broadphase para $O(N_{\text{acordados}} \log N_{\text{estáticos}})$).
- **Dependências:** Ao pular pares dormentes, é necessário garantir que a remoção ou movimentação de um corpo de suporte acorde os corpos adormecidos apoiados nele (ou reativar proximidade via `overlapAabb` ao mover/remover um corpo) e verificar se o hash de `pyramid(true)` em `GoldenPhysicsTests.cpp` muda (atualizando o hash documentadamente se a deriva numérica residual sobre corpos adormecidos for eliminada).
- **Esforço Relativo:** Baixo-Médio (1–2 dias).
- **Risco da Correção:** Médio (exige validar wake-up quando um corpo ativo atinge uma pilha adormecida e verificar `GoldenPhysicsTests` no caso `pyramidSleep`).
- **Momento Adequado:** **Agora** (próxima milestone imediata de física/estabilização).

---

#### `P0-02` — Ausência Total de Frustum Culling, Ordenação de Draws e Instancing no `Renderer`
- **ID:** `P0-02`
- **Subsistema:** `engine/renderer` (`Renderer`, `Scene`)
- **Descrição:** `Renderer::renderScene` itera linearmente sobre `scene.entities()` (`SlotMap::dense()`) duas vezes por frame (no `ShadowPass` e no `ForwardPass`) e submete um `DrawIndexedInstanced(indexCount, 1, ...)` individual com alocação de 256 B na `FrameUploadArena` para **toda entidade com `visible && mesh`**, sem testar se o AABB da entidade intersecta o frustum da câmera ou o frustum ortográfico da sombra, sem ordenar por PSO/Mesh/Texture e sem agrupar instâncias repetidas da mesma malha/material.
- **Evidência:** Em `Renderer.cpp:395–421` e `471–500`, todas as $N$ entidades geram $2N$ draw calls mesmo que a câmera esteja olhando para o lado oposto. Além disso, como `SlotMap::erase` usa swap-and-pop, a ordem de desenho em `scene.entities()` se embaralha com o tempo, degradando a taxa de acerto dos filtros sequenciais `bindTriangleGeometry` e `boundAlbedo`.
- **Arquivo e função/linha:** `engine/src/renderer/Renderer.cpp` — `Renderer::renderScene` (linhas `354–510`).
- **Impacto:** Escala linearmente o custo de CPU de driver D3D12 com o tamanho total do mundo carregado em vez do subconjunto visível na tela, e impede renderizar florestas, rochas, cercas e estruturas modulares do vilarejo nórdico a 120 FPS.
- **Probabilidade / Reprodutibilidade:** 100% reprodutível em todas as cenas.
- **Severidade:** Crítica (`P0`).
- **Confiança:** Confirmada por inspeção direta do código e contadores `drawCallsPerFrame` / `geometryBindsPerFrame` nos benchmarks.
- **Solução Recomendada:**
  1. Extrair os 6 planos do frustum de `cameraProj * cameraView` e os 6 planos do frustum de `lightViewProj`.
  2. Manter um AABB de espaço de mundo por `Entity` (ou calcular a partir do AABB local da `Mesh` transformado por `Transform`) e filtrar entidades visíveis antes de alocar `ObjectConstants` (separando visibilidade de sombra e visibilidade da câmera).
  3. Gerar uma chave de ordenação de 64 bits por draw visível (`[MeshID : 16][TextureSRV : 16][DepthQuantized : 32]`), ordenar o vetor de draws visíveis e submeter em lotes (ou via `StructuredBuffer` de instâncias `DrawIndexedInstanced(indexCount, instanceCount, ...)` para props repetidos).
- **Alternativas:** Usar uma `DynamicAabbTree` na `Scene` para culling hierárquico de frustum em $O(K \log N)$ quando $N > 10.000$.
- **Dependências:** `Mesh` precisa armazenar seu `AABB localBounds` calculado na criação (`Mesh::create`).
- **Esforço Relativo:** Médio (3–4 dias).
- **Risco da Correção:** Baixo (puramente aditivo e validável por equivalência de imagem offscreen quando todos os objetos estão dentro do frustum).
- **Momento Adequado:** **Próximas milestones (antes do Vertical Slice).**

---

#### `P0-03` — Upload Síncrono Bloqueante (`waitForGpuIdle()`) e Alocação `CreateCommittedResource` Individual por `Mesh` e `Texture2D`
- **ID:** `P0-03`
- **Subsistema:** `engine/renderer` (`GraphicsDevice`, `D3D12Internal.hpp`, `Mesh`, `Texture2D`)
- **Descrição:** Cada chamada a `Mesh::create` (2 vezes: Vertex Buffer e Index Buffer) e `Texture2D::createRGBA8` (1 vez para todas as mips) cria recursos `D3D12_HEAP_TYPE_DEFAULT` e `D3D12_HEAP_TYPE_UPLOAD` via `CreateCommittedResource` individual e chama `GraphicsDevice::Impl::executeUpload()`, que submete a cópia na fila `DIRECT` principal e invoca imediatamente **`waitForGpuIdle()`**, paralisando a CPU até que toda a fila da GPU termine.
- **Evidência:** `D3D12Internal.hpp:783–819` (`executeUpload` chama `waitForGpuIdle()` na linha `812`); `Mesh.cpp:42–184` chama `executeUpload` duas vezes seguidas (uma para o VB na linha `98`, outra para o IB na linha `171`).
- **Arquivo e função/linha:** `engine/src/renderer/D3D12Internal.hpp:783–819`, `engine/src/renderer/Mesh.cpp:42–184`, `engine/src/renderer/Texture2D.cpp:135–265`.
- **Impacto:**
  1. Criar $M$ malhas executa $2M$ sincronizações completas CPU-GPU (`waitForGpuIdle()`).
  2. Qualquer criação de malha ou textura durante o gameplay (streaming de células, spawn de efeitos) trava o loop principal e derruba os 120 FPS.
  3. Cada `Mesh` pequena desperdiça $128\text{ KiB}$ de VRAM física devido ao alinhamento mínimo de $64\text{ KiB}$ de `CreateCommittedResource` para VB e IB separados.
- **Probabilidade / Reprodutibilidade:** 100% reprodutível em toda criação de `Mesh` e `Texture2D`.
- **Severidade:** Crítica (`P0`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:**
  1. Em `Mesh::create`, alocar um **único** buffer `DEFAULT` (combinando VB + IB alinhado no mesmo recurso, reduzindo pela metade as chamadas `CreateCommittedResource` e o desperdício de páginas de 64 KiB) — ou subalocar de páginas maiores de geometria estática.
  2. Substituir o `waitForGpuIdle()` síncrono em `executeUpload` por um **ring-buffer / lote de upload de assets**: acumular os comandos `CopyBufferRegion`/`CopyTextureRegion` e as barreiras `COPY_DEST -> GENERIC_READ` em `uploadList`, submeter o lote uma única vez no início de `beginFrame()` (ou via fence assíncrona de upload) e enfileirar os buffers temporários de upload em `deferredDeletions` governados pela fence submetida!
- **Alternativas:** Fila dedicada `D3D12_COMMAND_LIST_TYPE_COPY` para streaming em background thread + barreira de transição na fila `DIRECT`.
- **Dependências:** Preservar os pontos de falha `GraphicsFault::UploadAllocatorReset/UploadListReset/UploadListClose` exigidos por `agi_gpu_failure_tests`.
- **Esforço Relativo:** Médio (2–3 dias).
- **Risco da Correção:** Baixo-Médio (deve manter os 15 testes de falha/validação D3D12 passando).
- **Momento Adequado:** **Antes do Vertical Slice** (junto à introdução do carregador de assets).

---

### Achados `P1` (Altos)

#### `P1-01` — Avaliação de Restituição Após Aplicação Parcial de Warm-Start Causa Ejeção a $13{,}3\text{ m/s}$ em Cadeias Comprimidas
- **ID:** `P1-01` (corresponde ao item **P11** do `docs/PERFORMANCE_BACKLOG.md`)
- **Subsistema:** `engine/physics` (`PhysicsWorld`)
- **Descrição:** Em `PhysicsWorld::preStepConstraints`, um único loop percorre `m_manifolds` calculando `vRelN` (e armando o `cp.velocityBias` de restituição se `vRelN < -1.0f`) **e aplicando imediatamente os impulsos de warm-start nas velocidades dos corpos `a` e `b` na mesma iteração**. Em uma cadeia comprimida (`Pusher Cinemático -> Caixa 1 -> Caixa 2 -> Caixa 3 -> Parede`), quando o manifold `Caixa 1 <-> Caixa 2` é avaliado, `Caixa 1` já recebeu o forte impulso de warm-start de `Pusher <-> Caixa 1`, enquanto `Caixa 2` ainda não recebeu o warm-start oposto de `Caixa 2 <-> Caixa 3`. Isso cria um `vRelN` falso de alta velocidade que dispara restituição elástica espúria em contatos que estavam apenas comprimidos, ejetando caixas a $13{,}3\text{ m/s}$ ($5{,}3\times$ a velocidade do pusher de $2{,}5\text{ m/s}$).
- **Evidência:** `PhysicsWorld.cpp:940–1007` e reprodução documentada em `tests/KinematicContactTests.cpp` (`testChainCrush`) e `docs/PERFORMANCE_BACKLOG.md` (P11).
- **Arquivo e função/linha:** `engine/src/physics/PhysicsWorld.cpp` — `PhysicsWorld::preStepConstraints` (linhas `940–1007`).
- **Impacto:** Instabilidade física visível quando plataformas móveis, portas ou magia telecinética empurram pilhas ou filas de objetos contra paredes.
- **Probabilidade / Reprodutibilidade:** 100% reprodutível em cadeias de $\ge 2$ corpos dinâmicos prensados por corpo cinemático.
- **Severidade:** Alta (`P1`).
- **Confiança:** Confirmada por inspeção direta do código e rastreamento (`--trace`) em `agi_kinematic_contact_tests`.
- **Solução Recomendada:** Dividir `preStepConstraints` em duas passadas sobre `m_manifolds`:
  - **Passada 1:** Calcular braços `rA`, `rB`, massas efetivas (`normalMass`, `tangentMass1/2`), `vRelN`, `cp.velocityBias` e `limitKinematicPush` usando as velocidades pré-warm-start inalteradas de todos os corpos.
  - **Passada 2:** Grampear e aplicar os impulsos acumulados de warm-start (`normalImpulse`, `tangentImpulse1/2`) nas velocidades lineares e angulares.
  - Adicionalmente, propagar um teto de impulso de esmagamento para contatos `Dynamic-Dynamic` quando um dos corpos está simultaneamente em contato oposto ($\mathbf{n}_1 \cdot \mathbf{n}_2 < -0{,}5$) com um `Static` ou `Kinematic` saturado.
- **Alternativas:** Desativar `velocityBias` de restituição quando um ponto de contato já possui `normalImpulse > 0` vindo do warm-start (contato persistente em repouso/compressão, não impacto novo!).
- **Dependências:** Verificar se `GoldenPhysicsTests` muda (caso mude, documentar e regenerar hashes com `--print`).
- **Esforço Relativo:** Baixo (1 dia).
- **Risco da Correção:** Baixo (melhora diretamente a estabilidade física e o realismo de contatos persistentes).
- **Momento Adequado:** **Agora** (junto com `P0-01`).

---

#### `P1-02` — Shadow Map Ortográfico Único Fixo na Origem `(0, 0, 0)` Faz Sombras Desaparecerem a $> 40$–$95\text{ m}$
- **ID:** `P1-02`
- **Subsistema:** `engine/renderer` (`Renderer`)
- **Descrição:** `computeLightViewProj` (`Renderer.cpp:25–58`) constrói a matriz `view` da luz direcional sempre olhando para a origem fixa do mundo `{0.0f, 0.0f, 0.0f}` (`lightPos = -lightDir * shadowDist`, `lookAt(lightPos, {0,0,0})`) com `shadowOrthoSize` fixo ($38\text{ m}$ a $95\text{ m}$). O volume de sombra não acompanha a posição da câmera.
- **Evidência:** `Renderer.cpp:36–41`: `const Vec3 lightPos = -lightDir * shadowDist; const Mat4 lightView = Mat4::lookAtLH(lightPos, {0.0f, 0.0f, 0.0f}, up);`.
- **Arquivo e função/linha:** `engine/src/renderer/Renderer.cpp` — `computeLightViewProj` (linhas `25–58`).
- **Impacto:** Qualquer área do mapa fora da caixa $[-S, +S]$ ao redor de `(0, 0, 0)` fica 100% sem sombras direcionais. Além disso, para cobrir $95\text{ m}$ no `agi_physics_demo`, cada texel do shadow map $2048 \times 2048$ cobre $\frac{190\text{ m}}{2048} \approx 9{,}3\text{ cm}$, produzindo sombras serrilhadas de baixa resolução perto do jogador.
- **Probabilidade / Reprodutibilidade:** 100% reprodutível ao afastar o jogador/câmera da origem.
- **Severidade:** Alta (`P1`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:**
  1. **Imediato (1 hora):** Centrar o frustum ortográfico da sombra em um ponto à frente da câmera (`shadowCenter = cameraPos + cameraForward * (0.5f * orthoSize)` projetado no plano horizontal) e quantizar (`floor`) a origem no espaço texel da luz (`texelSize = (2.0f * orthoSize) / 2048.0f`) para eliminar *shadow edge shimmering* quando a câmera se move!
  2. **Vertical Slice (Milestone Visual):** Evoluir para **Cascaded Shadow Maps (CSM)** com 3 cascatas (ex.: $0$–$15\text{ m}$, $15$–$60\text{ m}$, $60$–$220\text{ m}$) em um `Texture2DArray` $2048 \times 2048 \times 3$.
- **Alternativas:** 2 cascatas + contact shadows em screen-space para detalhes finos.
- **Dependências:** Nenhuma para o passo 1 (apenas atualizar `computeLightViewProj` passando a `Camera`).
- **Esforço Relativo:** Muito Baixo para centralização + texel snapping (< 0,5 dia); Médio para CSM (2–3 dias).
- **Risco da Correção:** Muito Baixo.
- **Momento Adequado:** **Agora / Próxima milestone visual.**

---

#### `P1-03` — Limite Estático Rígido de 256 SRVs (`kMaxSrvDescriptors = 256`) no Descriptor Heap Shader-Visible
- **ID:** `P1-03`
- **Subsistema:** `engine/renderer` (`D3D12Internal.hpp`)
- **Descrição:** O `FixedDescriptorAllocator` do heap `D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV` possui capacidade compilada fixa de `kMaxSrvDescriptors = 256` (`D3D12Internal.hpp:47`). Como o slot 0 é a textura fallback branca e o slot 1 é o `ShadowMap`, restam apenas **254 slots** para `Texture2D` em toda a execução. A 255ª textura falha com `allocate() == kInvalidDescriptorIndex`, registrando `AGI_LOG_ERROR("SRV descriptor heap exhausted!")`.
- **Evidência:** `D3D12Internal.hpp:47` (`constexpr u32 kMaxSrvDescriptors = 256;`) e `Texture2D.cpp:226–232`.
- **Arquivo e função/linha:** `engine/src/renderer/D3D12Internal.hpp:47, 198–244`, `engine/src/renderer/GraphicsDevice.cpp:365–375`.
- **Impacto:** Bloqueia o carregamento de materiais PBR (onde cada material usa 3 a 4 texturas: Albedo, Normal, Roughness/Metallic, AO $\to$ apenas $\sim 60$ materiais possíveis antes de falhar!).
- **Probabilidade / Reprodutibilidade:** 100% ao criar $> 254$ texturas.
- **Severidade:** Alta (`P1`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:** Elevar imediatamente `kMaxSrvDescriptors` para **`16384`** (ou `65536` — o Tier 1 de D3D12 suporta até $1.000.000$ de SRVs em um heap shader-visible, e $16.384$ descritores de $32\text{ B}$ consomem apenas **$512\text{ KiB}$** de memória do driver!) e substituir o array fixo da free-list em `FixedDescriptorAllocator` por um `std::vector<u32>` pré-reservado no `initialize()`.
- **Alternativas:** Manter um heap CPU staging para criação e copiar para o heap shader-visible por frame (desnecessário enquanto $16.384$ descritores cabem folgadamente em um único heap shader-visible persistente).
- **Dependências:** Nenhuma.
- **Esforço Relativo:** Muito Baixo (< 2 horas).
- **Risco da Correção:** Nenhum.
- **Momento Adequado:** **Agora / Próxima milestone de renderer.**

---

#### `P1-04` — Resistência ao Rolamento de Esferas Aplicada 16 Vezes por Substep Sem Limite Acumulado
- **ID:** `P1-04`
- **Subsistema:** `engine/physics` (`PhysicsWorld`)
- **Descrição:** Em `PhysicsWorld::solveVelocityConstraints`, `applySphereRollingResistance(a, b, cp.normalImpulse, dt)` é chamada dentro do laço de pontos de contato em **cada uma das 16 iterações de velocidade** (`m_config.velocityIterations = 16`). A função usa o impulso normal **total acumulado** `cp.normalImpulse` (e não um acumulador de torque de rolamento limitado por `rollCoeff * cp.normalImpulse`) para subtrair velocidade angular em todas as 16 iterações.
- **Evidência:** `PhysicsWorld.cpp:1012` (`for (u32 iter = 0; iter < m_config.velocityIterations; ++iter)`), linha `1120` (`applySphereRollingResistance(a, b, cp.normalImpulse, dt);`).
- **Arquivo e função/linha:** `engine/src/physics/PhysicsWorld.cpp` — `applySphereRollingResistance` (linhas `1101–1122`).
- **Impacto:** O amortecimento de rolamento de esferas fica 16× mais forte do que o coeficiente físico configurado (`rollingResistance`) e muda de comportamento se `velocityIterations` for alterado.
- **Probabilidade / Reprodutibilidade:** 100% em todos os contatos envolvendo `ColliderType::Sphere`.
- **Severidade:** Alta (`P1`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:** Mover `applySphereRollingResistance` para uma única aplicação pós-loop das 16 iterações de velocidade (usando o `cp.normalImpulse` final convergido do manifold) — ou armazenar `rollingImpulse` no `ContactManifold` e grampear o impulso acumulado de rolamento em `rollCoeff * totalNormalImpulse`.
- **Alternativas:** Dividir `rollCoeff` por `m_config.velocityIterations`.
- **Dependências:** Atualizar os golden hashes de `mixedArena` e `ccdBarrage` em `GoldenPhysicsTests.cpp` com `--print` após a correção.
- **Esforço Relativo:** Muito Baixo (< 2 horas).
- **Risco da Correção:** Baixo.
- **Momento Adequado:** **Próxima milestone de física.**

---

#### `P1-05` — Ausência de Grafo de Contatos / Ilhas Impede Wake-Up Automático Quando Suporte é Removido ou Movido
- **ID:** `P1-05`
- **Subsistema:** `engine/physics` (`PhysicsWorld`)
- **Descrição:** `PhysicsWorld` controla `isSleeping` individualmente por corpo sem manter um grafo de adjacência de contatos ou ilhas de simulação. Quando um corpo dinâmico ou cinemático de suporte na base de uma pilha é removido (`removeBody`), teleportado (`teleportBody`) ou puxado suavemente sem colidir com os corpos acima dele, os corpos dinâmicos adormecidos que estavam apoiados sobre ele **permanecem flutuando no ar com `isSleeping == true`** até que algo colida com eles.
- **Evidência:** `PhysicsWorld::removeBody` (`PhysicsWorld.cpp:89–116`) e `PhysicsWorld::teleportBody` (`PhysicsWorld.cpp:133–149`) removem/atualizam o proxy do corpo alvo, mas não acordam os vizinhos que tinham manifolds ativos com ele. (Por essa mesma razão, `PlaygroundApp::cycleGravity` na linha `671` teve de iterar manualmente sobre todos os corpos chamando `getBodyMut` para acordá-los!).
- **Arquivo e função/linha:** `engine/src/physics/PhysicsWorld.cpp` — `removeBody` (linhas `89–116`), `teleportBody` (linhas `133–149`), `setGravity` / `updateSleeping` (linhas `1241–1286`).
- **Impacto:** Comportamento físico quebrado ("caixas flutuando no ar") ao destruir ou puxar com telecinese a caixa inferior de uma pilha adormecida.
- **Probabilidade / Reprodutibilidade:** 100% ao remover ou teleportar a base de uma pilha adormecida.
- **Severidade:** Alta (`P1`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:**
  1. Antes de remover, teleportar ou acordar um corpo via `getBodyMut`/`applyForce`/`applyImpulse`, consultar `m_movableTree.query(expandedOldAabb, ...)` (com margem de $5\text{ cm}$ acima do AABB anterior do corpo) e acordar todos os corpos dinâmicos adormecidos cujos AABBs se sobreponham à vizinhança do corpo alterado! Como `m_movableTree` já está construída, essa consulta custa $< 2\ \mu\text{s}$ e resolve 100% dos casos de remoção/teleporte/telecinese sem precisar manter ponteiros de grafo permanentes.
  2. Quando `PhysicsConfig::gravity` mudar, acordar automaticamente todos os corpos dinâmicos.
- **Alternativas:** Construir ilhas de simulação por Union-Find a cada passo sobre `m_manifolds` e adormecer/acordar ilhas inteiras juntas.
- **Dependências:** Complementa diretamente a correção `P0-01`.
- **Esforço Relativo:** Baixo (0,5–1 dia via wake-up espacial na `m_movableTree`; 2–3 dias para Union-Find de ilhas).
- **Risco da Correção:** Muito Baixo.
- **Momento Adequado:** **Agora** (junto com `P0-01`).

---

### Achados `P2` (Médios)

#### `P2-01` — `CpuProfiler` Marca Todos os Frames como `complete = false` se Qualquer Escopo Executar em `onInit()`
- **ID:** `P2-01`
- **Subsistema:** `engine/core` (`CpuProfiler`, `Application`)
- **Descrição:** Qualquer função instrumentada com `AGI_PROFILE_SCOPE` chamada durante `Application::onInit()` (antes do primeiro `CpuProfiler::beginFrame()`, enquanto `epoch == 0`) incrementa o contador cumulativo global `r.dropped` (`Profiler.cpp:173`). Como `Application::run()` não chama `CpuProfiler::resetHistory()` após `onInit()`, e `collect()` define `f.profile.complete = !f.pendingProducers && !f.profile.droppedScopes && !f.profile.expiredBatches` usando o valor cumulativo de `r.dropped`, **todos os frames subsequentes da aplicação têm `complete == false`**.
- **Evidência:** `Profiler.cpp:80, 173, 253–254` e `Application.cpp:69–76`. Em `CubeSandboxApp::onInit()` (`CubeSandboxApp.cpp:259`), `m_physics.syncToScene(m_scene)` executa `AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSync)` durante `onInit()`, contaminando `r.dropped` para toda a execução.
- **Arquivo e função/linha:** `engine/src/core/Profiler.cpp:173, 253–254` e `engine/src/core/Application.cpp:74`.
- **Impacto:** Corrompe a flag `CpuFrameProfile::complete` e `droppedScopes` em todas as aplicações que usam subsistemas da engine durante `onInit()`.
- **Probabilidade / Reprodutibilidade:** 100% sempre que um método com `AGI_PROFILE_SCOPE` (como `syncToScene` ou `computeBroadphasePairs`) é chamado em `onInit()`.
- **Severidade:** Média (`P2`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:**
  1. Em `Application::run()` (`Application.cpp:74`, logo antes de `m_clock.reset()`), chamar `CpuProfiler::resetHistory()`.
  2. Em `Profiler.cpp`, rastrear `droppedScopes` **por frame/época** (ou calcular o delta de `r.dropped` ocorrido durante a época do frame) em vez de copiar o contador acumulado desde o boot para o campo `f.profile.droppedScopes` de cada frame individual.
- **Alternativas:** Ignorar silenciosamente `enterZone` sem incrementar `r.dropped` quando `r.epoch == 0` (antes do primeiro `beginFrame()`).
- **Dependências:** Manter todos os asserts de `tests/ProfilerPublicationTests.cpp` intactos.
- **Esforço Relativo:** Muito Baixo (< 1 hora).
- **Risco da Correção:** Muito Baixo.
- **Momento Adequado:** **Agora.**

---

#### `P2-02` — Prensa Cinemática Ultra-Lenta ($< 2\text{ cm/s}$) Não Satura `normalImpulseLimit` e Não Cede no NGS
- **ID:** `P2-02` (corresponde ao item **P12** do `docs/PERFORMANCE_BACKLOG.md`)
- **Subsistema:** `engine/physics` (`PhysicsWorld`)
- **Descrição:** Em `PhysicsWorld::limitKinematicPush`, o limite de impulso normal inclui `kinematicPushAcceleration * dt` ($250\text{ m/s}^2 \times \frac{1}{120}\text{ s} \approx 2{,}083\text{ m/s}$). Quando uma plataforma cinemática esmaga um corpo dinâmico contra uma parede/piso estático a uma velocidade muito baixa ($< 2\text{ cm/s}$), o impulso normal estabiliza abaixo de `0.999f * m.normalImpulseLimit`. Como resultado, a condição de yield em `solvePositionConstraints` (`PhysicsWorld.cpp:1185`) nunca dispara e o NGS empurra o corpo dinâmico para dentro do obstáculo estático.
- **Evidência:** `PhysicsWorld.cpp:931` e `PhysicsWorld.cpp:1182–1186`; documentado em `docs/PERFORMANCE_BACKLOG.md` (P12).
- **Arquivo e função/linha:** `engine/src/physics/PhysicsWorld.cpp:931, 1182–1186`.
- **Impacto:** Penetração lenta em geometria estática sob plataformas de movimento lento.
- **Probabilidade / Reprodutibilidade:** 100% quando $v_{\text{kin}} < 0{,}02\text{ m/s}$ em prensa contra estático.
- **Severidade:** Média (`P2`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:** Durante `solvePositionConstraints`, marcar por corpo dinâmico se ele possui contato ativo com um corpo `Static` (guardando a normal estática $\mathbf{n}_{\text{stat}}$). Se o mesmo corpo dinâmico tiver um manifold com um corpo `Kinematic` cuja normal se oponha a $\mathbf{n}_{\text{stat}}$ ($\mathbf{n}_{\text{kin}} \cdot \mathbf{n}_{\text{stat}} < -0{,}5$) e ambos os contatos estiverem acima de `penetrationSlop`, fazer o NGS do manifold cinemático ceder (`kinematicYields++`) independentemente da magnitude do impulso de velocidade.
- **Alternativas:** Reduzir `kinematicPushAcceleration` proporcionalmente à velocidade de aproximação quando o corpo dinâmico já está em contato com um `Static`.
- **Dependências:** Testar com `testCarryAndPushStillWork` em `KinematicContactTests.cpp` para garantir que um elevador carregando uma pilha contra a gravidade nunca ceda no NGS.
- **Esforço Relativo:** Baixo (0,5–1 dia).
- **Risco da Correção:** Baixo (um elevador subindo empurra na mesma direção da normal do chão, não contra um obstáculo estático no topo, até que a pilha encoste em um teto estático!).
- **Momento Adequado:** **Próxima milestone de física.**

---

#### `P2-03` — `SlotMap::clear()` Reinicia Todas as Gerações para `1`, Permitindo Aliasing de Handles Antigos Pós-Clear
- **ID:** `P2-03`
- **Subsistema:** `engine/core` (`SlotMap`) e `engine/motion` (`CharacterController`)
- **Descrição:** `SlotMap::clear()` (`SlotMap.hpp:189–194`) executa `m_slots.clear()` e `m_freeHead = kNoSlot`. Se uma coleção (`Scene` ou `PhysicsWorld`) for limpa com `clear()` e repopulada, os novos elementos nos índices `0, 1, 2...` recebem novamente `generation = 1`! Qualquer sistema externo que guardou um `Handle` de antes do `clear()` (como `CharacterController::m_proxyBodies` ou `m_groundBody`) verá `contains(oldHandle) == true` apontando silenciosamente para um objeto completamente diferente recém-criado no mesmo slot!
- **Evidência:** `SlotMap.hpp:189–194`:
  ```cpp
  void clear() noexcept {
      m_dense.clear();
      m_denseToSlot.clear();
      m_slots.clear();
      m_freeHead = kNoSlot;
  }
  ```
- **Arquivo e função/linha:** `engine/include/agi/core/SlotMap.hpp` — `SlotMap::clear()` (linhas `189–194`).
- **Impacto:** Violação do contrato de segurança geracional após `Scene::clearEntities()` ou `PhysicsWorld::clear()` (troca de nível ou reload de cena).
- **Probabilidade / Reprodutibilidade:** 100% sempre que um handle pré-`clear()` é consultado após repopular o `SlotMap`.
- **Severidade:** Média (`P2`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:** Em `SlotMap::clear()`, **não apagar `m_slots`**: iterar sobre os slots atualmente ocupados (via `m_denseToSlot`), incrementar sua geração de ímpar (vivo) para par (livre) e encadeá-los na free-list `m_freeHead` (ou reconstruir a free-list preservando `slot.generation + 1`). Adicionar `resetForBenchmark()` separado apenas se um benchmark precisar zerar a memória de `m_slots`.
- **Alternativas:** Somar um `epochOffset` par a todas as gerações novas após `clear()`.
- **Dependências:** Verificar `DataFoundationTests.cpp` (linha `testClearAndReuse` se esperar geração `1` após `clear()`).
- **Esforço Relativo:** Muito Baixo (< 2 horas).
- **Risco da Correção:** Baixo.
- **Momento Adequado:** **Agora / Antes de implementar carregamento/troca de níveis.**

---

#### `P2-04` — Regressão de $+3{,}6\%$ a $+31\%$ em `physics.body_churn_*` por Alocação/Enfileiramento de Proxy Antes da Construção das Árvores
- **ID:** `P2-04` (corresponde ao item **P9** do `docs/PERFORMANCE_BACKLOG.md`)
- **Subsistema:** `engine/physics` (`PhysicsWorld`)
- **Descrição:** Em `PhysicsWorld::createBody` e `removeBody`, `ensureProxySlot(handle.index)` e `queueProxy(handle.index)` são chamados incondicionalmente. Quando um mundo sofre alto churn de criação/remoção sem chamar `stepFixed` ou `updateBroadphase` entre lotes (ou quando `m_treesDirty == true`), `m_bodyProxies`, `m_proxyQueued` e `m_proxyQueue` realizam verificações e escritas extras que aumentaram o tempo de `physics.body_churn_32768_v1` em $+31\%$ na `v0.4.0`.
- **Evidência:** `PhysicsWorld.cpp:83–84, 96–104` e `benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md` (linha 62).
- **Arquivo e função/linha:** `engine/src/physics/PhysicsWorld.cpp` — `createBody` (`83–84`), `removeBody` (`96–104`), `queueProxy` (`283–296`).
- **Impacto:** Custo extra de gerenciamento de proxies durante spawn/despawn em lote.
- **Probabilidade / Reprodutibilidade:** 100% reproduzido no benchmark `physics.body_churn_*`.
- **Severidade:** Média (`P2`).
- **Confiança:** Confirmada por benchmark com controle A/A na `v0.4.0`.
- **Solução Recomendada:** Se `m_treesDirty == true` (as árvores ainda não foram construídas e serão construídas do zero em `rebuildTrees()` na próxima chamada a `updateBroadphase()`), `createBody`, `removeBody` e `teleportBody` **não precisam chamar `ensureProxySlot` nem `queueProxy`** (`if (m_treesDirty) return;`)! E quando um corpo que ainda está com `proxy == kNullNode` na `m_proxyQueue` é removido antes de `updateBroadphase()`, não há proxy na árvore para destruir.
- **Alternativas:** Compactar `m_proxyQueued` em bitset e pré-reservar `m_bodyProxies` junto com `SlotMap::grow()`.
- **Dependências:** Nenhuma.
- **Esforço Relativo:** Muito Baixo (< 2 horas).
- **Risco da Correção:** Muito Baixo.
- **Momento Adequado:** **Próxima milestone de física.**

---

#### `P2-05` — Pipeline de Cores Não-Linear (Falta de `_SRGB` em Texturas/RTV e Double Gamma no Shader) + Eixo `+Y` Hardcoded no Narrowphase
- **ID:** `P2-05`
- **Subsistema:** `engine/renderer` (`Texture2D`, `LitForward.hlsl`) e `engine/physics` (`Narrowphase`, `PhysicsWorld`)
- **Descrição:**
  1. `Texture2D` cria texturas como `R8G8B8A8_UNORM` linear e gera mipmaps tirando média de bytes sem decodificar sRGB, enquanto `LitForward.hlsl:173` eleva o resultado final a `1/2.2`, causando *double gamma* em texturas que já estiverem em sRGB.
  2. `Narrowphase.cpp:427` (guarda de costura coplanar `faceAxis(bestSlot).y < 0.95f`) e `PhysicsWorld::isGrounded` (`PhysicsWorld.cpp:1132`, `m.normal.y`) assumem `+Y` fixo como vertical, divergindo do suporte a gravidade/up arbitrários do `CharacterController`.
- **Evidência:** `Texture2D.cpp:54–95, 148`, `shaders/LitForward.hlsl:122, 173`, `Narrowphase.cpp:427`, `PhysicsWorld.cpp:1132`.
- **Arquivo e função/linha:** Citados acima.
- **Impacto:** Iluminação fisicamente incorreta ao introduzir texturas reais de artistas e falha da guarda de costura / `isGrounded` sob gravidade rotacionada (*Arcana*).
- **Probabilidade / Reprodutibilidade:** 100%.
- **Severidade:** Média (`P2`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:**
  1. Usar `DXGI_FORMAT_R8G8B8A8_UNORM_SRGB` para texturas de albedo (mantendo `UNORM` linear para futuros normal/roughness maps).
  2. Parametrizar `isGrounded` e a guarda de costura pela direção `-gravity.normalized()` (com fallback para `{0, 1, 0}` quando `gravity == 0`).
- **Alternativas:** Decodificar `pow(albedo.rgb, 2.2)` no shader até migrar formatos de textura.
- **Dependências:** Nenhuma.
- **Esforço Relativo:** Baixo (0,5 dia).
- **Risco da Correção:** Baixo.
- **Momento Adequado:** **Antes do Vertical Slice.**

---

### Achados `P3` (Baixos)

#### `P3-01` — Dependência Circular de Headers entre `scene` e `renderer` e Acoplamento Direto de `physics` com `scene`
- **ID:** `P3-01`
- **Subsistema:** `engine/scene`, `engine/renderer`, `engine/physics`
- **Descrição:** `Entity.hpp` inclui `Mesh.hpp` e `Material.hpp` (armazenando `std::shared_ptr<Mesh>` e `std::shared_ptr<Texture2D>`), enquanto `Renderer.hpp` inclui `Scene.hpp`. Além disso, `RigidBody.hpp` e `PhysicsWorld.hpp` incluem `Entity.hpp` e `Scene.hpp`.
- **Evidência:** `engine/include/agi/scene/Entity.hpp:4–5`, `engine/include/agi/renderer/Renderer.hpp:5`, `engine/include/agi/physics/PhysicsWorld.hpp:9`.
- **Arquivo e função/linha:** Citados acima.
- **Impacto:** Acopla o layout de `Entity` ($144\text{ B}$, com dois `std::shared_ptr` com contagem de referência atômica e $32\text{ B}$ de `std::string name`) ao backend de renderização e impede compilar a física sem headers de cena/render.
- **Probabilidade / Reprodutibilidade:** Estrutural (100%).
- **Severidade:** Baixa (`P3` no curto prazo; `P2` quando o sistema de assets crescer).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:** Quando o `AssetManager` for introduzido, substituir `std::shared_ptr<Mesh>` e `std::shared_ptr<Texture2D>` em `Entity`/`Material` por handles leves `MeshHandle` e `TextureHandle` (`SlotMap` de 8 bytes no `Renderer`/`AssetRegistry`), reduzindo `Entity` de $144\text{ B}$ para $\le 96\text{ B}$ (ou movendo `std::string name` para uma tabela lateral fria `m_debugNames`, reduzindo `Entity` para **$64\text{ bytes}$ — exatamente 1 cache line!**).
- **Alternativas:** Manter `shared_ptr` até a milestone de Asset Pipeline e apenas mover `name` para fora do struct quente `Entity`.
- **Dependências:** Milestone de Asset Pipeline.
- **Esforço Relativo:** Médio (2 dias).
- **Risco da Correção:** Baixo.
- **Momento Adequado:** **Milestone de Asset Pipeline (antes do Vertical Slice).**

---

#### `P3-02` — Renderização de Debug Lines Instancia até 9.000 `Entity` de Cubos na `Scene` e HUD Usa Janela Popup Win32 Separada
- **ID:** `P3-02`
- **Subsistema:** `sandbox` (`PhysicsDemoApp`, `PlaygroundApp`, `DemoOverlay`) e `engine/renderer`
- **Descrição:** Na falta de um passe de linhas e de texto 2D no D3D12, os demos criam até 9.000 `Entity` na `Scene` (cubos escalados em hastes) para desenhar AABBs/raios e usam uma janela `WS_POPUP` Win32 GDI (`DemoOverlay`) para mostrar texto.
- **Evidência:** `PhysicsDemoApp.cpp:544–616` (`kMaxLines = 9000`), `PlaygroundApp.cpp:855–914`, `DemoOverlay.cpp:43–115`.
- **Arquivo e função/linha:** Citados acima.
- **Impacto:** Polui `Scene::entityCount()`, consome até 9.000 draw calls extras quando o debug visual está ligado e impede que o HUD apareça em capturas de backbuffer (`--screenshot`) ou em modo fullscreen exclusivo.
- **Probabilidade / Reprodutibilidade:** 100% nos demos interativos.
- **Severidade:** Baixa (`P3`).
- **Confiança:** Confirmada por inspeção direta do código.
- **Solução Recomendada:** Adicionar em `Renderer` um buffer imediato de linhas (`drawDebugLine(a, b, color)`) e um batch 2D de quads/fonte bitmap (`drawText2D`) gravados diretamente na `FrameUploadArena` e desenhados em **1 draw call de `LINELIST`** e **1 draw call de `TRIANGLELIST` 2D** ao final do `ForwardPass`.
- **Alternativas:** Manter `DemoOverlay` apenas para ferramentas externas e usar o batch 2D in-engine para o HUD do jogador.
- **Dependências:** Nenhuma.
- **Esforço Relativo:** Baixo-Médio (1,5–2 dias).
- **Risco da Correção:** Muito Baixo.
- **Momento Adequado:** **Próximas milestones (antes das demos de Gameplay/Arcana).**

---

#### `P3-03` — Desatualização Pontual de Versão em `README.md` e `docs/ARCHITECTURE.md` e Worktree Auxiliar Órfã
- **ID:** `P3-03`
- **Subsistema:** Documentação e ambiente Git
- **Descrição:**
  1. O título na linha 1 de `README.md` ainda diz `# AGI Engine — v0.2.1 (Performance Foundation & Instrumentation)` (embora tenha uma seção v0.5 adicionada na linha 72).
  2. `docs/ARCHITECTURE.md` ainda abre com `# AGI Engine v0.2.1 — Arquitetura Real Implementada` (com notas inline da v0.3/v0.4 e sem documentar `engine/motion`, `engine/input`, `CharacterController`, `CharacterCamera`, `InputMap`, `GamepadState` e `agi_playground` da `v0.5`).
  3. `git worktree list` mostra uma worktree auxiliar `C:/Users/kaio-/workspace/ag-engine-golden-v022` marcada como `prunable`.
- **Evidência:** `README.md:1`, `docs/ARCHITECTURE.md:1`, `git worktree list`.
- **Arquivo e função/linha:** Citados acima.
- **Impacto:** Pode confundir um novo engenheiro ou agente de IA que leia apenas o topo de `README.md` ou `docs/ARCHITECTURE.md` sem verificar `CMakeLists.txt` e `docs/README.md`.
- **Probabilidade / Reprodutibilidade:** 100%.
- **Severidade:** Baixa (`P3`).
- **Confiança:** Confirmada por inspeção direta.
- **Solução Recomendada:** Atualizar o cabeçalho de `README.md` e a visão geral de `docs/ARCHITECTURE.md` para `v0.5.0` e executar `git worktree prune` na próxima tarefa autorizada de manutenção.
- **Alternativas:** Apontar `docs/ARCHITECTURE.md` diretamente para este documento de avaliação técnica.
- **Dependências:** Nenhuma.
- **Esforço Relativo:** Muito Baixo (< 30 minutos).
- **Risco da Correção:** Nenhum.
- **Momento Adequado:** **Agora.**

---

## 12. Riscos de Evolução

Se o desenvolvimento avançar para as fases de gameplay (*Arcana*, combate, IA) e mundo aberto sem endereçar os pontos estruturais identificados acima, os seguintes riscos se materializarão:

1. **Risco de "Engine de Cubos Procedurais" (Adiamento Excessivo do Pipeline de Assets e Cena):**
   - Até a `v0.5.0`, 100% das milestones focaram em fundação de código C++ usando cubos e esferas gerados em memória. Se o projeto tentar implementar IA, economia, combate e narrativa antes de ter um carregador de malhas/texturas, serialização de nível e iluminação/terreno básicos, o time construirá sistemas abstratos em cenas de caixas coloridas que precisarão ser retrabalhados assim que a geometria real do vilarejo nórdico entrar.
2. **Risco de Colapso do Orçamento de CPU por Corpos Adormecidos (`P0-01`) e Submissão Sem Culling (`P0-02`):**
   - Um vilarejo vivo com 1.500 props físicos (barris, ferramentas, lenha, móveis, carroças) e 8.000 malhas modulares de arquitetura/vegetação estourará o orçamento de $8{,}33\text{ ms}$ ($120\text{ FPS}$) no primeiro segundo se os 1.500 props adormecidos continuarem rodando 16+5 iterações do solver contra o chão estático e se todas as 8.000 malhas forem submetidas sem frustum culling nem instancing.
3. **Risco de Inchaço Monolítico de `agi::Entity`:**
   - Hoje `Entity` ($144\text{ B}$) é apenas um nó visual (`Transform + Mesh + Material`). Se os próximos subsistemas (vida, stamina, inventário, estado mágico, IA, som) forem adicionados como novos campos dentro da struct `agi::Entity`, ela passará de $500\text{ B}$, destruindo a localidade de cache do renderer e de `syncToScene`.
   - **Mitigação Arquitetural:** **Não transformar `agi::Entity` em um mega-objeto de gameplay, nem construir um ECS genérico complexo com archetypes dinâmicos.** Seguir o padrão data-oriented que já deu certo na `v0.3`–`v0.5`: manter `Scene::Entity` enxuta (apenas representação visual/espacial) e criar tabelas tipadas em `SlotMap` por domínio (`PhysicsWorld` já tem `SlotMap<RigidBody>`, o gameplay terá `SlotMap<Actor>`, `SlotMap<ArcanaVolume>`, `SlotMap<Interactable>`), referenciando `EntityHandle` e `BodyHandle` por composição explícita!
4. **Risco de Paralisia por Escopo da Visão (*The 21-Subsystem Trap*):**
   - A Bíblia Visual (`docs/vision/AGI_Master_Roadmap.html`) descreve uma visão enciclopédica digna de um estúdio AAA de 200 pessoas (simulação econômica macroscópica, caravanas entre cidades, propagação de rumores, genealogia, 4 estações dinâmicas, deformação de neve/lama, acústica física, GOAP+HTN+Utility AI). Tentar implementar os 21 subsistemas em largura antes de fechar um **Vertical Slice de 15–20 minutos em um único vale/vilarejo (*Living Village*)** inviabilizará o objetivo comercial de curto/médio prazo.

---

## 13. Dependências entre Subsistemas

Para planejar a sequência de engenharia até o Vertical Slice sem retrabalho, o diagrama abaixo mapeia as dependências técnicas reais entre os subsistemas já existentes (`v0.5.0`, em verde/sólido) e os subsistemas que precisam ser construídos (em tracejado):

```mermaid
flowchart TD
    subgraph Existing["Fundação Implementada (v0.1 – v0.5)"]
        CORE["Core: SlotMap, Profiler, MemoryTracker"]
        MATH["Math & SSE2 Transform"]
        PLAT["Platform Win32, InputMap & XInput"]
        PHYS["PhysicsWorld & DynamicAabbTree + SpatialQuery"]
        CHAR["CharacterController & CharacterCamera"]
        D3D["GraphicsDevice D3D12 (Fail-Closed + UploadArena)"]
        REND["Forward Renderer Básico (Shadow + Blinn-Phong)"]
    end

    subgraph NextFoundation["Desbloqueadores Críticos de Engenharia"]
        PFIX["Estabilização Física: Dormant Skip (P0-01),<br/>Warm-Start Split (P1-01), Gravidade por Corpo,<br/>Wake-up Espacial & Contact Events"]
        RFIX["Renderer Core Upgrade: SRV Heap 16K (P1-03),<br/>Async Upload Batch (P0-03), Camera-Following Shadow (P1-02),<br/>Frustum Culling & Instancing (P0-02), Debug Lines & 2D HUD"]
        ASSET["Asset & Level Pipeline: Formato Binário .agimesh/.agitex<br/>(Conversor glTF/DDS) + Serialização de Nível (.agilevel)"]
    end

    subgraph GameplayCore["Sistemas de Gameplay & Mundo (Vertical Slice)"]
        ARC["Sistêmica Arcana & Veil:<br/>Telecinese (Hold/Throw), Volumes de Gravidade,<br/>Domo de Antimagia (Veil) & Dano Físico"]
        CMB["Combate & Atores:<br/>Health/Stamina, Melee/Ranged Hitboxes,<br/>Foco/Interação & NPCs sobre CharacterController"]
        ENV["Ambiente Nórdico:<br/>Heightfield Terrain Collider + Mesh, Foliage Instancing,<br/>Cascaded Shadows (CSM), Sky/Atmosfera & PBR Simples"]
        AI["IA & Vida do Vilarejo:<br/>Navegação Local / Waypoints + Rotinas Diárias +<br/>Reação a Roubo/Combate/Arcana + Áudio XAudio2"]
    end

    CORE --> PHYS
    MATH --> PHYS
    PHYS --> CHAR
    PLAT --> CHAR
    D3D --> REND

    PHYS --> PFIX
    CHAR --> PFIX
    REND --> RFIX
    D3D --> RFIX
    RFIX --> ASSET

    PFIX --> ARC
    CHAR --> ARC
    RFIX --> ARC

    PFIX --> CMB
    CHAR --> CMB
    ARC --> CMB

    ASSET --> ENV
    RFIX --> ENV
    PFIX --> ENV

    CMB --> AI
    ENV --> AI
```

### Regras de Precedência Técnica Derivadas do Grafo
1. **Não implementar *Arcana* (Telecinese/Gravidade) nem Combate Físico antes de `PFIX` (`P0-01`, `P1-01`, `P1-05`, gravidade por corpo e eventos de contato):** Telecinese e ondas de choque dependem de acordar pilhas adormecidas ao puxar um objeto (`P1-05`), de não explodir velocidades quando objetos são prensados em cadeia (`P1-01`), de aplicar gravidade local apenas aos corpos dentro de um volume e de ler o impulso de impacto para calcular dano.
2. **Não iniciar a produção visual do Vilarejo Nórdico antes de `RFIX` + `ASSET` (`P0-02`, `P0-03`, `P1-02`, `P1-03`):** Carregar dezenas de malhas e texturas reais exige elevar o heap de SRVs de 256 para 16.384 (`P1-03`), eliminar o `waitForGpuIdle()` por upload (`P0-03`), fazer a sombra seguir a câmera (`P1-02`) e ter Frustum Culling + Instancing (`P0-02`).
3. **Debug Draw Nativo (Linhas D3D12) e HUD 2D In-Engine devem preceder os protótipos de Combate e IA:** Depurar hitboxes, cones de visão de NPCs, raios de telecinese, volumes de gravidade/antimagia e barras de vida/stamina sem poluir a `Scene` com milhares de `Entity` de cubos esticados economizará semanas de iteração.

---

## 14. Avaliação Crítica do Roadmap

### 14.1 Confronto entre Documentos de Roadmap e a Implementação Real (`v0.5.0`)

O repositório possui hoje três camadas de planejamento que evoluíram em momentos distintos:
1. **`docs/MASTER_ROADMAP.md` (16 Fases de Longo Prazo) e `docs/vision/AGI_Master_Roadmap.html` (Bíblia Visual Interativa):**
   - Descrevem a visão completa de 16 fases (Fase 0 a Fase 15) cobrindo os 21 subsistemas até o lançamento comercial.
   - **Importante:** As seções interativas em `AGI_Master_Roadmap.html` ("Arcana & Veil Sandbox", "Living Economy Simulator", "AI Utility Planner", etc.) são **simulações conceituais 2D escritas em JavaScript dentro do próprio HTML** para ilustrar as regras de design do GDD. Elas **não refletem código C++ existente na engine**.
2. **`docs/PERFORMANCE_ROADMAP.md` (`v0.2` a `v1.0`):**
   - Foi o guia operacional real das últimas versões e foi seguido com alta fidelidade até a `v0.5.0`:
     - `v0.1`: Bootstrap Win32 + D3D12 + Física inicial (**Concluído**).
     - `v0.2` / `v0.2.1` / `v0.2.2`: Instrumentação, `CpuProfiler` por época, `MemoryTracker`, `FrameUploadArena`, suíte `agi_benchmarks`, endurecimento D3D12 fail-closed (**Concluído**).
     - `v0.3`: *Data-Oriented Foundation* — `SlotMap` geracional, `syncToScene` incremental, `Transform` SSE2 direto, state filtering (**Concluído**).
     - `v0.4`: *Scalable Physics* — `DynamicAabbTree` dupla, `BroadphaseMode::Auto`, `SpatialQuery` e `agi_physics_demo` (**Concluído**).
     - `v0.5`: *Character & Playground* — `CharacterController`, `InputMap` + XInput, `CharacterCamera`, `limitKinematicPush` e `agi_playground` (**Concluído em código na `main`**).

### 14.2 Desalinhamento Crítico no Roadmap A Partir da `v0.6`

Ao examinar o que `docs/PERFORMANCE_ROADMAP.md` e `docs/MASTER_ROADMAP.md` preveem para as próximas versões (`v0.6` a `v0.9`):
- `PERFORMANCE_ROADMAP.md` lista para **`v0.6`**: *"Frustum culling, spatial index na Scene, draw sorting e batching básico"*; para **`v0.7`**: *"Streaming & World Cells"*; para **`v0.8`**: *"PBR, Cascaded Shadow Maps, atmosfera"*; e para **`v0.9`**: *"Job System & paralelização"*.
- **Crítica de Engenharia Principal:**
  1. **Onde estão o Gameplay Sistêmico (*Arcana*, Telecinese, Gravidade, *Veil*, Combate) e o Pipeline de Assets no `PERFORMANCE_ROADMAP.md`?** Eles não aparecem nas versões `v0.6`–`v0.9` do `PERFORMANCE_ROADMAP.md`! Se o time seguir apenas o `PERFORMANCE_ROADMAP.md`, passará as próximas quatro milestones construindo infraestrutura gráfica e de streaming em cenas de cubos sem ter **nenhum loop jogável de RPG/magia/combate** e sem conseguir importar uma única malha de artista.
  2. Inversamente, se o time seguir a ordem linear das 16 fases do `MASTER_ROADMAP.md`, só chegará à Magia Sistêmica na Fase 9 e ao Vertical Slice na Fase 15 — tarde demais para validar o diferencial central do jogo e buscar crowdfunding/publishers.
  3. **Conclusão sobre o Roadmap:** Agora que a fundação de física espacial (`v0.4`) e a locomoção/câmera/input do jogador (`v0.5`) estão prontas e sólidas na `main`, o roadmap precisa **convergir imediatamente para o gameplay diferencial (*Arcana + Veil + Combate Físico*) em paralelo com a fundação visual e de assets mínima para o Vertical Slice**.

---

## 15. Distância até o Primeiro Vertical Slice Comercial (*Living Village*)

Para que o primeiro Vertical Slice de *The Northern Valley* cumpra seu objetivo comercial (formação de comunidade, trailer de gameplay autêntico, crowdfunding e demonstração executável para publishers) rodando a **120 FPS em 1440p no Ryzen 7 5800X + Radeon RX 7700 XT**, devemos separar com rigor cirúrgico o que é **indispensável** do que pode ser **simplificado** ou **adiado**:

### 15.1 O Que é Estritamente Indispensável no Vertical Slice
1. **O "Hook" de Gameplay Sistêmico Ao Vivo (100% Real, Não Scriptado):**
   - Locomoção fluida em 1ª e 3ª pessoa (`CharacterController` + `CharacterCamera` da `v0.5`).
   - **Telecinese Física:** Capturar qualquer objeto dinâmico do cenário (barris, pedras, móveis, armas, escudos), orbitá-lo/arremessá-lo com conservação de momento e causar dano real de impacto e destruição/desmontagem de pilhas.
   - **Manipulação Local de Gravidade:** Criar zonas esféricas/cilíndricas de gravidade zero, gravidade pesada ($3g$) ou gravidade invertida/lateral que afetem tanto os corpos dinâmicos quanto o `CharacterController` do jogador e dos inimigos dentro do volume.
   - **Antimagia (*The Veil*):** Um pulso ou campo de antimagia (lançado pelo jogador ou por um inquisidor/inimigo) que colapsa instantaneamente zonas de gravidade e derruba objetos telecinéticos no chão com peso real.
   - **Combate Responsivo Integrado à Física:** Ataque corpo-a-corpo (leve/pesado), esquiva/bloqueio, stamina, stagger físico quando atingido por objetos pesados e 2–3 arquétipos de inimigos/guardas que reajam fisicamente ao ambiente.
2. **Um Único Vale / Vilarejo Nórdico Coeso ($500\text{ m} \times 500\text{ m}$) com Identidade Visual Forte:**
   - Pipeline de importação de malhas estáticas (`.agimesh` / glTF) e texturas comprimidas (`.agitex` / DDS BCn) sem stalls de GPU.
   - Terreno com colisor `Heightfield`, rochas/pinheiros/grama renderizados via **Hardware Instancing**, arquitetura modular de madeira/pedra nórdica.
   - **Cascaded Shadow Maps (3 cascatas)** acompanhando a câmera, **iluminação PBR enxuta** (Albedo, Normal, Roughness/Metallic), **céu/atmosfera nórdica com neblina volumétrica/altura e ciclo dia/noite**, render target HDR com ACES tone mapping e bloom sutil.
3. **Simulação Local Visível no Vilarejo:**
   - 10–15 NPCs no vilarejo com rotinas visíveis (trabalhar, patrulhar, abrigar-se da chuva/noite, reagir a combate, roubo ou uso aberto de magia proibida) e feedback sonoro básico (XAudio2: passos, vento, impactos físicos, magia).

### 15.2 O Que Pode Ser Simplificado / Simulado no Vertical Slice
- **Animação de Personagens:** Pode usar malhas rígidas articuladas por hierarquia de ossos simples ou clipes básicos de locomoção/ataque sem retargeting complexo ou motion matching.
- **Clima Dinâmico:** Em vez de simular termodinâmica e 4 estações completas, implementar 2–3 estados climáticos contínuos controláveis (Sol Frio de Manhã, Neblina Densa / Chuva Nórdica, Crepúsculo/Noite) que alterem iluminação, partículas de chuva/neve e atrito físico do solo (`PhysicsMaterial`).
- **Interações Elementais:** Focar na tríade física **Cinética/Telecinese + Gravidade + Antimagia (*Veil*)** (e opcionalmente Fogo/Gelo alterando `PhysicsMaterial::ice()` no chão), sem precisar de uma matriz química de 10 elementos.
- **UI / HUD:** Minimalista e diegética, renderizada com um único passe 2D de quads/fonte SDF ou bitmap no D3D12 (retícula reativa, barra discreta de vida/stamina/foco e prompt de interação).

### 15.3 O Que Deve Ser Adiado para Depois do Vertical Slice
- **Streaming de Mundo Aberto Multi-Quilômetro ($> 4\text{ km}^2$) e Coordenadas Relativas de Célula:** Um vale de $500\text{ m} \times 500\text{ m}$ cabe inteiramente nos $32\text{ GB}$ de RAM e $12\text{ GB}$ de VRAM da RX 7700 XT sem streaming dinâmico de disco!
- **Simulação Econômica Macroscópica, Caravanas Inter-Cidades, Genealogia e Propagação Global de Rumores.**
- **Job System Multi-Thread Complexo, Render Graph Automático, GPU-Driven Indirect Rendering e Global Illumination Dinâmica:** Com Frustum Culling + Instancing + fix do sleeping (`P0-01`), uma cena de vilarejo com $10.000$ objetos estáticos instanciados e $500$ corpos físicos rodará folgadamente a **$> 120\text{ FPS}$ em 1440p** na RX 7700 XT e em **$< 2{,}5\text{ ms}$ de CPU** em uma única thread do Ryzen 7 5800X!

---

## 16. Recomendações Imediatas e por Horizonte Temporal

Todas as recomendações abaixo incluem os **8 critérios obrigatórios**: *(1) Por que fazer, (2) O que desbloqueia, (3) Qual problema resolve, (4) Dependências, (5) Impacto esperado, (6) Risco, (7) Esforço relativo, (8) Critério objetivo de conclusão*.

---

### 16.1 AGORA (Saneamento Técnico Imediato na `v0.5.x` antes de novas features)

#### Recomendação A1: Filtrar Pares Dormentes `(Dynamic Sleeping, Static/Dormant Kinematic)` + Wake-Up Espacial na `m_movableTree`
1. **Por que fazer:** Elimina o maior desperdício comprovado de CPU da física em cenas com objetos em repouso e impede que objetos fiquem flutuando quando seu suporte é removido ou movido.
2. **O que desbloqueia:** Cenas de mundo aberto e do vilarejo com milhares de props físicos adormecidos a custo quase zero de CPU ($< 0{,}1\text{ ms}$) e interação confiável por telecinese.
3. **Qual problema resolve:** Achados **`P0-01`** (Backlog P1) e **`P1-05`**.
4. **Dependências:** Nenhuma.
5. **Impacto esperado:** Redução de $\sim 2{,}0\text{ ms/step}$ para $< 0{,}15\text{ ms/step}$ em cenas estabilizadas de 900+ corpos (`agi_physics_demo`).
6. **Risco:** Baixo-Médio (exige garantir que o cache de warm-starting de corpos adormecidos seja preservado e que qualquer remoção/movimento acorde vizinhos via consulta AABB na `m_movableTree`).
7. **Esforço relativo:** Baixo (1–2 dias).
8. **Critério objetivo de conclusão:** Em `agi_physics_demo --headless-steps 600 --preset 1`, após os corpos adormecerem, `activeManifolds().size()` resolvidos pelo solver cai para $0$ (ou apenas contatos com corpos acordados), o tempo de `stepFixed` cai em $> 80\%$, e um novo teste automatizado confirma que remover a caixa base de uma pilha adormecida acorda imediatamente todas as caixas acima.

#### Recomendação A2: Separar `preStepConstraints` em Duas Passadas + Yield Geométrico no NGS + Fix de Rolling Resistance e Proxy Churn
1. **Por que fazer:** Fecha as pendências matemáticas do solver identificadas nos backlogs P9, P11 e P12 e corrige a dependência de iteração da resistência ao rolamento.
2. **O que desbloqueia:** Empurrão estável de pilhas e filas de objetos por plataformas móveis, personagens e magia telecinética sem ejeções espúrias.
3. **Qual problema resolve:** Achados **`P1-01`** (Backlog P11), **`P1-04`**, **`P2-02`** (Backlog P12) e **`P2-04`** (Backlog P9).
4. **Dependências:** Nenhuma.
5. **Impacto esperado:** Velocidade máxima em `testChainCrush` cai de $13{,}3\text{ m/s}$ para $< 4\text{ m/s}$; prensa ultra-lenta ($< 2\text{ cm/s}$) cede sem empurrar corpos para dentro do chão; `physics.body_churn_*` recupera os $+31\%$ quando `m_treesDirty == true`.
6. **Risco:** Baixo.
7. **Esforço relativo:** Baixo (1,5–2 dias).
8. **Critério objetivo de conclusão:** `agi_kinematic_contact_tests` passa com limite de velocidade em `testChainCrush` reduzido para $6{,}0\text{ m/s}$ + novo teste de prensa a $1\text{ cm/s}$ aprovado sem penetração estática + `physics.body_churn_32768_v1` sem regressão $> 5\%$ contra a `v0.3.0`.

#### Recomendação A3: Corrigir `SlotMap::clear()` (Preservação de Paridade Geracional), `CpuProfiler::resetHistory()` Pós-`onInit()` e `kMaxSrvDescriptors = 16384`
1. **Por que fazer:** Três correções cirúrgicas de menos de 50 linhas combinadas que eliminam bugs reais de aliasing de handles após `clear()`, falsos positivos de `droppedScopes` no profiler e o teto de 256 texturas no D3D12.
2. **O que desbloqueia:** Troca/recarregamento seguro de níveis sem handles zumbis, telemetria `CpuFrameProfile::complete == true` confiável em todas as apps e carregamento de milhares de texturas.
3. **Qual problema resolve:** Achados **`P1-03`**, **`P2-01`**, **`P2-03`** e **`P3-03`**.
4. **Dependências:** Nenhuma.
5. **Impacto esperado:** Segurança geracional 100% preservada através de `clear()`, $16.384$ slots SRV disponíveis ($512\text{ KiB}$ de heap).
6. **Risco:** Muito Baixo.
7. **Esforço relativo:** Muito Baixo (0,5 dia).
8. **Critério objetivo de conclusão:** Teste unitário em `DataFoundationTests` provando que um handle criado antes de `SlotMap::clear()` retorna `get(oldHandle) == nullptr` após `clear()` + `insert()`; `CubeSandboxApp` reportando `complete == true` no frame 1; `GraphicsDevice` inicializando heap de $16.384$ SRVs com 0 erros na Debug Layer.

---

### 16.2 PRÓXIMAS MILESTONES (Desbloqueio de Gameplay Sistêmico e Visibilidade Visual)

#### Recomendação M1: Primitivas Físicas para Gameplay (*Arcana*) — Gravidade por Corpo, Volumes de Trigger/Sensor e Eventos de Impacto, + Protótipo Jogável de *Arcana & Veil* no Playground
1. **Por que fazer:** Valida imediatamente a tese central do jogo (Telecinese, Manipulação de Gravidade e Antimagia *Veil*) aproveitando o `CharacterController` e as `SpatialQuery` recém-entregues na `v0.5`.
2. **O que desbloqueia:** Os protótipos jogáveis #1 (Telecinese), #2 (Manipulação da Gravidade) e #3 (Antimagia *Veil*).
3. **Qual problema resolve:** Ausência de gameplay sistêmico e de callbacks/sensores na física.
4. **Dependências:** Recomendações A1 e A2.
5. **Impacto esperado:** Transforma o `agi_playground` de um teste de locomoção em uma demonstração viva dos poderes sistêmicos de *The Northern Valley*.
6. **Risco:** Baixo.
7. **Esforço relativo:** Médio (1 milestone de 1–2 semanas).
8. **Critério objetivo de conclusão:** Jogador no `agi_playground` pode capturar, levitar e arremessar qualquer corpo dinâmico com telecinese (causando dano de impacto proporcional ao impulso normal), posicionar uma esfera de gravidade local (que afeta apenas corpos e personagens dentro dela) e disparar um pulso de *Veil* que anula instantaneamente ambos os efeitos, coberto por testes headless determinísticos.

#### Recomendação M2: Debug Draw Nativo D3D12 (Linhas Wireframe), Batch 2D In-Engine para HUD e Sombra Direcional Acompanhando a Câmera com Texel Snapping
1. **Por que fazer:** Remove as 9.000 `Entity` falsas de linhas de debug da `Scene`, traz o HUD para dentro do backbuffer D3D12 e garante sombras nítidas ao redor do jogador em qualquer coordenada do mapa.
2. **O que desbloqueia:** Visualização limpa de volumes de *Arcana*, hitboxes de combate, sensores de IA e HUD funcional em screenshots e fullscreen.
3. **Qual problema resolve:** Achados **`P1-02`** e **`P3-02`**.
4. **Dependências:** Recomendação A3 (`kMaxSrvDescriptors`).
5. **Impacto esperado:** Redução de até 9.000 draw calls quando debug draw está ativo (para 1 único draw call `LINELIST`) e sombras presentes em 100% da área explorável sem shimmering.
6. **Risco:** Muito Baixo.
7. **Esforço relativo:** Baixo-Médio (3–4 dias).
8. **Critério objetivo de conclusão:** `PhysicsDemoApp` e `PlaygroundApp` desenham todas as AABBs, raios, cápsulas e HUD 2D via `Renderer` em $\le 2$ draw calls adicionais, zero `Entity` extras na `Scene` e 0 avisos na D3D12 GPU-Based Validation.

---

### 16.3 ANTES DO VERTICAL SLICE (Escala Visual, Combate e Produção de Conteúdo)

#### Recomendação V1: Frustum Culling, Draw Sorting, Hardware Instancing e Upload em Lote Sem `waitForGpuIdle()`
1. **Por que fazer:** Permite renderizar uma cena de mundo aberto rica ($10.000+$ objetos modulares e vegetação) a 120 FPS e carregar assets sem travar a fila da GPU.
2. **O que desbloqueia:** Construção do ambiente do vilarejo e floresta nórdica com milhares de árvores, rochas e peças arquitetônicas.
3. **Qual problema resolve:** Achados **`P0-02`** e **`P0-03`**.
4. **Dependências:** Recomendação A3.
5. **Impacto esperado:** Redução de $5\times$ a $20\times$ no número de draw calls em cenas com malhas repetidas e eliminação total de stalls `waitForGpuIdle()` no carregamento.
6. **Risco:** Baixo-Médio.
7. **Esforço relativo:** Médio (1 milestone de 1–2 semanas).
8. **Critério objetivo de conclusão:** Novo benchmark `render.culling_and_instancing_10000_entities` submetendo $10.000$ entidades em $< 0{,}5\text{ ms}$ de CPU e $< 1{,}5\text{ ms}$ de GPU em 1440p na RX 7700 XT, com 0 stalls de `waitForGpuIdle()` durante upload em lote.

#### Recomendação V2: Pipeline Enxuto de Assets (`.agimesh`, `.agitex` BCn, `.agilevel`) e Desacoplamento de `Entity` via Handles de Recursos
1. **Por que fazer:** Substitui a criação de níveis em C++ hardcoded por arquivos de dados reais com malhas, texturas comprimidas e hot-reload.
2. **O que desbloqueia:** Produção artística do Vertical Slice (*Living Village*) e redução do tamanho de `Entity` para $\le 96\text{ B}$ (ou $64\text{ B}$).
3. **Qual problema resolve:** Achados **`P2-05`** e **`P3-01`** e lacuna total de ferramentas de conteúdo.
4. **Dependências:** Recomendação V1 (upload em lote).
5. **Impacto esperado:** Carregamento de um nível completo de disco em $< 100\text{ ms}$ e ciclo de iteração de level design sem recompilar C++.
6. **Risco:** Baixo.
7. **Esforço relativo:** Médio (1–2 semanas).
8. **Critério objetivo de conclusão:** Ferramenta CLI `agi_asset_cooker` (ou leitor direto) converte malhas glTF 2.0 e texturas DDS/PNG para `.agimesh`/`.agitex` sRGB/linear corretos, e `agi_playground` carrega um nível `.agilevel` de disco com hot-reload em `F5`.

#### Recomendação V3: Combate Físico, Atores NPCs com `CharacterController` e Identidade Visual Nórdica (CSM, Terreno Heightfield, Sky/Fog, PBR Simples)
1. **Por que fazer:** Completa os pilares visuais e de interação necessários para o Vertical Slice comercial.
2. **O que desbloqueia:** Os protótipos #4 (Combate), #5 (Interação com NPCs) e a demo executável *Living Village*.
3. **Qual problema resolve:** Distância entre uma tech demo de física e um RPG de ação sistêmico comercialmente atraente.
4. **Dependências:** Recomendações M1, V1 e V2.
5. **Impacto esperado:** Primeiro Vertical Slice jogável a 120 FPS em 1440p na RX 7700 XT.
6. **Risco:** Médio.
7. **Esforço relativo:** Alto (2 milestones focadas).
8. **Critério objetivo de conclusão:** Cenário de vale nórdico com terreno `Heightfield`, vegetação instanciada, CSM de 3 cascatas, iluminação PBR + céu atmosférico, 10+ NPCs autônomos e loop completo de exploração + combate + *Arcana/Veil* rodando a $\ge 120\text{ FPS}$ em 1440p no hardware de referência.

---

### 16.4 APÓS O VERTICAL SLICE E PESQUISA DE LONGO PRAZO

#### Recomendação L1 (Após o Vertical Slice): Streaming de Células de Mundo (`WorldCell`), Camera-Relative Rendering + Reversed-Z, e Job System para Física/Culling
1. **Por que fazer:** Expande o vale único do Vertical Slice ($500\text{ m} \times 500\text{ m}$) para o mundo aberto contínuo de múltiplos quilômetros de *The Northern Valley*.
2. **O que desbloqueia:** Mapa contínuo de $8\text{ km} \times 8\text{ km}+$ sem telas de carregamento e utilização dos 8 núcleos físicos do Ryzen 7 5800X.
3. **Qual problema resolve:** Precisão `float32` longe da origem (Seção 7.5), orçamento de memória para o mundo completo e paralelização de narrowphase/solver por ilhas (Seção 7.6).
4. **Dependências:** Vertical Slice concluído (`V1`–`V3`) e contadores `MemoryTracker` particionados por thread (TLS) para evitar contenção de cache line.
5. **Impacto esperado:** Streaming transparente em $< 0{,}5\text{ ms/frame}$ e escalabilidade para $50.000+$ entidades e $5.000+$ corpos físicos ativos em paralelo.
6. **Risco:** Médio.
7. **Esforço relativo:** Alto.
8. **Critério objetivo de conclusão:** Travessia contínua por 10 km de células transmitidas assincronamente com jitter de vértice $< 0{,}1\text{ mm}$, zero frame drops $> 8{,}33\text{ ms}$ e speedup $\ge 4\times$ na narrowphase/solver em 8 núcleos.

#### Recomendação L2 (Pesquisa de Longo Prazo): Iluminação Indireta Sem Ray Tracing Obrigatório, Simulação Social/Econômica Off-Screen e GPU-Driven Culling
1. **Por que fazer:** Eleva a qualidade visual e a profundidade sistêmica para o jogo completo mantendo o compromisso de 120 FPS na RX 7700 XT sem exigir hardware de ray tracing ou frame generation.
2. **O que desbloqueia:** Atmosfera nórdica dinâmica com GI difusa rápida (ex.: *irradiance probes* / * Cascaded Light Propagation Volumes* ou *Screen-Space GI* + * Bent Normals*), Clustered Forward+ para centenas de luzes locais e simulação econômica persistente entre vilas.
3. **Qual problema resolve:** Itens do `docs/RESEARCH_BACKLOG.md` para as Fases 10–15 do `MASTER_ROADMAP.md`.
4. **Dependências:** Recomendação L1.
5. **Impacto esperado:** Qualidade visual e profundidade sistêmica de referência na categoria AA/Indie Premium dentro do orçamento de $8{,}33\text{ ms}$ em 1440p.
6. **Risco:** Médio-Alto.
7. **Esforço relativo:** Alto (contínuo ao longo da produção).
8. **Critério objetivo de conclusão:** Passe completo de iluminação indireta + Clustered Forward+ custando $\le 1{,}8\text{ ms}$ na RX 7700 XT em 1440p.

---

## 17. Plano Realista para as Próximas Cinco Milestones

Fundamentado estritamente no código real da `v0.5.0`, propomos a seguinte sequência de **5 milestones concretas, incrementais e auditáveis** para levar a AGI Engine do estado atual até o primeiro Vertical Slice jogável:

### Milestone 1 — `v0.5.1`: Physics Sleeping Fix, Solver Hardening & Core Hygiene
- **Foco:** Resolver todos os achados críticos e altos da fundação atual (`P0-01`, `P1-01`, `P1-03`, `P1-04`, `P1-05`, `P2-01`, `P2-02`, `P2-03`, `P2-04`, `P3-03`) e instituir o *Performance Lab* em 3 níveis (`--tier quick|validation|release`).
- **Entregáveis no Código:**
  - Filtro de pares dormentes `(Dynamic Sleeping, Static / Dormant Kinematic)` na broadphase/narrowphase/solver + wake-up espacial via `m_movableTree` ao remover/mover suportes.
  - Divisão de `PhysicsWorld::preStepConstraints` em 2 passadas (avaliação de `vRelN`/restituição antes do warm-start) + yield geométrico no NGS para prensas lentas + correção de `applySphereRollingResistance` e short-circuit de `queueProxy` quando `m_treesDirty == true`.
  - `SlotMap::clear()` preservando paridade geracional, `CpuProfiler::resetHistory()` após `Application::onInit()`, e `kMaxSrvDescriptors = 16384`.
- **Validação:** Todos os 15 testes CTest passando + nova bateria `DormantAndWakeTests` + campanha Tier 2 (`Validation`) confirmando queda $> 80\%$ no custo de cenas adormecidas.

### Milestone 2 — `v0.6.0`: Systemic Gameplay Foundation (*Arcana, Gravity & The Veil*)
- **Foco:** Construir o diferencial de gameplay de *The Northern Valley* sobre a física da `v0.4` e o `CharacterController` da `v0.5`, junto com Debug Draw nativo D3D12 e HUD 2D in-engine.
- **Entregáveis no Código:**
  - `RigidBody::gravityScale`, volumes sensores (`isTrigger`), eventos de contato com impulso normal (`ContactEvent`) e módulo de interação `WorldInteraction` (raycast/sphereCast de foco).
  - Sistema de **Telecinese** (captura por mola amortecida PD, órbita, arremesso com dano físico por impulso, escudo telecinético), **Volumes de Gravidade Local** (esferas/caixas de $0g$, $3g$ e gravidade invertida/lateral) e **Antimagia (*The Veil*)** (pulso e domo que anulam efeitos ativos instantaneamente).
  - PSO de linhas D3D12 (`drawDebugLine`) e batch 2D in-engine (`drawRect2D`/`drawText2D`) no `Renderer`, eliminando as 9.000 `Entity` de hastes.
- **Validação:** Protótipos jogáveis #1, #2 e #3 ativos no `agi_playground` + suíte `agi_arcana_tests` headless.

### Milestone 3 — `v0.7.0`: Scalable Renderer & Asset/Level Pipeline
- **Foco:** Preparar o renderer e o fluxo de dados para geometria e texturas reais sem stalls de GPU e com submissão escalável.
- **Entregáveis no Código:**
  - **Frustum Culling** (câmera e sombra), **Draw Sorting** (por malha/material/profundidade) e **Hardware Instancing** (`StructuredBuffer` na `FrameUploadArena`) para malhas repetidas (`P0-02`).
  - **Upload em Lote Assíncrono** sem `waitForGpuIdle()` e combinação de VB+IB em buffer único por `Mesh` (`P0-03`).
  - Sombra direcional acompanhando a câmera com *texel snapping* (`P1-02`) e evolução para **Cascaded Shadow Maps (3 cascatas)**.
  - Formatos binários `.agimesh`, `.agitex` (com suporte a BC1–BC7 e `_SRGB` correto, `P2-05`) e `.agilevel` com conversor CLI e hot-reload (`F5`), mais redução de `Entity` para handles leves (`P3-01`).
- **Validação:** Benchmark `render.culling_and_instancing_10000_entities` $< 0{,}5\text{ ms}$ CPU + `agi_gpu_validation` 0 erros + testes de carregamento/reload de nível.

### Milestone 4 — `v0.8.0`: Physical Combat, Autonomous NPCs & Systemic AI Sandbox
- **Foco:** Implementar os protótipos #4 (Combate) e #5 (Interação com NPCs) em uma arena/vila de teste.
- **Entregáveis no Código:**
  - Sistema de Atores (`SlotMap<Actor>`), `Health/Stamina/Poise`, combate melee e ranged integrado à física (hitboxes varridas por `capsuleCast`, knockback/stagger, dano por objetos arremessados com telecinese ou esmagados por gravidade).
  - Múltiplos NPCs controlados por `CharacterController` com percepção espacial (cone de visão via `raycast` + audição de impactos físicos), navegação local + steering e planejador enxuto de estados/utilidade (patrulha, rotina de trabalho, combate, uso/reação a *Arcana* e *Veil*).
- **Validação:** Protótipos #4 e #5 jogáveis + suíte `agi_combat_ai_tests` validando lutas determinísticas e reações sistêmicas sem janela.

### Milestone 5 — `v0.9.0`: Nordic Environment, Atmosphere, Audio & *Living Village* Vertical Slice
- **Foco:** Integrar terreno, atmosfera nórdica, áudio básico e o mapa do vilarejo em uma demonstração vertical polida.
- **Entregáveis no Código:**
  - Colisor e malha de terreno **`Heightfield`** em `Narrowphase`/`SpatialQuery` e `Renderer`, com instancing de vegetação (pinheiros, rochas, grama) e estruturas modulares nórdicas.
  - Iluminação **PBR enxuta + Normal Mapping**, render target HDR (`R16G16B16A16_FLOAT`) com ACES tone mapping, skybox atmosférico nórdico com neblina de altura e 3 estados climáticos (Sol Frio, Chuva/Neblina, Crepúsculo).
  - Backend de áudio enxuto via **XAudio2** (do próprio Windows SDK — mantendo zero dependências externas!) para passos, vento, combate, impactos físicos e magia.
  - Fechamento Tier 3 (`Release`) do Vertical Slice *Living Village* a **120 FPS em 1440p** no Ryzen 7 5800X + Radeon RX 7700 XT.

---

## 18. Performance Backlog Recomendado

A tabela abaixo reconcilia os itens atuais de `docs/PERFORMANCE_BACKLOG.md` (`P1` a `P12`) com os novos achados desta auditoria, ordenados por retorno real por dia de engenharia:

| ID Backlog | Achado Associado | Subsistema | Descrição e Hipótese / Evidência | Status Atual | Prioridade Recomendada |
| :---: | :---: | :--- | :--- | :---: | :---: |
| **P1** | **`P0-01`** | `physics` | **Corpos dormentes na broadphase/narrowphase/solver:** Pares `(Dynamic Sleeping, Static)` não são filtrados ($\sim 2{,}0\text{ ms/step}$ gastos em corpos imóveis). | Aberto | **1º (Imediato — `v0.5.1`)** |
| **P11** | **`P1-01`** | `physics` | **Restituição após warm-start em cadeias comprimidas:** `preStepConstraints` calcula `vRelN` e aplica warm-start no mesmo loop, ejetando caixas a $13{,}3\text{ m/s}$. | Aberto | **2º (Imediato — `v0.5.1`)** |
| **P12** | **`P2-02`** | `physics` | **Prensa cinemática ultra-lenta ($< 2\text{ cm/s}$):** Impulso fica abaixo de `250 * dt` e NGS não cede. | Aberto | **3º (Imediato — `v0.5.1`)** |
| **P9** | **`P2-04`** | `physics` | **Custo de proxy no churn de corpos ($+3{,}6\%$ a $+31\%$):** Pular `ensureProxySlot`/`queueProxy` quando `m_treesDirty == true`. | Aberto | **4º (Imediato — `v0.5.1`)** |
| **NOVO-P13** | **`P1-05`** | `physics` | **Wake-up espacial na `m_movableTree`:** Acordar corpos adormecidos apoiados sobre um corpo removido, teleportado ou puxado por telecinese. | Novo | **5º (Imediato — `v0.5.1`)** |
| **NOVO-P14** | **`P1-04`** | `physics` | **Resistência ao rolamento independente de iterações:** Aplicar uma vez pós-loop ou grampear acumulador por ponto de contato. | Novo | **6º (Imediato — `v0.5.1`)** |
| **NOVO-P15** | **`P0-02`** | `renderer` | **Frustum Culling (câmera + sombra), Draw Sorting e Hardware Instancing:** Reduzir draw calls de $2N_{\text{total}}$ para $O(\text{visíveis únicos})$. | Novo | **7º (`v0.7.0`)** |
| **NOVO-P16** | **`P0-03`** | `renderer` | **Upload em lote sem `waitForGpuIdle()` e buffer único VB+IB por `Mesh`:** Eliminar stalls síncronos de GPU e desperdício de páginas de 64 KiB. | Novo | **8º (`v0.7.0`)** |
| **NOVO-P17** | **`P3-01`** | `scene` | **Separação Hot/Cold de `Entity` ($144\text{ B} \to 64\text{ B}$):** Mover `std::string name` para tabela fria e trocar `shared_ptr<Mesh/Texture2D>` por handles de 8 B. | Novo | **9º (`v0.7.0`)** |
| **P4** | — | `scene` | **Índice de nomes em `Scene`:** `findEntityByName` linear $O(N)$ ($666\ \mu\text{s}$ / 512 buscas). Adicionar hash table lateral apenas se busca por nome entrar em caminho de runtime/reload. | Aberto | **10º (`v0.7.0`, no level loader)** |
| **P2** | — | `physics` | **Warm-start e NGS em mundos com $> 3.000$ dinâmicos ativos:** Substituir `std::lower_bound` global por cache indexado por par persistente / ilhas e pré-reservar `m_ngsLocalAnchors`. | Aberto | **11º (Pós-Vertical Slice)** |
| **P10** | — | `physics` | **Localidade de cache de `RigidBody` após broadphase em árvore:** Reordenar ou separar hot/cold de `RigidBody` ($248\text{ B}$) quando $N_{\text{ativos}} > 2.000$. | Aberto | **12º (Pós-Vertical Slice)** |
| **P5–P8** | — | `core` / `math` | **Micro-itens da `v0.3`:** Transiente de streaming L3 em `iterate_dense_v1` (P5, resolvido no protocolo `_v2`), `Mat3::fromQuat` (P6), regressões de $< 1{,}3\text{ ns}$ em $N=128$ (P7) e alinhamento de código do harness em `lookup_missing` (P8). | Documentados | **Baixa (Manter apenas monitorados)** |

---

## 19. Questões Arquiteturais Ainda Não Respondidas

As seguintes decisões arquiteturais ainda não estão fechadas no código nem nos ADRs atuais e precisam de definição explícita antes das milestones `v0.6`–`v0.8`:

1. **Modelo de Composição de Gameplay (Tabelas `SlotMap` por Domínio vs. ECS de Archetypes)?**
   - *Recomendação desta auditoria:* Formalizar via **ADR 0008** o modelo de **Tabelas `SlotMap` Tipadas por Domínio** (`SlotMap<Entity>` para visual, `SlotMap<RigidBody>` para física, `SlotMap<Actor>` para personagens/NPCs, `SlotMap<ArcanaVolume>` para magia), unidas por handles geracionais de 64 bits. Isso mantém 100% da simplicidade, velocidade e depurabilidade do código C++20 atual sem o custo de engenharia de um framework ECS genérico.
2. **Formato Canônico de Assets e Autoria de Níveis (glTF 2.0 Direto vs. Binário `.agimesh`/`.agitex` Pré-Cozido)?**
   - *Recomendação:* Usar **Blender $\to$ glTF 2.0 (`.glb`)** como fonte de autoria de malhas e cenas (aproveitando custom properties do Blender para marcar colisores, spawners e volumes) e um pequeno conversor (ou parser `.glb` binário direto sem JSON pesado) para gerar `.agimesh`, `.agitex` (DDS BCn) e `.agilevel`.
3. **Estratégia de Iluminação e Sombras para 120 FPS em 1440p na Radeon RX 7700 XT?**
   - *Recomendação:* **Forward+ (ou Forward com Culling + 3-Cascade CSM + Sky/IBL hemisférico analítico + Fog de Altura)** em render target HDR `R16G16B16A16_FLOAT` com **Reversed-Z**. Evitar Deferred Shading pesado em G-Buffer completo na primeira versão para preservar largura de banda de VRAM em 1440p a 120 Hz e simplificar transparências/efeitos de *Arcana*.
4. **Representação de Animação de Personagens no Vertical Slice?**
   - *Recomendação:* Implementar primeiro **hierarquia rígida de transformações / skinning linear simples (LBS) de até 64 ossos em Vertex Shader** lendo matrizes de osso diretamente da `FrameUploadArena` (mesmo padrão zero-heap de `ObjectConstants`), suficiente para locomoção, ataques de espada/magia e reações de stagger.
5. **Estratégia de Coordenadas para Grande Escala ($> 4\text{ km}$)?**
   - *Recomendação:* Manter `Vec3` (`f32`) durante todo o Vertical Slice (onde o vale de $500\text{ m}$ tem precisão sub-milimétrica de $0{,}03\text{ mm}$), adicionando **Camera-Relative Rendering** no `Renderer` já na `v0.7`, e deixar coordenadas compostas `(CellCoord i32, LocalPos f32)` para a milestone de World Streaming pós-Vertical Slice.

---

## 20. Apêndice Técnico com Evidências Relevantes

### 20.1 Tamanhos Reais e Alinhamentos das Estruturas Principais (MSVC x64)

| Estrutura (`namespace agi`) | Header de Definição | `sizeof` (Bytes) | `alignof` (Bytes) | Observações de Layout e Cache |
| :--- | :--- | ---: | ---: | :--- |
| `Handle<Tag>` (`EntityHandle`, `BodyHandle`) | `core/SlotMap.hpp:19` | **8 B** | 4 B | `{u32 index, u32 generation}`; geração ímpar = vivo, par = livre/aposentado. |
| `SlotMap<T>::Slot` | `core/SlotMap.hpp:234` | **8 B** | 4 B | `{u32 dense, u32 generation}`; `dense` guarda o índice denso ou o link LIFO `freeHead`. |
| `Transform` | `scene/Transform.hpp:28` | **40 B** | 4 B | `Vec3 position` (12 B) + `Quat rotation` (16 B) + `Vec3 scale` (12 B). |
| `Material` | `renderer/Material.hpp:9` | **48 B** | 8 B | `Vec4 baseColor` (16 B) + `shared_ptr<Texture2D>` (16 B) + `Vec2 uvScale` (8 B) + 2 `f32` (8 B). |
| `Entity` | `scene/Entity.hpp:10` | **144 B** | 8 B | `std::string name` (32 B) + `Transform` (40 B) + `shared_ptr<Mesh>` (16 B) + `Material` (48 B) + 2 `bool` + 6 B padding. |
| `Vertex` | `renderer/Vertex.hpp:7` | **32 B** | 4 B | `Vec3 position` (12 B) + `Vec3 normal` (12 B) + `Vec2 uv` (8 B) — 2 vértices por cache line. |
| `FrameConstants` (CBV `b0`) | `renderer/D3D12Internal.hpp:97` | **256 B** | 16 B | 4 cache lines exatas (`static_assert(sizeof == 256)`). |
| `ObjectConstants` (CBV `b1`) | `renderer/D3D12Internal.hpp:121` | **256 B** | 16 B | `Mat4 world` (64 B) + `Mat4 normalMatrix` (64 B) + `Vec4 baseColor` (16 B) + material/pad (112 B). |
| `Collider` + `CollisionFilter` | `physics/Collider.hpp`, `CollisionFilter.hpp` | **24 B** | 4 B | `Collider` (20 B: `ColliderType` + `Vec3 halfExtents` + `f32 radius`) + `CollisionFilter` (4 B: `u16 category, mask`). |
| `PhysicsMaterial` | `physics/PhysicsMaterial.hpp:17` | **24 B** | 4 B | 6 `f32`: `density`, `staticFriction`, `dynamicFriction`, `restitution`, `linearDamping`, `angularDamping`. |
| `AABB` | `physics/Collider.hpp:10` | **24 B** | 4 B | `Vec3 min` (12 B) + `Vec3 max` (12 B). |
| `DynamicAabbTree::Node` | `physics/DynamicAabbTree.hpp:118` | **48 B** | 4 B | `AABB box` (24 B) + `parentOrNext`, `child1`, `child2`, `userData`, `filterBits` (20 B) + `i32 height` (4 B). |
| `RigidBody` | `physics/RigidBody.hpp:14` | **248 B** | 8 B | $240\text{ B}$ na `v0.3` + `CollisionFilter` (4 B) + 4 B padding na `v0.4`/`v0.5`. |
| `ContactPoint` | `physics/Contact.hpp:11` | **76 B** | 4 B | Posição, `rA`, `rB`, penetração, impulsos acumulados (`normal`, `t1`, `t2`), massas efetivas e `velocityBias`. |
| `ContactManifold` | `physics/Contact.hpp:33` | **384 B** | 8 B | Índices/handles, `normal`, `t1`, `t2`, ` ContactPoint points[4]` (304 B), `CombinedMaterial`, `normalImpulseLimit`. |

### 20.2 Oráculos Bit-Exatos de Física (`tests/GoldenPhysicsTests.cpp`)

Hashes FNV-1a de 64 bits verificados e idênticos entre `Debug`, `Release`, `Profiling` e `Distribution` desde a baseline `v0.2.2` (`f349e3c`) até `v0.5.0` (`18cdc00`):
- **`narrowphase` (20.000 pares OBB-OBB e Sphere-OBB):** `0xe86d3f2c1b7f3304ULL`
- **`pyramidAwake` (66 caixas dinâmicas + piso, 360 steps a 120 Hz, sleep OFF):** `0xe65059eaee703efbULL`
- **`pyramidSleep` (66 caixas dinâmicas + piso, 1.200 steps a 120 Hz, sleep ON):** `0x747c997c69977497ULL`
- **`mixedArena` (160 esferas/caixas + 5 paredes, 240 steps a 120 Hz):** `0xa1850f010aa52c0cULL`
- **`ccdBarrage` (48 esferas rápidas 28–48 m/s em caixa de paredes finas 30 cm, 240 steps):** `0x95c476a0f3c0e34eULL`

### 20.3 Comandos Canônicos de Build, Teste e Benchmark (PowerShell)

```powershell
# Configuração e Build isolado (Visual Studio 2022 x64, MSBuild serial sem reutilização de nós)
cmake -S . -B build/audit -G "Visual Studio 17 2022" -A x64
cmake --build build/audit --config Release --parallel 1 -- /nr:false

# Execução dos 15 testes automatizados via CTest
ctest --test-dir build/audit -C Release --output-on-failure --timeout 90

# Execução rápida de benchmark (Tier 1 Quick / Filtro de Subsistema)
.\build\audit\benchmarks\Release\agi_benchmarks.exe --filter physics. --json build/results/physics_quick.json

# Execução headless dos ambientes de demonstração (v0.4 e v0.5)
.\build\audit\sandbox\Release\agi_physics_demo.exe --headless-steps 600 --preset 1
.\build\audit\sandbox\Release\agi_playground.exe --smoke-frames 240 --screenshot build/results/playground_smoke.bmp
```
