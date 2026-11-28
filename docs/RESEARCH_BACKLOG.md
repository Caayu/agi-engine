# AGI Engine — Backlog de Pesquisa e Experimentação (`RESEARCH_BACKLOG.md`)

**Status:** Registro Vivo de P&D (atualizado na consolidação do Master Roadmap sobre `v0.5.3` / `2abbbf9`)  
**Governança:** Nenhuma hipótese abaixo entra no runtime principal sem protótipo isolado e validação empírica no `AGI Performance Lab` (ver [ENGINE_PRINCIPLES.md](ENGINE_PRINCIPLES.md) e [MASTER_ROADMAP.md](MASTER_ROADMAP.md)).

---

## 1. Papel do Backlog de Pesquisa

Os números deste backlog são **metas experimentais**, não medições nem
compromissos simultaneamente demonstrados. Cada experimento deve registrar
hipótese, alternativa simples, workload, qualidade, hardware, erro e critério
de descarte. Aprovar resultado exige os [Quality Gates](QUALITY_GATES.md).

Construir um RPG sistêmico *offline* de mundo aberto (*The Northern Valley*) combina problemas clássicos de engenharia (alocadores lineares, tabelas esparsas, culling, bindless D3D12) com **questões abertas de pesquisa aplicada** onde o custo computacional, o determinismo ou a estabilidade sistêmica não são triviais. Este documento isola essas frentes de investigação para impedir que experimentos prematuros contaminem a base de produção.

---

## 2. Curto Prazo — Fundação, Física e Observabilidade (Fases 1 a 5)

### `RES-11` — Publicação coerente de telemetria antes de jobs

> **Status (`v0.2.2`):** publicação por *epoch* com bancos privados implementada ([ADR 0002](adr/0002-profiler-publication.md)). A suíte adversarial com *workers* reais de um *Job System* permanece pré-requisito antes de paralelizar subsistemas na `v0.8.x`.

- **Problema confirmado:** atomics por campo removem a race original, mas não
  publicam uma amostra indivisível nem associam frames corretamente sob coleta
  concorrente. O loop begin/end pode perder contribuições.
- **Proposta:** bancos privados com ownership/ack por epoch ou fila SPSC limitada;
  ver [ADR 0002](adr/0002-profiler-publication.md), ainda proposto.
- **Experimento:** adversário determinístico entre cada etapa de publicação,
  produtor preemptado, recursão mútua, threads efêmeras e consumidor atrasado.
- **Aceitação:** nenhuma leitura/escrita concorrente de payload comum, tuplas
  coerentes, atribuição e perda explicitamente contabilizadas, sem mutex global
  por escopo após registro. Medir overhead e memória antes de escolher bancos.
- **Dependência:** bloqueia Job System instrumentado; não requer implementá-lo agora.

### `RES-01` — Validação por Timeline da Ocupação CPU–GPU e Escalonamento de Clock
- **Subsistemas:** `AGI Performance Lab`, `AGI Render`
- **Fase Alvo:** Transição Fase 1 $\rightarrow$ Fase 2 / Fase 6
- **Pergunta / Hipótese:** Qual fração do intervalo entre submissões (`~662 µs` CPU vs `~172 µs` GPU intra-command-list em `1.500` entidades) corresponde a ociosidade real das unidades computacionais da GPU versus latência da fila WDDM e redução automática de clock (*downclocking* P-state/GFXCLK em cargas curtas)?
- **Metodologia Experimental:** Parear `ID3D12CommandQueue::GetClockCalibration` com capturas *PIX Timing Capture* / *Radeon GPU Profiler* em cenas crescentes (`256`, `1.500`, `10.000` objetos).
- **Critério de Aceitação:** Metodologia documentada capaz de distinguir *queue starvation* real de artefatos de gerenciamento dinâmico de energia da GPU.

