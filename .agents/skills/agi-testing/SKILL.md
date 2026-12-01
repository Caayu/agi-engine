---
name: agi-testing
description: "Testes e validação da AGI Engine: alvos CTest (agi_*_tests), padrão AGI_EXPECT, oráculos de referência, golden hashes da física, testes headless de nível (Playground e vilarejo), smoke com captura de tela, matriz Debug/Release/Profiling/Distribution, ASan, Debug Layer D3D12 e Quality Gates. Use ao escrever ou alterar testes, ao escolher quais testes rodar para uma mudança, ao reproduzir um defeito antes de corrigi-lo, ao investigar falha ou teste pulado no CTest, ou ao montar a validação de um fechamento."
---

# AGI — testes e validação

Caminhos relativos à raiz do repositório. Comandos de build e a matriz de gates
estão em `AGENTS.md` e `docs/QUALITY_GATES.md`; aqui fica como testar bem neste
código e o que cada alvo cobre.

## Escopo

`tests/`, o que roda sob CTest, os smokes dos executáveis e os gates de
memória e GPU. Medição de performance é `agi-performance`.

## Como um teste é escrito aqui

- **Um executável por área, sem framework.** Cada `tests/*.cpp` traz o próprio
  verificador (em geral `check()` + `AGI_EXPECT(cond)`), acumula falhas,
  imprime `[FAIL] arquivo:linha -> expressão` e devolve código de saída não zero.
- **Cabeçalho do arquivo diz o que ele protege** e quais opções aceita
  (`--report`, `--print`, `--bench`, `--trace`). Mantenha esse padrão.
- **O teste roda o código real.** Os testes de nível ligam as mesmas
  bibliotecas do executável (`agi_playground_level`, `agi_village_assets`,
  `agi_arcana_game`, `agi_player_ui`, em `sandbox/CMakeLists.txt`) e leem o
  `nordic_village.scene` do repositório. Nunca copie o nível para dentro do teste,
  nem liste de novo uma fonte do sandbox no teste (era compilada uma vez por alvo).
- **Novo alvo:** bloco em `tests/CMakeLists.txt` com `add_executable`,
  `target_link_libraries(... PRIVATE [bibliotecas do sandbox] agi_engine agi_project_warnings)`,
  `agi_apply_optimization_policy(...)` e `add_test(...)`. Se ele abre janela ou
  device D3D12, entra em `AGI_DESKTOP_TESTS` (lock `desktop`) no fim do arquivo;
  dê a ele os labels da área.

## O que torna um teste válido neste projeto

1. **Falha antes, passa depois.** Um teste de correção precisa ter falhado
   contra o código anterior. Quando possível registre o **controle negativo**:
   na v0.5.3 os testes novos, rodados contra o cenário da v0.5.2, deram 111
   falhas e apontaram os colisores culpados pelo nome.
2. **Oráculo simples preservado.** Reescrita que promete o mesmo resultado é
   comparada com a versão simples mantida no código ou no teste
   (`computeBroadphasePairsReference`, formulação escalar da TRS, força bruta
   das consultas). Igualdade bit a bit quando a promessa é "mesmo resultado".
3. **Mede o que o jogador vê, não o que o autor supôs.** O teste headless do
   vilarejo passava enquanto o jogo tinha obstáculos invisíveis, porque
   `instantiatePhysicsOnly()` não criava os mesmos corpos de `instantiate()`.
   O teste do buffer de salto injetava `jumpPressed` direto no tick e nunca
   viu os toques que se perdiam antes dele. Garanta que o caminho testado é o
   caminho do executável.
4. **Afirma comportamento, não só um hash.** Um golden diz "igual a quando foi
   gravado"; ao lado dele fica o invariante que mostra que está certo.
5. **Tolerância com origem.** Limites numéricos vêm de uma medição ou de uma
   derivação escrita no comentário (≤ 4 cm, ≤ 2 cm, < 0,02 texel), não de
   afrouxar até passar.
