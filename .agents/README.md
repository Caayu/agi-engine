# Agent Skills da AGI Engine

Conhecimento operacional do projeto no padrão aberto *Agent Skills*: uma pasta
por skill, com um `SKILL.md` (metadados YAML `name` + `description` e
instruções) e, quando preciso, `references/` e `scripts/`. O agente lê só as
descrições; o corpo de uma skill entra no contexto quando a tarefa bate com a
descrição, e as referências só quando a skill manda abri-las.

**Fonte única: `.agents/skills/`.** Não existe outra cópia. `AGENTS.md`
continua sendo a regra geral do projeto; as skills não a repetem.

## Skills

| Skill | Use quando a tarefa for |
| --- | --- |
| `agi-cpp-engineering` | C++ transversal: handles, lifetime, módulos, CMake, dependência nova |
| `agi-physics` | `PhysicsWorld`, solver, sono, broadphase, consultas, forças por corpo |
| `agi-rendering` | Renderer D3D12, shaders, sombras, lifetime de GPU, diagnósticos |
| `agi-performance` | Medir, comparar, otimizar, registrar no backlog |
| `agi-responsive-gameplay` | Personagem, câmera, input, laço de tick fixo, sensação de jogo |
| `agi-testing` | Escrever e escolher testes, gates, ASan, smoke |
| `agi-assets` | glTF, `.scene`, colisores de cenário, terreno, licenças |
| `agi-arcana` | Manifestações mágicas, artefatos de antimagia, combate com espada, jogo do vilarejo |
| `agi-rpg-core` | Combatentes, atributos, vida, mana e stamina, efeitos temporários, dano, custos, derrota |
| `agi-elements` | Matéria: substâncias, temperatura, combustão, água e gelo no chão, condução elétrica, vento; manifestações elementais e a área de Elementos |
| `agi-progression` | Progressão do personagem: prática por resultado, perícias e graus, conhecimento, capacidade permanente, desbloqueios únicos, fontes, persistência do estado; a bancada de Progressão |
| `agi-ui` | HUD, menus, texto e desenho em espaço de tela, favoritos e atalhos, pausa por menu e isolamento de input |
| `agi-inventory` | Itens: definição, instância, representação e conhecimento; carregar, pegar e largar, entregar a outro portador, equipamento como efeito vestido, consumíveis, peso, Legados (fundação), persistência |
| `agi-social` | Identidade persistente, acontecimentos, testemunhas, conhecimento e crença, opinião, lei, rumores, propriedade, karma experimental; o pátio social e seus ganchos no jogo |
| `agi-delivery` | Commit, integração, handoff, relato final |

## Princípios e onde cada um é aplicado

Os **17 pilares oficiais inegociáveis**, a filosofia operacional e os critérios transversais *Anti-Slop* estão consolidados em [`docs/ENGINE_PRINCIPLES.md`](../docs/ENGINE_PRINCIPLES.md). As skills aplicam esses pilares diretamente em procedimentos verificáveis sem repeti-los por extenso:

| Pilar / Princípio | Leitura operacional nas skills | Skill principal | Fonte canônica |
| --- | --- | --- | --- |
| Gameplay First | A mudança termina em comportamento experimentável num executável jogável | `agi-responsive-gameplay`, `agi-delivery` | `docs/ENGINE_PRINCIPLES.md`, `docs/MASTER_ROADMAP.md` |
| Responsiveness First | Nenhum comando válido some ou atrasa; suavização apenas visual | `agi-responsive-gameplay` | `docs/ENGINE_PRINCIPLES.md`, `docs/releases/evidence/v0.5.3/input-taps.md` |
| Fluidity by Design | Simulação a `120 Hz`, desenho interpolado, regras invariantes ao FPS | `agi-responsive-gameplay` | `docs/ENGINE_PRINCIPLES.md`, `docs/V0_5_CHARACTER_AND_PLAYGROUND.md` |
| Performance by Design & Minimum Waste | Complexidade certa desde o início; zero alocação recorrente no hot path; otimização complexa só medida | `agi-performance`, `agi-cpp-engineering`, `agi-physics` | `AGENTS.md`, `docs/ENGINE_PRINCIPLES.md` |
| Maximum Perceived Quality & Content Density | Priorizar impacto real em imagem/som/tato e reuso sem duplicar geometria/texturas (futuro `AGI Compression Lab`) | `agi-rendering`, `agi-assets` | `docs/ENGINE_PRINCIPLES.md`, `docs/vision/TECHNICAL_VISION.md` |
| World Coherence, Monumentality & Layering | Terreno visual = físico, colisores fiéis ao modelo e coerência espacial de cena | `agi-assets`, `agi-physics` | `docs/ENGINE_PRINCIPLES.md`, `docs/vision/GAME_DESIGN.md` |
| Anti-Slop & Evidências Verificáveis | Afirmação exige comando e resultado; medido, derivado, hipótese e proposta rotulados; sem documentos ou abstrações concorrentes | `agi-delivery`, `agi-testing`, `agi-cpp-engineering` | `docs/ENGINE_PRINCIPLES.md`, `docs/QUALITY_GATES.md` |
| Human Creative Direction & Mathematical Authorship | Sensação de jogo, direção artística (8 estágios), cânone e exceções pertencem ao responsável humano; algoritmos assistem autoria | `agi-delivery`, `agi-responsive-gameplay`, `agi-assets` | `AGENTS.md`, `docs/ENGINE_PRINCIPLES.md`, `docs/vision/GAME_DESIGN.md` |