### `RES-02` — Ponto de Cruzamento entre BVH Dinâmica e Sweep-and-Prune (SAP)
> **Status (`v0.4.0`):** resolvido e entregue com duas `DynamicAabbTree` + `BroadphaseMode::Auto` abaixo de `256` corpos ([ADR 0007](adr/0007-dynamic-aabb-tree-broadphase.md)); oportunidades residuais registradas em [PERFORMANCE_BACKLOG.md](PERFORMANCE_BACKLOG.md).
- **Subsistemas:** `AGI Physics`, `AGI Performance Lab`
- **Fase Alvo:** Fase 3 (*Scalable Physics*, `v0.4.0`)
- **Pergunta / Hipótese:** Em cenas típicas de RPG onde `70%–90%` dos colisores são estáticos ou adormecidos (rochas, construções, mobília em repouso) e `10%–30%` movem-se ativamente, qual estrutura entrega menor `P95` combinando atualização incremental + *raycasts* de câmera/combate/IA: uma **BVH dinâmica dual** (árvore estática + árvore ativa com *fat AABBs*) ou **Sweep-and-Prune multi-box**?
- **Metodologia Experimental:** Benchmark comparativo no `agi_benchmarks` com três distribuições espaciais realistas (vila densa, floresta esparsa, avalanche/colapso de pilha) medindo simultaneamente passo de colisão e lote de `1.000` raycasts.
- **Critério de Aceitação / Descarte:** A estrutura vencedora deve sustentar `1.024` corpos em `< 80 µs` e `1.000` raycasts em `< 150 µs` com `0` alocações de heap em regime estacionário.

### `RES-03` — Paralelização Determinística do Solver 6-DOF (Ilhas vs Colorização de Grafo SIMD)
- **Subsistemas:** `AGI Physics`, `AGI Core`
- **Fase Alvo:** Fase 3 & Fase 5 (*Parallel Runtime*)
- **Pergunta / Hipótese:** Para pilhas acopladas grandes (uma única ilha conectada com `> 300` contatos, onde *island splitting* puro não paraleliza intra-ilha), a **colorização de grafo de restrições + blocos SIMD de 4/8 contatos** justifica sua complexidade frente ao solver sequencial por ilha sobre `SolverBody` compacto (`64 B`)?
- **Risco Técnico:** Perda de determinismo por ordem de execução de threads ou degradação de convergência Jacobi vs Gauss-Seidel.
- **Critério de Aceitação / Descarte:** Só adotar paralelismo intra-ilha se mantiver determinismo bit-a-bit sob mesma semente e reduzir o tempo de uma ilha única de `500` contatos em `>= 2,0×` em `8` núcleos sem aumentar penetração residual.

---

## 3. Médio Prazo — Renderização, Clima, Termodinâmica e Acústica (Fases 6 a 11)

### `RES-12` — Iluminação e sombras adaptativas eficientes (AARF como hipótese)

- **Pergunta:** alocar resolução e frequência de atualização segundo erro
  perceptual/temporal melhora a atmosfera sem instabilidade, vazamentos ou
  mudanças nas regras de furtividade? AARF é um rótulo de investigação do
  projeto; especificação, algoritmo e referência bibliográfica ainda abertos.
- **Alternativa simples:** shadow mapping raster com cascatas/PCF e probes
  estáveis. Comparar separadamente distribuição de resolução, atualização
  temporal e técnica de GI; não pressupor que uma solução resolve todas.
- **Cenas:** sol baixo sobre floresta e neve, interior junto a janela, fogueira
  móvel, chuva/neblina, câmera rápida e objetos telecinéticos.
- **Métricas:** GPU P50/P95/P99, VRAM, draw/dispatch count, erro de luminância,
  shimmering/ghosting, manutenção de silhuetas e visibilidade para IA.
- **Aceitação:** ganho medido contra alternativa simples sob qualidade equivalente,
  sem artefato severo na revisão visual e sem ultrapassar o orçamento conjunto
  da cena. Não exigir RT. Descartar se complexidade ou instabilidade superar ganho.
