# AGI Engine — Advanced Graphics & Interaction (`v0.2.0`)

**AGI** (**Advanced Graphics & Interaction**) é uma engine 3D modular escrita em **C++20 moderno** para Windows (**Win32 + Direct3D 12 + Motor de Física de Corpos Rígidos 3D**), sem dependências externas obrigatórias (compila diretamente com CMake + MSVC + Windows SDK).

A versão **`0.2.0 — Performance Foundation`** estabelece a infraestrutura de medição, segurança de recursos gráficos em voo, telemetria de memória e suíte reproduzível de benchmarks para evolução orientada por dados.

---

## Arquitetura & Sistemas Principais

- **Fundação de Performance & Observabilidade (`v0.2.0`)**:
  - **Profiler de CPU (`agi::CpuProfiler`)**: Escopos RAII de baixo overhead com identificadores estáveis para 11 zonas do motor (`Frame`, `SceneUpdate`, `PhysicsBroadphase`, `PhysicsNarrowphase`, `PhysicsSolver`, `PhysicsSync`, `RenderPrep`, `ShadowPass`, `ForwardPass`, `CommandSubmission`, `FenceWait`), armazenamento `thread_local` sem locks/alocações no hot path e remoção total em tempo de compilação (`AGI_ENABLE_PROFILING=0`) em builds `Distribution`.
  - **Profiler Assíncrono de GPU (`D3D12_QUERY_HEAP_TYPE_TIMESTAMP`)**: Coleta assíncrona em anel `READBACK` por frame em voo (zero waits globais), confrontando lado a lado o tempo de gravação na CPU com o tempo real de execução das passagens gráficas na GPU.
  - **Telemetria de Memória (`agi::MemoryTracker` & `GraphicsMemoryStats`)**: Rastreamento de alocações e bytes no heap por frame, utilização e crescimento das upload arenas, inventário lógico vs físico (`GetResourceAllocationInfo`) de buffers/texturas, orçamento/consumo de VRAM via DXGI 1.4 (`IDXGIAdapter3`) e ocupação de descriptor heaps (`RTV`, `DSV`, `SRV`).
  - **Suíte Dedicada de Benchmarks (`agi_benchmarks`)**: 21 workloads determinísticos cobrindo matemática, lookup/sync de cena, broadphase, narrowphase, física completa, submissão de render e renderização *offscreen* D3D12 (`VSync=OFF`), reportando média, mediana, P95, P99, IQR, CV%, throughput, hardware e exportação **JSON/CSV**.
- **Backend Explícito Direct3D 12 (`agi::renderer`)**:
  - `IDXGISwapChain3` Flip-Model (`DXGI_SWAP_EFFECT_FLIP_DISCARD` + suporte a `DXGI_PRESENT_ALLOW_TEARING` para VSync desligado real) e modo *headless/offscreen* determinístico.
  - `FrameUploadArena` multi-página alinhada em `256 B` com crescimento seguro em páginas encadeadas e proteção explícita contra overflow, além de fila de descarte diferido governada por `ID3D12Fence` preservando recursos e descriptors referenciados por frames em voo.
  - **2-Pass Forward Lighting**: Shadow Mapping `2048x2048` (`D32_FLOAT`) com filtro PCF 3x3 + Iluminação Linear + Neblina + **ACES Filmic Tone Mapping**.
- **Motor de Física 3D, Colisões Exatas & Materiais Físicos (`agi::physics`)**:
  - **Narrowphase 3D**: OBB vs OBB (SAT de 15 eixos + recorte Sutherland-Hodgman com redução para 4 contatos + *Edge-Edge* 3D), Esfera vs OBB, Esfera vs Esfera e Raycasting analítico.
  - **Solver Sequential Impulse (6-DOF)**: Tensores de inércia 3x3, *Warm-Starting*, Cone de Atrito Estático/Dinâmico de Coulomb, Split-Impulse NGS, *Sleeping* e CCD adaptativo.

---

## Documentação de Engenharia (`docs/`)

- [docs/ENGINE_PRINCIPLES.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/ENGINE_PRINCIPLES.md) — Princípios de engenharia, simpatia mecânica, disciplina de memória e critérios de decisão.
- [docs/ARCHITECTURE.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/ARCHITECTURE.md) — Auditoria completa de complexidade algorítmica, alocações, localidade de cache, sincronização D3D12 e lifetime.
- [docs/BENCHMARK_METHODOLOGY.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/BENCHMARK_METHODOLOGY.md) — Metodologia estatística, controle de variáveis, perfis de compilação (`Debug`, `Release`, `Profiling`, `Distribution`), LTO e PGO.
- [docs/PERFORMANCE_BASELINE.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/PERFORMANCE_BASELINE.md) — Baseline empírica medida em hardware real (`Ryzen 7 5800X` + `Radeon RX 7700 XT`).
- [docs/PERFORMANCE_ROADMAP.md](file:///C:/Users/kaio-/workspace/ag-engine/docs/PERFORMANCE_ROADMAP.md) — Roadmap priorizado pelos gargalos comprovados para `v0.3.0+`.

---

## Como Compilar, Testar e Executar Benchmarks

```powershell
# 1. Configurar o projeto (gera Debug, Release, Profiling e Distribution)
cmake --preset msvc-x64

# 2. Compilar em modo Profiling (O2 + PDB + instrumentação completa) ou Distribution (zero overhead)
cmake --build build --config Profiling
cmake --build build --config Distribution

# 3. Executar a suíte de testes automatizados (unidade, física, D3D12, arenas, lifetimes e strip de distribuição)
ctest --test-dir build -C Profiling --output-on-failure

# 4. Executar a suíte dedicada de benchmarks com exportação JSON e CSV
.\build\benchmarks\Profiling\agi_benchmarks.exe `
    --json build/benchmark_results/profiling_v0_2_0.json `
    --csv  build/benchmark_results/profiling_v0_2_0.csv

# 5. Executar o laboratório 3D interativo
.\build\sandbox\Profiling\agi_sandbox.exe
```

---

## Controles no Sandbox (`agi_sandbox`)

| Entrada | Ação |
| :--- | :--- |
| **`1` / `2` / `3` / `4` / `5`** | Troca em tempo real o **Material** do cubo do jogador e dos disparos (**Borracha, Metal, Madeira, Gelo, Concreto**) |
| **`W` / `A` / `S` / `D`** | Move o cubo aplicando forças físicas reais (`Left Shift` para correr) |
| **`Espaço`** | Aplica impulso vertical de pulo |
| **`Q` / `E`** | Aplica torque de rotação no cubo |
| **`Clique Esquerdo`** / **`V`** / **`C`** | Dispara uma **Esfera** (`Clique`/`V`) ou **Cubo OBB** (`C`) na direção da câmera |
| **`T`** | Solta fileira comparativa (**Borracha, Madeira, Metal, Gelo**) sobre a rampa inclinada |
| **`Botão Direito + Mouse`** (`I/J/K/L`) | Orbita a câmera ao redor do cubo (`Scroll` para Zoom) |
| **`Setas`** / **`F`** / **`G`** | Gira o Sol / Pausa luz pontual (`F`) / Alterna sombras PCF (`G`) |
| **`F2`** | Registra no console snapshot instantâneo dos profilers de CPU, GPU e Memória |
| **`F3`** | Alterna **VSync** em tempo real (`ON` / `OFF` com suporte a tearing DXGI 1.5) |
| **`Home` / `Backspace`** | Reconstrói toda a arena e a pirâmide de caixas |
| **`Esc`** | Fecha a aplicação |
