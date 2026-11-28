# AGI Engine — Princípios de Engenharia e Performance

**Versão de referência:** `0.2.1` (*Foundation Validation & Project Vision*)  
**Princípios sistêmicos de longo prazo:** ver também [vision/TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md)

Este documento define os princípios inegociáveis de engenharia de sistemas que guiam a construção da **AGI Engine**. O objetivo é desenvolver uma engine 3D em C++20 orientada a dados, especializada em RPGs sistêmicos de mundo aberto (*offline*, simulação persistente e máxima eficiência computacional) sobre hardware moderno (CPU multi-core + Direct3D 12 explícito).

---

## 1. Decisões Baseadas em Evidência Mensurável e Integridade Científica

1. **Nenhuma otimização sem baseline reproduzível:** Toda alteração motivada por performance deve partir de uma medição controlada no `agi_benchmarks` ou de contadores dos profilers de CPU/GPU/Memória, preservando intactas as baselines históricas.
2. **Proibição de otimizações especulativas e de manipulação de benchmarks:** Código mais complexo só entra no repositório quando demonstra ganho estatisticamente relevante (`Mediana`, `P95`, `P99`, throughput ou memória). Nenhum benchmark pode ter sementes, qualidade ou condições manipuladas para simular ganhos artificiais.
3. **Separação explícita do estado epistêmico:** Toda documentação e revisão técnica na AGI Engine deve distinguir claramente:
   - **Medições Diretas & Funcionalidades Existentes:** código implementado/testado e dados lidos diretamente dos contadores.
   - **Estimativas e Extrapolações:** projeções aritméticas derivadas de microbenchmarks isolados.
   - **Problemas Comprovados:** defeitos ou gargalos demonstrados no código e confirmados empiricamente.
   - **Hipóteses Técnicas:** explicações de comportamento de hardware/timeline que exigem validação adicional antes de virar conclusão.
   - **Propostas Futuras:** evoluções planejadas para fases subsequentes, fora do escopo imediato.

---

## 2. Simpatia Mecânica, Simplicidade e Design Orientado a Dados

1. **O layout de memória precede o algoritmo:** Em CPUs modernas (ex.: Zen 3 com `32 KB` L1d, `512 KB` L2 e linhas de cache de `64 bytes`), *cache misses* custam ordens de grandeza mais que operações aritméticas em registradores.
2. **Separação Quente/Frio (*Hot/Cold Splitting*):** Dados acessados milhares de vezes por frame não devem compartilhar linhas de cache com metadados frios (`std::string name`, configurações editoriais ou blocos de controle com contagem atômica).
3. **Processamento em Lote e Estado Compartilhado:** Sistemas devem operar sobre coleções contíguas homogêneas ($N$ elementos por vez), compartilhando estados físicos canônicos em vez de duplicar simulações paralelas.
4. **Estabilidade de Identificadores e Simplicidade:** Referências persistentes entre subsistemas devem usar identificadores opacos/geracionais estáveis (`EntityId`, `BodyId`), preferindo estruturas diretas e simples a abstrações prematuras.

---

## 3. Disciplina Estrita de Memória e Zero Alocações no Hot Path

1. **Alocação zero em caminhos críticos de frame:** O loop de simulação física e o loop de preparação/submissão gráfica devem tender a **zero chamadas ao alocador global de heap (`malloc`/`new`)** em regime estacionário.
2. **Arenas Lineares por Frame em Voo:** Memória transitória CPU $\rightarrow$ GPU (`D3D12_HEAP_TYPE_UPLOAD`) deve ser subalocada linearmente por frame em voo, com alinhamento explícito (`256 bytes` para CBVs) e falha explícita segura (`gpuAddress == 0`) quando limites máximos são atingidos — **jamais** retornando endereços base silenciosamente corrompidos.
3. **Ciclo de Vida Governado por Fences da GPU:** Nenhum `ID3D12Resource`, `ID3D12PipelineState`, `ID3D12RootSignature` ou slot em descriptor heap `SHADER_VISIBLE` pode ser liberado ou sobrescrito na CPU enquanto houver frames em voo na GPU que possam referenciá-lo (`ID3D12Fence::GetCompletedValue()`).
4. **Visibilidade de Alinhamento Físico de VRAM:** O consumo de memória gráfica deve considerar tanto os bytes lógicos quanto o alinhamento físico imposto pelo driver D3D12 (`GetResourceAllocationInfo`, tipicamente `64 KB` para recursos *committed*).

