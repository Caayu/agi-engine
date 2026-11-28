# AGI Engine — Advanced Graphics & Interaction (`v0.2.1`)

**AGI** (**Advanced Graphics & Interaction**) é uma engine 3D modular em **C++20 moderno** para Windows (**Win32 + Direct3D 12 + Motor de Física de Corpos Rígidos 3D**), sem dependências externas obrigatórias, projetada no longo prazo para **RPGs sistêmicos de mundo aberto** com simulação persistente, máxima eficiência computacional e operação 100% *offline* (título demonstrador provisório: ***The Northern Valley***).

A versão declarada é **`0.2.1 — Foundation Validation & Project Vision`**, sem tag Git de release. A [auditoria independente de 2026-11-27](docs/audits/2026-11-27-engineering-audit.md) corrigiu regressões delimitadas e identificou pendências de consistência do profiler, falhas DX12 e validade das medições. A fundação existe; a visão de 16 fases permanece planejamento. Consulte o [índice documental](docs/README.md), as [instruções de contribuição](AGENTS.md) e os [critérios de aprovação](docs/QUALITY_GATES.md).

---

## Arquitetura Implementada (`v0.2.1`)

- **Fundação de Performance & Observabilidade (`v0.2.0` / `v0.2.1`)**:
  - **Profiler de CPU (`agi::CpuProfiler`)**: Escopos RAII para 11 zonas, hierarquia privada `thread_local` e acumuladores atômicos de `64 B`. Depois do registro da thread, o hot path não usa mutex. Campos individuais não formam um snapshot coerente durante publicação concorrente: sincronize workers antes da coleta. Macros de escopo são desativadas em `Distribution`; veja o [ADR de publicação](docs/adr/0002-profiler-publication.md).
  - **Profiler Assíncrono de GPU (`D3D12_QUERY_HEAP_TYPE_TIMESTAMP`)**: Coleta assíncrona em anel `READBACK` por frame em voo (zero waits globais), pareando tempo de gravação na CPU e tempo intra-command-list de execução na GPU.
  - **Telemetria de Memória (`agi::MemoryTracker` & `GraphicsMemoryStats`)**: Rastreamento de alocações `operator new`/`delete`, utilização e crescimento das upload arenas, inventário lógico vs físico (`GetResourceAllocationInfo`), orçamento/consumo de VRAM via DXGI 1.4 (`IDXGIAdapter3`) e ocupação de descriptor heaps (`RTV`, `DSV`, `SRV`).
  - **Suíte Dedicada de Benchmarks (`agi_benchmarks`)**: 21 workloads determinísticos com exportação **JSON/CSV** e baselines arquivadas por versão e hardware em `benchmarks/baselines/`.
- **Backend Explícito Direct3D 12 (`agi::renderer`)**:
  - `IDXGISwapChain3` Flip-Model (`DXGI_SWAP_EFFECT_FLIP_DISCARD` + `DXGI_PRESENT_ALLOW_TEARING`) e modo *headless/offscreen* determinístico.
  - `FrameUploadArena` multi-página alinhada em `256 B` segura contra overflow e fila de descarte diferido governada por `ID3D12Fence`.
  - **2-Pass Forward Lighting**: Shadow Mapping `2048x2048` (`D32_FLOAT`) PCF 3x3 + Iluminação Linear + Neblina + **ACES Filmic Tone Mapping**.
- **Motor de Física Rígida 3D & Materiais Físicos (`agi::physics`)**:
  - **Narrowphase 3D**: OBB vs OBB (SAT de 15 eixos + recorte Sutherland-Hodgman + *Edge-Edge* 3D), Esfera vs OBB, Esfera vs Esfera e Raycasting analítico.
  - **Solver Sequential Impulse (6-DOF)**: Tensores de inércia 3x3, *Warm-Starting*, Cone de Atrito de Coulomb, Split-Impulse NGS, *Sleeping* e CCD adaptativo.

---

## Documentação de Engenharia, Visão e Formação (`docs/`)

