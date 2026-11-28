# AGI Engine — Master Roadmap Integrado (`v0.2.1` $\rightarrow$ *The Northern Valley*)

**Status:** Plano Diretor de Engenharia de Longo Prazo (`v0.2.1 — Foundation Validation & Project Vision`)  
**Roadmap Granular de Curto Prazo (Preservado):** [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md)

> [!IMPORTANT]
> Este documento integra o plano tático de otimização orientada por dados ([PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md)) com a visão completa de 16 fases que conduz da fundação atual (`v0.2.1`) até a primeira demonstração sistêmica integrada (**Fase 14 — *Living Village***) e ao jogo demonstrador (**Fase 15 — *The Northern Valley***). **Nenhuma implementação da `v0.3.0` ou fases posteriores foi iniciada na `v0.2.1`.**

---

## 1. Arquitetura Evolutiva em 16 Fases

As setas indicam ordem preferencial de integração, não exigem implementar toda pesquisa anterior. Fase 13 é opcional; Fase 16 não bloqueia as demos. SIMD, GPU-driven, RT e bibliotecas por subsistema dependem de evidência, não do número da fase. A revisão atual não inicia gameplay nem a v0.3.0.

```mermaid
flowchart TD
    subgraph T1["Bloco I — Fundação Orientada a Dados & Física Escalável"]
        P1["1. Performance Foundation (v0.2.0 / v0.2.1)"]
        P2["2. Data-Oriented Core (v0.3.0+)"]
        P3["3. Scalable Physics (v0.4.0+)"]
        P4["4. Motion & Arcana Prototype"]
        P5["5. Parallel Runtime (v0.5.0+)"]
        P1 --> P2 --> P3 --> P4 --> P5
    end

    subgraph T2["Bloco II — Pipeline Audiovisual, Mundo & Termodinâmica"]
        P6["6. Modern Renderer"]
        P7["7. Animation Foundation"]
        P8["8. Terrain & World"]
        P9["9. Radiance & Weather"]
        P10["10. Elements & Resonance"]
        P5 --> P6 --> P7 --> P8 --> P9 --> P10
    end

    subgraph T3["Bloco III — Produção, Sociedade & Inteligência Local"]
        P11["11. Character Forge"]
        P12["12. Cognitive, Society & Identity"]
        P13["13. Generative Dialogue"]
        P10 --> P11 --> P12 --> P13
    end

    subgraph T4["Bloco IV — Integração Sistêmica, Jogo & Fronteira"]
        P14["14. Living Village (1ª Demo Integrada)"]
        P15["15. The Northern Valley"]
        P16["16. Advanced Research"]
        P12 --> P14 --> P15 --> P16
        P13 -. "opcional" .-> P14
    end
```

---

## 2. Alinhamento com o `PERFORMANCE_ROADMAP.md` Existente

O documento [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md) é um conjunto de propostas quantitativas a revalidar, subordinado aos [Quality Gates](QUALITY_GATES.md), e serve como detalhamento das próximas entregas imediatas de código, mapeando-se diretamente nas fases iniciais deste Master Roadmap:

