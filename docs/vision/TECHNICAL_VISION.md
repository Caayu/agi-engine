# AGI Engine — Visão Técnica, Subsistemas Conceituais e Portabilidade

**Estado documental:** Arquitetura Conceitual Consolidada de Longo Prazo (`v0.5.3` / `2abbbf9`)  
**Código atualmente implementado:** ver [../ARCHITECTURE.md](../ARCHITECTURE.md) · **Sequência de entregas:** [../MASTER_ROADMAP.md](../MASTER_ROADMAP.md) · **Pilares e métricas:** [../ENGINE_PRINCIPLES.md](../ENGINE_PRINCIPLES.md)

> [!IMPORTANT]
> **Fronteira Arquitetural:** Os domínios `AGI *` abaixo organizam as **responsabilidades conceituais de longo prazo** da engine especializada para o nosso RPG. Eles **não** implicam dezenas de bibliotecas independentes, processos separados, *frameworks* genéricos ou abstrações prematuras. Só existe no runtime hoje o que está marcado como **Implementado** ou **Parcialmente implementado** e confirmado em [../ARCHITECTURE.md](../ARCHITECTURE.md).

---

## 1. Princípios Estruturais da Arquitetura

1. **Especialização no nosso RPG:** evoluir sistemas sob medida para um RPG sistêmico de mundo aberto *offline* em 1ª/3ª pessoa, sem copiar indiscriminadamente a complexidade de engines generalistas.
2. **Estado físico e material único:** subsistemas compartilham tabelas densas e eventos tipados em vez de duplicar simulações paralelas (ex.: umidade em `AGI Elements` alimenta atrito em `AGI Physics`, condução em `AGI Arcana` e timbre em `AGI Resonance`).
3. **Orçamento adaptativo multirresolução (LOD Sistêmico):**
   - **LOD 0 — Bolha Tática (`~0–120 m`, `60–120 Hz`):** corpos rígidos completos, cápsulas, animação/IK, campos elementais ativos, acústica local e cognição tática.
   - **LOD 1 — Vizinhança Ativa (`~120–600 m`, `2–10 Hz` fatiado):** deslocamento simplificado, balanço térmico agregado e percepção econômica.
   - **LOD 2 — Região Fora de Vista (`> 600 m` / descarregada, `0,1–1 Hz` ou orientada a eventos):** conservação determinística de estoques, rotas, clima regional e consequências persistentes sem perder identidade dos agentes.
4. **Autoridade determinística do estado:** a simulação C++ detém 100% da verdade do mundo. Renderização, VFX e áudio consomem *snapshots*/eventos; `AGI Forge` e `AGI Compression Lab` operam sobre o pipeline de autoria/empacotamento; eventual modelo local de linguagem nunca altera estado diretamente.

---

## 2. Mapa de Dependências entre Domínios Conceituais

