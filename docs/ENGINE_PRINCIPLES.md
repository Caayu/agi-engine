# AGI Engine — Pilares Oficiais, Princípios de Engenharia e Qualidade

**Estado do repositório de referência:** `v0.5.3` + infraestrutura *Agent Skills* e input por eventos (`2abbbf9` na `main`)  
**Visão arquitetural e subsistemas:** [vision/TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md) · **Visão de produto:** [vision/GAME_DESIGN.md](vision/GAME_DESIGN.md) · **Sequência de evolução:** [MASTER_ROADMAP.md](MASTER_ROADMAP.md)

Este documento consolida os **pilares oficiais inegociáveis**, a **filosofia operacional de desenvolvimento**, as **regras de engenharia, performance, latência e compressão** e os **critérios transversais Anti-Slop** que governam a **AGI Engine** e o RPG de mundo aberto em desenvolvimento (*The Northern Valley*, título provisório).

---

## 1. Pilares Oficiais Inegociáveis

Estes dezessete pilares unificam as diretrizes criativas, científicas e de engenharia do projeto, eliminando redundâncias entre documentos.

### 1.1. Experiência, Resposta e Fluidez
1. **Gameplay First:** O desenvolvimento existe para produzir uma experiência interessante de jogar. Tecnologia sem necessidade concreta não deve bloquear funcionalidades jogáveis.
2. **Responsiveness First:** Comandos válidos não devem desaparecer, repetir involuntariamente ou esperar mais que o necessário. O jogador recebe feedback imediato; peso e *timing* intencionais de gameplay devem ser rigorosamente distinguidos de atraso técnico.
3. **Fluidity by Design:** Fluidez é propriedade arquitetônica: *frame pacing* estável, simulação em passo fixo (`120 Hz`) com interpolação visual apropriada, controle de latência, consistência de regras entre taxas de quadros, navegação fluida de menus e ausência de bloqueios desnecessários.

### 1.2. Eficiência, Qualidade Percebida e Densidade
4. **Performance by Design:** Escolher desde o início algoritmos, estruturas espaciais e layouts de memória com a complexidade certa para o mundo real do jogo. Otimizações complexas exigem evidência medida; pequenas funcionalidades não disparam campanhas massivas de benchmark.
5. **Maximum Perceived Quality:** Maximizar a qualidade efetivamente percebida pelo jogador, priorizando recursos que contribuem de forma observável para imagem, som, interação física, atmosfera e sensação tátil.
6. **Minimum Computational Waste:** Evitar trabalho redundante, processamento irrelevante, transferências desnecessárias, alocações recorrentes no *hot path* e simulações sem contribuição observável — sem sacrificar coerência nem persistência do mundo.
7. **Maximum Content Density — Minimum Storage Footprint:** Maximizar a quantidade, diversidade e qualidade perceptível do conteúdo minimizando armazenamento em disco, redundância e transferências desnecessárias (`AGI Compression Lab`), buscando um RPG de mundo aberto compacto sem comprometer qualidade visual, sonora, mecânica ou *frame time*.

### 1.3. Mundo, Liberdade e Identidade de RPG
8. **World Coherence:** O mundo deve possuir causalidade física, ambiental, histórica, econômica e social perceptível.
9. **Player Freedom:** Permitir abordagens distintas sem impor criatividade artificial. Combate convencional deve ser plenamente satisfatório; furtividade, diplomacia, investigação, exploração e interações sistêmicas constituem possibilidades reais.
10. **Organic Progression:** O personagem evolui pelas experiências e atividades significativas que realiza, sem depender exclusivamente de classes rígidas.
11. **Systemic Gameplay:** Mecânicas interagem por regras e propriedades materiais compartilhadas, evitando soluções exclusivamente roteirizadas caso a caso.
12. **Persistent Identity:** Ações, relacionamentos, reputação situada e consequências formam uma identidade duradoura em um mundo não-onisciente.