| Ciclo no `PERFORMANCE_ROADMAP.md` | Correspondência no Master Roadmap | Escopo Técnico Principal |
| :--- | :--- | :--- |
| **`v0.2.0` / `v0.2.1`** (*Entregas históricas; aceitação independente pendente*) | **Fase 1 — Performance Foundation** | Profiler CPU com acumuladores atômicos, timestamps GPU assíncronos, telemetria de memória/VRAM, upload arena, suíte `agi_benchmarks` e baselines arquivadas; garantias limitadas pela auditoria. |
| **`v0.2.2`** (*Engineering Hardening; gates abertos no [encerramento](releases/v0.2.2_CLOSURE_REPORT.md)*) | **Fase 1 — Performance Foundation** (correções) | Falhas DX12 fail-closed e UINT64_MAX como remoção, profiler por epoch com bancos privados e acknowledgment, workloads matemáticos `_v2` observáveis e janela GPU completa. Nenhuma otimização. |
| **`v0.3.0`** (*Encerrada em 2026-11-28 com exceção explícita para o gate de cauda; [encerramento](releases/v0.3.0_CLOSURE_REPORT.md), seção 11; próxima, não iniciada: [v0.4](V0_4_SCALABLE_PHYSICS.md)*) | **Fase 2 — Data-Oriented Core** (Etapa inicial) | Zero alocações no hot path da física, matemática TRS direta + cache por frame e indexação $O(1)$ com handles geracionais. |
| **`v0.4.0`** | **Fase 3 — Scalable Physics** & base **Fase 6** | Broadphase espacial (BVH/SAP), frustum culling, ordenação de draws, subalocação `ID3D12Heap` e fila `COPY` assíncrona. |
| **`v0.5.0`** (*implementada, sem encerramento formal; [v0.5](V0_5_CHARACTER_AND_PLAYGROUND.md)*) | **Fase 4 — Motion & Arcana Prototype** (parte *Motion*) | Character controller cinemático por cápsula, câmeras de 1ª e 3ª pessoa, input por ações com controle, AGI Playground; contatos cinemático–dinâmico limitados no solver. |
| **`v0.5.0+`** (*numeração do plano de performance, anterior à decisão de entregar a Fase 4 como `v0.5.0`; segue pendente*) | **Fase 2 (SoA/SIMD)**, **Fase 5 (Parallel Runtime)** & **Fase 6 (GPU-Driven)** | Separação quente/frio SoA + SIMD `AVX2`, Job System *work-stealing* e submissão *bindless* / `ExecuteIndirect`. |

---

## 3. Detalhamento das 16 Fases

### Fase 1 — Performance Foundation (`v0.2.0` – `v0.2.1`)
- **Subsistemas:** `AGI Performance Lab`, base `AGI Core`, `AGI Render` inicial, `AGI Physics` inicial.
- **Escopo:** Instrumentação de baixo overhead (CPU `thread_local` com publicação atômica lock-free + timestamps assíncronos D3D12), rastreamento de heap/VRAM/descriptors, correção de lifetimes D3D12 em voo, suíte determinística `agi_benchmarks` e preservação imutável de baselines históricas.
- **Critério de Conclusão:** Suíte de testes e concorrência 100% verde em `Debug`, `Profiling`, `Release` e `Distribution`; baselines `v0.2.0` e `v0.2.1` arquivadas e auditadas. (**Status: entrega histórica em `v0.2.1`; aprovação independente condicionada às pendências da auditoria**). Testes verdes não encerram snapshot concorrente, falhas de fence/device removal ou validade dos benchmarks. Antes de promover a próxima release, cumprir [Quality Gates](QUALITY_GATES.md) e [plano de correção](audits/2026-11-27-engineering-audit.md). A `v0.2.2` endereça CPU-01/02, GPU-01/02 e BENCH-01/02; o que permanece aberto está no [encerramento da v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md).

### Fase 2 — Data-Oriented Core (`v0.3.0+`)
- **Subsistemas:** `AGI Core`, refatoração estrutural de dados em cena e matemática.
- **Escopo:** Eliminação de alocações dinâmicas em caminhos críticos, arenas lineares e *pools* tipados, identificadores geracionais estáveis $O(1)$, separação de dados quentes/frios (*SoA*), composição algébrica direta de transformações e primeiros kernels SIMD (`SSE4.2`/`AVX2`) para lotes de transformações e volumes delimitadores.
- **Critério Mensurável:** `0,0` alocações de heap por passo estacionário nos benchmarks de física/renderização; ganho expressivo comprovado nos workloads `math.transform_*`, `scene.find_entity_*` e `scene.physics_sync_*`.

### Fase 3 — Scalable Physics (`v0.4.0+`)
- **Subsistemas:** `AGI Physics`.
- **Escopo:** Estrutura de aceleração espacial dinâmica (BVH incremental com *fat AABBs* comparada experimentalmente contra Sweep-and-Prune), cache de AABBs estáticas/adormecidas, raycasting/sweeps em $O(\log N)$, *island splitting*, solver iterativo operando sobre arrays compactos `SolverBody` (`64 B`) e juntas/restrições mecânicas básicas (dobradiças, vínculos de distância, quebra por limite de impulso).
- **Critério Mensurável:** Escalabilidade sub-quadrática validada em `1.024–10.000` corpos rígidos dentro do orçamento de `120 Hz` sem instabilidade em pilhas altas.