```mermaid
flowchart TB
    subgraph L1["Camada 1 — Fundação, Observabilidade, Ferramentas & Compressão"]
        Core["AGI Core (Memória, SlotMap, Matemática, Jobs/SIMD)"]
        Perf["AGI Performance Lab (Profilers, Benchmarks, Latência)"]
        Comp["AGI Compression Lab (Lossless/Perceptual, Streaming Pak)"]
        Forge["AGI Forge (Autoria Matemática, Aprovação Humana & Bake)"]
        Plat["Platform, Input & Persistence (Win32/D3D12, PAL Futura, Save)"]
    end

    subgraph L2["Camada 2 — Mundo Autoral, Física & Estado Ambiental"]
        World["AGI World (Cenas, Terreno, Células, Portais/Streaming)"]
        Phys["AGI Physics (Corpos Rígidos 120 Hz, Árvores AABB, Consultas)"]
        Weather["AGI Weather (Frentes, Vento, Neblina, Estações)"]
        Cryo["AGI Cryosphere (Neve, Gelo, Acumulação/Derretimento)"]
        Hydro["AGI Hydrology (Rios, Correntes, Escoamento)"]
        Elem["AGI Elements (Temperatura, Umidade, Combustão, Condutividade)"]
    end

    subgraph L3["Camada 3 — Personagem, Combate, Magia & RPG"]
        Motion["AGI Motion (CharacterController, Câmeras 1P/3P)"]
        Anim["AGI Animation (Esqueleto, Blending, IK, Skinning)"]
        Arcana["AGI Arcana (Telecinese, Gravidade, Armas, Antimagia)"]
        Combat["AGI Combat ( Ataques, Defesa, Buffering, Colisões Varridas)"]
        Prog["AGI Progression + Inventory & Equipment"]
        Enc["AGI Encounter (Espaços & Abordagens Sistêmicas)"]
    end

    subgraph L4["Camada 4 — Cognição, Identidade, Sociedade & Narrativa"]
        Id["AGI Identity (Identidade, Karma, Reputação Não-Onisciente)"]
        Cog["AGI Cognitive (Percepção, Memória, Utility AI/GOAP, Diálogo)"]
        Soc["AGI Society (Rotinas, Ofícios, Comércio, Facções)"]
        Narr["AGI Narrative (Missões, Consequências & Cânone)"]
    end

    subgraph L5["Camada 5 — Apresentação Visual, Sonora & Interface"]
        Ren["AGI Render (D3D12, PBR, Culling, Instancing, LODs)"]
        Rad["AGI Radiance (Sombras, GI Híbrida, Atmosfera, Volumetria)"]
        Res["AGI Resonance (Síntese Híbrida, Acústica Monumental, Audição)"]
        UI["UI / UX & Acessibilidade (HUD, Menus, Foco Gamepad/Mouse)"]
    end

    Core --> L2
    Core --> L3
    Core --> L4
    Core --> L5
    Plat --> Core
    Perf -.-> Core
    Forge --> Comp --> World

    World --> Weather --> Elem
    Weather --> Cryo
    Weather --> Hydro
    Elem <--> Phys
    Cryo <--> Phys
    Hydro <--> Phys

    Phys --> Motion <--> Anim
    Phys <--> Arcana
    Elem <--> Arcana
    Motion --> Combat
    Arcana <--> Combat
    Combat <--> Prog
    Enc --> Combat
    Enc --> Cog

    Id <--> Cog <--> Soc
    Narr <--> Cog
    Narr <--> Id
    Weather --> Soc

    L2 --> Ren <--> Rad
    L2 --> Res
    Res --> Cog
    Rad --> Cog
    L3 --> UI
    L4 --> UI
```

---

## 3. Catálogo dos 23 Domínios `AGI *` e Domínios Transversais

### 3.1. Fundação, Métricas, Compressão e Ferramentas
1. **`AGI Core`** (*Parcialmente implementado*): `Types.hpp`, `SlotMap` geracional, álgebra `agi::math` (escalar + TRS SSE2), relógio e log; evolução futura quando medida: separação SoA seletiva, SIMD (`AVX2`) e *Job System* leve sobre escopos fechados ([ADR 0002](../adr/0002-profiler-publication.md)).
2. **`AGI Performance Lab`** (*Implementado; níveis proporcionais propostos*): `CpuProfiler` lock-free por *epoch*, timestamps assíncronos D3D12, contadores de alocação/VRAM, `agi_benchmarks`, baselines históricas e futura instrumentação de latência (*input-to-motion* / *input-to-frame*).
3. **`AGI Compression Lab`** (*Proposta — início pós-First Playable*): laboratório de teoria da informação, compressão *lossless* e perceptual, quantização adaptativa, deduplicação e *streaming* comprimido (detalhes na Seção 6).
4. **`AGI Forge`** (*Parcialmente implementado via builders iniciais; expansão em `v0.8.x`–`v0.9.x`*): ferramentas pequenas orientadas por necessidade real — laboratórios paramétricos de terreno, vegetação, arquitetura e materiais, inspeção de colisores/NPCs/missões/iluminação, integração com Blender/Python/Geometry Nodes, *bake* determinístico e registro do fluxo humano de aprovação. Não construir editor monolítico universal prematuramente.

