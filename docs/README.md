# Documentação da AGI Engine

A versão declarada no código é **0.6.1** (*RPG Core*), sem tag e sem push.

- **Estado atual (`v0.6.1`):** fundação sistêmica de RPG sobre a magia e o combate da `v0.6.0`. `agi::rpg::RpgWorld` mantém combatentes com identidade geracional, atributos e propriedades derivadas, vida, mana e stamina, efeitos temporários e um único caminho de dano (defesa ativa com custo, defesa física, resistência por tipo, imunidade explícita, morte única); ataques custam stamina e magias custam mana, a telecinese cede quando a mana acaba, corpos arremessados e quedas ferem pela energia que a física reporta (`PhysicsWorld::impacts`), e nenhum estado essencial depende mais da fila de eventos da Arcana. O `agi_village` ganhou cinco alvos com perfis distintos, emissores que ferem, derrota e reinício, bancada (`F7`/`F8`/`F9`, `N`, `M`) e barras de vida, mana e stamina. Regras, fórmulas e valores em [v0.6.1 — RPG Core](V0_6_1_RPG_CORE.md); validação e limites no [handoff v0.6.1](handoffs/v0.6.1.md); números e capturas na [evidência](releases/evidence/v0.6.1/README.md). **Atributos, fórmulas e valores são experimentais, não cânone, e nenhum playtest humano foi realizado.**
- **Entrega anterior (`v0.6.0`, `9ccd3f8`):** primeira fundação jogável de magia sistêmica e combate. `agi::arcana::ArcanaWorld` mantém manifestações com ciclo de vida explícito (telecinese por mola amortecida com limites de força, campos gravitacionais com regra de sobreposição, corte de energia por *shape cast*, aprimoramento por modificadores derivados) e três artefatos de antimagia (anulação, reflexão, absorção); `agi::combat::SwordFighter` dá ataque leve, forte e defesa com varredura da lâmina; o `agi_village` joga tudo isso numa área de experimentação no Círculo Rúnico (tecla `9`). Regras e controles em [v0.6 — Arcana & Combat](V0_6_ARCANA_AND_COMBAT.md); validação e limites no [handoff v0.6.0](handoffs/v0.6.0.md); números e capturas na [evidência](releases/evidence/v0.6.0/README.md). **Nenhum playtest humano foi realizado: sensação de combate, de telecinese e escolha de teclas aguardam o responsável.**
- **Antes (`v0.5.3` + `2abbbf9`):** colisores do vilarejo medidos contra os modelos glTF e a malha do terreno (`0` buracos em `89.401` amostras), sombras direcionais alinhadas à grade de texels, sonda de chão corrigida junto a obstáculos baixos, `CollisionDebugView` (`F3`), *Agent Skills* canônicas em `.agents/skills/` e `InputSystem::frameEvents()` resolvendo perda de toques curtos de teclado/mouse dentro do mesmo frame (`agi_input_tap_tests` — ver [handoff v0.5.3](handoffs/v0.5.3.md) e [evidência de input](releases/evidence/v0.5.3/input-taps.md)). O playtest humano daquela entrega também segue pendente.
- **Histórico recente integrado:** `v0.5.2` (*Asset Foundation & Living Village*: `glTF 2.0/GLB`, `AssetCache`, `SceneManifest`, *frustum culling* e o cenário espacial `agi_village` — ver [V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md](V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md), [handoff v0.5.2](handoffs/v0.5.2.md) e [assets/LICENSES.md](../assets/LICENSES.md)); `v0.5.1` (sono por ilha com *wake-up* por suporte e solver estabilizado — [handoff v0.5.1](handoffs/v0.5.1.md), [evidência](releases/evidence/v0.5.1/README.md), [Arcana Readiness](ARCANA_READINESS.md)); `v0.5.0` (`CharacterController`, câmeras 1P/3P, `InputMap` e `agi_playground` — [v0.5](V0_5_CHARACTER_AND_PLAYGROUND.md), [handoff](handoffs/v0.5.0.md)); `v0.4.0` (`DynamicAabbTree` e consultas espaciais — [v0.4](V0_4_SCALABLE_PHYSICS.md), [handoff](handoffs/v0.4.0.md)); `v0.3.0` (*Data-Oriented Foundation*, encerrada em 2026-11-28 com **exceção explícita** adiando o gate de cauda `P95/P99` — [encerramento v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md), seção 11; histórico anterior em [v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md) e [auditoria](audits/2026-11-27-engineering-audit.md)).