6. **Não desreferencie ponteiro invalidado "para ver se funciona".** Teste que
   o contrato impede o uso (handle obsoleto → `nullptr`/`false`).

## Qual teste roda para qual mudança

Tabela completa dos testes CTest, com opções:
[references/test-targets.md](references/test-targets.md).

| Mexeu em | Rode pelo menos |
| --- | --- |
| Física (solver, contatos, sono, broadphase, consultas) | `agi_sleep_solver_tests`, `agi_kinematic_contact_tests`, `agi_contact_impact_tests`, `agi_spatial_physics_tests`, `agi_golden_physics_tests`, `agi_data_foundation_tests`, depois personagem e níveis |
| Física da v0.6.6 (gravidade arbitrária, juntas, sensores e eventos de contato, cápsula, casco e composto, CCD por varredura, bancada) | os da linha acima mais o da área: `agi_gravity_stability_tests`, `agi_joint_tests`, `agi_sensor_tests`, `agi_collider_tests`, `agi_collision_integrity_tests`, `agi_collision_lab_tests`, `agi_telekinesis_throw_tests`, `agi_blade_clearance_tests`; o rótulo `physics` roda todos (`tools/agi.ps1 -Label physics`) |
| Espada sólida da v0.6.7A (`engine/src/combat`, `RodMotionCast.cpp`, filtros de consulta, `ArcanaGame::swordFrame`, desenho da espada) | `agi_rod_motion_tests` (consultas contra o movimento amostrado), `agi_blade_clearance_tests` (o gate), `agi_sword_combat_tests`, `agi_blade_lab_tests`, `agi_collision_integrity_tests`; se tocou o jogo, o rótulo `village` e `agi_village --ui-check` (ataque pelo botão real junto à parede) |
| Personagem, câmera, input | `agi_character_tests`, `agi_input_camera_tests`, `agi_input_tap_tests`, `agi_playground_level_tests`, `agi_village_level_tests`, `agi_gravity_frame_tests` |
| Gravidade direcional da v0.6.7B (camadas de gravidade, giro do referencial, sustentação, sem peso, referencial da câmera, `sandbox/src/lab/GravityLab.hpp`, mira no referencial) | `agi_gravity_frame_tests` (controlador e câmera numa sala; compara bit a bit a caminhada com e sem alinhamento), `agi_gravity_lab_tests` (a bancada sem janela: salão, anel, zonas, trocas, combate em parede e teto com a espada medida em todo frame), `agi_blade_clearance_tests`, os de personagem e nível, que precisam passar sem alteração, e `agi_village --ui-check` (anda e ataca na parede pelas teclas reais). Custo: `agi_character_bench` nas duas árvores |
| Reorientação gravitacional da v0.6.7C (`GravityShift` em `engine/src/arcana`, `Ability::Reorientation` em `ArcanaGame`) | `agi_gravity_shift_tests` (a manifestação contra o controlador: recusas, fim, antimagia, campos, donos, taxas de tick), `agi_reorientation_village_tests` (preço, sustentação, recusas, espadas, campo do jogador, combate durante o giro), os dois da v0.6.7B, `agi_progression_village_tests` (conta técnicas) e `agi_village --ui-check` (`F` e `R` reais) |
| Giro do corpo ao mudar a gravidade, pouso, vista que segue o corpo, mira durante a troca (v0.6.7C-R2: `CharacterController::reorient`, `CharacterCamera::followUp`, `VillageApp::aimFrame`, `ArcanaGame::lateTick`) | `agi_gravity_continuity_tests` (`--report` imprime a tabela e o custo), mais `agi_gravity_frame_tests`, `agi_world_integration_tests`, `agi_gravity_lab_tests`, os portões da espada e `agi_village_ui_check`; a caminhada de pé tem de dar os mesmos bits em `agi_character_bench` nas duas árvores; para ver no executável, `agi_village --script ARQ --probe-log F.csv --tick-log T.csv` (roteiros em `docs/releases/evidence/v0.6.7C-R2/roteiros`) |
| Colisores do vilarejo, lâmina sem espaço, mira no `lateTick`, proteção da câmera, borda de campo (v0.6.7C-R1: `.scene`, `SceneManifest`, `BladeResolver::place`, `ArcanaGame::lateTick`, `CharacterCamera`, `CharacterController::reorient`) | `agi_village_surface_tests`, `agi_blade_recovery_tests`, `agi_world_integration_tests` (tudo junto no vilarejo real, 7 s), mais `agi_blade_clearance_tests`, `agi_village_level_tests`, `agi_asset_scene_tests` e `agi_village_ui_check`; para ver no executável, `agi_village --script ARQ --probe-log SAIDA.csv` (roteiros em `docs/releases/evidence/v0.6.7C-R1/roteiros`) |
| Arcana, espada, jogo do vilarejo | `agi_arcana_tests`, `agi_sword_combat_tests`, `agi_arcana_village_tests`, `agi_rpg_village_tests`, mais os da física e do personagem se a mudança os toca |
| RPG Core (atributos, recursos, efeitos, dano) | `agi_rpg_core_tests`, `agi_rpg_village_tests`; `agi_contact_impact_tests` se o dano por impacto mudou |
| Progressão (prática, perícias, conhecimento, fontes, save do estado, bancada de Progressão) | `agi_progression_tests`, `agi_progression_village_tests`; os três de vilarejo desta tabela, que precisam passar sem terem sido alterados |
| Elements (matéria, manifestações elementais, área de Elementos) | `agi_elements_tests`, `agi_elements_village_tests`; os dois de vilarejo acima se o jogo ou o `.scene` mudou; `agi_character_tests` se a aderência mudou |
| `.scene`, modelos, importador | `agi_village_collision_tests`, `agi_village_level_tests`, `agi_asset_scene_tests` |
| Renderer, shaders, device | `agi_gpu_validation`, `agi_gpu_failure_tests`, `agi_gpu_diagnostics`, `agi_engine_tests` |
| HUD, menus, canvas e passe de UI, pausa por menu, bindings do vilarejo | `agi_ui_tests` (77 = gate de GPU aberto), `agi_village_ui_check` (abre uma janela por alguns segundos), `agi_input_tap_tests`; capturas `--ui-page` abertas e olhadas |
| `SlotMap`, cena, sincronização | `agi_data_foundation_tests`, `agi_audit_tests`, `agi_engine_tests` |
| Profiler | `agi_profiler_publication_tests`, `agi_dist_strip_tests` |