### 1.4. Autoria, Escala e Integridade
13. **Human Creative Direction:** Direção artística, narrativa, valores de jogo, escopo de milestones e decisões definitivas de design pertencem exclusivamente ao responsável humano pelo projeto.
14. **Mathematical Assisted Authorship:** Ciência, matemática e algoritmos atuam como ferramentas de criação, variação e experimentação em desenvolvimento sobre um mundo final fixo, autoral e persistente.
15. **Architectural Monumentality:** Explorar escala arquitetônica e natural — verticalidade, contraste entre espaços íntimos e ancestrais, perspectiva, luz, neblina e acústica — como elemento central de imersão.
16. **Historical Layering:** Estruturas e regiões devem transmitir períodos históricos distintos: função original, civilização construtora, abandono, reocupação, reformas, danos e materiais de épocas diferentes.
17. **Anti-Slop:** Rejeitar conteúdo genérico, complexidade ornamental, código redundante, documentos concorrentes, resultados inventados e decisões sem intenção. Não se promete ausência absoluta de defeitos; estabelecem-se procedimentos objetivos para detectá-los, revisá-los e corrigi-los (Seção 7).

---

## Aprovação de gameplay — princípio obrigatório

Decisão do responsável pelo projeto, 2026-11-30.

**Testes automatizados aprovados são necessários, mas não suficientes para a
aprovação de funcionalidades de gameplay.** Toda funcionalidade de gameplay deverá
passar pela validação manual do responsável pelo projeto no executável real. A IA
não possui autoridade para substituir essa aprovação.

Não se declara uma funcionalidade aprovada apenas porque o código compila, todos
os testes passam, não há erros de GPU, os benchmarks são bons, a implementação
está integrada à `main` ou as capturas automatizadas parecem corretas. Uma
reprovação humana explícita prevalece sobre esses indicadores.

Primeiro caso: a [gravidade lateral](GRAVITY_LATERAL_STATUS.md), implementada,
integrada, com testes aprovados e **reprovada**.

---

## 2. Filosofia Operacional de Desenvolvimento

O projeto evolui por **entregas pequenas, integradas e experimentáveis**. A prioridade imediata após a fundação tecnológica (`v0.1`–`v0.5.3`) é construir um **RPG funcional** (`v0.6.x` *RPG Foundation* $\rightarrow$ `v0.7.x` *First Playable*), evitando desenvolver eternamente a engine antes do jogo.

- **Funcionalidades antes de refinamentos especulativos:** arquitetura suficiente para a necessidade concreta atual; abstração apenas quando justificada por uso real.
- **Testes proporcionais ao risco:** desde suítes focadas de subsistema e níveis *headless* até os quatro perfis + ASan + validação D3D12 em fechamentos (ver [QUALITY_GATES.md](QUALITY_GATES.md)).
- **Reutilização e simplicidade nos caminhos críticos:** reaproveitar sistemas existentes (`SlotMap`, `PhysicsWorld`, `SceneManifest`, `InputMap`, `CharacterController`), evitar reimplementação de lógica, *frameworks* internos ornamentais e dependências externas sem justificativa rigorosa.
- **Jogo sempre executável:** manter os alvos interativos (`agi_playground`, `agi_village` e futuros alvos do jogo) compiláveis e experimentáveis durante a evolução.
- **Documentação operacional e proporcional:** registrar limitações explicitamente, sem confundir rigor profissional com burocracia documental.

---

## 3. Evidência Mensurável e Integridade Científica

1. **Nenhuma otimização complexa sem baseline reproduzível:** alterações motivadas por performance partem de medição controlada em `agi_benchmarks` ou dos profilers de CPU/GPU/Memória, preservando intactas as baselines históricas ([BENCHMARK_METHODOLOGY.md](BENCHMARK_METHODOLOGY.md)).
2. **Proibição de manipulação de benchmarks:** sementes, carga de trabalho, qualidade e aquecimento jamais são adulterados para fabricar ganhos. Oportunidades que não cabem na entrega atual entram em [PERFORMANCE_BACKLOG.md](PERFORMANCE_BACKLOG.md) com medição e hipótese.
3. **Separação explícita do estado epistêmico:** toda documentação e handoff distingue rigorosamente:
   - **Implementado & Medido:** código existente no repositório e números lidos diretamente dos contadores (sempre com commit, cena, perfil e hardware).
   - **Estimativas / Extrapolações:** projeções aritméticas derivadas de microbenchmarks isolados.
   - **Problemas Comprovados:** defeitos ou gargalos demonstrados no código e reproduzidos em teste ou medição.
   - **Hipóteses Técnicas:** explicações ou abordagens experimentais pendentes de validação empírica.
   - **Propostas / Decisões Abertas:** evoluções planejadas ou escolhas criativas aguardando aprovação humana.

