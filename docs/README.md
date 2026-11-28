# Documentação da AGI Engine

A versão declarada é **0.5.3** (*Living Village Playtest Fixes*, integrada à `main`, a
fonte única de verdade do projeto; sem tag e sem push): colisores do vilarejo
medidos contra os modelos e a malha do terreno, sombras estáveis e a visão de
colisores (F3) — ver o [handoff mais recente](handoffs/v0.5.3.md). Ela corrige o
playtest da entrega anterior (*Asset Foundation / Living Village*): fundação de importação
de modelos 3D (`glTF 2.0 / GLB`), cache compartilhado de recursos GPU,
carregador declarativo de cenários (`.scene`), *frustum culling* e o vilarejo
nórdico explorável (`agi_village`) com modelos CC0 reais — ver
[Asset Foundation & Living Village](V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md), o
[handoff v0.5.2](handoffs/v0.5.2.md) e o registro de licenças em
[assets/LICENSES.md](../assets/LICENSES.md) — sobre as correções de física
que preparam magia sistêmica, telecinese e gravidade local (sono por ilha
com wake-up quando o suporte muda, solver sem restituição espúria e com
prensa lenta que cede, pilhas que ficam em pé, mais a telemetria de perdas
do profiler por frame; ver o [handoff v0.5.1](handoffs/v0.5.1.md), a
[evidência](releases/evidence/v0.5.1/README.md) e os contratos em
[Arcana Readiness](ARCANA_READINESS.md)). A **v0.5.0** (*Character Controller &
Player Experience*) trouxe o personagem jogável em primeira e terceira
pessoa, input por ações e o AGI Playground — ver
[v0.5](V0_5_CHARACTER_AND_PLAYGROUND.md) e o
[handoff](handoffs/v0.5.0.md). A **v0.4.0** (*Scalable Physics*) trouxe a
broadphase por árvores AABB e as consultas espaciais
([v0.4](V0_4_SCALABLE_PHYSICS.md), [handoff](handoffs/v0.4.0.md)). Não há
relatório de encerramento formal da v0.4 nem da v0.5; os gates herdados
(cauda P95/P99) continuam adiados. A **v0.3.0** (*Data-Oriented Foundation*) foi
**encerrada em 2026-11-28 com uma exceção explícita** (gate de cauda P95/P99 adiado por autorização do responsável; demais gates satisfeitos no escopo testado — [encerramento](releases/v0.3.0_CLOSURE_REPORT.md), seção 11; commit de código `9277781`). O código implementa a fundação,
física rígida e renderer DX12. O RPG e os laboratórios do HTML são visão e
protótipos independentes. Leia primeiro a [auditoria independente](audits/2026-11-27-engineering-audit.md)
e os encerramentos da [v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md) e da
[v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md) (a seção 11 é o relatório final).

## Fontes de verdade e navegação