### Fase 4 — Motion & Arcana Prototype
- **Subsistemas:** `AGI Motion`, protótipo sistêmico de `AGI Arcana`, integração com `AGI Physics`.
- **Escopo:** *Character controller* cinemático-físico robusto (cápsula varrida com resposta realista a inclinações, degraus, gelo, plataformas móveis e transferência de momento), câmeras de **primeira e terceira pessoa** com responsividade equivalente e bancada *graybox* de magias físicas composáveis (telecinese com massa real, impulsos vetoriais e campos gravitacionais locais).
- **Critério Mensurável:** Latência *input-to-motion* consistente, ausência de *snagging* em costuras geométricas e conservação estável de momento na interação personagem–objetos.
- **Status (`v0.5.0`):** a parte *Motion* está implementada e testada automaticamente ([v0.5](V0_5_CHARACTER_AND_PLAYGROUND.md)); gelo/materiais de superfície e a bancada de magias (*Arcana*: telecinese, gravidade local, antimagia) são a próxima milestone. Latência *input-to-motion* e sensação de movimento não foram medidas nem avaliadas por pessoa.

### Fase 5 — Parallel Runtime (`v0.5.0+`)
- **Subsistemas:** `AGI Core`, `AGI Performance Lab`.
- **Escopo:** *Job System* leve baseado em *work-stealing* dimensionado aos núcleos físicos da CPU, grafo explícito de tarefas por frame (sem locks ad-hoc), paralelização determinística de narrowphase/ilhas físicas, atualização de cena em lote e gravação multi-thread de listas de comandos Direct3D 12.
- **Critério Mensurável:** Escalonamento medido de `1` a $N$ núcleos físicos nos benchmarks pesados de física e submissão gráfica, com zero *data races* sob testes de estresse.

### Fase 6 — Modern Renderer
- **Subsistemas:** `AGI Render`.
- **Escopo:** Subalocação de VRAM via `ID3D12Heap` + `CreatePlacedResource` (eliminando o desperdício de alinhamento de `64 KB` em malhas pequenas), fila `COPY` assíncrona sem stalls, *frustum* e *hi-Z occlusion culling*, recursos *bindless* (`SM 6.6`), submissão *GPU-driven* (`ExecuteIndirect`) e sombreamento PBR enxuto fiel a materiais naturais nórdicos.
- **Critério Mensurável:** Suporte fluido a dezenas de milhares de instâncias visíveis com submissão de CPU inferior a `1 ms` e eliminação de *stalls* durante upload de recursos.

### Fase 7 — Animation Foundation
- **Subsistemas:** `AGI Animation`, acoplamento com `AGI Motion` e `AGI Render`.
- **Escopo:** Amostragem e *blending* esquelético em layout SoA + SIMD, *compute skinning* na GPU, *inertialization* para transições suaves, *foot/hand/look-at IK* adaptados a relevo acidentado e sincronização rigorosa entre animações de 1ª e 3ª pessoa.
- **Critério Mensurável:** Avaliação de centenas de esqueletos simultâneos dentro de fração sub-milissegundo do frame em CPU/GPU, sem deslize de pés (*foot sliding*).

### Fase 8 — Terrain & World
- **Subsistemas:** `AGI World`.
- **Escopo:** Terreno contínuo de grande escala (clipmaps/CDLOD em GPU) com texturização por bioma/inclinação/altitude, particionamento espacial em células hierárquicas, *streaming* assíncrono em background com orçamento fixo de I/O e memória, e formato binário compacto de persistência de deltas do mundo.
- **Critério Mensurável:** Travessia contínua em alta velocidade através de múltiplos quilômetros sem *frame spikes* (`P99` controlado) e salvamento/carregamento rápido de estado.