- **Dependência:** timestamps completos e timeline confiável antes da comparação;
  integração apenas após protótipo isolado e ADR. Upscaling/reconstrução temporal
  é investigação separada, com latência, ghosting e qualidade reportados.

### `RES-13` — Campos de força, artefatos demoníacos de antimagia e coerência física

- **Decisão criativa aprovada:** a antimagia é poder raro restrito a **artefatos demoníacos** (três conceitos de espadas: **Anulação**, **Reflexão** e **Absorção**), não uma escola convencional aprendível.
- **Pergunta técnica (`v0.6.0`):** como compor gravidade vetorial local, telecinese, magia em armas e as três operações de antimagia preservando energia limitada, estabilidade de contatos e legibilidade?
- **Pré-condições:** direção de suporte sem eixo `+Y` fixo, vetor `gravityOverride` por corpo, `CharacterController::jump` usando `gravity()`, despertar por alteração de campo e forças reaplicadas por tick ([ARCANA_READINESS.md](ARCANA_READINESS.md)).
- **Regras propostas a experimentar:** (1) *Anulação* encerra efeitos mágicos ativos elegíveis sem reverter consequências físicas já produzidas (queda gravitacional, calor já transferido); (2) *Reflexão* redireciona manifestações elegíveis preservando atribuição e impedindo loops infinitos entre refletores; (3) *Absorção* possui capacidade finita com leitura visual (reúso de carga como hipótese opcional).
- **Aceitação:** zero explosão numérica/energia ilimitada, política determinística de prioridades entre campos sobrepostos e contrajogo legível aprovado em playtest humano.

### `RES-04` — Iluminação Global Difusa Híbrida sem Ray Tracing Obrigatório
- **Subsistemas:** `AGI Radiance`, `AGI Render`
- **Fase Alvo:** Fase 9 (*Radiance & Weather*)
- **Pergunta / Hipótese:** Como entregar luz indireta melancólica coerente em vales profundos, florestas fechadas e interiores medievais escuros (incluindo leitura confiável de luminância para furtividade) em GPUs sem uso de RT dedicado?
- **Candidatos Arquiteturais:** Grades em cascata de *Irradiance Probes* / *Radiance Cascades* / *Signed Distance Fields* esparsos atualizados incrementalmente em compute shader, com *ray tracing* de hardware (`DXR`) apenas como modo opcional de amostragem direta.
- **Critério de Aceitação / Descarte:** Custo total de GI no caminho base `< 1,5 ms` em `1440p` na RX 7700 XT, zero *light leaking* severo através de paredes de cabanas/cavernas e divergência de luminância média para furtividade `< 10%` entre perfis *Low* e *Ultra*.

### `RES-05` — Acoplamento Esparso Termodinâmica–Criosfera–Hidrologia
- **Subsistemas:** `AGI Elements`, `AGI Cryosphere`, `AGI Hydrology`, `AGI Weather`
- **Fase Alvo:** Fase 10 (*Elements & Resonance*)
- **Pergunta / Hipótese:** Como acoplar transferência de calor, umidade, congelamento/degelo, deformação de neve e escoamento superficial em terreno aberto mantendo custo constante $O(\text{células ativas})$ em vez de $O(\text{área do mapa})$?
- **Metodologia Experimental:** Grade esparsa em blocos (*sparse tile map* `8x8 m` ou `16x16 m`) com estado estacionário analítico para blocos inativos (derivado apenas das curvas globais de `AGI Weather`) e subdivisão fina somente onde há agentes, fogo, magia ou deformação recente.
- **Critério de Aceitação / Descarte:** Custo combinado na CPU + GPU `< 0,6 ms/frame` durante nevasca ativa com dezenas de fontes térmicas locais.

