# AGI Engine — Princípios de Engenharia e Performance

**Versão de referência:** `0.2.0` (*Performance Foundation*)

Este documento define os princípios inegociáveis de engenharia que guiam a evolução da **AGI Engine** (*Advanced Graphics & Interaction*). O objetivo de longo prazo é construir uma engine 3D em C++20 orientada a dados, especializada no hardware moderno (CPU multi-core com hierarquia profunda de cache + Direct3D 12 explícito) e capaz de competir com engines profissionais em workloads equivalentes.

---

## 1. Decisões Baseadas em Evidência Mensurável (Não em Intuição)

1. **Nenhuma otimização sem baseline reproduzível:** Toda alteração motivada por performance deve partir de uma medição controlada no `agi_benchmarks` ou de contadores dos profilers de CPU/GPU/Memória.
2. **Proibição de otimizações especulativas:** Código mais complexo só entra no repositório quando demonstra ganho estatisticamente relevante em latência (`Mediana`, `P95`, `P99`), throughput ou redução comprovada de alocações/banda de memória.
3. **Separação explícita do estado epistêmico:** Toda documentação e revisão técnica na AGI Engine deve distinguir claramente:
   - **Funcionalidades Existentes:** código implementado, testado e ativo na versão atual.
   - **Problemas Comprovados:** gargalos ou defeitos demonstrados por inspeção direta do código e confirmados por medições/testes.
   - **Hipóteses Técnicas:** explicações plausíveis de comportamento microarquitetural que exigem experimento isolado antes de virar mudança arquitetural.
   - **Propostas Futuras:** evoluções planejadas para versões subsequentes, fora do escopo imediato.

---

## 2. Simpatia Mecânica e Design Orientado a Dados (Data-Oriented Design)

1. **O layout de memória precede o algoritmo:** Em CPUs modernas (ex.: Zen 3 com `32 KB` L1d, `512 KB` L2 e linhas de cache de `64 bytes`), *cache misses* custam ordens de grandeza mais que operações aritméticas em registradores.
2. **Separação Quente/Frio (*Hot/Cold Splitting*):** Dados acessados milhares de vezes por frame (posições, rotações, velocidades, AABBs, handles de recursos gráficos) não devem compartilhar linhas de cache com metadados frios (`std::string name`, configurações editoriais ou ponteiros compartilhados com blocos de controle atômicos).
3. ** Processamento em Lote (*Batch Processing*):** Sistemas devem operar sobre coleções contíguas homogêneas ($N$ elementos por vez), e não por despacho virtual individual de objetos isolados.
4. **Estabilidade de Identificadores:** Referências persistentes entre subsistemas devem usar identificadores opacos/geracionais estáveis (`EntityId`, `BodyId`), nunca ponteiros crus ou referências para elementos internos de `std::vector` sujeitos a realocação.

---

## 3. Disciplina Estrita de Memória e Zero Alocações no Hot Path

1. **Alocação zero em caminhos críticos de frame:** O loop de simulação física (broadphase, narrowphase, solver) e o loop de preparação/submissão gráfica devem tender a **zero chamadas ao alocador global de heap (`malloc`/`new`)** em regime estacionário.
2. **Arenas Lineares por Frame em Voo:** Memória transitória de CPU->GPU (como constant buffers em `D3D12_HEAP_TYPE_UPLOAD`) deve ser subalocada linearmente por frame em voo, com alinhamento explícito de hardware (`256 bytes` para CBVs) e falha explícita segura quando limites máximos são atingidos — **jamais** retornando endereços base silenciosamente corrompidos.
3. **Ciclo de Vida Governado por Fences da GPU:** Nenhum `ID3D12Resource`, `ID3D12PipelineState`, `ID3D12RootSignature` ou slot em descriptor heap `SHADER_VISIBLE` pode ser liberado ou sobrescrito na CPU enquanto houver frames em voo na GPU que possam referenciá-lo. A reciclagem ocorre exclusivamente após a confirmação assíncrona de `ID3D12Fence::GetCompletedValue()`.
4. **Visibilidade de Alinhamento Físico de VRAM:** O consumo de memória gráfica deve considerar tanto os bytes lógicos quanto o alinhamento físico imposto pelo driver D3D12 (`GetResourceAllocationInfo`, tipicamente `64 KB` para recursos *committed*).