### Fundação & Performance
- [docs/ENGINE_PRINCIPLES.md](docs/ENGINE_PRINCIPLES.md) — Princípios de engenharia, simpatia mecânica, disciplina de memória e rigor científico.
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Auditoria de complexidade algorítmica, alocações, cache locality, concorrência e lifetimes D3D12.
- [docs/BENCHMARK_METHODOLOGY.md](docs/BENCHMARK_METHODOLOGY.md) — Metodologia estatística, fontes de tempo, perfis de compilação (`Debug`, `Release`, `Profiling`, `Distribution`), LTO e PGO.
- [docs/PERFORMANCE_BASELINE.md](docs/PERFORMANCE_BASELINE.md) — Medições diretas, extrapolações, hipóteses e limitações em hardware real (`Ryzen 7 5800X` + `Radeon RX 7700 XT`).
- [docs/PERFORMANCE_ROADMAP.md](docs/PERFORMANCE_ROADMAP.md) — Roadmap tático orientado por dados para `v0.3.0`–`v0.5.0+`.

### Visão de Longo Prazo & Pesquisa
- [docs/vision/GAME_DESIGN.md](docs/vision/GAME_DESIGN.md) — Visão criativa e pilares sistêmicos de *The Northern Valley* e da demo *Living Village*.
- [docs/vision/TECHNICAL_VISION.md](docs/vision/TECHNICAL_VISION.md) — Princípios arquiteturais sistêmicos e catálogo das 21 responsabilidades conceituais planejadas.
- [docs/MASTER_ROADMAP.md](docs/MASTER_ROADMAP.md) — Plano diretor integrado de 16 fases (`Performance Foundation` $\rightarrow$ `Living Village` $\rightarrow$ `The Northern Valley` $\rightarrow$ `Advanced Research`).
- [docs/RESEARCH_BACKLOG.md](docs/RESEARCH_BACKLOG.md) — Backlog estruturado de P&D, riscos técnicos e critérios quantitativos de aceitação/descarte.

### Trilha Educacional & Entregas
- [docs/learning/README.md](docs/learning/README.md) — Currículo técnico de engenharia de engines alinhado às implementações.
- [docs/learning/01_cpu_gpu_profilers.md](docs/learning/01_cpu_gpu_profilers.md) — Módulo 01: Matemática, silício, concorrência lock-free e código real dos profilers CPU/GPU.
- [docs/releases/v0.2.1_CLOSURE_REPORT.md](docs/releases/v0.2.1_CLOSURE_REPORT.md) — Relatório de encerramento e auditoria da `v0.2.1`.

---

## Como Compilar, Testar e Executar Benchmarks

```powershell
# 1. Configurar o projeto (gera Debug, Release, Profiling e Distribution)
cmake --preset msvc-x64

# 2. Compilar em modo Profiling (O2 + PDB + instrumentação) ou Distribution (instrumentação desativada)
cmake --build build --config Profiling
cmake --build build --config Distribution

# 3. Executar a suíte de testes automatizados (unidade, física, D3D12, concorrência do profiler e strip)
ctest --test-dir build -C Profiling --output-on-failure

# 4. Executar a suíte de benchmarks em caminho separado (sem sobrescrever baselines históricas)
.\build\benchmarks\Profiling\agi_benchmarks.exe `
    --json build/benchmark_results/local_run.json `
    --csv  build/benchmark_results/local_run.csv

# 5. Executar o laboratório 3D interativo
.\build\sandbox\Profiling\agi_sandbox.exe
```

---

## AGI Playground (`agi_playground`, v0.5)

O ambiente jogável da engine: personagem em primeira e terceira pessoa num nível de
rampas, escadas, corredores, plataformas móveis e corpos físicos.

```powershell
cmake -S . -B build/v050 -G "Visual Studio 17 2022" -A x64
cmake --build build/v050 --config Release --parallel 1 -- /nr:false
.\build\v050\sandbox\Release\agi_playground.exe
```

`WASD` mover · mouse olhar · `Espaço` pular · `Shift` correr · `Ctrl`/`C` agachar ·
`V` 1ª/3ª pessoa · botão esquerdo empurrar · botão direito arremessar · `1`–`4` criar corpos ·
`R` respawn · `Backspace` reiniciar · `G` gravidade · `F1` painel e lista de controles ·
`F2` debug · `Esc` libera o mouse (de novo, sai). Controle Xbox suportado.
Detalhes: [docs/V0_5_CHARACTER_AND_PLAYGROUND.md](docs/V0_5_CHARACTER_AND_PLAYGROUND.md).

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