### 3.2. Mundo, Física e Simulação Ambiental
5. **`AGI Physics`** (*Implementado; juntas/sensores futuros*): corpos rígidos a `120 Hz`, `DynamicAabbTree` dupla, SAT sem heap, solver SI + NGS com *warm start* integral, sono por ilhas, CCD discreto e consultas espaciais; extensões previstas em [../ARCANA_READINESS.md](../ARCANA_READINESS.md) (vetor de gravidade por corpo, eventos início/fim de contato, sensores e juntas).
6. **`AGI World`** (*Parcialmente implementado*): hoje `Scene` + `SceneManifest` (`.scene`) + terreno verificado da vila; evoluirá para terreno contínuo com LOD, células espaciais, *streaming* regional assíncrono, visibilidade interior/exterior para arquitetura monumental (portais, PVS ou hierarquia de oclusão) e serialização compacta de deltas.
7. **`AGI Weather`** (*Planejado — `v0.8.x`*): frentes regionais, temperatura, umidade, pressão, vento vetorial, precipitação, neblina, estações e eventos extremos persistentes.
8. **`AGI Cryosphere`** (*Parcialmente implementado — apenas preset de atrito `ice()`*): acumulação, compactação, derretimento e recongelamento de neve e gelo com alteração real de superfície e travessia.
9. **`AGI Hydrology`** (*Planejado — `v0.8.x`*): rios, correntes, nível d'água, empuxo/arrasto hidrodinâmico, escoamento e enchentes localizadas quando aplicável.
10. **`AGI Elements`** (*Planejado — `v0.8.x`*): substrato compartilhado de temperatura, umidade, inflamabilidade/combustão, congelamento e condutividade elétrica sobre objetos e células ativas esparsas.