---

## 4. Concorrência Explícita, Assincronia CPU-GPU e Proibição de Stalls Globais

1. **Contratos explícitos de sincronização entre threads:** Estruturas `thread_local` lidas por outras threads (como `CpuProfiler`) devem publicar métricas por protocolos atômicos lock-free explícitos, evitando locks em cada escopo e eliminando *data races* sob o modelo de memória do C++20.
2. **Pipelines CPU-GPU desacoplados:** A CPU grava listas de comandos do frame $N$ enquanto a GPU executa o frame $N-1$. A sincronização por frame aguarda estritamente o fence do slot correspondente ($N - \text{kFrameCount}$), nunca esvaziando toda a fila com `waitIdle()` em execução contínua.
3. **Telemetria com custo conhecido e removível:** Macros de escopo são desativadas com `AGI_ENABLE_PROFILING=0` (`Distribution`). Isso não prova custo binário total zero: APIs explícitas e demais consultas precisam de inspeção. Timestamps GPU usam READBACK após fence, sem espera global adicional para coletar. Atomicidade por campo não garante snapshot coerente; seguir o [ADR 0002](adr/0002-profiler-publication.md) antes de jobs e medir overhead em experimento controlado.

---

## 5. Minimalismo de Dependências e Reprodutibilidade Offline

1. **Zero dependências externas sem justificativa técnica rigorosa:** A engine compila diretamente sobre C++20 padrão, Win32 e Direct3D 12 / DXGI, mantendo controle integral sobre memória, threads e execução 100% *offline*.
2. **Determinismo de Testes e Benchmarks:** Simulações físicas utilizam passo fixo (`fixedDeltaTime = 1/120 s`), benchmarks utilizam sementes PRNG fixas (`0xA61E0200`) e renderização sintética opera em modo *offscreen* desacoplado de DWM e VSync.
3. **Commits pequenos, auditáveis e verificados:** Nenhuma etapa avança quebrando testes existentes (`agi_tests`, `agi_tests_dist_strip` e smoke test do `agi_benchmarks`).

---

## 6. Classificação do Estado Atual (`v0.2.1`)

| Categoria | Status em `v0.2.1` |
| :--- | :--- |
| **Funcionalidades Existentes** | Arena de upload multi-página segura contra overflow; fila de destruição diferida por fence D3D12; `CpuProfiler` RAII com publicação atômica lock-free validada sob concorrência; `GpuFrameProfile` assíncrono via timestamps D3D12; `MemoryTracker` + `GraphicsMemoryStats`; `agi_benchmarks` com baselines `v0.2.0` e `v0.2.1` arquivadas; builds `Debug`, `Release`, `Profiling`, `Distribution` + LTO/PGO opcional. |
| **Problemas Comprovados (Alvo `v0.3.0+`)** | Alocações de `std::vector` por par OBB-OBB na narrowphase; realocação de `std::unordered_map` e `std::vector` por substep no `PhysicsWorld`; broadphase $O(N^2)$; sincronização `syncToScene` $O(B \times E)$; recomputação redundante de `worldMatrix()` + `normalMatrix()` duas vezes por entidade sombreada por frame. |
| **Hipóteses Técnicas** | Percentual exato de ociosidade das unidades de execução da GPU (dependente de captura de timeline PIX/RGP) e peso relativo de bindings do driver D3D12 após eliminação do gargalo matricial em `Transform`. |
| **Propostas Futuras (`v0.3.0+` & Visão 16 Fases)** | Ver [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md) e [MASTER_ROADMAP.md](MASTER_ROADMAP.md). |

### Atualização `v0.3.0`

Resolvidos com evidência: alocações por par OBB-OBB e por substep (zero em
regime estacionário), `syncToScene` agora O(corpos alterados), busca de
entidade/corpo O(1) com handles geracionais e matriz world/normal calculada e
enviada uma vez por objeto por frame. Continua comprovado e aberto: broadphase
O(N²) (alvo [v0.4](V0_4_SCALABLE_PHYSICS.md)). Detalhes no
[encerramento v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md).
