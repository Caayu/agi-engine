# AGI Engine — Visão Técnica e Arquitetura de Longo Prazo

**Status:** Documento de Visão Arquitetural (`v0.2.1 — Foundation Validation & Project Vision`)  
**Escopo Atual do Código (`v0.2.1`):** Fundação de Performance, Matemática, Cena, Física Rígida 3D e Renderizador Forward Direct3D 12 (ver [../ARCHITECTURE.md](../ARCHITECTURE.md))

> [!IMPORTANT]
> **Fronteira Epistêmica:** Os subsistemas descritos abaixo documentam as **responsabilidades conceituais de longo prazo** da AGI Engine para viabilizar *The Northern Valley*. **Nenhum novo módulo foi implementado na `v0.2.1`**, e os nomes `AGI *` definem **domínios conceituais de responsabilidade**, não necessariamente bibliotecas estáticas ou dinâmicas independentes.

---

## 1. Missão Técnica da Engine

A **AGI Engine** é uma engine C++ de alto desempenho especializada em **RPGs sistêmicos de mundo aberto**, construída com três compromissos centrais:

1. **Máxima Eficiência Computacional:** Extrair o máximo de trabalho útil por ciclo de clock e por byte transferido da hierarquia de memória (Data-Oriented Design, layouts SoA, arenas lineares, vetorização SIMD, paralelismo *work-stealing* e renderização *GPU-driven* em Direct3D 12).
2. **Simulação Persistente e Contínua:** Manter clima, estado material, economia, ecossistema social e consequências avançando continuamente em todo o mundo aberto — dentro e fora do campo de visão do jogador — por meio de atualização multirresolução.
3. **Autonomia Offline Completa:** Toda a experiência — física, renderização, acústica, sociedade e inclusive eventuais modelos locais de diálogo — deve operar **100% offline** na máquina do usuário, sem dependência de servidores remotos, telemetria invasiva ou APIs em nuvem.

---

## 2. Princípios de Arquitetura de Longo Prazo

Estes princípios expandem os fundamentos de baixo nível definidos em [../ENGINE_PRINCIPLES.md](../ENGINE_PRINCIPLES.md) para a escala de um RPG sistêmico completo:

### 2.1. Compartilhamento Explícito de Estados Físicos e Eventos
Subsistemas não operam em silos herméticos. Propriedades físicas fundamentais (posição, velocidade, massa, temperatura superficial, umidade, rugosidade acústica, luminância local) residem em tabelas compartilhadas orientadas a dados ou são propagadas por barramentos de eventos tipados em lote. Quando a chuva molha uma ponte de madeira, `AGI Weather` atualiza o campo de umidade de `AGI Elements`, que altera imediatamente o coeficiente de atrito consultado por `AGI Physics`, a inflamabilidade consultada por `AGI Arcana` e o timbre de passos sintetizado por `AGI Resonance`.

### 2.2. Proibição de Duplicação de Simulações
Nunca manter duas representações concorrentes resolvendo o mesmo fenômeno (por exemplo, uma malha física separada para gameplay e outra simulação paralela redundante para efeitos elementais ou IA quando ambas dependem do mesmo volume espacial). Uma única fonte de verdade espacial e material alimenta física, percepção de NPCs, áudio e renderização.

### 2.3. LOD Sistêmico e Atualização Multirresolução
Simular um vale inteiro na mesma frequência (`120 Hz` / `60 Hz`) é fisicamente inviável e desperdiça orçamento computacional. Todo subsistema de mundo aberto deve ser projetado em **anéis concêntricos de fidelidade**:

| Nível Sistêmico | Raio Típico / Condição | Frequência de Atualização | Modelo Computacional |
| :--- | :--- | :---: | :--- |
| **LOD 0 — Bolha Tática (Micro)** | Arredores imediatos do jogador (`~0–120 m`) | `60–120 Hz` (contínuo) | Corpos rígidos completos, animação esquelética, IK, campos térmicos finos, acústica por raios/oclusão e Utility AI por frame/tick curto. |
| **LOD 1 — Vizinhança Ativa (Meso)** | Células visíveis distantes / vila adjacente (`~120–600 m`) | `2–10 Hz` (escalonado) | Cinemática simplificada em trilhas de navegação, balanço térmico agregado por estrutura, percepção simplificada e atualização fatiada (*time-sliced*). |
| **LOD 2 — Região Fora de Vista (Macro)** | Assentamentos e rotas distantes (`> 600 m` / descarregados) | `0,1–1 Hz` ou *event-driven* | Equações diferenciais discretas de produção/consumo, deslocamento de caravanas em grafo viário, acumulação climática regional e resolução estatística determinística. |