## Quanto validar

Proporcional ao risco da mudança, não um ritual fixo. Durante o
desenvolvimento use o preset persistente e só os alvos tocados
(`tools/agi.ps1`, [fluxo](../../../docs/DEVELOPMENT_WORKFLOW.md)):

| Mudança | Validação durante o desenvolvimento |
| --- | --- |
| Só documentação, comentário ou skill | Links e caminhos (`.agents/check-skills.ps1` para skills); nenhum build |
| Ajuste visual (HUD, cor, posição, texto) | `dev` com os testes da área; captura aberta e olhada |
| Funcionalidade local, sem mudar contrato nem resultado numérico | `dev` e os testes afetados (tabela acima) |
| Memória, ownership, ponteiros, lifetime | O anterior, mais `asan` só nos testes que exercitam o código tocado |
| Contrato de API, input, caminho quente | `dev` e `dev-debug` com a suíte inteira, mais o smoke do executável afetado |
| Estrutura da física | `dev`, `dev-debug` e `asan` nos testes de física e de nível; golden hashes |
| Concorrência, recurso GPU, fences | O anterior, mais os casos adversariais da área em `QUALITY_GATES.md` e os gates de GPU |
| Fechamento de milestone ou versão declarada | Os quatro perfis com a suíte inteira, ASan e os gates de `docs/QUALITY_GATES.md` |
| Release comercial | Matriz completa obrigatória (gates, LTO/PGO se candidatos, nova matriz própria) |