---

## 4. Disciplina de Memória, Dados, Concorrência e GPU

1. **Simpatia mecânica e dados contíguos:** o layout de memória precede micro-otimizações aritméticas. Preferir vetores densos, separação quente/frio quando medida como benéfica e handles geracionais estáveis $O(1)$ (`EntityHandle`, `BodyHandle`; [ADR 0003](adr/0003-generational-slot-storage.md)). Ponteiros e referências para elementos internos expiram com crescimento ou remoção.
2. **Zero alocações recorrentes no *hot path*:** o passo estacionário de física e a preparação/submissão por frame tendem a zero chamadas ao alocador global (`malloc`/`new`), usando *scratch buffers* com capacidade provada e arenas lineares por frame em voo (`FrameUploadArena` alinhada em `256 B`, falhando fechado com `gpuAddress == 0`). Zero reportado em `Distribution` indica contador compilado fora, não prova de zero alocações.
3. **Lifetime governado por fences D3D12:** nenhum recurso GPU, PSO, Root Signature ou descritor `SHADER_VISIBLE` é reciclado antes da conclusão confirmada de `ID3D12Fence` ([GPU_LIFETIME.md](GPU_LIFETIME.md)). *Device removal* (`UINT64_MAX`) jamais é confundido com conclusão de fence.
4. **Concorrência explícita e pipelines desacoplados:** cena, física e renderer operam hoje sob uma thread coordenadora com `kFrameCount = 2` frames em voo, sem `waitForGpuIdle()` em execução contínua. O `CpuProfiler` publica bancos privados por *epoch* ([ADR 0002](adr/0002-profiler-publication.md)); *workers* futuros de um *Job System* exigirão escopos fechados antes da coleta e validação adversarial prévia.
5. **Autonomia 100% offline e determinismo:** C++20 padrão + Win32 + Direct3D 12 explícito, passo físico fixo (`1/120 s`), sementes determinísticas em testes/benchmarks e execução integralmente *offline* sem dependência de serviços externos.

---

## 5. Hardware de Referência, Resolução, Latência e Performance Lab

### 5.1. Hardware Atual de Referência e Metas Aspiracionais
- **Máquina de referência:** `AMD Ryzen 7 5800X` · `AMD Radeon RX 7700 XT (12 GB VRAM)` · `32 GB RAM`.
- **Objetivo aspiracional de longo prazo:** saída em **4K a 120 FPS reais** (`~8,33 ms/frame`), **sem *frame generation***, com *frame pacing* estável, baixa latência e qualidade visual competitiva.
- **Meta intermediária plausível:** **1440p a 120 FPS reais**.
- Estas metas orientam decisões arquitetônicas e orçamentos de cena; **não constituem garantia antecipada** nem podem ser declaradas a partir de cenas sintéticas ou microbenchmarks isolados.

### 5.2. Taxonomia Obrigatória de Resolução e Reconstrução
Toda medição ou relato visual deve diferenciar explicitamente:
- **Resolução nativa:** renderização integral dos passes na resolução final de saída sem reconstrução espacial/temporal.
- **Resolução interna:** grade efetiva em que sombreamento/geometria primária são amostrados antes de reconstrução.
- **Resolução de saída:** sinal final entregue ao *swapchain*/display.
- **Reconstrução temporal:** acumulação de amostras entre frames para reconstruir detalhe de saída superior à resolução interna.
- **Resolução dinâmica (DRS):** ajuste contínuo da resolução interna para sustentar orçamento de *frame time*.
- **Frame generation:** interpolação/extrapolação de quadros sintéticos (fora da meta de `120 FPS` reais da AGI).