A transição entre anéis (*hydration* ao aproximar, *dehydration* ao afastar) deve conservar invariantes (massa de itens, inventários, saúde, posição plausível na rotina e estado de missões).

### 2.4. O LLM Nunca Será Autoridade Direta sobre o Estado do Mundo
A verdade canônica do mundo pertence **exclusivamente** ao runtime determinístico C++ (`AGI Society`, `AGI Identity`, `AGI Narrative`, `AGI Cognitive` via Utility AI). Quando modelos generativos locais forem empregados para diálogo:
- O modelo recebe um **contexto estruturado somente-leitura** (fatos conhecidos pelo NPC, estado emocional, relação com o jogador e intenção comunicativa já escolhida pela Utility AI);
- O modelo produz texto/intenções candidatas sujeitas a validação sintática e semântica estrita (*schema/grammar constraints*);
- **Nenhuma mutação de inventário, facção, reputação, missão ou física ocorre por texto livre do LLM** — apenas ações discretas previstas e validadas pelas regras da engine podem alterar o estado do jogo.

### 2.5. Preservação da Identidade Visual entre Configurações Gráficas
Reduzir configurações gráficas (*High* $\rightarrow$ *Medium* $\rightarrow$ *Low*) deve reduzir resolução interna de efeitos, densidade de amostras ou distância de detalhe secundário, mas **nunca alterar a atmosfera artística nem quebrar regras sistêmicas** (ex.: uma caverna escura ou nevasca densa não pode ficar artificialmente clara e transparente no perfil *Low*, preservando tanto a melancolia nórdica quanto a justiça da furtividade).

### 2.6. Ray Tracing Opcional
Toda iluminação global, sombras adaptativas e reflexos em `AGI Radiance` devem possuir um caminho base eficiente em rasterização + *compute shaders* capaz de entregar a direção artística completa em GPUs sem aceleração dedicada ou com orçamento apertado. *Hardware Ray Tracing* (`DXR`) atuará estritamente como refinamento opcional de precisão.

### 2.7. Mensurabilidade Obrigatória e Integridade Científica de Benchmarks
- **Toda otimização deve ser mensurável:** Mudanças motivadas por desempenho exigem baseline prévia e validação estatística (`Mediana`, `P95`, `P99`, alocações e memória) no `AGI Performance Lab`.
- **Proibição absoluta de manipulação de benchmarks:** É vedado alterar silenciosamente sementes, reduzir qualidade/carga de trabalho por trás dos bastidores, introduzir atalhos específicos para cenas de teste (*benchmark-only cheats*) ou omitir regressões em percentis altos para atingir metas numéricas.

### 2.8. Soluções Simples e Eficientes sobre Abstrações Prematuras
Preferir arrays contíguos, structs planas, funções livres/estáticas claras e despacho direto a hierarquias profundas de herança, metaprogramação opaca ou *frameworks* genéricos antes que pelo menos dois subsistemas concretos comprovem a necessidade de generalização.

---

## 3. Mapa Conceitual de Integração entre Subsistemas