- **Não repita validação aprovada** quando código, configuração e dependências
  relevantes não mudaram desde ela: cite a execução anterior (commit, preset,
  `N/N`). Mudou um arquivo depois do teste? O teste vale de novo para o que ele
  cobre desse arquivo.
- **Validação incremental não é aprovação de release.** Testes direcionados e
  ASan de um alvo não fecham milestone; o fechamento roda a matriz inteira.
- **Os gates obrigatórios não mudam com esta tabela.** Diminuir um gate é
  decisão do responsável, registrada no relato.

Na dúvida suba um degrau, e diga no relato o que rodou e o que ficou de fora.

## Invariantes

- **Passar não é aprovar gameplay.** O gate humano é do responsável
  (`docs/QUALITY_GATES.md`, "Gate humano de gameplay").
- **Pulado não é aprovado.** `agi_gpu_diagnostics` e `agi_gpu_validation`
  devolvem 77 quando falta a Debug Layer: gate aberto, e o relato diz isso.
- **Nenhum teste é desligado, afrouxado ou apagado para a suíte passar** sem
  que o relato diga qual, por quê e quem decidiu.
- **Golden hashes só mudam de propósito** (procedimento em `agi-physics`).
- **Nunca compare performance com ASan, Debug Layer ou validação GPU ligados.**
- **Um build por diretório.** Não inicie dois builds no mesmo `build/<nome>`;
  use diretório isolado quando houver build de outro trabalho.

## Erros conhecidos

- **ASan não acha a DLL de runtime:** ponha o diretório `bin\Hostx64\x64` do
  MSVC no `PATH`; `tools/agi.ps1` e o Developer PowerShell já fazem isso. O
  preset `asan` já desliga benchmarks; use `asan-profiling` se o profiler mudou.
- **ASan é 10 a 15 vezes mais lento nos testes de vilarejo** (75 s contra 6 s
  em Release): rode só os relevantes durante o desenvolvimento.
- **GLB procedural velho:** `agi_village` e os testes do vilarejo regeneram um
  `assets/village/models/nordic_*.glb` ausente com o gerador compilado no
  executável que rodar primeiro. Apague um GLB obsoleto só **depois** de recompilar.
- **Saída de teste no PowerShell 5.1:** stderr de executável nativo vira
  registro de erro. Para capturar tudo: `cmd /c "caminho\teste.exe --flag > out.txt 2>&1"`.
- **Captura de tela:** `--screenshot` grava BMP (ignorado pelo Git). Abra a
  imagem antes de afirmar o que ela mostra.
- **Cenário de teste que erra o alvo:** um corte passou por cima de uma caixa
  baixa e uma caixa arremessada, por cima do alvo; o teste acusava "sem dano".
  Antes de culpar a regra, registre por onde o corpo passou
  (`tests/RpgVillageTests.cpp` imprime a menor distância no `--report`).
- **ASan não cobre a aplicação com janela** nem prova ausência de race ou leak;
  não há TSan/UBSan no MSVC. Não os cite como executados.

## Performance

Um teste novo não deve alongar a suíte sem motivo: os de nível e os espaciais
já dominam o tempo de Debug. Cenário pesado vira benchmark, ou fica atrás de
uma opção (`--bench`) fora do CTest.

## Pronto quando

- o caso novo falha sem a correção e passa com ela;
- os alvos da tabela para a área passam em Release, e os quatro perfis no fechamento;
- nenhum teste pulado está contado como aprovado;
- o relato lista comando, perfil, contagem (`N/N`) e o que **não** foi executado.

## Referências

- `tests/CMakeLists.txt` (todos os alvos e o comentário de cada um)
- `tests/SleepAndSolverTests.cpp` (molde de teste com helpers), `tests/GoldenPhysicsTests.cpp`, `tests/VillageCollisionAuditTests.cpp`
- `docs/QUALITY_GATES.md` (matriz, ASan, casos adversariais por área)
- `docs/releases/evidence/` (como entregas anteriores registraram a validação)