### 3.3. Movimentação, Magia, Combate, Progressão e Encontro
11. **`AGI Motion`** (*Implementado; ajustes pontuais em `v0.6.0`*): `CharacterController` cinemático por cápsula varrida (`120 Hz`), câmeras 1ª/3ª pessoa interpoladas com paridade de mira/base de movimento e API de influências externas (`addForce`, `addImpulse`, `setGravityOverride`, `setUpDirection`).
12. **`AGI Animation`** (*Planejado — `v0.8.x`*): avaliação esquelética, *blending*/*inertialization*, IK de pés/mãos/olhar, *compute skinning*, LOD de animação e integração limpa entre 1ª/3ª pessoa e combate.
13. **`AGI Arcana`** (*Planejado — `v0.6.0`*): infraestrutura sistêmica de magia (telecinese, gravidade local, magia em armas e futura gramática composicional) mais as regras técnicas dos artefatos demoníacos de antimagia (anulação, reflexão, absorção).
14. **`AGI Combat`** (*Planejado — `v0.6.1`+*): janelas de ataque/defesa/esquiva/contra-ataque, *input buffering*, cancelamentos intencionais, colisores varridos, impacto físico/arcano e legibilidade de ameaças.
15. **`AGI Progression`** (*Planejado — `v0.6.1`–`v0.6.2`*): vida, recursos vitais, atributos, resistências, efeitos temporários e evolução orgânica por prática significativa (conhecimento, proficiência, capacidade, domínio, experiência prática).
16. **`AGI Encounter`** (*Planejado — `v0.7.x`–`v0.8.x`*): estruturação espacial e sistêmica de desafios e *dungeons* permitindo combate direto, magia, furtividade, diplomacia ou uso do ambiente.

### 3.4. Cognição, Identidade, Sociedade e Narrativa
17. **`AGI Identity`** (*Planejado — `v0.6.4`*): identidade persistente, histórico de atos, karma multidimensional e reputação regional/faccional propagada por testemunhas, relatos e rumores.
18. **`AGI Cognitive`** (*Planejado — base `v0.7.x`, expansão `v0.9.x`*): diálogo/estado determinístico inicial evoluindo para percepção visual/auditiva limitada, memória estruturada e decisão híbrida (*Utility AI* + GOAP + FSMs), com camada opcional de LLM local quantizado sem qualquer autoridade sobre o estado do mundo.
19. **`AGI Society`** (*Planejado — `v0.9.x`*): rotinas diárias/sazonais, famílias, ofícios, cadeias de produção/comércio e reações coletivas em orçamento adaptativo (LOD 0/1/2).
20. **`AGI Narrative`** (*Planejado — `v0.7.x`+*): missões, diálogos autorais e consequências persistentes articuladas sobre pré-condições reais do mundo.

### 3.5. Renderização, Iluminação, Áudio e Domínios Transversais
21. **`AGI Render`** (*Parcialmente implementado*): pipeline D3D12 explícito (hoje Forward 2-pass + upload arenas + fences + `glTF`/`AssetCache` + *frustum culling*); evoluções na Seção 4.
22. **`AGI Radiance`** (*Parcialmente implementado*): sombras direcionais estáveis alinhadas a texel; evolução para cascatas, iluminação global híbrida, atmosfera e volumetria (Seção 4).
23. **`AGI Resonance`** (*Planejado — `v0.8.x`*): síntese física/DSP combinada a samples, acústica espacial/monumental e percepção auditiva (Seção 5).
24. **Domínios Transversais (`Platform`, `Input`, `Inventory & Equipment`, `UI/UX`, `Persistence`)**: janela Win32, `InputSystem` por eventos e `InputMap`/gamepad já ativos; inventário orientado a dados (`v0.6.3`), renderização 2D/fontes/batching/foco de UI e serialização versionada de save/load (`v0.7.x`), e futura *Platform Abstraction Layer* (`v0.9.x`).

---

## 4. Renderização, Iluminação Avançada e Hipóteses Adaptativas

### 4.1. `AGI Render` & `AGI Radiance`
- **Pipeline base raster + compute:** evolução incremental para PBR fisicamente fundamentado (BRDF GGX, normal mapping, HDR, *tone mapping*, IBL), ordenação de estado, *instancing*, subalocação `ID3D12Heap`, fila `COPY` assíncrona, cache de PSOs/compilação antecipada de shaders, LODs, *streaming* e visibilidade hierárquica (incluindo *portal culling* / PVS para interiores e *dungeons* monumentais). Submissão *GPU-driven* (`ExecuteIndirect` / *bindless*) entra apenas quando o custo de CPU justificar em perfil real.
- **Iluminação e atmosfera nórdica:** sombras solares em cascatas estáveis para ângulos rasos, *ambient occlusion*, reflexões, *probes*/*spherical harmonics*/*distance fields* com caches temporais, volumetria e espalhamento atmosférico. *Hardware Ray Tracing* (`DXR`) é estritamente **opcional**; *path tracing* offline serve apenas como oráculo visual de referência para medir erro.

### 4.2. Renderização Adaptativa e Preditiva (*Hipótese Tecnológica — `RES-14`*)
Investigar a priorização de amostragem e atualização de caches utilizando visibilidade atual, orientação, velocidade angular da câmera, previsão curta de movimento, relevância espacial e eventos de gameplay para reduzir desperdício mantendo qualidade percebida.
- **Restrições obrigatórias de segurança:** (1) jamais descartar elementos fora da câmera que afetem sombras visíveis, luz indireta, reflexões, áudio, física ou persistência; (2) manter *fallback* imediato e sem artefato severo em rotações bruscas ou movimentos inesperados; (3) tratar integralmente como **hipótese experimental a medir**, sem alegar inovação ou ganho antes de protótipo e controle A/B.

---

## 5. `AGI Resonance` — Áudio Físico, Espacial e Monumental

O áudio não é cosmética tardia: ele transmite massa, materialidade e escala arquitetônica desde a integração de gameplay (`v0.8.x`):
- **Abordagem híbrida:** combinar síntese procedural fisicamente fundamentada onde ela traz variação orgânica compacta (síntese modal, ressonância, excitação por impacto/atrito de madeira, metal, pedra, gelo, neve, água e vento) com *samples* curados onde a qualidade artística exigir.
- **Espacialização e monumentalidade:** propagação, oclusão por paredes/portais, absorção por materiais (neve vs rocha) e reverberação parametrizada pelo volume real de cavernas, salões e vales, alimentando de forma consistente a **audição limitada dos NPCs** em thread dedicada sem alocações bloqueantes (com SIMD onde medido necessário).

---

## 6. `AGI Compression Lab` — Engenharia de Densidade e Armazenamento

Introduzido como frente de P&D após o *First Playable* (`v0.8.x`) e consolidado na preparação de produção (`v0.9.x`, [RES-15](../RESEARCH_BACKLOG.md)):
- **Escopo técnico:** teoria da informação, compressão *lossless* e perceptual, codificação de entropia, quantização adaptativa, compressão geométrica (malhas, índices, atributos), texturas, animações, áudio, terrenos/campos de altura, estruturas espaciais, deduplicação de blocos, representações paramétricas/reconstrução matemática determinística, empacotamento binário, *streaming* comprimido direto para RAM/VRAM e atualizações diferenciais (*delta patches*).
- **Candidatos tecnológicos (avaliar existentes antes de criar formato próprio):** `Zstandard`, `LZ4`, `meshoptimizer`, `BCn`, `KTX2` / `Basis Universal` (`UASTC`), `ACL` (*Animation Compression Library*), `Opus`, *delta/entropy coding*, quantização adaptativa, SIMD e descompressão paralela em *workers*. Soluções próprias só entram diante de ganho expressivo demonstrado em benchmark.
- **Garantias:** separar formatos de autoria, distribuição e runtime; reconstrução exata verificada para *lossless*; revisão humana em jogo para compressão perceptual; zero *stalls* de descompressão no *frame time* e investigação sem compromisso rígido da meta aspiracional de instalação **< 20 GB**.

---

## 7. Console Readiness — Diretrizes para PlayStation 5

Windows + Direct3D 12 continuam sendo a plataforma inicial de desenvolvimento. **Não implementar backend PlayStation nem camada multiplataforma genérica nesta fase.**

### 7.1. Arquitetura Portável sem Perda de Especialização
- **Core C++20 e Gameplay limpos:** manter matemática, `SlotMap`, física, `Arcana`, combate, progressão, IA, sociedade e persistência livres de cabeçalhos `Windows.h` e `d3d12.h`.
- **Fronteiras isoladas (futura *Platform Abstraction Layer* enxuta):** separar janela/apresentação, input (com suporte nativo a controles desde já), sistema de arquivos/armazenamento assíncrono, alocadores/orçamentos de memória, *threads*, áudio e carregamento de pacotes.
- **Backends gráficos especializados:** evitar interfaces de mais-baixo-denominador-comum que escondam filas assíncronas, subalocação explícita de memória ou *shaders* otimizados do console.

### 7.2. Metas Aspiracionais e Dependências Reais no PlayStation 5
- **Metas técnicas a investigar apenas quando houver hardware real (não são compromissos comerciais):**
  - *Modo principal:* **60 FPS reais** com saída em **4K** (usando reconstrução temporal ou resolução dinâmica quando necessário).
  - *Modo performance:* **até 120 FPS reais** com resolução e qualidade adaptativas, respeitando o orçamento de memória unificada disponibilizado pelo SDK.
- **Pré-requisitos externos (nenhum disponível hoje no projeto):** aprovação oficial no programa de desenvolvedores PlayStation, acordos/NDAs, acesso ao SDK oficial, hardware de desenvolvimento (*devkit*), implementação do backend gráfico/áudio/storage, medição real e certificação (*TRC*). *(Plataformas Nintendo permanecem possibilidade futura sem compromisso.)*
- **Cronograma de ação:** **Agora (`v0.6`–`v0.7`)** evitar acoplamentos desnecessários $\rightarrow$ **Pós-*First Playable* (`v0.8`)** auditar fronteiras reais de plataforma $\rightarrow$ **Amadurecimento (`v0.9`)** consolidar PAL e orçamentos rígidos de memória $\rightarrow$ **Pós-acesso oficial** desenvolver, medir e certificar o port.