## Como ler as skills

- **Elas descrevem o código de hoje.** "Não existe" e "como está implementado"
  são estado atual. Contratos aprovados (`AGENTS.md`, ADRs aceitas, pilares de
  design, roadmap) não são revogados pelo que o código faz: divergência é
  defeito ou dívida a registrar, e mudar contrato é decisão do responsável.
- **Números têm contexto.** Cada medição vale para o commit, a cena, o perfil e
  a máquina citados; serve para notar regressão, não como orçamento nem meta.
- **Aproximações são permitidas quando justificadas e validadas** (colisores,
  por exemplo): o motivo e a diferença medida ficam registrados.
- **A validação é proporcional ao risco da mudança** (tabela em `agi-testing`).

## Como cada agente encontra as skills

Conferido em 2026-11-28 nas versões instaladas na máquina do projeto.

| Agente | Versão | Onde lê | Situação |
| --- | --- | --- | --- |
| Codex CLI | 0.169.0 | `.agents/skills/` | Nativo; descoberta verificada por execução |
| Antigravity (Gemini) | 44.9.1 | `<workspace>/.agents/skills/` | Nativo; descoberta de `<workspace>/.agents/skills/` exercitada em sessão ativa (2026-11-28) |
| Claude Code | 2.1.325 | `.claude/skills/` | Não lê `.agents/skills`. Usa uma junção NTFS criada por `link-skills.ps1`; descoberta verificada por execução |
| Gemini CLI | 0.23.0 | — | **Sem suporte a skills nesta versão.** `.gemini/settings.json` (`context.fileName`) manda carregar o `AGENTS.md`, cujo ponteiro leva às skills. Não verificado por execução: o CLI instalado não autentica nesta máquina |

**Preparar um clone ou worktree (uma vez):**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .agents/link-skills.ps1
```

O script cria a junção `.claude\skills` → `.agents\skills`. Junção não exige
administrador nem modo desenvolvedor (link simbólico exige, e o Git no Windows
com `core.symlinks=false` faria checkout dele como arquivo de texto). Ela não é
versionada (`.gitignore`) e guarda caminho absoluto: se a pasta do repositório
mudar, rode o script de novo. Para desfazer use `-Remove`; nunca
`Remove-Item -Recurse` sobre a junção.

Qualquer agente sem descoberta nativa, ou um clone sem a junção, ainda chega às
skills pelo ponteiro em `AGENTS.md`: abrir o `SKILL.md` da área antes de trabalhar.

## Como usar

Não é preciso invocar nada: descreva a tarefa e o agente carrega a skill cuja
descrição corresponde. Para forçar, cite o nome ("use `agi-physics`") ou, no
Claude Code, digite `/agi-physics`. Para saber o que foi carregado, pergunte ao
agente quais skills ele abriu.

## Como adicionar uma skill

1. Só para um sistema que **existe no código**. Especializações previstas estão
   listadas em `docs/MASTER_ROADMAP.md`; elas viram skill quando o sistema for entregue.
2. Crie `.agents/skills/<nome>/SKILL.md`. `name` igual ao nome da pasta,
   minúsculas com hífen, prefixo `agi-`.
3. `description` em uma linha, até ≈ 1.000 caracteres: o que cobre, **quando
   usar** (sintomas e tipos de tarefa, com os nomes de símbolo que apareceriam
   no pedido) e o que **não** cobre, apontando a skill vizinha. Descrição
   genérica faz a skill disparar junto com todas as outras.
4. Corpo com as seções que as atuais usam: escopo, antes de mexer, o que
   saber, invariantes, erros conhecidos, performance, validação, pronto quando,
   referências. Alvo: menos de 150 linhas. O que passar disso vai para `references/`.
5. Só entra o que foi lido no código ou num handoff. Cite o arquivo. Marque o
   que é decisão da AGI e o que é prática geral. Nenhuma API, número ou
   recurso que não exista.
6. Rode a conferência abaixo e um teste de acionamento com um pedido real.

## Como atualizar

Atualize a skill no mesmo commit (ou na mesma branch) da mudança que a tornou
desatualizada: contrato alterado, defeito novo com causa medida, decisão
revertida, arquivo movido. Remova o que deixou de ser verdade em vez de
acrescentar uma exceção. Um handoff registra uma entrega; a skill guarda só o
que vale para a próxima.

**Conferir** que todos os caminhos citados existem e que os metadados estão
válidos (saída 0 = tudo certo):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .agents/check-skills.ps1
```