### Fase 9 — Radiance & Weather
- **Subsistemas:** `AGI Radiance`, `AGI Weather`.
- **Escopo:** Ciclo solar de alta latitude, sombras adaptativas de longo alcance, iluminação global híbrida em tempo real sem exigir RT (com extensão opcional `DXR`), céu/neblina volumétrica física e simulação meteorológica regional (vento orográfico, chuva, tempestades e nevascas com impacto direto em visibilidade e gameplay).
- **Critério Mensurável:** Preservação da identidade visual melancólica nórdica e da leitura de luminância (furtividade) entre perfis *Low*, *Medium*, *High* e *Ultra*.

### Fase 10 — Elements & Resonance
- **Subsistemas:** `AGI Elements`, `AGI Cryosphere`, `AGI Hydrology`, `AGI Resonance`.
- **Escopo:** Campos sistêmicos acoplados de calor, umidade, combustão e condução elétrica; acumulação, derretimento e deformação persistente de neve e formação de gelo; rios com correnteza física e empuxo; síntese/propagação acústica baseada em materiais e geometria alimentando tanto o mix de áudio quanto a percepção auditiva de IA.
- **Critério Mensurável:** Orçamento estrito e limitado por frame via atualização esparsa (*active tiles* / LOD sistêmico), validado em tempestades e incêndios localizados.

### Fase 11 — Character Forge
- **Subsistemas:** `AGI Forge`.
- **Escopo:** Ferramental *offline*/editor para geração paramétrica de variações anatômicas naturais, rostos críveis, roupas em camadas e adereços rurais nórdicos, geração automática de LODs/colisores e fluxo obrigatório de **inspeção, curadoria e aprovação humana** antes da exportação para o runtime.
- **Critério Mensurável:** Geração reprodutível por semente + parâmetros, zero geração descontrolada em tempo de carga e conformidade de memória por arquétipo de personagem.

### Fase 12 — Cognitive, Society & Identity
- **Subsistemas:** `AGI Cognitive`, `AGI Society`, `AGI Identity`, `AGI Encounter`, `AGI Narrative`, `AGI Combat`.
- **Escopo:** Combate completo corpo a corpo/distância com paridade 1ª/3ª pessoa; *Utility AI* orientada a dados com personalidade, emoções e memória episódica; simulação socioeconômica multirresolução (produção, consumo, estoque, famílias, facções e rotinas); encontros sistêmicos multi-abordagem; narrativas híbridas; e reputação/identidade comportamental multidimensional baseada em testemunhos.
- **Critério Mensurável:** Simulação contínua de centenas de cidadãos em múltiplos níveis de LOD sistêmico dentro de orçamento inferior a `1–2 ms` de CPU por frame.

### Fase 13 — Generative Dialogue
- **Subsistemas:** `AGI Cognitive` (camada linguística local opcional).
- **Escopo:** Integração *offline* opcional de modelo de linguagem compacto quantizado para realização de diálogos contextuais não-críticos, condicionado estritamente aos fatos estruturados de `AGI Cognitive`/`AGI Society`/`AGI Identity`, decodificação restrita por gramática/esquema, fallback determinístico instantâneo e **zero autoridade direta sobre o estado do mundo**.
- **Critério Mensurável:** Teto rígido de VRAM e CPU/GPU sem degradar o *frame pacing* (`P99`), zero alucinação capaz de corromper missões ou inventários e operação 100% funcional mesmo com o módulo generativo desativado.

### Fase 14 — Living Village (*Primeira Demonstração Integrada*)
- **Subsistemas:** Todos os subsistemas principais operando em conjunto em escala de vila.
- **Escopo:** Construção da **primeira demonstração vertical e sistêmica completa**: uma pequena vila nórdica funcional e seus arredores imediatos (rio, ponte, floresta, encosta nevada), povoada por NPCs autônomos com famílias e ofícios reais, microeconomia viva de recursos, ciclo climático completo (incluindo chuva, gelo e nevasca), interações físicas/elementais/acústicas, múltiplos caminhos para resolver conflitos (combate, magia, ferramentas, furtividade, diplomacia) e persistência duradoura de consequências ao longo de dias simulados.
- **Critério de Aceitação (Gate para Fase 15):** Estabilidade de longa duração (horas de simulação contínua sem colapso econômico, sem vazamentos de memória e dentro das metas de *frame time* em hardware alvo) e validação prática da diversão/responsividade.