**Regra de integridade:** jamais apresentar resolução reconstruída ou dinâmica como resolução nativa.

### 5.3. Latência e Níveis Proporcionais do `AGI Performance Lab`
- **Cadeia de latência (investigação futura):** distinguir *input-to-motion* (evento até resposta no estado simulado), *input-to-frame* (evento até frame preparado na CPU/GPU), *frame time*, fila de apresentação e *input-to-photon* (somente quando houver instrumentação física externa). Uma meta interna de `~16,7 ms` de *input-to-frame* a `120 Hz` é **proposta investigativa**, não resultado medido nem latência total de ponta a ponta.
- **Níveis de validação (organização proposta para o `AGI Performance Lab`, ainda não formalizada como flags independentes de CLI):**
  1. **Quick:** feedback rápido e focado durante implementação diária.
  2. **Validation:** comparação A/B direcionada nos workloads afetados pela mudança.
  3. **Release:** campanha representativa com controle A/A e estacionariedade quando exigida por fechamento de milestone.
- **Exceção histórica preservada:** o gate de cauda `P95/P99` permanece formalmente adiado desde o encerramento da `v0.3.0` por decisão explícita do responsável (2026-11-28; ver [QUALITY_GATES.md](QUALITY_GATES.md)) e não deve ser declarado aprovado até campanha dedicada.

---

## 6. Densidade de Conteúdo e Princípios do `AGI Compression Lab`

Como linha de engenharia pós-*First Playable* (amadurecida em *Production Readiness*), a compressão segue contratos estritos:

1. **Separação em três estágios:** preservar intocados os **assets originais de autoria**, separando-os dos pacotes de **distribuição** (disco/download/atualizações diferenciais) e das representações de **runtime** (RAM/VRAM prontas para GPU/DSP/física).
2. **Lossless vs. Perceptual sem ambiguidade:** compressão *lossless* exige validação automatizada de reconstrução bit-exata; compressão *perceptual* (texturas BCn/UASTC, áudio Opus, quantização adaptativa de malhas/animações) exige métricas objetivas apropriadas **e** revisão humana em condições representativas de jogo, sem reduzir resolução indiscriminadamente nem degradar conteúdo aprovado.
3. **Zero *stalls* e equilíbrio de recursos:** descompressão não pode introduzir *hitches* no gameplay nem trocar economia de disco por explosão de CPU, GPU ou RAM. Preservar o mundo fixo e autoral, empregando compartilhamento de geometria/materiais e reconstrução matemática determinística onde houver ganho medido.
4. **Protocolo de medição separada:** registrar individualmente tamanho de download, tamanho instalado, tamanho por asset, RAM, VRAM, velocidade de descompressão, latência de streaming, *frame time*, qualidade perceptível, integridade e tamanho de atualizações.
5. **Meta aspiracional:** investigar a viabilidade de um RPG denso e visualmente rico com instalação **inferior a 20 GB** — diretriz de pesquisa, não compromisso rígido antes de conhecer o volume real de conteúdo.

---

## 7. Critérios Transversais Anti-Slop e Procedimentos de Controle