## Autoridade documental

Para evitar fontes canônicas concorrentes (complementando a [ADR 0001](adr/0001-documentation-authority.md)):

1. **Código** (`engine/`, `sandbox/`, `shaders/`, `tests/`): descreve apenas o comportamento **atualmente implementado**. Uma implementação que diverge de contrato aprovado é defeito ou dívida técnica, nunca revogação tácita do contrato; o código atual tampouco restringe a visão futura.
2. **Contratos aprovados** ([AGENTS.md](../AGENTS.md), [ENGINE_PRINCIPLES.md](ENGINE_PRINCIPLES.md), [QUALITY_GATES.md](QUALITY_GATES.md), [ARCANA_READINESS.md](ARCANA_READINESS.md), cabeçalhos públicos): definem comportamento esperado, pilares oficiais e invariantes.
3. **ADRs** ([adr/README.md](adr/README.md)): registram decisões arquitetônicas e alternativas descartadas.
4. **Handoffs, encerramentos e baselines** (`docs/handoffs/`, `docs/releases/`, `benchmarks/baselines/`): registram entregas e evidências históricas (**imutáveis**; ajustes interpretativos entram em documentos vivos ou errata datada).
5. **Roadmap** ([MASTER_ROADMAP.md](MASTER_ROADMAP.md), espelhado visualmente em [vision/AGI_Master_Roadmap.html](vision/AGI_Master_Roadmap.html), com detalhamento inicial em [PERFORMANCE_ROADMAP.md](PERFORMANCE_ROADMAP.md) e pesquisa incerta em [RESEARCH_BACKLOG.md](RESEARCH_BACKLOG.md)): governa sequência, prioridades, maturidade da `AGI 1.0` e fases comerciais do jogo.
6. **World Bible** (semente consolidada em [vision/GAME_DESIGN.md](vision/GAME_DESIGN.md)): guarda o cânone criativo/científico aprovado pelo diretor humano, separado de *Research Library* (estudos) e *World Specification* (parâmetros técnicos).
7. **Skills** ([`.agents/README.md`](../.agents/README.md) e `.agents/skills/`): guardam procedimentos operacionais e lições medidas de sistemas já existentes.
8. **Art Bible** (diretriz consolidada em [vision/GAME_DESIGN.md](vision/GAME_DESIGN.md)): guarda identidade artística aprovada, referências, rejeições e o fluxo humano de curadoria em 8 estágios.

## Fontes de verdade e navegação