```mermaid
flowchart TB
    subgraph Foundation["Camada 1 — Fundação & Observabilidade"]
        Core["AGI Core\n(Memória, DoD/SoA, SIMD, Jobs)"]
        Perf["AGI Performance Lab\n(Profilers CPU/GPU, Benchmarks, R&D)"]
        Forge["AGI Forge\n(Geração Paramétrica, Revisão & Aprovação)"]
    end

    subgraph PhysicalWorld["Camada 2 — Verdade Espacial, Física & Ambiental"]
        World["AGI World\n(Terreno, Streaming, Persistência)"]
        Weather["AGI Weather\n(Estações, Clima Regional, Nevascas)"]
        Elements["AGI Elements\n(Calor, Umidade, Combustão, Eletricidade)"]
        Cryo["AGI Cryosphere\n(Neve, Gelo, Acumulação, Deformação)"]
        Hydro["AGI Hydrology\n(Rios, Água, Interação com Fluidos)"]
        Phys["AGI Physics\n(Corpos Rígidos Escaláveis, Contatos, Joints)"]
    end

    subgraph Agency["Camada 3 — Locomoção, Combate, Magia & Encontro"]
        Motion["AGI Motion\n(Controller, Câmeras 1P & 3P)"]
        Anim["AGI Animation\n(Esqueleto, Blending, IK)"]
        Combat["AGI Combat\n(Combate Físico Responsivo)"]
        Arcana["AGI Arcana\n(Magia Composável, Gravidade, Tempo/Espaço)"]
        Enc["AGI Encounter\n(Vetorização Sistêmica de Abordagens)"]
    end

    subgraph LivingSociety["Camada 4 — Cognição, Sociedade & Consequência"]
        Soc["AGI Society\n(Economia, Rotinas, Famílias, Facções)"]
        Id["AGI Identity\n(Karma Multidimensional, Reputação)"]
        Cog["AGI Cognitive\n(Personalidade, Memória, Utility AI, LLM Local)"]
        Narr["AGI Narrative\n(Histórias Artesanais & Emergentes)"]
    end

    subgraph Presentation["Camada 5 — Apresentação Visual & Acústica"]
        Ren["AGI Render\n(Pipeline D3D12 GPU-Driven)"]
        Rad["AGI Radiance\n(Luz Híbrida, Sombras, GI, DXR Opcional)"]
        Res["AGI Resonance\n(Áudio Procedural, Acústica, Percepção)"]
    end

    Core --> PhysicalWorld
    Core --> Agency
    Core --> LivingSociety
    Core --> Presentation
    Perf -.->|Instrumenta & Valida| Core
    Forge -.->|Alimenta Assets Validados| World
    Forge -.->|Alimenta Personagens| Anim

    World --> Weather
    Weather --> Elements
    Weather --> Cryo
    Weather --> Hydro
    Elements <--> Phys
    Cryo <--> Phys
    Hydro <--> Phys

    Phys --> Motion
    Motion <--> Anim
    Phys <--> Combat
    Elements <--> Arcana
    Phys <--> Arcana
    Enc --> Combat
    Enc --> Arcana
    Enc --> Cog

    Soc <--> Id
    Id <--> Cog
    Soc <--> Narr
    Cog <--> Narr
    Weather --> Soc

    PhysicalWorld --> Ren
    Ren <--> Rad
    PhysicalWorld --> Res
    Res -->|Percepção Auditiva| Cog
    Rad -->|Visibilidade / Luz| Cog
```

---

## 4. Catálogo de Subsistemas Planejados (Responsabilidades Conceituais)

### 4.1. Fundação, Runtime e Ferramentas

#### 1. `AGI Core`
- **Responsabilidade:** Gerenciamento explícito de memória (arenas por frame, *slab/pool allocators*, * handles* geracionais $O(1)$), estruturas orientadas a dados (SoA / *hot-cold splitting*), kernels matemáticos vetorizados (SIMD `SSE4.2`/`AVX2`) e runtime paralelo baseado em *Job System work-stealing* com grafo declarativo de dependências por frame.
- **Estado em `v0.2.1`:** Embrião funcional presente em `agi::core` e `agi::math` (tipos fixos, relógio, log, `MemoryTracker` inicial e álgebra escalar). Evolução orientada a dados inicia na `v0.3.0` (Fase 2).

#### 2. `AGI Performance Lab`
- **Responsabilidade:** Infraestrutura permanente de observabilidade científica: profiler lock-free de CPU por zonas, timestamps assíncronos de GPU, telemetria de memória/VRAM, suíte determinística `agi_benchmarks`, preservação histórica de baselines por hardware, detecção automatizada de regressões e bancada de microexperimentos para pesquisa arquitetural.
- **Estado em `v0.2.1`:** Núcleo operacional implementado na `v0.2.0` e validado concorrentemente na `v0.2.1`.