| Domínio | O que é rejeitado (*Anti-Slop*) | Procedimento de detecção, revisão e correção |
| :--- | :--- | :--- |
| **Código** | Duplicação de lógica, abstrações ornamentais sem segundo uso real, comentários óbvios/redundantes, APIs inventadas, tratamento superficial de erros (`HRESULT`/limites ignorados) e caminhos divergentes desnecessários (ex.: carregador de teste diferente do carregador de jogo). | Revisão de diff contra `agi-cpp-engineering`, compilação limpa nos 4 perfis, ASan, validação D3D12 e unificação de caminhos (lição da `v0.5.3` em `SceneManifest`). |
| **Arte** | Assets genéricos sem intenção, repetição visual mecânica, materiais/formas fisicamente incoerentes, excesso de ornamentos, misturas culturais arbitrárias e substituição ou aprovação automática por agentes. | Fluxo humano obrigatório de 8 estágios (`Placeholder` $\rightarrow$ `Game ready`), `agi_village_collision_tests` para aderência física-visual e registro explícito de referências e motivos de rejeição. |
| **Narrativa** | Diálogos genéricos, NPCs sem motivação concreta, conflitos sem causalidade material/social, exposição artificial, escolhas falsas e volume inflado em detrimento de profundidade. | Revisão humana autoral contra o cânone da *World Bible*, causalidade verificada nos sistemas de reputação/conhecimento limitado e *fallback* determinístico sem alucinação de LLM. |
| **Tecnologia** | *Buzzwords* sem implementação, benchmarks enganosos, promessas de FPS/resolução sem evidência, hipóteses descritas no indicativo como fatos e pesquisas desconectadas do jogo. | Controle A/A, oráculos escalares de referência, separação epistêmica obrigatória em handoffs (`agi-delivery`) e critérios explícitos de descarte em [RESEARCH_BACKLOG.md](RESEARCH_BACKLOG.md). |
| **Documentação** | Repetição entre arquivos, múltiplas fontes canônicas concorrentes, listas gigantes sem prioridade, funcionalidades futuras descritas como existentes e relatórios prolixos onde uma tabela resolve. | Hierarquia de autoridade em [README.md](README.md), verificador `.agents/check-skills.ps1`, preservação de registros históricos e erratas datadas. |

---

## 8. Registro Histórico: Classificação na `v0.2.1` e `v0.3.0` (Preservado)

> [!NOTE]
> A tabela abaixo preserva o retrato histórico registrado na `v0.2.1` e atualizado no fechamento da `v0.3.0`. Para o estado implementado em `v0.5.3` (`2abbbf9`), consulte [ARCHITECTURE.md](ARCHITECTURE.md) e [MASTER_ROADMAP.md](MASTER_ROADMAP.md).

| Categoria | Status histórico em `v0.2.1` |
| :--- | :--- |
| **Funcionalidades Existentes (`v0.2.1`)** | Arena de upload multi-página segura contra overflow; fila de destruição diferida por fence D3D12; `CpuProfiler` RAII (substituído por publicação por *epoch* na `v0.2.2`, [ADR 0002](adr/0002-profiler-publication.md)); `GpuFrameProfile` assíncrono via timestamps D3D12; `MemoryTracker` + `GraphicsMemoryStats`; `agi_benchmarks` com baselines `v0.2.0` e `v0.2.1` arquivadas; builds `Debug`, `Release`, `Profiling`, `Distribution` + LTO/PGO opcional. |
| **Problemas Comprovados na época (Alvo `v0.3.0+`)** | Alocações de `std::vector` por par OBB-OBB na narrowphase; realocação de `std::unordered_map` e `std::vector` por substep no `PhysicsWorld`; broadphase $O(N^2)$; sincronização `syncToScene` $O(B \times E)$; recomputação redundante de `worldMatrix()` + `normalMatrix()` duas vezes por entidade sombreada por frame. |
| **Hipóteses Técnicas (`v0.2.1`)** | Percentual exato de ociosidade das unidades de execução da GPU (dependente de captura PIX/RGP) e peso relativo de bindings do driver D3D12 após eliminação do gargalo matricial em `Transform`. |

**Atualização histórica `v0.3.0`–`v0.5.3`:** Na `v0.3.0` foram resolvidos com evidência as alocações no *hot path* da física (`0` em regime estacionário), `syncToScene` orientada a mudanças, handles geracionais $O(1)$ e cálculo/upload único de TRS por objeto por frame ([encerramento v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md)). Na `v0.4.0`, a broadphase $O(N^2)$ foi substituída por árvores AABB dinâmicas ([ADR 0007](adr/0007-dynamic-aabb-tree-broadphase.md)). Entre `v0.5.0` e `v0.5.3` entraram `CharacterController`, câmeras 1P/3P, sono por ilhas, pipeline `glTF`/`SceneManifest`, *frustum culling*, sombras alinhadas a texel, vilarejo explorável (`agi_village`), `CollisionDebugView`, as 8 *Agent Skills* e a captura de bordas de input por eventos (`0c46522`).