### `RES-06` — Acústica Física Unificada para Áudio e Percepção de NPCs
- **Subsistemas:** `AGI Resonance`, `AGI Cognitive`
- **Fase Alvo:** Fase 10 & Fase 12
- **Pergunta / Hipótese:** É viável utilizar o mesmo grafo/traçado acústico simplificado (atenuação por distância, oclusão por portais/paredes, absorção por cobertura de neve e mascaramento por vento/chuva/rio) tanto para parametrizar o DSP de áudio quanto para alimentar a audição dos NPCs em `AGI Cognitive`?
- **Risco Técnico:** Custo de consultas geométricas por fonte sonora ou comportamento imprevisível de furtividade para o jogador.
- **Critério de Aceitação / Descarte:** Orçamento `< 0,3 ms/frame` para até `64` eventos acústicos simultâneos e resposta previsível e legível para gameplay furtivo.

### `RES-09` — Geração Paramétrica *Human-in-the-Loop* (`AGI Forge`)
- **Subsistemas:** `AGI Forge`, `AGI Animation`, `AGI Render`
- **Fase Alvo:** Fase 11 (*Character Forge*)
- **Pergunta / Hipótese:** Como combinar síntese paramétrica de morfologia facial/corporal, desgaste de tecidos e variações de arquitetura nórdica preservando naturalismo artístico rigoroso e orçamento estrito de draw calls/texturas?
- **Critério de Aceitação / Descarte:** Ferramenta *offline* determinística onde 100% dos ativos exportados passam por validação automática de orçamento (triângulos, ossos, memória de textura) e aprovação visual humana explícita.

---

## 4. Longo Prazo & Alta Incerteza — Sociedade, LLM Local e Arcana Avançada (Fases 12 a 16)

### `RES-07` — Transição Conservativa Micro $\leftrightarrow$ Macro no LOD Sistêmico (`AGI Society`)
- **Subsistemas:** `AGI Society`, `AGI World`, `AGI Cognitive`
- **Fase Alvo:** Fase 12 & Fase 14 (*Living Village*)
- **Pergunta / Hipótese:** Como garantir que uma vila simulada por horas em **LOD 2 (Macro)** — via taxas agregadas de produção/consumo — não produza estados impossíveis, teletransportes incoerentes ou colapsos econômicos inflacionários/deflacionários ao ser materializada em **LOD 0 (Micro)** quando o jogador chega?
- **Metodologia Experimental:** Simulação acelerada *headless* de `365` dias in-game no `AGI Performance Lab` alternando repetidamente ciclos de *hydration* e *dehydration* e verificando invariantes de conservação de recursos e sobrevivência populacional.
- **Critério de Aceitação / Descarte:** Zero criação/destruição espontânea não explicada de itens críticos, estabilidade de preços/estoques em horizontes longos e custo de simulação macro `< 0,2 ms` para toda a região.

### `RES-08` — Diálogo Generativo Local Quantizado com Zero Autoridade sobre o Mundo
- **Subsistemas:** `AGI Cognitive`
- **Fase Alvo:** Fase 13 (*Generative Dialogue*)
- **Pergunta / Hipótese:** É possível executar *offline* um modelo de linguagem pequeno quantizado (`~1B–3B` parâmetros em `4-bit`) concorrentemente com um mundo aberto Direct3D 12 sem estourar o orçamento de VRAM (`<= 1,5–2,0 GB` dedicados opcionais), sem causar *stutter* no frame gráfico e com **zero alucinação de fatos do mundo**?
- **Riscos Críticos:** Contenção de banda de memória na GPU contra `AGI Render`/`AGI Radiance`; latência até o primeiro token (`TTFT > 300 ms`); quebra de tom medieval nórdico.
- **Arquitetura de Contenção e *Kill Criteria*:**
  1. O modelo opera apenas como camada opcional de realização textual sobre fatos estruturados fornecidos pela Utility AI;
  2. Decodificação restrita por gramática estruturada + validador determinístico pós-geração;
  3. **Critério de Descarte (*Kill Switch*):** Se em hardware alvo de `12 GB` de VRAM a inferência degradar o `P99` de frame time em `> 1,0 ms` ou violar fatos canônicos em testes automatizados adversariais, o subsistema recua automaticamente para composição textual determinística baseada em templates ricos parametrizados, sem qualquer impacto no restante da engine.

