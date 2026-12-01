# AGI Engine — instruções de engenharia

AGI é uma engine C++20/Win32/Direct3D 12 especializada em RPGs sistêmicos de
mundo aberto. *The Northern Valley* orienta o design; experiência offline,
simulação persistente e eficiência são objetivos. A maior parte dessa visão
ainda não está implementada. Comece por [docs/README.md](docs/README.md).

## Escopo e convenções

- Confirme branch, HEAD, worktrees, `git status` e versão no CMake antes de
  trabalhar (ver [Git Workflow](#git-workflow)). Preserve modificações locais
  e arquivos desconhecidos. Não resete, descarte, reescreva histórico, mova o
  HTML ou sobrescreva baselines históricas.
- Siga o C++ existente: namespace `agi`, tipos em `core/Types.hpp`, RAII,
  cabeçalhos públicos em `engine/include/agi`, implementações em `engine/src`.
  Matrizes usam armazenamento row-major, vetores-coluna e `mul(M, v)` no HLSL.
- Prefira estruturas simples e dados contíguos. Justifique mudanças por
  correção, evidência de performance ou requisito concreto. Não introduza
  gameplay, jobs, GPU-driven rendering, render graph ou dependências por iniciativa
  de uma tarefa de auditoria. Não crie infraestrutura de agentes sem necessidade.

## Skills por área

Conhecimento operacional por domínio fica em `.agents/skills/<nome>/SKILL.md`
(padrão Agent Skills; fonte única, sem cópias). Antes de trabalhar numa área,
abra a skill correspondente, mesmo que o seu agente não as descubra sozinho:
`agi-cpp-engineering`, `agi-physics`, `agi-rendering`, `agi-performance`,
`agi-responsive-gameplay`, `agi-testing`, `agi-assets`, `agi-arcana`,
`agi-rpg-core`, `agi-elements`, `agi-progression`, `agi-ui`, `agi-inventory`,
`agi-social`, `agi-delivery`.
Elas não repetem este arquivo; em conflito, este arquivo vence. Descoberta por
agente, como adicionar e como atualizar: [.agents/README.md](.agents/README.md).

## Git Workflow

A `main` é a fonte única de verdade do projeto.

1. Antes de qualquer tarefa, verifique branch, HEAD e worktrees
   (`git status`, `git log -1`, `git worktree list`).
2. Toda milestone começa da `main` atualizada.
3. Branches de desenvolvimento são permitidas e temporárias, com nomes
   descritivos: `feat/v0.5-player-experience`, `fix/physics-solver`. Não
   mantenha branches permanentes por agente (Claude, Codex, Gemini, Carbon ou
   outros).
4. Commits incrementais e auditáveis, um assunto por commit.
5. Ao concluir uma implementação, execute os testes direcionados e integre-a à
   `main`, por fast-forward quando possível. Trabalho incompleto ou quebrado
   não entra na `main` como concluído.
6. Depois de integrar, confirme que a `main` compila.
7. Uma milestone só está encerrada quando sua implementação concluída está na
   `main`.
8. Antes de excluir uma branch temporária, confirme que tudo foi integrado
   (`git branch --merged main`) e que não há alterações pendentes; exclua com
   `git branch -d`, nunca `-D`.
9. Sem reescrita de histórico, force push, reset destrutivo ou exclusão
   forçada. Push, tag e publicação só quando solicitados.

## Política: Performance by Design, incremental

- Escolha desde o início algoritmos e layouts com a complexidade certa para o
  mundo real do jogo (ex.: estrutura espacial, não O(N²)), medindo cenários
  representativos; não persiga o máximo teórico antes de avançar.
- Priorize funcionalidade concreta, correção e escalabilidade. Oportunidades e
  regressões que não cabem na entrega vão para o
  [Performance Backlog](docs/PERFORMANCE_BACKLOG.md) com medição e hipótese.
- Benchmarks rápidos durante o trabalho; uma comparação consolidada com
  controle A/A no fechamento. Sem campanhas massivas por alteração.
- Mantenha a implementação simples anterior como oráculo de teste (ex.:
  `computeBroadphasePairsReference`). A broadphase preserva a ordem canônica
  de pares; mudá-la exige regenerar os golden hashes de forma documentada.
- CMake é a definição do build. Não edite projetos gerados. Shaders externos e
  `BuiltinShaders.hpp` precisam manter o mesmo comportamento.

## Build e validação (PowerShell, raiz)

Requer VS 2022 C++ x64 + Windows SDK + Ninja; presets requerem CMake 3.25+.
Caminho diário: presets Ninja em diretórios persistentes `build/<preset>` (um
por worktree, nunca um por milestone), compilando só o alvo tocado e rodando só
os testes dele. `tools/agi.ps1` entra no ambiente MSVC, guarda o log completo em
`build/<preset>/logs/` e imprime só o resumo ([fluxo](docs/DEVELOPMENT_WORKFLOW.md)):

```powershell
.\tools\agi.ps1 -Target agi_rpg_core_tests -Test '^agi_rpg_core_tests$'   # preset dev (Release)
.\tools\agi.ps1 -Preset asan -Target agi_inventory_tests -Test '^agi_inventory_tests$'
.\tools\agi.ps1 -Preset dev-debug -Test '*'                                # suíte inteira
.\build\bench\benchmarks\agi_benchmarks.exe --json build/results/run.json --csv build/results/run.csv  # preset bench
```

Presets: `dev`, `dev-debug`, `dev-profiling`, `dev-distribution`, `asan`,
`asan-profiling`, `bench`. A receita multi-config do Visual Studio segue válida
(`cmake -S . -B build/audit -G "Visual Studio 17 2022" -A x64`, `cmake --build
build/audit --config X --parallel 1 -- /nr:false`; compila com `/MP` dentro de
cada projeto). Quanto validar por tipo de mudança:
[`agi-testing`](.agents/skills/agi-testing/SKILL.md#quanto-validar).

Demonstração física interativa: `build\dev\sandbox\agi_physics_demo.exe`
(`--help`; `--headless-steps N` mede sem renderizar).
Ambiente jogável (v0.5): `agi_playground.exe` (`--help`; `--smoke-frames N
--screenshot arq.bmp` executa um roteiro e sai, sem pessoa). O nível também é
percorrido sem janela por `agi_playground_level_tests`. Ordem por tick fixo:
plataformas cinemáticas, `CharacterController::update`, `PhysicsWorld::stepFixed`.
Vilarejo (v0.5.2+): `agi_village.exe` (`F3` desenha os colisores e nomeia o da
mira e o que bloqueou o personagem). Colisor de prop é a caixa ajustada ao modelo;
ao editar `assets/village/nordic_village.scene` rode `agi_village_collision_tests`
(`--report` mede cada objeto contra o modelo e o terreno físico contra a malha).
Arcana e combate (v0.6): área de experimentação no Círculo Rúnico (tecla `9`;
`F1` lista os controles). `agi_village --arcana-demo NOME --smoke-frames N`
roda o roteiro de uma mecânica pelo caminho real de input e sai;
`agi_arcana_village_tests` joga o mesmo `ArcanaGame` sem janela. Com Arcana, a
ordem por tick é: plataformas cinemáticas, `ArcanaGame::tick`,
`CharacterController::update`, `PhysicsWorld::stepFixed` e, desde a v0.6.7A,
`ArcanaGame::lateTick` (desde a v0.6.7B, `GravityLab::tick` abre o tick do vilarejo).
RPG Core (v0.6.1): o jogador, cinco alvos e os emissores são combatentes de
`rpg::RpgWorld` (vida, mana, stamina, atributos, efeitos); todo dano passa por
`RpgWorld::applyDamage`. `F7`/`F8`/`F9`, `N` e `M` são a bancada; `0` reinicia
e revive. Roteiros `--arcana-demo rpg-attack|rpg-guard|rpg-defeat|rpg-mana|rpg-throw`;
`agi_rpg_core_tests` e `agi_rpg_village_tests` jogam as regras sem janela.
Estado essencial (dano, custo, carga, morte) nunca sai de fila de eventos.
Elements (v0.6.2): área de Elementos ao norte do Círculo (tecla `5`; `I` troca o
elemento, `K` o que os emissores disparam). Matéria é do `elements::ElementWorld`
(substância vem do material do `.scene`, nunca do modelo); ele reporta física e
todo dano continua passando por `RpgWorld::applyDamage`. Com Elements, a ordem
por tick é: plataformas cinemáticas, `ArcanaGame::tick` (que termina em
`ArcanaWorld::update` e `ElementWorld::update`), `CharacterController::update`,
`PhysicsWorld::stepFixed`. Roteiros `--arcana-demo elements-a` a `elements-e`,
`elements-reflect`, `elements-nullify`; `agi_elements_tests` e
`agi_elements_village_tests` jogam as regras sem janela.
Organic Progression (v0.6.3): bancada de Progressão a leste do Círculo (tecla `U`;
`J` usa a estação na mira, `O` troca o perfil, `,` e `.` salvam e carregam a
progressão). O personagem é do `progression::ProgressionWorld` e tem identidade
própria (`CharacterId`): não é o combatente, que é recriado a cada recarga. Só a
progressão escreve a base do combatente do jogador; prática é relatada de
resultados, nunca de eventos; custo, sustentação e intensidade recebem o fator
da perícia uma vez. `ProgressionWorld::advance` abre `ArcanaGame::tick`.
Roteiros `--arcana-demo progress-a` a `progress-g`; `agi_progression_tests` e
`agi_progression_village_tests` jogam as regras sem janela.
Player Experience (v0.6.3.1): o `agi_village` tem HUD e menus em espaço de tela
(`ui::Canvas`, `ui::Renderer`, `sandbox/src/ui/PlayerUi`). **As teclas dos
parágrafos acima (`9`, `5`, `I`, `K`, `U`, `J`, `O`, `,`, `.`, `F7` a `F9`, `N`,
`0`, `Tab`, `Z`) só existem com `--arcana-demo`** (no jogo normal `I` é o inventário)**.** No jogo normal: `M` magia,
`Q` favoritos, `X` armas e artefatos, `1` a `8` atalhos, `F` conjura, `R`
encerra, `E` interage, `Esc` pausa, `F10` laboratório (lugares, recursos,
perfis, save, recarga), `F1` diagnóstico. Menu aberto não roda tick algum; a
UI só lê os sistemas e nunca copia regra ou preço. `agi_village --ui-check`
confere pausa e retomada no laço real; `--ui-page NOME --screenshot arq.bmp`
captura uma tela; `agi_ui_tests` cobre o resto. Controles e limites:
[v0.6.3.1](docs/V0_6_3_1_PLAYER_EXPERIENCE.md).
Inventory & Equipment (v0.6.4): `E` pega o item na mira, `I` abre o inventário,
`X` as armas; no menu `Enter`/`E` equipa, desequipa ou usa e `R` larga. Itens
são de `inventory::InventoryWorld`: definição, instância (`ItemId`),
representação (`VisualId`) e conhecimento ficam separados, e a tela mostra
`present()`, nunca a definição. Equipamento chega ao combatente só como efeito
`rpg::kEffectWorn`; a arma em mãos é relida da definição
(`ArcanaGame::refreshWeapon`). Objeto dinâmico `item_<chave>` no `.scene` é um
item no chão: ao editar, rode `agi_village_collision_tests`. `agi_inventory_tests`
e `agi_inventory_village_tests` jogam as regras sem janela; `--ui-page
inventory|armor|legacy|pickup` captura as telas. Regras e limites:
[v0.6.4](docs/V0_6_4_INVENTORY_AND_EQUIPMENT.md).
Identity & Karma (v0.6.5): pátio social a sudeste do santuário (laboratório:
*Pátio social*); `E` numa pessoa devolve o que é dela, dá algo que cura ou
conversa; o laboratório tem a página *Estado social* e as ações de bancada
(conversas, boato falso, Ulf ataca). Identidade é `identity::CharacterId` (a
mesma da progressão e do inventário). O que aconteceu, quem percebeu, o que
cada um sabe e pensa e o que a lei sabe ficam em `social::SocialWorld`;
nenhuma opinião muda sem conhecimento, rumor nunca muda acontecimento, nada
social roda por tick além de um relógio. O `ArcanaGame` só chama ganchos de
`sandbox/src/social/VillageSociety`. `agi_social_tests` e
`agi_social_village_tests` jogam as regras sem janela; `--ui-page social`
captura a página. Regras e limites: [v0.6.5](docs/V0_6_5_IDENTITY_AND_KARMA.md).
Physics Advanced (v0.6.6): a física tem juntas (`PhysicsWorld::createHingeJoint`
e as outras três), sensores (`createSensor`, `sensorEvents`), eventos de contato
(`RigidBody::reportContacts`), colisores cápsula, casco e composto
(`CollisionShapes`) e CCD por varredura por corpo (`RigidBody::sweptCcd`); o
CCD por subpassos continua o padrão. Eventos saem uma vez por `stepFixed`, sem
callback. Caixa e esfera seguem nos caminhos dos golden. Um corpo varrido que
toca um dinâmico para ali e quem responde é o solver; a telecinese varre o que
segura por padrão (`ArcanaConfig::sweepHeldBodies`). A *Bancada de colisão*
(as cinco primeiras linhas do laboratório `F10`; `F3` desenha formas, juntas,
sensores, contatos e a trajetória do último disparo) fica em
`sandbox/src/lab/CollisionLab`, numa plataforma fora do `.scene`;
`agi_collision_lab_tests` a joga sem janela, `agi_village --ui-check` entra nela
pelo menu real e o rótulo `physics` do CTest roda a física inteira. O que uma
entrega acrescenta ao laboratório vai no topo da lista. Matriz de colisores,
limites e tolerâncias: [v0.6.6](docs/V0_6_6_PHYSICS_ADVANCED.md).
Blade Collision (v0.6.7A, primeira unidade da *Motion Advanced*): a espada é
sólida. O relógio do golpe dá a pose pedida; `combat::BladeResolver` dá a
mantida, varrendo o caminho de uma à outra (`SpatialQuery::castRodMotion`). O
corte termina no primeiro sólido, de qualquer tipo de corpo
(`SwordEvents::bladeStopped`); fora dele a espada cede (recolhe a guarda, gira
a lâmina) e nunca encolhe nem empurra. `ArcanaGame::lateTick` fecha o tick
depois de `PhysicsWorld::stepFixed` (`SwordFighter::settle`) e o desenho usa
`SwordFighter::renderPose`: o que se desenha é o que colide. A *Bancada da
lâmina* (as quatro primeiras linhas do `F10`; `F3` mostra pose pedida,
volume, contato e caminho) fica em `sandbox/src/lab/BladeLab`;
`agi_blade_lab_tests` a joga sem janela, `agi_village --ui-check` ataca a
parede pelo botão real. **Gate da v0.6.7, cumprido e no CTest:**
`agi_blade_clearance_tests --gate`. Método, provas, tolerâncias, limites e o
que está em aberto: [a lâmina e o que é sólido](docs/V0_6_7_BLADE_COLLISION.md).
Directional Gravity (v0.6.7B): o `up` do personagem é o oposto da gravidade que
ele sente, e ela tem três camadas com um dono cada: própria
(`CharacterController::setPersonalGravity`), do lugar (`setGravityOverride`,
dos campos de `ArcanaWorld`), do mundo. O eixo da cápsula gira para ela com taxa
limitada e só se couber; chão é o que sustenta o peso; sem peso não há chão;
trocar a gravidade nunca move nem freia o personagem. `CharacterCamera` leva o
referencial junto (`frame()`): nada lê `+Y` para saber onde é "em cima". Com a
gravidade do mundo a caminhada é bit a bit a de antes. No jogo normal `G` manda
a gravidade para a superfície na mira, `H` devolve a do mundo, `N` troca a
intensidade, `J` faz a gravidade seguir o chão. A *Bancada de gravidade* (as
oito primeiras linhas do `F10`) fica em `sandbox/src/lab/GravityLab`;
`agi_gravity_frame_tests` e `agi_gravity_lab_tests` jogam as regras sem janela,
`agi_village --ui-check` anda e ataca na parede pelas teclas reais,
`agi_character_bench` mede o tick do personagem entre duas versões. Regra,
limites e divergências do roadmap: [gravidade direcional](docs/V0_6_7B_DIRECTIONAL_GRAVITY.md).
Gravity Reorientation (v0.6.7C): a magia que escolhe a gravidade própria.
`ArcanaWorld::castGravityShift` cria a manifestação (uma por conjurador) e
`ArcanaWorld::update` escreve `setPersonalGravity` enquanto ela vive e retira
só o que escreveu; o que acontece ao corpo é do controlador. No jogo é
`Ability::Reorientation` (menu `M`, categoria Gravidade; chegar à bancada de
gravidade a equipa): `F` conjura na superfície firme da mira, `R` encerra,
custo em `CombatRules::reorientMana` e `reorientManaPerSecond`. Nullifier e
Absorber em guarda a retiram como retiram o aprimoramento; o Reflector não.
Bancada (`G`/`H`/`N`/`J`) e magia nunca escrevem a gravidade ao mesmo tempo.
`agi_gravity_shift_tests` e `agi_reorientation_village_tests` jogam as regras
sem janela. Regras e limites: [reorientação gravitacional](docs/V0_6_7C_GRAVITY_REORIENTATION.md).
World Collision Hardening (v0.6.7C-R1, correção sobre a v0.6.7; aguarda
playtest): o que é sólido é a superfície que se desenha. Colisor de construção
é declarado peça a peça no `.scene` (caixas giradas, `archetype_hull`,
`archetype_cone`, `archetype_model_hull`) e `agi_village_surface_tests` mede
cada arquétipo por raios contra os triângulos do modelo: ao editar colisores
ou modelos, rode-o. Uma coisa de vários corpos é um alvo, uma estação e um
condutor só. A espada tem três situações com nome: na mão (`bladeInHand`),
colada ao corpo (`BladeStatus::Withdrawn`: livre, não golpeia) e sem pose
(`Obstructed`: não é pose livre); `agi_blade_recovery_tests`. A mira que a
espada usa tem os olhos e o `up` do instante em que o personagem está
(`ArcanaGame::lateTick`); a câmera protege o near plane inteiro
(`CharacterCameraConfig::viewGuard`); `agi_world_integration_tests` joga tudo
junto. `agi_village --script ARQ --probe-log SAIDA.csv` reproduz uma cena pelas
teclas reais e mede espada e olhos contra o sólido e o desenhado. Causas,
medidas e limites: [v0.6.7C-R1](docs/V0_6_7C_R1_WORLD_COLLISION.md).
Gravity Continuity (v0.6.7C-R2, correção sobre a v0.6.7; na main desde 2026-11-30; gravidade
lateral reprovada, ver *Aprovação de gameplay*):
gravidade sentida, orientação do corpo, orientação da vista e comandos do
jogador são quatro coisas. A gravidade muda na hora; o corpo gira para ela com
aceleração e velocidade limitadas e chega em repouso
(`CharacterConfig::reorientAcceleration`, `math::stoppingSpeed`), em torno dos
pés quando eles já se apoiam; a vista segue o `up` do corpo com limites
próprios (`CharacterCameraConfig::viewTurnMaxRate`, `viewTurnAcceleration`);
guinada e arfagem nunca são suavizadas. A mira do tick é a direção da vista,
exata, com os olhos e o `up` do corpo. `agi_gravity_continuity_tests` mede a
troca como o executável a roda; `agi_village --script ARQ --tick-log T.csv`
grava cada tick. Causa, medidas e limites:
[v0.6.7C-R2](docs/V0_6_7C_R2_GRAVITY_CONTINUITY.md).
Dodge & Camera (v0.6.7D, na main com R1 e R2 desde 2026-11-30; aguarda playtest): `Alt` esquiva
na direção de `WASD` (sem direção, para trás). O movimento é do controlador
(`CharacterController::dodge`: pico no tick do comando, distância igual a
qualquer taxa de ticks, colide como andar); custo, buffer, quebra da espada
(`SwordFighter::interrupt`) e ataque guardado para a última passada são de
`ArcanaGame::updateDodge`. O boom da 3ª pessoa tolera por 0,12 s um oclusor
fino com a câmera livre e volta criticamente amortecido; parede continua no
mesmo quadro. `agi_dodge_tests`, `agi_dodge_village_tests`; regra e roteiro de
teste: [v0.6.7D](docs/V0_6_7D_DODGE_AND_CAMERA.md).
First Playable — Living Village (nome candidato v0.7.1; branch `feat/first-playable-living-village`,
fora da main, aguarda playtest): o vilarejo vestido com arte fotográfica CC0 (`assets/village/art`,
`ph`; pipeline offline em `tools/art`, licenças em `assets/LICENSES.md` §5–6) e cinco habitantes
(ids 109–113, `people/npc_*.glb`, estáticos em pose; sem animação até o AGI Motion). `E` numa pessoa
com livro abre a conversa (`assets/village/dialogue/vilarejo.dlg`, `sandbox/src/dialogue`): pausa como
menu; `1`–`8`/setas/`Enter` respondem, `Esc` encerra; respostas **entregar** devolvem ou curam pela
`VillageSociety`. Condições leem só o que a pessoa sabe (`SocialWorld`), a lei, ferimento, inventário e a
memória da conversa; conversar não é ato. `agi_dialogue_tests`, `agi_dialogue_village_tests`;
`--ui-page dialogue-<pessoa>[-pocao][-N]` captura. Materiais com recorte alfa (`Material::alphaCutout`)
e 1024 SRVs no renderer. Itens do chão (`art/item_*.gltf`, `tools/art/items.py`; meias-extensões em
`kVisuals`) e pessoas do pátio (`people/yard_*.glb`) também são arte; fora de `--arcana-demo`
(`ArcanaVisuals::View::bench`) telecinese e golpes usam centelhas, não caixas de arame, e marcadores de
bancada só aparecem perto dela. Regras e limites: [First Playable](docs/V0_7_1_FIRST_PLAYABLE_LIVING_VILLAGE.md).
The Northern Valley (sobre o First Playable, mesma branch, aguarda o responsável): **`agi_village` sem
opções abre o mundo do jogo** (`assets/valley/northern_valley.scene`: floresta, mirante, aldeia, taverna,
lago, cumeeira), sem F10/F1/F3/F5 nem teclas de bancada; **`--lab` é o vilarejo de bancadas de sempre**
(e `--arcana-demo`, `--ui-check`, `--perf-csv` e as `--ui-page` antigas entram nele sozinhos; `--game`
força o vale). O vale é gerado por `tools/valley` (Blender + Node; edite o gerador, não o `.scene`) e
medido por `agi_valley_tests` (chão desenhado = sólido, itens parados, a caminhada da floresta à
taverna): rode-o depois de mexer no gerador. Terreno é `heightfield` (cascos convexos por célula);
som é `agi::audio::AudioMixer` + `ValleyAmbience`. Regras e limites: [The Northern Valley](docs/V0_7_1_NORTHERN_VALLEY.md).
Abertura (2026-12-01): o `agi_village` imprime linhas `STARTUP` (`StartupTrace`: marcas e fases até o
primeiro quadro jogável); meça a abertura por elas. Um arquivo de imagem é decodificado uma vez
(`AssetCache`); quem só quer geometria carrega com `GltfImageLoading::None`. A janela bombeia mensagens
e mostra a etapa da carga durante o `onInit`: [inicialização do vale](docs/releases/evidence/v0.7.1-northern-valley/startup/README.md).
Compile só pela ferramenta PowerShell: ninja chamado de dentro do Bash grava objetos sem dependências.
Sensação de movimentação, câmera e combate só se valida jogando: não declare playtest.
Os presets antigos (`msvc-x64`, `cmake --build --preset release`, `ctest --preset
release`) continuam válidos. O build serial de 2026-11-27 vinha de um MSBuild
paralelo travado; Ninja com 12 jobs e CTest com 8 processos passaram nas
medições de 2026-11-29 ([relatório](docs/audits/2026-11-29-build-and-context-efficiency.md)).
Use [Quality Gates](docs/QUALITY_GATES.md) para
regressões adversariais, ASan e validação D3D12. Um teste pulado não é aprovação.

## Eficiência de contexto

O objetivo é cortar trabalho repetido, não qualidade.

- Logs completos ficam em disco (`tools/agi.ps1` faz isso). No contexto entram só
  erros relevantes, avisos novos, duração, resumo dos testes e o caminho do log.
  Nunca cole log inteiro de build, CTest ou benchmark.
- Espere a notificação de um processo em segundo plano; não consulte o status em laço.
- Não releia arquivo já lido e não modificado. Busque por símbolo e referência
  (`rg`) e leia só o trecho relevante.
- Abra só as skills da área da tarefa. Sem subagentes redundantes nem revisões
  duplicadas; sem auditoria ampla numa tarefa delimitada.
- Não rode de novo teste aprovado sem motivo técnico (código, configuração ou
  dependência mudou). Validação segue o risco (`agi-testing`).
- Documentação não se repete entre arquivos: escreva num lugar e aponte para ele.
  Handoff compacto: estado, decisões, evidências e próximas ações.
- Builds, testes e benchmarks não rodam ao mesmo tempo quando isso compromete
  uma medição.

## Memória, concorrência e medição

- Ponteiros/referências de `Scene`/`PhysicsWorld` expiram com crescimento/remoção
  dos vetores. Guarde handles (`EntityHandle`, `BodyHandle`; geracionais desde a
  v0.3, ADR 0003) e readquira.
  Recursos GPU e descriptors só podem ser reciclados após fence válida.
- Verifique limites, overflow antes de casts, alinhamento e lifetime. Não
  esconda falhas de HRESULT nem confunda device removal com conclusão de fence.
  Função `noexcept` que aloca pode terminar o processo em OOM.
- Cena, física, renderer e métricas de frame de memória são de uma thread
  coordenadora. Atomicidade por campo não implica snapshot coerente.
  Workers do profiler atual devem fechar todos os escopos antes da coleta;
  leia [ADR de publicação](docs/adr/0002-profiler-publication.md) antes de jobs.
- Preserve seed, workload, qualidade, warmup e amostras. Execute benchmarks
  sem builds/testes concorrentes; registre hardware real, configuração e diff.
  Zero em Distribution significa contador desativado, não zero alocações.
  Separe medição, extrapolação, hipótese e proposta. Não atribua causalidade a
  uma única execução; siga [metodologia](docs/BENCHMARK_METHODOLOGY.md).

## Aprovação de gameplay (obrigatória)

**Testes automatizados aprovados são necessários, mas não suficientes para
aprovar funcionalidades de gameplay.** Toda funcionalidade de gameplay passa pela
validação manual do responsável pelo projeto no executável real, e a IA não tem
autoridade para substituí-la. Compilar, passar em todos os testes, não ter erros
de GPU, ter bons benchmarks, estar na `main` ou ter capturas automáticas que
parecem corretas não aprova nada. Uma reprovação humana explícita prevalece. Ver
[o princípio](docs/ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório).

**Gravidade lateral: REPROVADA em 2026-11-30, congelada por tempo
indeterminado.** Não corrigir, remover, reverter nem avançar sem que o
responsável reabra: [status](docs/GRAVITY_LATERAL_STATUS.md). Magias elementais,
interações entre elementos, arco e flechas, projéteis, armas corpo a corpo,
armas com magia e fluidez e impacto do combate são áreas de interesse em
planejamento conduzido pelo responsável: não defina escopo, arquitetura,
prioridade, release ou mecânica, nem implemente, sem pedido.

## Entrega e commits

Relate o que mudou, evidência, limitações e pendências. Não declare release
aprovada com gates obrigatórios pendentes. Commits devem ser pequenos e coerentes,
com assunto `tipo(escopo): descrição`, sem incluir alterações do usuário ou
artefatos gerados. Commits e integração à `main` seguem o
[Git Workflow](#git-workflow); não faça push, tag ou publicação
implicitamente. Consulte [auditoria](docs/audits/2026-11-27-engineering-audit.md),
[arquitetura](docs/ARCHITECTURE.md) e [princípios](docs/ENGINE_PRINCIPLES.md).
