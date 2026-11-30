# AGI Engine — Master Roadmap & Visão Consolidada de Produto

**Estado atual do repositório:** `v0.6.6` (*Physics Advanced*; [handoff](handoffs/v0.6.6.md), [especificação](V0_6_6_PHYSICS_ADVANCED.md)), sobre a `v0.6.5` (*Identity & Karma*; [handoff](handoffs/v0.6.5.md), [especificação](V0_6_5_IDENTITY_AND_KARMA.md)), sobre a `v0.6.4` (*Inventory & Equipment*; [handoff](handoffs/v0.6.4.md), [especificação](V0_6_4_INVENTORY_AND_EQUIPMENT.md)), sobre a `v0.6.3.1` (*Player Experience Foundation*; [handoff](handoffs/v0.6.3.1.md), [especificação](V0_6_3_1_PLAYER_EXPERIENCE.md)), sobre a `v0.6.3` (*Organic Progression*; [handoff](handoffs/v0.6.3.md), [especificação](V0_6_3_ORGANIC_PROGRESSION.md)), sobre a `v0.6.2` (*Elements*; [handoff](handoffs/v0.6.2.md), [especificação](V0_6_2_ELEMENTS.md)), a `v0.6.1` (*RPG Core*; [handoff](handoffs/v0.6.1.md), [regras](V0_6_1_RPG_CORE.md)), a `v0.6.0` (*Arcana & Combat Foundation*, `9ccd3f8`; [handoff](handoffs/v0.6.0.md)), a `v0.5.3` + *Agent Skills Foundation* (`ba3eddd`) + input sub-frame por eventos (`0c46522`..`2abbbf9`), integrados à `main` (sem tag, sem push)  
**Próxima frente de implementação:** playtest humano da `v0.6.0` à `v0.6.6` (a bancada de colisão tem [roteiro próprio](V0_6_6_PHYSICS_ADVANCED.md#roteiro-de-playtest-humano)); a `v0.6.7 — Motion Advanced` (dentro de `v0.6.x — RPG Foundation`) tem duas unidades entregues, a espada sólida (`v0.6.7A`) e a gravidade direcional (`v0.6.7B`), com playtest humano pendente, e segue aberta $\rightarrow$ `v0.7.x — First Playable`  
** Documentos subordinados e complementares:** [GAME_DESIGN.md](vision/GAME_DESIGN.md) · [TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md) · [ENGINE_PRINCIPLES.md](ENGINE_PRINCIPLES.md) · [ARCANA_READINESS.md](ARCANA_READINESS.md) · [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md) · [RESEARCH_BACKLOG.md](RESEARCH_BACKLOG.md) · [Design Bible HTML](vision/AGI_Master_Roadmap.html)

> [!IMPORTANT]
> **Diretriz Central (*Gameplay First*):** A AGI Engine evolui para uma engine avançada e especializada em RPGs sistêmicos de mundo aberto, mas **o jogo é a razão de existir da tecnologia**. Após a fundação tecnológica entregue até a `v0.5.3`, a prioridade imediata é construir os sistemas essenciais de RPG (`v0.6.x`) e entregar a **primeira aventura completa jogável de ponta a ponta** (`v0.7.x — First Playable`), escalando tecnologia pesada, ferramentas, compressão e arte final de forma incremental conforme necessidades reais do produto.

---

## 1. Onde Estamos Hoje (`v0.6.3.1`)

> Esta seção descreve a fundação até a `v0.5.3` (HEAD `2abbbf9`), como foi escrita então. O que veio depois está na tabela de [marcos concluídos](#31-marcos-concluídos-v01--v0631--implementado): `v0.6.0` (Arcana e combate), `v0.6.1` (RPG Core), `v0.6.2` (Elements), `v0.6.3` (Organic Progression) e `v0.6.3.1` (Player Experience Foundation), cada uma com handoff e evidência próprios. Os números de validação abaixo são os daquela época, não os da versão atual.

### 1.1. Fundação Implementada na `main`
- **Núcleo, Dados e Observabilidade (`v0.1`–`v0.3.0`):** matemática própria `row-major` compatível com HLSL, `SlotMap` com handles geracionais de 64 bits (`EntityHandle`, `BodyHandle`), armazenamento denso, sincronização física $\rightarrow$ cena orientada a mudanças ($O(D)$), TRS em SSE2 com upload único por objeto/frame, `CpuProfiler` com bancos privados por *epoch*, timestamps assíncronos de GPU, `MemoryTracker` e suíte reproduzível `agi_benchmarks`.
- **Renderização Direct3D 12 e Assets (`v0.2.0`–`v0.5.3`):** gerenciamento explícito de recursos e descritores governado por fences, validação Debug Layer + GBV + injeção de falhas GPU, importador `glTF 2.0 / GLB` (`cgltf` + `stb_image`), `AssetCache` deduplicado, carregador declarativo `.scene` (`SceneManifest`), *frustum culling* e sombras direcionais alinhadas à grade de texels com bias em unidades de mundo.
- **Física Escalável e Movimento Responsivo (`v0.4.0`–`v0.5.3` + `0c46522`):** física 3D em passo fixo (`120 Hz`), broadphase por duas `DynamicAabbTree`, narrowphase SAT sem alocação no *hot path*, solver Sequential Impulse + Split-Impulse NGS com *warm starting* integral, *sleeping* por ilhas com *wake-up* por mudança de suporte, consultas espaciais (`raycast`, `overlap*`, `sphereCast`, `capsuleCast`), CCD discreto, `CharacterController` cinemático, câmeras de 1ª e 3ª pessoa interpoladas e `InputSystem::frameEvents()` + `InputMap` preservando toques curtos de teclado/mouse dentro do mesmo frame.
- **Ambientes Executáveis e Engenharia Agêntica:** `agi_physics_demo`, `agi_playground`, `agi_village` (*Nordic Living Village* espacial/físico com recarga a quente `F5` e `CollisionDebugView` `F3`), mais **8 Agent Skills canônicas** em `.agents/skills/` com verificadores automatizados (`.agents/check-skills.ps1` e paridade de shaders).

### 1.2. Evidências Recentes, Limites Conhecidos e Pendências Reais
- **Validação automatizada na `v0.5.3` (`a8ca9fb`):** `19/19` testes CTest em `Debug`, `Release`, `Profiling` e `Distribution`; `18/18` sob ASan; `6` recargas consecutivas do vilarejo mantendo `283` entidades, `173` corpos, `64` malhas e `44` texturas GPU estáveis; `89.401` amostras verificando aderência entre terreno visual e físico (`0` buracos). *(Estes números validam integridade estrutural da cena atual, não performance final do produto.)*
- **Suspeita de perda de input sub-frame (verificada no HEAD `2abbbf9`):** **resolvida para teclado e mouse** em `0c46522` (`20/20` testes em `Debug` e `Release`, incluindo `agi_input_tap_tests`: `0/256` toques de `4–80 ms` perdidos entre `15` e `240 FPS`, onde antes perdiam-se `68/256`; evidência em [input-taps.md](releases/evidence/v0.5.3/input-taps.md)). **Limites remanescentes registrados:** (a) até 1 *press* por ação por frame; (b) **gamepad XInput** permanece por *polling* uma vez por frame (toque mais curto que 1 frame ainda pode sumir, e não houve teste com controle físico); (c) a antecedência garantida do *jump buffer* (`120 ms`) encolhe até 1 frame em FPS baixo (`74 ms` a `20 FPS`), aguardando decisão humana caso se deseje carimbo de tempo por evento; (d) `Profiling`, `Distribution` e `ASan` não foram reexecutados após `0c46522`.
- **Playtest humano pendente:** nem a `v0.5.3` nem o ajuste de input `0c46522` passaram ainda por sessão de **playtest humano** (sensação de movimento, câmera, resposta de toque curto e sombras em movimento). Deve ser realizado antes ou na abertura da `v0.6.0`, sem presumir aprovação.
- **Gate histórico pendente:** o gate de cauda `P95/P99` segue formalmente **adiado por exceção explícita** do responsável desde o encerramento da `v0.3.0` (2026-11-28; [QUALITY_GATES.md](QUALITY_GATES.md)).

---

## 2. Autoridade Documental Canônica

Para impedir fontes concorrentes ou revogação acidental de contratos, vigora a seguinte hierarquia (complementando a [ADR 0001](adr/0001-documentation-authority.md)):

| Autoridade | Papel canônico | Onde vive no repositório |
| :--- | :--- | :--- |
| **1. Código** | Descreve exclusivamente o **comportamento atualmente implementado**. Não revoga contratos aprovados nem limita a visão futura: divergência contra contrato aprovado é defeito ou dívida técnica. | `engine/`, `sandbox/`, `shaders/`, `tests/` e retrato em [ARCHITECTURE.md](ARCHITECTURE.md) |
| **2. Contratos Aprovados** | Definem o comportamento esperado, invariantes de segurança, pilares e critérios de aceite. | [AGENTS.md](../AGENTS.md), [ENGINE_PRINCIPLES.md](ENGINE_PRINCIPLES.md), [QUALITY_GATES.md](QUALITY_GATES.md), [ARCANA_READINESS.md](ARCANA_READINESS.md) e cabeçalhos públicos |
| **3. ADRs** | Registram decisões arquitetônicas tomadas, alternativas descartadas e consequências. | [docs/adr/](adr/README.md) |
| **4. Handoffs, Encerramentos e Baselines** | Registram entregas concluídas e evidências medidas de cada época (**imutáveis como histórico**; correções entram via errata datada). | `docs/handoffs/`, `docs/releases/`, `benchmarks/baselines/` |
| **5. Roadmap** | Organiza sequência evolutiva, prioridades, dependências e critérios de maturidade. O HTML reflete esta mesma visão sem divergência silenciosa. | Este documento ([MASTER_ROADMAP.md](MASTER_ROADMAP.md)), [AGI_Master_Roadmap.html](vision/AGI_Master_Roadmap.html), [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md) e [RESEARCH_BACKLOG.md](RESEARCH_BACKLOG.md) |
| **6. World Bible** | Contém o **cânone criativo e científico aprovado** do universo (separado de *Research Library* e *World Specification*). | Semente atual em [vision/GAME_DESIGN.md](vision/GAME_DESIGN.md) (Seções 9–12); desdobramento dedicado conforme aprovação humana |
| **7. Agent Skills** | Contêm procedimentos operacionais e armadilhas reais de sistemas **já existentes**. | [`.agents/skills/`](../.agents/README.md) |
| **8. Art Bible** | Contém identidade artística aprovada, referências, exemplos rejeitados e fluxo de curadoria humana. | Diretriz inicial em [vision/GAME_DESIGN.md](vision/GAME_DESIGN.md) (Seção 13); desdobramento dedicado na produção artística |

---

## 3. Roadmap da Engine até a `AGI Engine 1.0`

Os marcos concluídos (`v0.1`–`v0.6.3.1`) preservam sua numeração real. A organização `v0.6.x`–`v1.0` é indicativa e orientada por dependências reais de produto, não uma promessa rígida de calendário.

```mermaid
flowchart TD
    subgraph T0["Fundação Tecnológica Concluída (v0.1 – v0.5.3)"]
        F1["v0.1 – v0.2.2: Core, D3D12, Profilers & Hardening"]
        F2["v0.3.0 – v0.4.0: DoD Core, SlotMap & Scalable Physics"]
        F3["v0.5.0 – v0.5.3+: Character, Assets, Village, Skills & Input Events"]
        F1 --> F2 --> F3
    end

    subgraph T1["Prioridade Imediata — RPG Funcional (v0.6.x – v0.7.x)"]
        R1["v0.6.0: AGI Arcana & Artefatos Demoníacos"]
        R2["v0.6.1 – v0.6.7: RPG Core, AGI Elements, Progressão Orgânica (entregues), Inventário & Equipamentos, Identidade & Karma, Physics Advanced, Motion Advanced"]
        R3["v0.7.x: FIRST PLAYABLE (Primeira Aventura Completa)"]
        F3 --> R1 --> R2 --> R3
    end

    subgraph T2["Amadurecimento & Escala (v0.8.x – v1.0)"]
        M1["v0.8.x: Refinamento de Gameplay, Animação, Áudio, VFX, Render/Clima, Streaming & Início Compression Lab"]
        M2["v0.9.x: Production Readiness (AGI Forge, Pipeline de Compressão, Escala Social & Console Readiness)"]
        M3["v1.0: AGI Engine 1.0 (Specialized Systemic Open-World RPG Engine)"]
        R3 --> M1 --> M2 --> M3
    end

    subgraph TOpt["Pesquisa Opcional / Fronteira (Não Bloqueante)"]
        O1["Renderização Preditiva, LLM Local sem Autoridade & Magia Espaço-Temporal"]
    end

    M1 -. "investigação isolada" .-> O1
```

### 3.1. Marcos Concluídos (`v0.1` – `v0.6.3.1`) — *Implementado*

| Versão | Entrega | Estado |
| :--- | :--- | :--- |
| **`v0.1.0`** | Protótipo fundador Win32 + D3D12 Forward + física rígida inicial. | **Implementado** |
| **`v0.2.0` – `v0.2.2`** | *Performance Foundation & Hardening*: arenas de upload seguras, GC por fence, profilers CPU/GPU (publicação por *epoch*, ADR 0002), `agi_benchmarks` e baselines históricas. | **Implementado** |
| **`v0.3.0`** | *Data-Oriented Foundation*: `SlotMap` geracional (ADR 0003), zero alocação estacionária na física, sync por mudanças (ADR 0004), TRS SSE2 + upload único por frame (ADR 0005/0006). Encerrada com exceção explícita para cauda `P95/P99`. | **Implementado** (*cauda P95/P99 adiada*) |
| **`v0.4.0`** | *Scalable Physics*: broadphase por duas `DynamicAabbTree` (ADR 0007) e consultas espaciais (`raycast`, `overlap*`, `sphereCast`, `capsuleCast`). | **Implementado** |
| **`v0.5.0`** | *Character Controller & Playground*: cápsula cinemática varrida, câmeras 1P/3P em paridade, `InputMap`, gamepad e `agi_playground`. | **Implementado** |
| **`v0.5.1`** | *Arcana Physics Readiness*: sono por ilhas com *wake-up* por suporte, correção de restituição/prensa lenta e contratos em [ARCANA_READINESS.md](ARCANA_READINESS.md). | **Implementado** |
| **`v0.5.2`** | *Asset Foundation & Nordic Village*: importador `glTF/GLB`, `AssetCache`, `SceneManifest` (`.scene`), *frustum culling* e cenário espacial `agi_village` (~150×150 m). *(Nota: entrega o ambiente físico/arquitetônico da vila, não ainda a simulação social autônoma completa.)* | **Implementado** |
| **`v0.5.3` + `2abbbf9`** | *Playtest Fixes, Agent Skills & Sub-Frame Input*: colisores ajustados aos modelos, terreno visual = físico, sombras alinhadas a texel, sonda de chão junto a obstáculos baixos, `CollisionDebugView` (`F3`), 8 *Agent Skills* e bordas de input por eventos (`0c46522`). | **Implementado** (*playtest humano pendente*) |
| **`v0.6.0`** | *Arcana & Combat Foundation*: manifestações mágicas com ciclo de vida explícito (`ArcanaWorld`: telecinese, campos gravitacionais, corte de energia, aprimoramento), três artefatos de antimagia (anulação, reflexão, absorção), combate com espada (`SwordFighter`) e área de experimentação jogável no `agi_village` ([v0.6](V0_6_ARCANA_AND_COMBAT.md)). | **Implementado** (*playtest humano pendente; valores experimentais*) |
| **`v0.6.1`** | *RPG Core*: combatentes com identidade geracional (`rpg::RpgWorld`), atributos e propriedades derivadas, vida, mana e stamina com custos nas ações, efeitos temporários, caminho único de dano (defesa ativa, defesa física, resistência, imunidade, morte), dano por impacto físico e queda a partir de `PhysicsWorld::impacts`, estados essenciais fora da fila de eventos, bancada com cinco alvos e HUD temporário no `agi_village` ([v0.6.1](V0_6_1_RPG_CORE.md)). | **Implementado** (*playtest humano pendente; atributos, fórmulas e valores experimentais, não cânone*) |
| **`v0.6.2`** | *Elements*: matéria com propriedades por substância (`Substance` no `PhysicsMaterial`) e estado por instância (`elements::ElementWorld`: temperatura, água e gelo, combustão, poças que congelam em gelo físico, pulsos elétricos, vento por arrasto); cinco manifestações elementais no `ArcanaWorld` (projétil de fogo, gelo, raio e água, zona térmica, rajada) sob as três espadas; dano só pelo `RpgWorld` a partir de exposição e carga; área de Elementos no `agi_village`; deduplicação de dano sem limite de fontes ([v0.6.2](V0_6_2_ELEMENTS.md)). | **Implementado** (*playtest humano pendente; modelos físicos simplificados e valores experimentais, não cânone*) |
| **`v0.6.3`** | *Organic Progression*: o personagem como identidade estável separada do combatente (`progression::ProgressionWorld`, `CharacterId`); quatro estados independentes (valores permanentes dos stats do RPG Core, prática por perícia, conhecimento, desbloqueios) e o resto derivado; prática relatada a partir de resultados autoritativos, com repetição, limite por ação e frescor; fontes de capacidade, treinamento, aquisição única e conhecimento; técnica conhecida que ainda exige controle ou capacidade; persistência testada do estado de progressão; bancada de Progressão no `agi_village`, contratos de repertório e seleção de habilidades ([v0.6.3](V0_6_3_ORGANIC_PROGRESSION.md)). | **Implementado** (*playtest humano pendente; curvas, pesos e nomes experimentais, não cânone; sem conteúdo narrativo e sem save do jogo*) |
| **`v0.6.3.1`** | *Player Experience Foundation*: interface em espaço de tela sobre o que já existia, sem mecânica nova. `ui::Canvas` e `ui::Renderer` (texto, retângulos, imagens, clipping, um passe alpha depois do mundo); HUD de três barras (mana, vida, stamina) sem números, com o que está equipado e o que está ativo; menu de magia por categorias com seleção direta de cada técnica e variante, custos e requisitos lidos dos sistemas; favoritos e oito atalhos configuráveis; armas e artefatos; laboratório à parte para os comandos de experimentação; o jogo pausa com um menu aberto e o input do menu não vaza para o jogo ([v0.6.3.1](V0_6_3_1_PLAYER_EXPERIENCE.md)). | **Implementado** (*primeira experimentação do responsável positiva, playtest completo pendente; texto só Latin-1 com a fonte do sistema; controle parcial; sem inventário*) |
| **`v0.6.4`** | *Inventory & Equipment*: `agi::inventory::InventoryWorld` (definição, instância, representação e conhecimento separados; pilhas, peso e carga, cinco lugares de equipamento como efeitos vestidos do RPG Core, consumíveis, itens soltos ligados a corpos rígidos, save e restore); armas que mudam tipo, dano e custo do golpe; 21 itens no vilarejo; páginas de inventário e de armas; fundação de Legados (descrição como projeção do conhecimento, `reveal`) sem investigação ([v0.6.4](V0_6_4_INVENTORY_AND_EQUIPMENT.md)). | **Implementado** (*playtest pendente; sem economia, crafting, durabilidade, contêineres, segunda mão nem itens em atalhos; a arma desenhada na mão é sempre a espada; conteúdo experimental*) |

### 3.2. `v0.6.x` — RPG Foundation — *Em andamento (`v0.6.0` a `v0.6.4` entregues)*

O conteúdo exato das subversões pode ajustar-se às dependências práticas descobertas no código; **o combate é integrado incrementalmente ao longo de toda a `v0.6.x`**.

- **Pré-requisito / Abertura da `v0.6.0` (Responsividade):** executar playtest humano da `v0.5.3` + `0c46522`, decidir se gamepad/jump-buffer exigem ajuste imediato e aplicar os ajustes cirúrgicos de gravidade local mapeados em [ARCANA_READINESS.md](ARCANA_READINESS.md) (`CharacterController::jump` usando `gravity()`, vetor opcional `gravityOverride` por `RigidBody`).
- **`v0.6.0` — AGI Arcana & Artefatos Demoníacos — *implementado*** (o que foi entregue, com limites e decisões experimentais, está no [handoff v0.6.0](handoffs/v0.6.0.md); do pré-requisito acima, `gravityOverride` entrou, o salto manteve a decolagem pela gravidade do mundo por decisão registrada em [ARCANA_READINESS.md](ARCANA_READINESS.md), seção C, e **o playtest humano continua pendente**). Escopo planejado:
  - Conjunto inicial enxuto e representativo de magia física: **Telecinese** (seleção, levantamento, atração/repulsão, distância, rotação, arremesso com massa/torque/colisão reais), **Gravidade Local** (redução, aumento, inversão, redirecionamento e volumes localizados sobre corpos e personagem) e **Magia Aplicada a Armas** (aprimoramento temporário, manipulação física e projeção de cortes de energia).
  - Experimentação jogável das **três espadas demoníacas de antimagia** (decisão criativa aprovada: antimagia rara ligada a artefatos, não escola convencional): **Anulação** (encerra sustentação mágica ativa sem reverter consequências físicas já produzidas), **Reflexão** (redireciona manifestações elegíveis preservando atribuição e sem loops infinitos) e **Absorção** (captura limitada com leitura visual clara; reutilização experimental).
  - Feedback visual (VFX) funcional e legível, sem exagero luminoso.
- **`v0.6.1` — RPG Core — *implementado*** ([regras, fórmulas e valores](V0_6_1_RPG_CORE.md); [handoff](handoffs/v0.6.1.md)): vida, mana e stamina, atributos (proposta experimental de sete, cinco com consequência), resistências, defesa física, bloqueio ativo com custo, efeitos temporários, morte e reinício, custos de ataque e de magia, dano por impacto físico e queda, alvos com perfis distintos e HUD temporário. Ficou de fora, por não ter sido pedido ou não caber: esquiva, quebra de postura, inimigos com IA. **Playtest humano pendente.**
- **`v0.6.2` — AGI Elements — *implementado*** ([especificação, propriedades, simplificações e controles](V0_6_2_ELEMENTS.md); [handoff](handoffs/v0.6.2.md)): fogo, gelo, eletricidade, água e vento agem sobre propriedades materiais compartilhadas, não sobre uma tabela de combinações. Temperatura, umidade, combustão e condutividade pertencem à matéria (`elements::ElementWorld`), não aos atributos de RPG; o dano térmico, de frio e elétrico é decidido pelo `RpgWorld` a partir do que a matéria reporta. Anular, refletir e absorver agem na manifestação, nunca na consequência física já produzida. *Pendências reais:* playtest humano; superfícies molhadas não mudam a aderência (só o gelo muda); corpos maiores que 3 m não têm temperatura própria; sem fluidos, sem escoamento, sem clima.
- **`v0.6.3` — Organic Progression — *implementado*** ([especificação, fórmulas, experimentos e controles](V0_6_3_ORGANIC_PROGRESSION.md); [handoff](handoffs/v0.6.3.md)): progressão por prática significativa, sem classes, sem nível global e sem escalonamento de inimigos. Conhecimento, proficiência, capacidade e desbloqueio são estados independentes do personagem; controle, eficiência e domínio derivam deles. A prática é relatada pelo jogo a partir dos mesmos resultados que decidem o dano, nunca de eventos; conjurar no vazio não ensina, a mesma coisa repetida vale menos e uma manifestação não rende além do limite de uma ação. Os quatro caminhos de aquisição de poder aprovados como direção criativa (ressonância primordial, reconstrução da essência, vestígios das entidades, compreensão das leis) existem como **contratos genéricos de fonte** (capacidade, treinamento, aquisição única, conhecimento), sem nenhum conteúdo narrativo no runtime. *Pendências reais:* playtest humano; todas as curvas e pesos; domínio por disciplina, não por técnica; sem inimigos que revidem para dar desafio ao combate; a persistência é a do estado de progressão, não a do jogo; controle (gamepad) sem as teclas novas.
- **`v0.6.3.1` — Player Experience Foundation — *implementado*** ([especificação e controles](V0_6_3_1_PLAYER_EXPERIENCE.md); [handoff](handoffs/v0.6.3.1.md)): entrega intermediária pedida depois da experimentação da `v0.6.3`, cujas teclas e seleção sequencial dificultavam o teste. HUD e menus em espaço de tela substituem a memorização de teclas: as teclas antigas ficaram restritas aos roteiros `--arcana-demo`. Nenhuma regra de jogo mudou; a interface só lê os sistemas autoritativos. A fundação (`Canvas`, passe, listas, favoritos por identidade estável, pausa e isolamento de input) é a que a `v0.6.4` reutiliza. *Pendências reais:* avaliação humana da qualidade visual e dos controles; tipografia própria; ícones por técnica; paridade no controle; laboratório sem grupos.
- **Sequência proposta pelo responsável (2026-11-28, ampliada em 2026-11-29) para o restante da `v0.6.x`** — *proposta de ordem; escopo de cada uma a detalhar na sua abertura; nenhuma delas está implementada*:
  - **`v0.6.4` — Inventory & Equipment — *implementado*** ([especificação](V0_6_4_INVENTORY_AND_EQUIPMENT.md); [handoff](handoffs/v0.6.4.md)). *Escopo original:* separação estrita entre definição/instância persistente de gameplay e malha visual (itens funcionam com *placeholders*), empilhamento, equipamento ativo, propriedades, efeitos, valor, estado, armaduras sobre a defesa física do RPG Core e suporte a artefatos únicos (sem complexidade econômica prematura).
  - **`v0.6.5` — Identity & Karma — *implementado*** ([especificação](V0_6_5_IDENTITY_AND_KARMA.md); [handoff](handoffs/v0.6.5.md)): identidade persistente (`identity::CharacterId`, a mesma da progressão e do inventário), registro objetivo de acontecimentos, testemunhas por distância, cone de visão, oclusão física e alcance de identificação, conhecimento próprio com fonte e confiança, crença derivada, opinião individual e de grupo que nasce só do que cada um sabe, leis locais separadas da moral, rumores com decaimento e sem ciclos, propriedade com roubo e devolução, ajuda e proteção; karma só como métrica experimental que ninguém no mundo conhece. *Escopo original:* identidade persistente, histórico de ações, karma situado e reputação regional/grupal/individual não-onisciente (reação apenas ao que NPCs presenciaram, descobriram ou ouviram por testemunhas/rumores). *Pendências reais:* playtest humano; IA de NPC, diálogos, facções, missões e economia (só contratos); percepção auditiva desligada; o inventário dos NPCs e o mundo não são salvos; valores, leis e números experimentais.
  - **`v0.6.6` — Physics Advanced — *implementado*** ([especificação](V0_6_6_PHYSICS_ADVANCED.md); [handoff](handoffs/v0.6.6.md)): gravidade sem `+Y` embutido na física (suporte, sono com suporte, guarda de emenda) e campos que desvanecem na borda; juntas (distância, fixa, dobradiça com limites e motor, corrediça) com sono e wake-up através delas; sensores sem resposta e eventos de contato por corpo; colisores cápsula, casco convexo e composto com matriz de combinações suportadas; CCD por varredura opcional por corpo; contratos de integridade (personagem, portas, telecinese, lâmina) e a bancada de colisão no `agi_village`. *Escopo original:* juntas e restrições; sensores e *triggers*; colisores convexos e representações avançadas; CCD seletivo; referenciais gravitacionais arbitrários; robustez e integração com Arcana. *Pendências reais:* playtest humano; malha estática e *heightfield* adiados (sem consumidor; o personagem precisa de contato por triângulo, `v0.6.7`); a garantia do CCD varrido é do centro do corpo, e cinemáticos rápidos e teleportes não são varridos; juntas, sensores e formas novas fora do `.scene` e do save; a queda d'água do `ElementWorld`, a câmera e o salto do personagem ainda assumem `+Y` (`v0.6.7`); a lâmina ainda atravessa obstáculos visualmente (gate da `v0.6.7`). No checkpoint de fechamento (2026-11-29) a telecinese passou a varrer o que segura por padrão (`ArcanaConfig::sweepHeldBodies`), com o golpe varrido entregue ao solver.
  - **`v0.6.7` — Motion Advanced** — *marco proposto (2026-11-29); depende da `v0.6.6`*. **Gate obrigatório, registrado pelo responsável em 2026-11-29: a espada não atravessa visualmente obstáculos sólidos** (não basta o dano ser bloqueado); [requisito, proposta, tolerâncias, consultas físicas a aprimorar e casos de regressão](V0_6_7_BLADE_COLLISION.md); a milestone não fecha sem `agi_blade_clearance_tests --gate` passando. Escopo: **reorientação gravitacional do jogador**, funcionalidade aprovada pelo responsável. O jogador deverá poder alterar a direção da própria gravidade, cair em direção à superfície escolhida, caminhar em paredes e em tetos, correr e saltar sob gravidade arbitrária, combater e usar magia nesses referenciais e voltar à orientação normal. Controlador, suporte, colisão, câmera, movimento, animação e combate deverão compartilhar um mesmo referencial coerente. Anular uma manifestação gravitacional sustentada poderá devolver o jogador à gravidade efetiva restante, preservando as consequências físicas (a velocidade que já tinha, onde já estava). *Linhas propostas no mesmo marco:* esquiva, movimentação avançada e melhorias de câmera. **Dungeons gravitacionais não são requisito do *First Playable*.** *Unidades entregues (o marco segue aberto; a versão no código continua 0.6.6):* **`v0.6.7A` — a espada sólida** ([especificação](V0_6_7_BLADE_COLLISION.md); [handoff](handoffs/v0.6.7A.md)): gate cumprido. **`v0.6.7B` — gravidade direcional** ([especificação](V0_6_7B_DIRECTIONAL_GRAVITY.md); [handoff](handoffs/v0.6.7B.md)): o `up` do personagem segue a gravidade que ele sente (do mundo, de um campo ou própria), a câmera leva o seu referencial junto, e ele anda, corre, salta e combate em paredes e tetos pelo mesmo código; os campos gravitacionais existentes passam a reorientar quem está dentro; bancada de gravidade no `agi_village`. *Divergências deste texto, ditas na especificação:* a reorientação foi entregue como capacidade da engine e controles de bancada (`G`, `H`, `N`, `J`), **não como magia** (sem custo, sem manifestação, fora do menu); anular devolve a gravidade restante para **campos**, não para a gravidade própria, que ainda não é manifestação; **esquiva** e **animação** não foram feitas. *Pendências reais:* playtest humano das duas unidades; a magia de reorientação; esquiva; contato por triângulo.
  - *A ordem `v0.6.4` → `v0.6.5` (Inventory & Equipment, Identity & Karma), depois da `v0.6.3` entregue, está preservada; `v0.6.6` e `v0.6.7` vêm depois dela e não a bloqueiam.*

### 3.3. `v0.7.x` — First Playable (Primeira Aventura Completa) — *Prioridade Imediata de Produto*

Construir a primeira aventura fechada de começo, meio e fim utilizando assets temporários onde necessário (escopo ilustrativo possível de `~20 a 40 minutos`, não requisito rígido; meta aspiracional de alcançar rapidamente em dias de foco intensivo, sem promessa de prazo).

**Fluxo completo exigido (13 passos):**
1. Entrar no vilarejo · 2. Explorar o ambiente · 3. Conversar com NPCs · 4. Receber uma missão · 5. Preparar o personagem · 6. Equipar armas e itens · 7. Utilizar combate e magia · 8. Entrar em uma *dungeon* compacta (já demonstrando identidade monumental e camadas históricas) · 9. Enfrentar desafios, inimigos e interações físicas/arcanas · 10. Resolver o objetivo · 11. Retornar ou alcançar conclusão narrativa/sistêmica · 12. Receber consequências e recompensas · 13. Salvar e carregar a progressão.

**Magia elemental no First Playable:** fogo, gelo, eletricidade, água e vento, entregues na `v0.6.2` ([especificação](V0_6_2_ELEMENTS.md)), fazem parte do repertório da primeira aventura (passos 7 e 9), ao lado da telecinese, da gravidade local e das espadas de antimagia. A reorientação gravitacional do jogador (`v0.6.7`) e dungeons gravitacionais **não** são requisito do *First Playable*.

**Interface de magia — *implementada na `v0.6.3.1`*** ([especificação](V0_6_3_1_PLAYER_EXPERIENCE.md)): HUD, menu de magia por categorias com seleção direta, favoritos, oito atalhos configuráveis, armas e artefatos e um laboratório à parte; teclado e mouse completos, controle parcial; **o tempo pausa** com um menu aberto (decisão experimental, a confirmar jogando); a integração com inventário e equipamentos fica para a `v0.6.4`. *Registro da proposta original (2026-11-29):* o responsável queria substituir a seleção sequencial de habilidades (`Tab`) por uma interface de magia inspirada na liberdade da de *Skyrim*, com identidade visual própria (não uma cópia). Proposta de conteúdo: categorias de magia; habilidades conhecidas, com as desconhecidas ausentes ou veladas; custo e requisitos de cada uma (o que falta: conhecimento, capacidade única, controle ou reserva); seleção das habilidades ativas; favoritos; atalhos configuráveis; navegação por teclado, mouse e controle em paridade; integração futura com inventário e equipamentos (`v0.6.4`). A `v0.6.3` entregou apenas os contratos de que ela precisa: `ArcanaGame::repertoire()` (as habilidades com categoria, grau, custo e o que impede o uso) e a seleção direta `PlayerCommands::selectAbility`. **Questão de design que estava em aberto** (se o tempo pausa, desacelera ou segue normal enquanto a interface está aberta): a `v0.6.3.1` pausa.

**Critérios de aprovação do First Playable:**
- Jogável integralmente de ponta a ponta sem bloqueios críticos (*softlocks*/crashes);
- Combate compreensível e responsivo; magia sistêmica inicial funcional, a elemental incluída; movimentação fluida em 1P/3P;
- Interface (HUD, inventário, diálogo, missão, save/load) funcional e navegável em teclado/mouse e controle;
- Estado persistente básico confiável (salvar/carregar preserva inventário, missão, mundo relevante e consequências);
- **Aprovação explícita em playtest humano.**

### 3.4. `v0.8.x` — Gameplay Refinement & Advanced Technology — *Planejado / Experimental*
Evolução proporcional guiada pelas dores reais medidas após o *First Playable* (sem bloquear experimentação e conceitos artísticos em paralelo):
- Refinamento profundo de combate + **animação esquelética integrada** (`AGI Animation`: blending, IK de pés/mãos/olhar, skinning GPU);
- **Áudio físico e espacial** (`AGI Resonance`: impactos/atrito híbridos modal+samples, reverberação monumental, oclusão e percepção auditiva de NPCs);
- **VFX com identidade própria** (campos vetoriais, poeira/matéria, dissolução de antimagia, controle de *overdraw*);
- **Renderização e Iluminação escaláveis** (`AGI Render` + `AGI Radiance`: PBR/GGX, HDR, cascatas solares estáveis, iluminação global híbrida raster/compute sem exigir RT, atmosfera de alta latitude, *culling* por portais/hierarquia para dungeons monumentais);
- **Clima e Elementos acoplados** (`AGI Weather`, `Cryosphere`, `Hydrology`, `Elements`: estado compartilhado de calor, umidade, gelo, neve, vento e neblina afetando mundo e NPCs; a primeira fundação de `AGI Elements` foi antecipada para a `v0.6.2`, e aqui fica o seu acoplamento ao clima e à escala de mundo);
- **Streaming regional** (`AGI World`) e **paralelismo multi-core** (`Job System` + SIMD quando justificados por perfil);
- **Abertura da pesquisa do `AGI Compression Lab`** conforme o volume real de assets começar a crescer.

### 3.5. `v0.9.x` — Production Readiness — *Planejado*
- **Ferramentas de autoria sob demanda (`AGI Forge`):** laboratórios paramétricos de terreno/vegetação/arquitetura, inspeção de NPCs/missões/colisores/iluminação, integração Blender/Python/Geometry Nodes e fluxo humano de aprovação em 8 estágios com *bake* determinístico;
- **Pipeline maduro do `AGI Compression Lab`:** separação autoria $\rightarrow$ distribuição $\rightarrow$ runtime, empacotamento, *streaming* comprimido sem *stalls*, atualizações diferenciais e estudo prático da meta aspiracional `< 20 GB`;
- **Simulação social escalável (`AGI Cognitive` + `AGI Society`):** rotinas, memória estruturada, economia regional e orçamento adaptativo multirresolução (LOD 0/1/2);
- **Preparação de portabilidade (`Console Readiness`):** isolamento limpo de plataforma/API gráfica e disciplina de orçamentos de memória visando futuro port para **PlayStation 5**;
- Estabilidade de longa duração, polimento técnico e produção de conteúdo representativo (*Commercial Vertical Slice*).

### 3.6. `v1.0` — Specialized RPG Engine — *Objetivo de Longo Prazo*
Engine madura, validada em produção real e especializada em RPGs de mundo aberto com gameplay sistêmico. **Não é declarada por checklist burocrático**, mas por evidência integrada nos quatro eixos da Seção 4.

> **Rastreabilidade histórica com as 16 fases anteriores (`v0.2.1`):** Fases 1–3 e metade *Motion* da Fase 4 foram entregues entre `v0.2.0` e `v0.5.3` (junto com a base espacial de assets/vila). A metade *Arcana* da Fase 4 e os núcleos jogáveis da Fase 12 sobem para `v0.6.x`–`v0.7.x` (*First Playable*). Fases 5–10 distribuem-se proporcionalmente em `v0.8.x`; Fase 11 (*Forge*) e a escala completa das Fases 12/14 consolidam-se em `v0.9.x`; Fase 13 (*Generative Dialogue*) e Fase 16 (*Advanced Research*, mais renderização preditiva) permanecem trilhas **opcionais não-bloqueantes**; a Fase 15 (*The Northern Valley*) corresponde ao roadmap próprio do jogo (Seção 5).

### 3.7. Prioridade transversal futura — a engine pronta para receber conteúdo de produção — *Proposta registrada (2026-11-29)*

O ecossistema AGI passará, aos poucos, de desenvolver tecnologia a produzir jogo. Fica registrada, **sem alterar nenhum marco acima e sem antecipar `Production Readiness`**, a necessidade de preparar o mínimo na engine para receber o que os laboratórios da `AGI Forge` vierem a produzir. Os laboratórios são **projetos de produção separados do runtime**; nenhum foi iniciado e nenhum gerador pertence à engine.

| Laboratório (proposta) | O que produziria | O que a engine precisaria aceitar (a detalhar quando houver conteúdo real) |
| :--- | :--- | :--- |
| `Character Lab` | humanos gerados parametricamente | malhas com esqueleto e variações; hoje o importador `glTF` não lê *skins* |
| `Creature Lab` | animais e monstros | o mesmo, com esqueletos não humanoides e colisores por parte |
| `Object Lab` | objetos e mobiliário | arquétipos de `.scene` com material físico e substância; é o caminho que já existe |
| `Architecture Lab` | estruturas e edifícios | colisores compostos e interiores; hoje declarados à mão por arquétipo |
| `Animation Lab` | geração offline, *retargeting* e adaptação matemática de movimentos | um formato de animação e o `AGI Animation` (`v0.8.x`), que ainda não existe |

A ordem `v0.6.4` (Inventory & Equipment) → `v0.6.5` (Identity & Karma) → `v0.6.6` (Physics Advanced) → `v0.6.7` (Motion Advanced) → `v0.7.x` (First Playable) permanece como está. Quando e em que marco essa preparação entra é decisão do responsável.

---

## 4. Critérios de Maturidade da `AGI Engine 1.0`

Critérios mensuráveis específicos por subsistema serão fixados antes da abertura da `v0.9.x`, sem porcentagens arbitrárias de conclusão e distinguindo **capacidades obrigatórias para o produto** de **pesquisas opcionais**.

| Eixo | Capacidades obrigatórias para declarar `AGI Engine 1.0` | Pesquisas opcionais (não bloqueiam a `1.0`) |
| :--- | :--- | :--- |
| **Gameplay** | Aventura completa jogável; sistemas fundamentais de RPG integrados (atributos, combate refinado 1P/3P, magia sistêmica `Arcana` + artefatos, progressão por uso, inventário/equipamentos, NPCs contextualizados, diálogos, missões multi-abordagem quando apropriado, identidade/reputação não-onisciente e persistência completa). | Composição livre avançada de todas as disciplinas mágicas; bolhas temporais, reversão causal e portais não-euclidianos (`RES-10`). |
| **Tecnologia** | Renderização PBR escalável; iluminação híbrida avançada e sombras estáveis; animação esquelética integrada; áudio físico/espacial integrado; *streaming* regional sem *hitches* severos nos cenários representativos; simulação ambiental acoplada e simulação social proporcional ao escopo; ferramentas `AGI Forge` utilizáveis e pipeline de distribuição/compressão estável. | *Hardware Ray Tracing* (`DXR`); renderização adaptativa/preditiva (`RES-14`); diálogo generativo por LLM local (`RES-08`); síntese acústica procedural pura sem samples; meta instalada `< 20 GB` (`RES-15`). |
| **Engenharia** | Contratos públicos claros; suíte automatizada cobrindo regressões e níveis; validação CPU (ASan) e GPU (Debug Layer/GBV/falhas); performance e cauda (`P95/P99`) medidas em cenas reais do jogo; cadeia de latência investigada e medida; estabilidade em sessões prolongadas; gestão estrita de memória/fences e pipeline de build reproduzível nos 4 perfis. | Port de console já certificado (depende de acesso externo a SDK/devkit oficial). |
| **Produção** | Assets versionados com separação autoria/distribuição/runtime; licenças auditadas (`assets/LICENSES.md`); fluxo formal de aprovação artística humana; mundo autoral fixo preservado sem regeneração acidental; integração ágil de conteúdo e **Vertical Slice representativo** rodando sobre a engine. | Campanha completa do jogo final (*RPG 1.0*, que pertence às Fases 6–9 do Produto). |

---

## 5. Roadmap do Jogo e Estratégia Comercial (`AGI Engine 1.0` $\neq$ `RPG 1.0`)

As fases de produto admitem sobreposição controlada (por exemplo, direção de arte e narrativa evoluem em paralelo à `v0.8.x` sem esperar toda tecnologia final).

| Fase de Produto | Objetivo central | Relação aproximada com a Engine | Estado |
| :--- | :--- | :--- | :--- |
| **Phase 0 — Technical Foundation** | Fundação C++20/D3D12, física escalável, controlador 1P/3P, pipeline glTF/cenas, vilarejo base e Agent Skills. | `v0.1` – `v0.5.3` (`2abbbf9`) | **Implementado** |
| **Phase 1 — First Playable** | Primeira aventura completa (vila $\rightarrow$ NPC/missão $\rightarrow$ combate/magia $\rightarrow$ dungeon $\rightarrow$ conclusão $\rightarrow$ save/load) com assets temporários. | `v0.6.x` – `v0.7.x` | **Planejado (Prioridade #1)** |
| **Phase 2 — Gameplay Refinement** | Refinamento profundo de sensação de combate, magia, artefatos, progressão, áudio, animação e leitura espacial. | `v0.8.x` | **Planejado** |
| **Phase 3 — Authoring Tools** | Ferramentas enxutas `AGI Forge`, integração Blender, autoria assistida por matemática e pipeline de compressão/validação. | `v0.8.x` – `v0.9.x` | **Planejado** |
| **Phase 4 — Art & Narrative Production** | Consolidação da *World Bible* e *Art Bible* aprovadas pelo diretor humano e produção de assets/narrativa definitivos. | Paralelo `v0.8.x` $\rightarrow$ pós-`v0.9.x` | **Planejado** |
| **Phase 5 — Commercial Vertical Slice** | Experiência curta com acabamento artístico, sonoro, narrativo e técnico representativo da qualidade comercial pretendida. | `v0.9.x` – `v1.0` | **Planejado** |
| **Phase 6 — World Expansion** | Construção autoral das regiões, assentamentos, dungeons monumentais, facções e ecossistemas do jogo completo. | Pós-`v1.0` (evolução contínua) | **Planejado** |
| **Phase 7 — Alpha** | Todos os sistemas e arcos principais de conteúdo integrados e jogáveis do início ao fim. | Produção completa | **Planejado** |
| **Phase 8 — Beta** | Conteúdo completo, balanceamento, otimização multi-hardware, localização, acessibilidade e caça a defeitos. | Estabilização comercial | **Planejado** |
| **Phase 9 — Release** | Publicação comercial para **PC** e avaliação/execução de port para **PlayStation 5** (conforme acesso oficial e certificação). | Lançamento | **Planejado** |

### Diretrizes de Estratégia Comercial e Console Readiness
- **Investigação comercial futura (no momento oportuno, a partir do *Vertical Slice*):** demonstração pública jogável capaz de transmitir a **identidade própria do jogo** (não apenas competência de código), devlogs técnicos/artísticos, página na Steam, construção de comunidade, sessões de feedback com jogadores, avaliação de Kickstarter/financiamento coletivo ou parceria com *publisher*, e publicação PC + PlayStation 5 (Nintendo permanece apenas possibilidade futura aberta, sem compromisso).
- **Realismo jurídico e comercial:** não pressupor elegibilidade automática a programas de plataforma, incentivos ou campanhas; requisitos legais, fiscais, contratuais e de certificação serão verificados no momento adequado, sem prometer financiamento ou resultado comercial.
- **PlayStation 5 (`Console Readiness`):** Windows + D3D12 permanecem a plataforma primária atual. Não criar agora backend PS5 nem abstração multiplataforma genérica prematura; preservar desde já core C++ portável, gameplay desacoplado de D3D12/Win32, controle rigoroso de memória e fronteiras limpas para futura *Platform Abstraction Layer* e backend GPU especializado (detalhes em [TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md), Seção 7).

---

## 6. Mapa Consolidado de Subsistemas Conceituais

Os nomes abaixo definem **domínios de responsabilidade**, não obrigatoriamente bibliotecas independentes ou processos isolados (arquitetura detalhada em [TECHNICAL_VISION.md](vision/TECHNICAL_VISION.md)).

| Domínio | Responsabilidade central | Dependências principais | Estado em `v0.5.3` (`2abbbf9`) | Marco alvo |
| :--- | :--- | :--- | :--- | :--- |
| **`AGI Core`** | Memória, `SlotMap`, matemática, tempo, log; futuro *Job System* e SIMD em lote. | Base de todos os domínios | **Parcialmente implementado** | `v0.1`–`v0.3` / `v0.8.x` |
| **`AGI Performance Lab`** | `CpuProfiler`, timestamps GPU, `MemoryTracker`, `agi_benchmarks`, baselines e regressões. | `AGI Core`, `AGI Render` | **Implementado** (*níveis Quick/Val/Rel propostos*) | `v0.2.x` / contínuo |
| **`AGI Compression Lab`** | Compressão *lossless*/perceptual, teoria da informação, empacotamento, *streaming* comprimido e patches. | `AGI Core`, `AGI Forge`, `AGI World` | **Proposta** (*pesquisa pós-First Playable*) | `v0.8.x` – `v0.9.x` |
| **`AGI Render`** | Backend D3D12, upload arenas, fences, `glTF`/`AssetCache`, *culling*; futuro PBR, instancing, LODs. | `AGI Core`, `Platform` | **Parcialmente implementado** | `v0.2`–`v0.5.3` / `v0.8.x` |
| **`AGI Radiance`** | Sombras solares estáveis (hoje 1 mapa alinhado a texel); futuro cascatas, GI híbrida, atmosfera, DXR opcional. | `AGI Render`, `AGI World` | **Parcialmente implementado** | `v0.5.3` / `v0.8.x` |
| **`AGI Physics`** | Corpos rígidos 120 Hz, `DynamicAabbTree`, SAT, solver SI, sono por ilhas, consultas e CCD; desde a `v0.6.6`: juntas, sensores, eventos de contato, cápsula, casco convexo e composto, CCD por varredura, gravidade arbitrária. | `AGI Core` | **Implementado** (*malha estática e heightfield: adiados, sem marco*) | `v0.1`–`v0.5.1`; `v0.6.6` |
| **`AGI Motion`** | `CharacterController` por cápsula varrida, câmeras 1P/3P interpoladas e interface de forças/gravidade; aderência pelo atrito do chão (`v0.6.2`). | `AGI Physics`, `Input/Platform` | **Implementado** (*referencial gravitacional do personagem e da câmera: `v0.6.7B`; esquiva: proposta*) | `v0.5.0`–`v0.5.3`; `v0.6.7B` |
| **`AGI Arcana`** | Magia sistêmica (telecinese, gravidade local, corte de energia, aprimoramento, projéteis e zonas elementais, rajada; composição futura) e artefatos de antimagia. | `AGI Physics`, `AGI Motion`, `AGI Elements` | **Implementado** (`v0.6.0`, `v0.6.2`; *playtest humano pendente*) | **`v0.6.0`**, **`v0.6.2`** |
| **`AGI Combat`** | Combate responsivo 1P/3P (ataques, defesa, esquiva, *buffering*, colisões varridas, impacto físico/mágico). | `AGI Motion`, `AGI Physics`, `AGI Arcana`, `AGI Animation` | **Planejado** | **`v0.6.1`+** |
| **`AGI Progression`** | Atributos, recursos vitais, habilidades e progressão orgânica por prática significativa. | `AGI Combat`, `AGI Arcana`, `Persistence` | **Implementado** (fundação: atributos e recursos na `v0.6.1`; prática por resultado, conhecimento, capacidade permanente, desbloqueios únicos e persistência do estado de progressão na `v0.6.3`; *playtest humano pendente; sem conteúdo narrativo*) | **`v0.6.1`** (RPG Core) / **`v0.6.3`** |
| **`AGI Identity`** | Identidade persistente, karma situado, histórico de ações e reputação não-onisciente por testemunhas. | `AGI Society`, `AGI Cognitive`, `Persistence` | **Planejado** | **`v0.6.5`** |
| **`AGI World`** | Hoje `Scene` + `SceneManifest` + terreno da vila; futuro células, *streaming*, portais/PVS e deltas. | `AGI Core`, `AGI Physics`, `AGI Render`, `Persistence` | **Parcialmente implementado** | `v0.5.2` / `v0.7.x`–`v0.8.x` |
| **`AGI Cognitive`** | Diálogo/estado básico no *First Playable*; futuro percepção, memória, *Utility AI* + GOAP/FSM e LLM local opcional. | `AGI World`, `AGI Identity`, `AGI Resonance` | **Planejado** | `v0.7.x` / `v0.9.x` |
| **`AGI Narrative`** | Missões, diálogos autorais e consequências sistêmicas (tema central: antimagia em sociedade dependente de magia). | `AGI Cognitive`, `AGI Identity`, `AGI Society` | **Planejado** | `v0.7.x`+ |
| **`AGI Encounter`** | Desafios e encontros legíveis com múltiplas abordagens viáveis (combate, magia, furtividade, diplomacia). | `AGI Combat`, `AGI Arcana`, `AGI Cognitive`, `AGI World` | **Planejado** | `v0.7.x`–`v0.8.x` |
| **`AGI Animation`** | Esqueleto, *blending*, *inertialization*, IK de pés/mãos/olhar e *compute skinning* em paridade 1P/3P. | `AGI Motion`, `AGI Render` | **Planejado** | `v0.8.x` |
| **`AGI Resonance`** | Áudio híbrido (síntese modal/DSP + samples), espacialização, acústica monumental e estímulos auditivos p/ IA. | `AGI Physics`, `AGI Elements`, `AGI World` | **Planejado** | `v0.8.x` |
| **`AGI Elements`** | Estado material compartilhado: temperatura, umidade, combustão, congelamento e condutividade (`elements::ElementWorld`), com água e gelo localizados no chão e vento como força. | `AGI Physics` | **Implementado** (fundação, `v0.6.2`; *sem fluidos, escoamento nem clima*) | **`v0.6.2`** (fundação) / `v0.8.x` (clima) |
| **`AGI Weather`** | Clima regional, vento, chuva, neblina, estações e frentes com impacto em visibilidade e rotinas. | `AGI World`, `AGI Elements`, `AGI Radiance` | **Planejado** | `v0.8.x` |
| **`AGI Cryosphere`** | Acumulação, deformação e derretimento de neve e formação de gelo superficial. | `AGI Weather`, `AGI Elements`, `AGI Physics` | **Parcialmente implementado** (*apenas material físico `ice()`*) | `v0.8.x` |
| **`AGI Hydrology`** | Rios, correntes, empuxo, escoamento e umedecimento de materiais. | `AGI World`, `AGI Weather`, `AGI Physics` | **Planejado** | `v0.8.x` |
| **`AGI Society`** | Rotinas, famílias, ofícios, comércio, rotas e simulação socioeconômica em LOD adaptativo. | `AGI Cognitive`, `AGI Identity`, `AGI Weather` | **Planejado** | `v0.9.x` |
| **`AGI Forge`** | Ferramentas incrementais de autoria paramétrica, validação, *bake* e fluxo de aprovação humana. | `AGI Core`, `AGI Compression Lab`, Blender | **Parcialmente implementado** (*builders procedurais iniciais da vila*) | `v0.8.x`–`v0.9.x` |
| **Transversais (`Platform`, `Input`, `Inventory`, `UI/UX`, `Persistence`)** | Janela/input/gamepad (já existentes em `platform`/`input`); inventário (`v0.6.4`), fundação de UI de jogo entregue na `v0.6.3.1` (HUD e menus em espaço de tela), UI completa e save/load (`v0.7.x`; desde a `v0.6.3` existem o contrato de repertório e seleção de habilidades e a persistência só do estado de progressão), futura PAL de console (`v0.9.x`). | Cruzam engine e gameplay | **Parcialmente implementado** (`Platform`/`Input` ativos) | `v0.5` $\rightarrow$ `v0.9.x` |

---

## 7. Agentic Engineering e Catálogo de Skills

### 7.1. Fundação Existente Preservada (`.agents/skills/`) — *Implementado*
Doze skills canônicas operacionais em fonte única ([`.agents/README.md`](../.agents/README.md)):
`agi-cpp-engineering` · `agi-physics` · `agi-rendering` · `agi-performance` · `agi-responsive-gameplay` · `agi-testing` · `agi-assets` · `agi-delivery`, mais `agi-arcana` (`v0.6.0`), `agi-rpg-core` (`v0.6.1`), `agi-elements` (`v0.6.2`), `agi-progression` (`v0.6.3`) e `agi-ui` (`v0.6.3.1`), criadas quando seus sistemas passaram a existir.

### 7.2. Regras de Crescimento e Qualidade das Skills
1. **Nunca criar skills sobre sistemas inexistentes:** uma skill entra em `.agents/skills/` somente quando o sistema ou pipeline correspondente passa a existir no repositório ou entra em produção ativa.
2. **Consolidar sobreposições:** os nomes abaixo formam um **catálogo indicativo proposto**; especializações vizinhas devem ser fundidas em uma única skill concisa sempre que isso evitar fragmentação de contexto (preservando *progressive disclosure*, sem duplicar `AGENTS.md` nem criar uma skill por jargão).
3. **Continuidade operacional:** a cada defeito não-trivial resolvido com causa medida, atualizar a skill correspondente no mesmo ciclo com o aprendizado reutilizável. Subagentes e *hooks* especializados só entram quando provarem ganho concreto.
4. **Requisitos futuros para Skills Artísticas:** incluir referências aprovadas, exemplos rejeitados, comentários humanos, critérios artísticos e técnicos, restrições de orçamento/performance e procedimentos de validação de assets.
5. **Requisitos futuros para Skills Matemáticas:** ensinar quando aplicar cada modelo, hipóteses, limitações, derivação essencial, implementação eficiente, estabilidade numérica, validação contra oráculo e alternativas — proibidas compilações genéricas de fórmulas.

### 7.3. Catálogo Indicativo de Skills Futuras (*Proposta por Domínio e Fase*)

| Categoria | Skills propostas (consolidar conforme eficiência real) | Fase de ativação |
| :--- | :--- | :---: |
| **Gameplay** | `agi-arcana`, `agi-combat`, `agi-inventory`, `agi-game-balance`, `agi-npc-ai`, `agi-quest-design`, `agi-social-simulation` | `v0.6.x` – `v0.9.x` |
| **UI e UX** | `agi-game-ui`, `agi-game-ux`, `agi-gamepad-ux`, `agi-accessibility`, `agi-ui-rendering`, `agi-ui-motion` | `v0.7.x` – `v0.9.x` |
| **Engenharia, Ciência e Compressão** | `agi-applied-mathematics`, `agi-world-science`, `agi-material-science`, `agi-gpu-optimization`, `agi-streaming`, `agi-data-compression`, `agi-asset-compression`, `agi-information-theory`, `agi-platform-portability` | `v0.8.x` – `v0.9.x` |
| **VFX e Iluminação** | `agi-vfx`, `agi-magic-vfx`, `agi-particle-systems`, `agi-shader-art`, `agi-radiance`, `agi-volumetrics`, `agi-weather-vfx` | `v0.6.0` (base) / `v0.8.x` |
| **Áudio** | `agi-audio-engineering`, `agi-spatial-audio`, `agi-acoustics`, `agi-sound-design`, `agi-music-direction`, `agi-adaptive-music` | `v0.8.x` – *Phase 4* |
| **Arte e Modelagem** | `agi-art-direction`, `agi-concept-art`, `agi-3d-modeling`, `agi-blender`, `agi-technical-art`, `agi-materials`, `agi-texturing`, `agi-character-art`, `agi-environment-art`, `agi-rigging`, `agi-animation` | `v0.8.x` – *Phase 4* |
| **Autoria e Mundo** | `agi-level-design`, `agi-dungeon-design`, `agi-monumental-architecture`, `agi-historical-layering`, `agi-mathematical-authorship`, `agi-terrain-authoring`, `agi-vegetation-authoring`, `agi-world-coherence` | `v0.7.x` (dungeon) / `v0.9.x` |
| **Narrativa** | `agi-narrative-design`, `agi-dialogue-design`, `agi-mythology`, `agi-character-writing` | `v0.7.x` – *Phase 4* |
| **Qualidade Transversal** | `agi-anti-slop-review` | Quando fluxo de produção escalar |

---

## 8. Governança: Decisões Aprovadas vs. Propostas e Questões Abertas

| Tema | Aprovado (Diretriz Oficial / Cânone) | Proposta / Experimental / Aguardando Aprovação Humana |
| :--- | :--- | :--- |
| **Identidade e Produto** | RPG de mundo aberto 1ª/3ª pessoa em paridade, *offline*, sistêmico, com 17 pilares oficiais e prioridade imediata ao *First Playable*. | Título definitivo (*The Northern Valley* é provisório); rótulo artístico *Nordic Mythic Realism*; escopo de `~20–40 min` para a primeira aventura. |
| **Mundo e Autoria** | **Mundo final fixo, autoral e persistente** (não procedural por partida); algoritmos matemáticos atuam no desenvolvimento sob curadoria e aprovação humana em 8 estágios; separação *Research Library* / *World Bible* / *World Specification*. | Parâmetros orbitais e hipótese de **três luas**; nomes de países, facções, religiões, eventos históricos, protagonista e mitologia; avanço de tempo com o jogo fechado. |
| **Magia (`Arcana`) e Antimagia** | Magia integrada às leis físicas; **antimagia é poder raro restrito a artefatos demoníacos** (não escola convencional), estruturada nos **3 conceitos de espadas demoníacas** (anular, refletir, absorver); paridade de regras jogador/NPC. | Nomes/taxonomia de escolas mágicas; nomes, origens, portadores e demônios das 3 espadas; regras exatas de anulação/reflexão/absorção e eventual reúso de energia absorvida (a experimentar na `v0.6.0`). |
| **RPG, Combate e Sociedade** | Combate convencional plenamente viável; progressão orgânica por uso significativo sem classes rígidas (fundação entregue na `v0.6.3`); **quatro caminhos de aquisição de poder mágico como direção criativa** (ressonância primordial, reconstrução da essência, vestígios das entidades, compreensão das leis; 2026-11-28), sem balanceamento nem implementação definitiva; separação item lógico vs malha 3D; reputação não-onisciente por testemunhas/rumores; LLM local opcional **jamais** tem autoridade sobre estado. | Lista definitiva de atributos, fórmulas de XP, curvas e pesos da progressão da `v0.6.3` (`ProgressionConfig`, `PracticeRules`), nomes e conteúdo das fontes dos quatro caminhos, custo narrativo da espada demoníaca, confirmação jogando da pausa do tempo e da identidade visual da interface da `v0.6.3.1`, balanceamento, modelo de escalabilidade de inimigos (vedado autoescalonamento universal automático sem decisão) e eixos morais definitivos de karma. |
| **Performance, Compressão e Plataformas** | Hardware de referência (`Ryzen 7 5800X` + `RX 7700 XT 12 GB` + `32 GB RAM`); Windows + D3D12 como plataforma inicial; distinção estrita entre resolução nativa/interna/reconstruída; preservação de código portável para futura prontidão PS5; exceção histórica `P95/P99` mantida explícita. | Metas aspiracionais (`4K @ 120 FPS` reais, `1440p @ 120 FPS` intermediário, `~16,7 ms` *input-to-frame*, instalação `< 20 GB`, modos PS5 `4K/60` e `120 FPS`), renderização adaptativa/preditiva, níveis Quick/Validation/Release do Performance Lab, acesso a SDK/devkit PlayStation, possibilidade Nintendo e modelo comercial (Steam/Kickstarter/publisher). |
| **Input e Sensação (`v0.5.3` / `2abbbf9`)** | Eventos ordenados de teclado/mouse no frame (`0c46522`) integrados e validados por `agi_input_tap_tests`. | Playtest humano de movimentação/câmera/sombras da `v0.5.3`; decisão sobre carimbo de tempo para *jump buffer* em FPS baixo e tratamento de *polling* sub-frame em gamepad. |

---

## 9. Próxima Ação Concreta de Engenharia

> **Atualização `v0.6.7B` (2026-11-30):** duas unidades da `v0.6.7 — Motion Advanced` estão entregues e integradas, a espada sólida (`v0.6.7A`, [handoff](handoffs/v0.6.7A.md)) e a gravidade direcional (`v0.6.7B`, [handoff](handoffs/v0.6.7B.md)); o marco continua aberto. A ação corrente é: **(1)** o responsável jogar a *Bancada de gravidade* do `agi_village` (`F10`, primeira linha; `G`, `H`, `N`, `J`) pelo [roteiro](releases/evidence/v0.6.7B/README.md#roteiro-de-playtest), junto com o playtest pendente das entregas anteriores; **(2)** decidir a forma da magia de reorientação gravitacional e o que mais entra na `v0.6.7` (esquiva, câmera) antes de fechá-la. Nada disso foi iniciado.
>
> **Atualização `v0.6.6` (2026-11-29), superada pela de cima:** a `v0.6.6 — Physics Advanced` está entregue ([handoff](handoffs/v0.6.6.md)). A ação corrente é: **(1)** o responsável jogar a *Bancada de colisão* do `agi_village` (`F10`, depois `F3`) pelo [roteiro](V0_6_6_PHYSICS_ADVANCED.md#roteiro-de-playtest-humano), junto com o playtest pendente da `v0.6.0` à `v0.6.5`; **(2)** abertura da `v0.6.7 — Motion Advanced`, que não foi iniciada, recebe da `v0.6.6` os contratos de locomoção em parede e teto e tem um gate obrigatório já registrado: [a lâmina e o que é sólido](V0_6_7_BLADE_COLLISION.md).
>
> **Atualização `v0.6.3.1` (2026-11-29), superada pela de cima:** a `v0.6.3.1 — Player Experience Foundation` está entregue ([handoff](handoffs/v0.6.3.1.md)). A ação corrente é: **(1)** o responsável jogar o `agi_village` com a interface nova (`M`, `Q`, `X`, `F10`; o HUD mostra as teclas) e julgar a qualidade visual, a pausa e os controles (ele jogou alguns minutos no dia da entrega e disse ter gostado; não foi uma avaliação completa), junto com o playtest pendente da `v0.6.0` à `v0.6.3`; **(2)** abertura da `v0.6.4 — Inventory & Equipment`, que não foi iniciada e deve reutilizar esta fundação de UI.
>
> **Atualização `v0.6.3` (2026-11-29), superada pela de cima:** a `v0.6.3 — Organic Progression` está entregue ([handoff](handoffs/v0.6.3.md)). A ação corrente é: **(1)** playtest humano da `v0.6.0` à `v0.6.3` no `agi_village` (teclas `9`, `5` e `U`, painel `F1`), seguindo o [roteiro da especificação](V0_6_3_ORGANIC_PROGRESSION.md#roteiro-de-experimentação-manual) e ajustando `ProgressionConfig`, `PracticeRules`, `CombatRules` e o catálogo de `ProgressionContent.cpp`; **(2)** abertura da `v0.6.4 — Inventory & Equipment`, que não foi iniciada.
>
> **Atualização `v0.6.2` (2026-11-29), superada pela de cima:** a `v0.6.2 — AGI Elements` está entregue ([handoff](handoffs/v0.6.2.md)). A ação corrente é: **(1)** playtest humano da `v0.6.0`, da `v0.6.1` e da `v0.6.2` no `agi_village` (teclas `9` e `5`, painel `F1`), ajustando `ElementConfig`, `ArcanaConfig`, `RpgConfig` e `CombatRules`; **(2)** abertura da `v0.6.3 — Organic Progression`. `v0.6.6 — Physics Advanced` e `v0.6.7 — Motion Advanced` estão registradas como marcos propostos e não foram iniciadas.
>
> **Atualização `v0.6.1` (2026-11-28), superada pela de cima:** os dois itens abaixo são o registro da abertura da `v0.6.0`, já entregue. A ação daquele momento era: **(1)** playtest humano da `v0.6.0` e da `v0.6.1` no `agi_village` (tecla `9`, painel `F1`), ajustando `ArcanaConfig`, `SwordConfig`, `RpgConfig` e `CombatRules`; **(2)** abertura da `v0.6.2 — AGI Elements` sobre os tipos de dano e o formato de efeito que o RPG Core já declara ([handoff v0.6.1](handoffs/v0.6.1.md)).

1. **Verificação humana rápida (`agi_village` / `agi_playground`):** realizar o playtest humano pendente da `v0.5.3` + `2abbbf9` para validar sensação de movimento, câmera 1P/3P, resposta de toques curtos e estabilidade visual das sombras em movimento, confirmando se há qualquer bloqueio de responsividade.
2. **Início da `v0.6.0` (`feat/v0.6-arcana-foundation`):** implementar a fundação de **`AGI Arcana` e das três espadas demoníacas de antimagia** sobre os contratos já preparados em [ARCANA_READINESS.md](ARCANA_READINESS.md) (começando pelos ajustes pontuais de `CharacterController::jump` sob override de gravidade e vetor gravitacional opcional por `RigidBody`, seguidos por Telecinese, Gravidade Local, Magia em Armas e bancada experimental de Anulação/Reflexão/Absorção no Círculo Rúnico de `agi_village` e em `agi_playground`).