### `RES-10` — Manipulação Temporal e Espacial Composável (`AGI Arcana` — Fronteira)
- **Subsistemas:** `AGI Arcana`, `AGI Physics`, `AGI Elements`, `AGI World`
- **Fase Alvo:** Fase 16 (*Advanced Research*)
- **Pergunta / Hipótese:** Como suportar feitiços sistêmicos de **bolha de dilatação temporal local** (objetos e projéteis em `0,1×` `dt` dentro de um volume enquanto o restante do mundo roda em `1,0×` `dt`), **reversão causal seletiva** (*rewind* curto de estado físico/elemental de um objeto) e **portais/dobras espaciais locais** sem explodir o consumo de memória de histórico nem desestabilizar o solver de contatos na fronteira da bolha?
- **Metodologia Experimental:** Buffers circulares comprimidos de deltas por entidade elegível + escalonamento local de massa efetiva/velocidade nas restrições que cruzam a interface temporal.
- **Critério de Aceitação / Descarte:** Isolado na Fase 16 para nunca bloquear *Living Village* (Fase 14) nem *The Northern Valley* (Fase 15); só promove mecânicas para o jogo quando demonstrar estabilidade numérica total em contatos mistos na borda do campo e orçamento fixo pré-alocado de memória.

### `RES-14` — Renderização Adaptativa e Preditiva Orientada a Movimento e Relevância
- **Subsistemas:** `AGI Render`, `AGI Radiance`, `AGI Performance Lab`
- **Fase Alvo:** `v0.8.x`+ (pesquisa opcional — nunca bloqueia o *First Playable*)
- **Pergunta / Hipótese:** Priorizar amostragem e frequência de atualização de caches temporais usando visibilidade atual, orientação, velocidade angular da câmera, previsão curta de movimento, relevância espacial e eventos de gameplay reduz desperdício de GPU sem perda perceptível?
- **Restrições Inegociáveis:** (1) preservar contribuições fora da câmera para sombras, iluminação indireta, reflexões, áudio, física e persistência; (2) garantir *fallback* determinístico imediato em rotações bruscas ou movimentos inesperados; (3) jamais apresentar hipótese ou reconstrução temporal como resolução nativa ou ganho comprovado antes de medição A/B.
- **Critério de Aceitação / Descarte:** Ganho medido em `P50/P95/P99` de GPU frente ao baseline não-preditivo em cenas reais do jogo, sem *popping*/descontinuidade severa em movimentos rápidos sob revisão humana.

### `RES-15` — `AGI Compression Lab`: Densidade Máxima de Conteúdo e Meta Aspiracional `< 20 GB`
- **Subsistemas:** `AGI Compression Lab`, `AGI Forge`, `AGI World`, `AGI Core`
- **Fase Alvo:** Pesquisa iniciada após o *First Playable* (`v0.8.x`), amadurecida em *Production Readiness* (`v0.9.x`)
- **Pergunta / Hipótese:** É viável entregar um RPG de mundo aberto denso, autoral e audiovisual rico com instalação **inferior a 20 GB** (meta aspiracional, não compromisso rígido prévio) sem introduzir *stalls* de descompressão, degradar qualidade percebida nem inflar consumo de CPU/GPU/RAM?
- **Candidatos a Investigar (antes de algoritmos próprios):** `Zstandard`, `LZ4`, `meshoptimizer`, `BCn`, `KTX2` / `Basis Universal` (`UASTC`), `ACL`, `Opus`, *delta/entropy coding*, quantização adaptativa, compartilhamento de geometria/materiais, reconstrução matemática determinística, SIMD e descompressão paralela.
- **Protocolo de Validação:** Medir separadamente download, tamanho instalado, tamanho por asset, RAM, VRAM, velocidade de descompressão, latência de *streaming*, *frame time*, qualidade perceptível, integridade e tamanho de atualizações; validar reconstrução bit-exata para *lossless* e métricas + revisão humana em jogo para compressão perceptual, mantendo intocados os originais de autoria.