---

## 4. Assincronia CPU-GPU e Proibição de Stalls Globais

1. **Pipelines desacoplados:** A CPU grava listas de comandos do frame $N$ enquanto a GPU executa o frame $N-1$. Sincronização por frame deve aguardar estritamente o fence do slot correspondente ($N - \text{kFrameCount}$), nunca esvaziando toda a fila com `waitIdle()` em tempo de execução contínuo.
2. **Telemetria não-intrusiva:** A coleta de métricas de GPU (`D3D12_QUERY_HEAP_TYPE_TIMESTAMP`) deve resolver dados em buffers `D3D12_HEAP_TYPE_READBACK` lidos assincronamente em frames posteriores, sem introduzir barreiras de espera na CPU e sem distorcer o paralelismo CPU-GPU.
3. **Custo Zero em Builds de Distribuição:** Toda instrumentação de CPU, memória e GPU deve poder ser removida em tempo de compilação (`AGI_ENABLE_PROFILING=0` na configuração `Distribution`), compilando macros de escopo para `((void)0)`.

---

## 5. Minimalismo de Dependências e Reprodutibilidade

1. **Zero dependências externas sem justificativa técnica rigorosa:** A engine compila diretamente sobre C++20 padrão, Win32 e Direct3D 12 / DXGI. Qualquer biblioteca externa futura precisa demonstrar ganho técnico claro frente ao custo de manutenção, tempo de compilação e controle de memória.
2. **Determinismo de Testes e Benchmarks:** Simulações físicas utilizam passo fixo (`fixedDeltaTime = 1/120 s`), benchmarks utilizam sementes PRNG fixas (`0xA61E0200`) e renderização sintética opera em modo *offscreen* desacoplado do compositor do sistema operacional (DWM) e de VSync.
3. **Commits pequenos, auditáveis e verificados:** Nenhuma etapa avança quebrando testes existentes (`agi_tests`, `agi_tests_dist_strip` e smoke test do `agi_benchmarks`).

---

## 6. Classificação do Estado Atual (v0.2.0)

| Categoria | Status em v0.2.0 |
| :--- | :--- |
| **Funcionalidades Existentes** | Arena de upload multi-página segura contra overflow; fila de destruição diferida por fence D3D12; `CpuProfiler` RAII `thread_local`; `GpuFrameProfile` assíncrono via timestamps D3D12; `MemoryTracker` + `GraphicsMemoryStats` (DXGI VRAM + descriptors); `agi_benchmarks` com exportação JSON/CSV; builds `Debug`, `Release`, `Profiling`, `Distribution` + suporte opcional a LTO/PGO. |
| **Problemas Comprovados (Mantidos Intencionalmente na Baseline v0.2.0 para Otimização Guiada)** | Alocações de `std::vector` por par OBB-OBB na narrowphase; realocação de `std::unordered_map` e `std::vector` por substep no `PhysicsWorld`; broadphase $O(N^2)$; sincronização `syncToScene` $O(B \times E)$; recomputação redundante de `worldMatrix()` + `normalMatrix()` (inversa 4x4) duas vezes por entidade sombreada por frame. |
| **Hipóteses Técnicas** | Impacto relativo do *pointer chasing* (`shared_ptr<Mesh> -> unique_ptr<Impl>`) frente ao custo de validação do driver D3D12 por draw call após a eliminação do gargalo matemático de `Transform`. |
| **Propostas Futuras (v0.3.0+)** | Clipping poligonal em buffer fixo na stack; cache plano de contatos; índice esparso $O(1)$ em `Scene`/`PhysicsWorld`; matrizes TRS diretas cacheadas por frame; árvore espacial AABB/SAP; frustum culling, ordenação de estado e subalocação em `ID3D12Heap`. |