#### 3. `AGI Forge`
- **Responsabilidade:** Pipeline *offline*/ferramental de geração paramétrica controlada para anatomia/rostos naturais, vestuário medieval em camadas, arquitetura vernacular nórdica e vegetação/rochas, obrigatoriamente acoplado a **fluxos de revisão, ajuste fino e aprovação humana** (*human-in-the-loop*), empacotamento binário rápido e geração de LODs visuais/físicos.
- **Estado em `v0.2.1`:** Não implementado (primitivas geométricas procedurais básicas existem apenas para testes em `Primitives`).

---

### 4.2. Renderização, Iluminação e Acústica

#### 4. `AGI Render`
- **Responsabilidade:** Pipeline gráfico explícito Direct3D 12 de alta vazão: subalocação de `ID3D12Heap`, streaming assíncrono em fila `COPY`, *frustum/occlusion culling* em CPU/GPU, recursos *bindless* (`Shader Model 6.6`), submissão *GPU-driven* (`ExecuteIndirect`), materiais PBR naturais enxutos e pós-processamento sóbrio.
- **Estado em `v0.2.1`:** Base inicial D3D12 funcional (`GraphicsDevice` double-buffered, `FrameUploadArena` multi-página, coleta diferida por fence e pipeline Forward de 2 passagens).

#### 5. `AGI Radiance`
- **Responsabilidade:** Solução de iluminação híbrida e atmosfera: sombras solares adaptativas otimizadas para ângulos rasos de latitudes nórdicas (cascaded/virtual shadow maps eficientes), iluminação global difusa/especular escalável sem exigir hardware RT, espalhamento atmosférico/neblina volumétrica coerente, amostragem de luminância para gameplay (furtividade) e camada opcional de *ray tracing* (`DXR`) para sombras de contato, oclusão e reflexos/GI refinados.
- **Estado em `v0.2.1`:** Apenas shadow map direcional simples `2048x2048` PCF 3x3 + luz pontual + neblina linear.

#### 6. `AGI Resonance`
- **Responsabilidade:** Síntese e espacialização de áudio baseada em física: geração procedural/parametrizada de impactos, passos, vento, água e rangidos conforme material, massa, velocidade de impacto e umidade; acústica geométrica simplificada (oclusão, absorção por neve/madeira/pedra, reverberação de vales e interiores) e emissão simultânea de estímulos quantificados de **percepção auditiva** para `AGI Cognitive` (eliminando "raios mágicos de barulho" desconectados do som real).
- **Estado em `v0.2.1`:** Não implementado.

---

### 4.3. Mundo, Clima, Termodinâmica e Física

#### 7. `AGI Physics`
- **Responsabilidade:** Simulação física 3D determinística e escalável: broadphase espacial hierárquica/incremental, narrowphase livre de alocações no heap, solver iterativo paralelo com *island splitting* e dados SoA, juntas/restrições mecânicas (cordas, portas, pontes, alavancas, carroças), destruição estrutural seletiva e interação tátil com objetos de inventário/cenário.
- **Estado em `v0.2.1`:** Base funcional 6-DOF Sequential Impulse + SAT/Sutherland-Hodgman + CCD adaptativo implementada em `agi::physics`, com gargalos de escala e alocação já medidos para refatoração nas Fases 2 e 3.

#### 8. `AGI World`
- **Responsabilidade:** Representação espacial contínua do mundo aberto: terrenos de grande escala com LOD geométrico contínuo (ex.: *clipmaps* / CDLOD), particionamento celular hierárquico, *streaming* assíncrono preditivo sem travamentos (*zero hitching*), sistema de coordenadas estável em grandes distâncias e persistência incremental compacta (*delta serialization* de estados alterados).
- **Estado em `v0.2.1`:** Apenas contêiner plano `agi::Scene` em memória para cenas pequenas.

#### 9. `AGI Weather`
- **Responsabilidade:** Dinâmica atmosférica sazonal e regional: passagem das estações, frentes frias, vento vetorial influenciado pelo relevo do vale, neblina orográfica, chuvas, tempestades e nevascas que alteram diretamente visibilidade, temperatura ambiente, propagação sonora, atrito do solo e decisões de rotina dos NPCs.
- **Estado em `v0.2.1`:** Não implementado.