| Pergunta | Documento responsável |
| --- | --- |
| Como contribuir, commitar e validar? | [AGENTS.md](../AGENTS.md), [Quality Gates](QUALITY_GATES.md) |
| Que conhecimento operacional os agentes carregam? | [Agent Skills](../.agents/README.md) (10 skills ativas em `.agents/skills/`, com `agi-arcana` desde a v0.6 e `agi-rpg-core` desde a v0.6.1; catálogo futuro em [Master Roadmap](MASTER_ROADMAP.md)) |
| Quais são os 17 pilares oficiais, métricas de latência/compressão e regras Anti-Slop? | [Pilares e Princípios de Engenharia](ENGINE_PRINCIPLES.md) |
| Qual é o roadmap até o *First Playable*, `AGI Engine 1.0` e lançamento comercial? | [Master Roadmap](MASTER_ROADMAP.md) |
| Qual experiência, magia, narrativa, ciência de mundo e direção artística construímos? | [Visão de Produto e Game Design](vision/GAME_DESIGN.md) |
| Quais são os 23+ subsistemas conceituais, `AGI Compression Lab` e *Console Readiness* (PS5)? | [Visão Técnica e Subsistemas](vision/TECHNICAL_VISION.md) |
| Onde navegar visualmente pelo roadmap e pelos laboratórios interativos? | [Design Bible & Master Roadmap HTML](vision/AGI_Master_Roadmap.html) |
| O que existe no código hoje? | [Arquitetura implementada](ARCHITECTURE.md) |
| Que garantias o backend DX12 oferece? | [Estados, sincronização e lifetime GPU](GPU_LIFETIME.md) |
| Como funcionam vida, dano, atributos, custos e efeitos da `v0.6.1`, com que fórmulas, e como experimentá-los? | [v0.6.1 — RPG Core](V0_6_1_RPG_CORE.md) |
| Como funcionam a magia, a espada e os artefatos da `v0.6.0`, e como jogá-los? | [v0.6 — Arcana & Combat Foundation](V0_6_ARCANA_AND_COMBAT.md) |
| Que contratos a física e o personagem oferecem à *Arcana*, e o que ainda falta? | [Arcana Readiness](ARCANA_READINESS.md) |
| Como jogar e validar os ambientes entregues na `v0.5+`? | [Asset Foundation & Living Village](V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md), [v0.5 — Character & Playground](V0_5_CHARACTER_AND_PLAYGROUND.md) |
| O que a `v0.4` e a `v0.3` entregaram? | [v0.4 — Scalable Physics](V0_4_SCALABLE_PHYSICS.md), [v0.3 — Data-Oriented Foundation](V0_3_DATA_ORIENTED_FOUNDATION.md) |
| Como detalhar as primeiras entregas táticas de performance? | [Roadmap de performance](PERFORMANCE_ROADMAP.md), subordinado ao Master Roadmap |
| Que oportunidades e regressões de performance estão registradas? | [Performance Backlog](PERFORMANCE_BACKLOG.md) |
| O que é pesquisa aberta ou experimental? | [Research Backlog](RESEARCH_BACKLOG.md) |
| Por que uma decisão arquitetônica foi tomada? | [ADRs](adr/README.md) |
| Como medir e interpretar benchmarks? | [Metodologia](BENCHMARK_METHODOLOGY.md) |
| Onde estão as baselines históricas imutáveis? | [Baseline comentada](PERFORMANCE_BASELINE.md) e diretórios em `benchmarks/baselines/` (`v0.2.0` a `v0.4.0`) |
| O que foi reportado em cada entrega histórica? | Handoffs ([v0.6.1](handoffs/v0.6.1.md), [v0.6.0](handoffs/v0.6.0.md), [v0.5.3](handoffs/v0.5.3.md), [v0.5.2](handoffs/v0.5.2.md), [v0.5.1](handoffs/v0.5.1.md), [v0.5.0](handoffs/v0.5.0.md), [v0.4.0](handoffs/v0.4.0.md), [v0.3.0](handoffs/v0.3.0.md), [v0.2.2](handoffs/v0.2.2.md)) e encerramentos ([v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md), [v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md), [v0.2.1](releases/v0.2.1_CLOSURE_REPORT.md)) |
| Como estudar os fundamentos? | [Formação técnica](learning/README.md) |

## Preservação e atualização

`docs/vision/AGI_Master_Roadmap.html` preserva integralmente sua identidade visual, ilustração vetorial e laboratórios interativos (com as Revisões 01 e 02 preservadas no histórico Git e a Revisão 03 alinhada ao [Master Roadmap](MASTER_ROADMAP.md)). Seus checkboxes persistem apenas em `localStorage` do navegador, e seus laboratórios SVG/JS/Web Audio são protótipos conceituais independentes do runtime C++.

Relatórios de encerramento, handoffs antigos e arquivos de baseline são registros históricos imutáveis: interpretações superadas recebem atualização em documentos vivos ou errata datada, sem reescrever medições originais.