### Fase 15 — The Northern Valley (*Jogo Demonstrador*)
- **Subsistemas:** Escala regional completa + polimento de produção.
- **Escopo:** Expansão da arquitetura validada em *Living Village* para o vale aberto completo de *The Northern Valley*, interligando múltiplos assentamentos, rotas comerciais, ruínas antigas, ecossistemas selvagens, facções em tensão e arcos narrativos artesanais + emergentes, mantendo rigor absoluto de performance e acabamento artístico.
- **Critério de Aceitação:** Experiência completa, coesa, *offline* e reproduzível em múltiplos perfis de hardware.

### Fase 16 — Advanced Research
- **Subsistemas:** `AGI Arcana` (fronteira), `AGI Resonance` (ondas), `AGI Radiance`, `AGI Performance Lab`.
- **Escopo:** Trilha dedicada de pesquisa de longo prazo desacopada do caminho crítico da Fase 14/15: mecânicas arcanas temporais e espaciais avançadas (bolhas de dilatação temporal local, reversão seletiva de histórico causal, topologias não-euclidianas/portais), difração acústica avançada, transições termomecânicas complexas e otimizações microarquiteturais de próxima geração (PGO de mundo aberto, novos conjuntos SIMD/GPU).

---

## 4. Agent Skills: especializações atuais e futuras

O conhecimento operacional de cada área vive em [`.agents/skills/`](../.agents/README.md).
Uma skill só é escrita para um sistema que **existe no código**: ela registra
contratos, invariantes e erros já observados, e não há o que registrar antes da
entrega. A lista abaixo reserva os nomes e diz o que precisa existir primeiro;
nenhuma dessas skills futuras foi criada.

**Existentes (v0.5.3):** `agi-cpp-engineering`, `agi-physics`, `agi-rendering`,
`agi-performance`, `agi-responsive-gameplay`, `agi-testing`, `agi-assets`,
`agi-delivery`.

| Skill futura | Fase | Criar quando existir no código |
| :--- | :---: | :--- |
| `agi-arcana` | 4 | A bancada de magias físicas (telecinese, gravidade local, antimagia). Até lá os pontos de extensão estão em [Arcana Readiness](ARCANA_READINESS.md) e em `agi-physics` |
| `agi-parallel-runtime` | 5 | Job system e grafo de tarefas por frame; pré-requisito: [ADR 0002](adr/0002-profiler-publication.md) |
| `agi-animation` | 7 | Esqueleto, blending e IK |
| `agi-world-streaming` | 8 | Terreno contínuo, células, streaming e persistência de deltas |
| `agi-radiance-weather` | 9 | Ciclo solar, iluminação global e clima regional |
| `agi-elements` | 10 | Campos de calor, umidade, combustão, neve, água e acústica |
| `agi-forge` | 11 | Geração paramétrica de personagens com curadoria e aprovação humana |
| `agi-combat` | 12 | Combate corpo a corpo e à distância com paridade 1ª/3ª pessoa |
| `agi-society-cognition` | 12 | Utility AI, rotinas, economia, reputação |
| `agi-dialogue` | 13 | Diálogo generativo local (fase opcional) |

Evoluções previstas das skills atuais, sem skill nova: juntas e restrições
(Fase 3) entram em `agi-physics`; culling por oclusão, instancing e submissão
GPU-driven (Fase 6) entram em `agi-rendering`, que se divide quando deixar de
caber em um `SKILL.md` conciso.

---

## 5. Documentos Relacionados

- [Game Design — *The Northern Valley* (`vision/GAME_DESIGN.md`)](vision/GAME_DESIGN.md)
- [Visão Técnica e Subsistemas (`vision/TECHNICAL_VISION.md`)](vision/TECHNICAL_VISION.md)
- [Roadmap Curto Prazo de Performance (`PERFORMANCE_ROADMAP.md`)](PERFORMANCE_ROADMAP.md)
- [Backlog de Pesquisa (`RESEARCH_BACKLOG.md`)](RESEARCH_BACKLOG.md)