#### 10. `AGI Cryosphere`
- **Responsabilidade:** Dinâmica física e visual da neve e do gelo: acumulação progressiva dependente de inclinação e abrigo do vento, compactação e deformação persistente por pegadas/rodas/corpos, derretimento governado por `AGI Elements`, formação de gelo sobre superfícies úmidas e rios rasos, variação de atrito/resistência ao movimento e risco localizado de deslizamento.
- **Estado em `v0.2.1`:** Apenas preset estático de atrito `PhysicsMaterial::ice()` no motor de corpos rígidos.

#### 11. `AGI Hydrology`
- **Responsabilidade:** Representação eficiente de corpos d'água: rios de montanha com campo de fluxo direcional, lagos, zonas alagadiças, empuxo hidrostático e arrasto hidrodinâmico sobre objetos/personagens em `AGI Physics`, umedecimento de materiais em contato e acoplamento com chuva/degelo de `AGI Weather` e `AGI Cryosphere`.
- **Estado em `v0.2.1`:** Não implementado.

#### 12. `AGI Elements`
- **Responsabilidade:** Substrato sistêmico de propriedades materiais e transferências energéticas: capacidade térmica, temperatura superficial, teor de umidade, inflamabilidade/combustão progressiva, congelamento e condução elétrica em grades esparsas e entidades, permitindo reações emergentes previsíveis sem scripts ad-hoc.
- **Estado em `v0.2.1`:** Não implementado.

---

### 4.4. Personagem, Movimento, Combate e Magia

#### 13. `AGI Animation`
- **Responsabilidade:** Pipeline esquelético orientado a dados: avaliação em lote de poses em espaço local/modelo, *blending* inercial e paramétrico, *motion matching* ou grafos enxutos orientados por dados, *inverse kinematics* (adaptação de pés em terreno irregular/neve, alcance de mãos em objetos/armas, direção do olhar) e integração limpa com reações físicas (*hit reactions* / *ragdoll* parcial).
- **Estado em `v0.2.1`:** Não implementado.

#### 14. `AGI Motion`
- **Responsabilidade:** Controlador cinemático-físico de personagem (varredura de cápsula robusta com resposta a rampas, degraus, gelo, neve profunda, correnteza e plataformas móveis) e arquitetura unificada de câmeras de **primeira e terceira pessoa**, garantindo transições suaves, zero *clipping* e precisão equivalente de mira e movimentação.
- **Estado em `v0.2.1`:** Não implementado.

#### 15. `AGI Combat`
- **Responsabilidade:** Sistema de combate físico, responsivo e acessível: janelas precisas de ataque/defesa/esquiva, colisores varridos por arma/membro, cálculo de impacto baseado em velocidade/massa/material/armadura, sistema de postura/equilíbrio, arquearia balística afetada por gravidade e vento, e leitura clara tanto em 1ª quanto em 3ª pessoa.
- **Estado em `v0.2.1`:** Não implementado.

#### 16. `AGI Arcana`
- **Responsabilidade:** Gramática sistêmica de magias composáveis integrada às leis do mundo: vetores de entrega + operadores físicos/elementais (impulsos gravitacionais locais, telecinese com conservação/limite de momento, transferência intensa de calor/frio, canalização elétrica) e frente dedicada de **pesquisa avançada em manipulação temporal e espacial localizada** (desaceleração temporal em bolha local, reversão curta de estado de objetos selecionados, portais/dobras espaciais restritas).
- **Estado em `v0.2.1`:** Não implementado.

#### 17. `AGI Encounter`
- **Responsabilidade:** Camada de estruturação sistêmica de espaços e conflitos: anotação leve de *affordances* táticas do ambiente (rotas furtivas, pontos de ancoragem física, coberturas, perigos elementais, ganchos sociais/diplomáticos) e coordenação tática de grupos para garantir que combates e desafios ofereçam múltiplas linhas de abordagem sem scripts frágeis.
- **Estado em `v0.2.1`:** Não implementado.

---

### 4.5. Cognição, Sociedade, Identidade e Narrativa

#### 18. `AGI Cognitive`
- **Responsabilidade:** Mente individual dos agentes autônomos: modelo compacto de traços de personalidade, estado fisiológico/emocional, memória episódica filtrada por relevância (eventos vistos/ouvidos via `AGI Radiance` e `AGI Resonance`), tomada de decisão determinística de baixo custo via **Utility AI** e, em camada opcional estritamente isolada, geração local controlada de diálogos contextuais (sem autoridade direta sobre o estado do mundo).
- **Estado em `v0.2.1`:** Não implementado.