| Pergunta | Documento responsável |
| --- | --- |
| Como contribuir e validar? | [AGENTS.md](../AGENTS.md), [Quality Gates](QUALITY_GATES.md) |
| Que conhecimento por área os agentes carregam? | [Agent Skills](../.agents/README.md): oito skills em `.agents/skills/`, fonte única para Claude Code, Codex e Gemini |
| Qual experiência estamos construindo? | [Game Design](vision/GAME_DESIGN.md) |
| Que responsabilidades técnicas serão necessárias? | [Visão técnica](vision/TECHNICAL_VISION.md) |
| O que existe no código hoje? | [Arquitetura](ARCHITECTURE.md) e evidências da auditoria |
| Que garantias o backend DX12 oferece? | [Estados, sincronização e lifetime GPU](GPU_LIFETIME.md) |
| Quais princípios governam mudanças? | [Princípios de engenharia](ENGINE_PRINCIPLES.md) |
| Qual a ordem de evolução? | [Master Roadmap](MASTER_ROADMAP.md) |
| Como detalhar as primeiras entregas de performance? | [Roadmap de performance](PERFORMANCE_ROADMAP.md), subordinado ao Master Roadmap |
| Como jogar e o que a v0.5+ entregou? | [Asset Foundation & Living Village](V0_5_2_ASSET_FOUNDATION_AND_VILLAGE.md), [v0.5 — Character Controller & Player Experience](V0_5_CHARACTER_AND_PLAYGROUND.md) (controles, decisões, validação) |
| O que a v0.4 entregou e como usar? | [v0.4 — Scalable Physics](V0_4_SCALABLE_PHYSICS.md) (implementada; plano original preservado); histórico: [v0.3](V0_3_DATA_ORIENTED_FOUNDATION.md) |
| Que contratos a física oferece para magia, telecinese e gravidade local? | [Arcana Readiness](ARCANA_READINESS.md) (forças, gravidade por corpo, eventos de contato, volumes, identidade, onde `+Y` ainda é fixo) |
| Que oportunidades e regressões de performance estão registradas? | [Performance Backlog](PERFORMANCE_BACKLOG.md) |
| O que é pesquisa ainda incerta? | [Research Backlog](RESEARCH_BACKLOG.md) |
| Por que uma decisão foi tomada? | [ADRs](adr/README.md) |
| Como medir e interpretar? | [Metodologia](BENCHMARK_METHODOLOGY.md) |
| Onde estão os resultados originais? | [Baseline comentada](PERFORMANCE_BASELINE.md), [v0.2.0](../benchmarks/baselines/v0.2.0/ryzen5800x-rx7700xt/README.md), [v0.2.1](../benchmarks/baselines/v0.2.1/ryzen5800x-rx7700xt/README.md), [v0.2.2](../benchmarks/baselines/v0.2.2/ryzen5800x-rx7700xt/README.md), [v0.3.0](../benchmarks/baselines/v0.3.0/ryzen5800x-rx7700xt/README.md), [fechamento da v0.3.0](../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/README.md), [v0.4.0](../benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md) |
| O que foi reportado em uma entrega? | [Encerramento v0.3.0](releases/v0.3.0_CLOSURE_REPORT.md), [v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md), [histórico v0.2.1](releases/v0.2.1_CLOSURE_REPORT.md) |
| Como continuar um trabalho interrompido? | [Handoff v0.5.3](handoffs/v0.5.3.md), [Living Village](handoffs/v0.5.2.md), [v0.5.1](handoffs/v0.5.1.md), [v0.5](handoffs/v0.5.0.md), [v0.4](handoffs/v0.4.0.md), [v0.3.0](handoffs/v0.3.0.md), [v0.2.2](handoffs/v0.2.2.md) |
| Como estudar os fundamentos? | [Formação técnica](learning/README.md) |
| Onde explorar a visão interativamente? | [Design Bible HTML](vision/AGI_Master_Roadmap.html) |

## Preservação e atualização

O HTML já está em `docs/vision/`; não existe uma segunda cópia na raiz. Ele
contém alterações locais anteriores a esta auditoria e permanece integralmente
preservado. Seus checkboxes são progresso de navegador, sem relação com Git.
Desenhos, fórmulas e som Web Audio não provam implementação no runtime C++.
Os Markdown de visão incorporam as decisões e perguntas relevantes do HTML;
status corrente e critérios de aprovação ficam no roadmap/gates, não no HTML.

Relatórios de release e arquivos de baseline são registros históricos. Corrija
interpretações em documentos vivos ou em uma errata datada, sem reescrever os
resultados originais. Nesta revisão não foi necessário mover arquivos: a
estrutura existente já separava visão, formação, releases e baselines.
Não foram encontrados `GEMINI.md`, `CLAUDE.md` ou `AGENTS.md` anteriores no
repositório. A atribuição “Gemini implementa” no HTML é contexto histórico;
as instruções operacionais atuais estão no AGENTS da raiz.