#### 19. `AGI Society`
- **Responsabilidade:** Simulação socioeconômica multirresolução: cadeias reais de recursos rurais/medievais (lenha, minério, ferramentas, grãos, pesca, peles), oferta/demanda local, transporte físico/macro entre assentamentos, agendas diárias e sazonais adaptativas, vínculos genealógicos/familiares, propriedade e dinâmicas políticas de facções.
- **Estado em `v0.2.1`:** Não implementado.

#### 20. `AGI Narrative`
- **Responsabilidade:** Orquestração híbrida entre narrativa autoral e simulação emergente: representação de arcos artesanais baseados em pré-condições de estado do mundo (resilientes à morte de NPCs não-essenciais ou a resoluções criativas inesperadas) combinada a geradores de tensões/rumores/contratos orgânicos derivados de eventos reais de `AGI Society` e `AGI Identity`.
- **Estado em `v0.2.1`:** Não implementado.

#### 21. `AGI Identity`
- **Responsabilidade:** Modelo multidimensional de identidade comportamental, karma situado e reputação: rastreamento de padrões de conduta do jogador por eixo moral/cultural e por comunidade/facção, propagação verossímil de testemunhos entre NPCs (um crime sem testemunhas ou evidências não gera onisciência instantânea nos guardas de outra vila) e desdobramento de consequências sociais, jurídicas e econômicas duradouras.
- **Estado em `v0.2.1`:** Não implementado.

---

## 5. Estratégia de Modularidade Física no Repositório

Embora existam **21 responsabilidades conceituais**, a organização física em CMake/C++ seguirá o princípio da simplicidade:
- Evitar dezenas de micro-DLLs com overhead de fronteira ABI, duplicação de templates e barreiras ao inlining/LTO;
- Agrupar subsistemas fortemente acoplados em módulos coesos sobre layouts de dados explícitos, mantendo cabeçalhos públicos mínimos, tempos de compilação enxutos e fronteiras de dependência acíclicas auditáveis.

---

## 6. Dependências e autoridade de estado

O HTML agrupa responsabilidades em 14 módulos; este catálogo detalha 21. São
visões em granularidades diferentes, sem compromisso de criar 21 bibliotecas.
Nenhum laboratório JavaScript constitui implementação desses subsistemas em C++.

Antes de jobs: identidade estável, ownership, política de memória, fases de
mutação e publicação coerente de telemetria ([ADR 0002](../adr/0002-profiler-publication.md)).
Antes de streaming: IDs persistentes, esquema versionado de save, migrações e
transições micro/macro que conservem estado. Antes de gravimancia/telecinese:
contrato de forças por tick, direção de suporte desacoplada do eixo Y, despertar
por mudança de campo e invalidação de caches. Antimagia exige distinguir fonte,
efeito sustentado e consequência material, com ordem determinística de resolução.

Simulação é dona do estado canônico. Renderer e áudio consomem snapshots/eventos;
percepção produz evidência limitada; diálogo apenas realiza texto validado. Forge
produz ativos candidatos offline, sujeitos a validação e aprovação humana.
Serialização, eventos e jobs ainda são propostas: não criar abstrações genéricas
antes de um caminho vertical demonstrar a necessidade.

A Fase 13 de diálogo generativo é opcional e **não bloqueia a Fase 14**. O mundo
deve funcionar com texto determinístico. Persistência fora da região ativa é
requisito de visão; avanço com aplicativo fechado permanece decisão aberta.
GI, sombras adaptativas, áudio físico e tempo/espaço têm hipóteses e critérios
de descarte no backlog. Metas numéricas futuras são orçamentos experimentais,
não performance medida nem garantia de viabilidade conjunta.

## 7. Documentos Relacionados

- [Game Design — *The Northern Valley* (`GAME_DESIGN.md`)](GAME_DESIGN.md)
- [Master Roadmap de 16 Fases (`../MASTER_ROADMAP.md`)](../MASTER_ROADMAP.md)
- [Roadmap Curto Prazo de Performance (`../PERFORMANCE_ROADMAP.md`)](../PERFORMANCE_ROADMAP.md)
- [Backlog de Pesquisa (`../RESEARCH_BACKLOG.md`)](../RESEARCH_BACKLOG.md)
