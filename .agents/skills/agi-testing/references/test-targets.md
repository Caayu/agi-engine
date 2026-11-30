# Testes CTest da AGI Engine (v0.6.1)

Fonte: `tests/CMakeLists.txt`. São 24 executáveis e 25 testes CTest em `tests/`
(um executável é registrado duas vezes), mais o smoke do benchmark: 26 no
total com `AGI_BUILD_BENCHMARKS=ON`. Rodar um só: `ctest --test-dir build/<dir> -C Release -R <nome> --output-on-failure`.
Os executáveis ficam em `build/<dir>/tests/<Config>/`.

| Teste CTest | Fonte | Protege |
| --- | --- | --- |
| `agi_engine_tests` | `EngineTests.cpp` (alvo `agi_tests`) | Matemática, primitivas, física básica e CCD, input e raycast, render headless, arena de upload, lifetime de recursos em voo, profilers CPU/GPU, projeção da sombra em texels inteiros |
| `agi_dist_strip_tests` | `DistStripTests.cpp` | Contrato de compilação: macros de profiling somem em `Distribution` (só cabeçalhos, não liga `agi_engine`) |
| `agi_audit_tests` | `AuditTests.cpp` | Regressões da auditoria de 2026-11-27 (força/torque com CCD, dt inválido, inversa geral) |
| `agi_gpu_failure_tests` | `GpuFailureTests.cpp` | Falhas do backend por injeção: Reset/Close, Signal/Wait, Present, `UINT64_MAX`, shutdown |
| `agi_gpu_diagnostics` | mesmo executável, `--require-diagnostics` | Debug Layer e InfoQueue ativos. **Código 77 = pulado = gate aberto** |
| `agi_gpu_validation` | `GpuValidationTests.cpp` | 8 cenários do renderer sob Debug Layer + validação GPU. **77 = pulado** |
| `agi_profiler_publication_tests` | `ProfilerPublicationTests.cpp` | Publicação do profiler por epoch sob concorrência (ADR 0002) |
| `agi_golden_physics_tests` | `GoldenPhysicsTests.cpp` | Cinco hashes bit a bit (narrowphase + 4 trajetórias). `--print` imprime a tabela |
| `agi_data_foundation_tests` | `DataFoundationTests.cpp` | `SlotMap`, handles, sync física→cena, TRS bit a bit contra o escalar, pares da broadphase contra o oráculo |
| `agi_spatial_physics_tests` | `SpatialPhysicsTests.cpp` | Árvore AABB, broadphase nos três modos, consultas contra força bruta |
| `agi_kinematic_contact_tests` | `KinematicContactTests.cpp` | Prensa, varredura de entulho, cadeia, elevador com pilha (backlog P3) |
| `agi_sleep_solver_tests` | `SleepAndSolverTests.cpp` | Sono por ilha, todos os casos de wake-up, restituição, prensa lenta, rolamento. `--bench`, `--trace` |
| `agi_character_tests` | `CharacterControllerTests.cpp` | Paredes, rampas, escadas, salto, bordas, agachar, plataformas, dinâmicos, gravidade/`up`, determinismo, 60/120/240 Hz |
| `agi_input_camera_tests` | `InputAndCameraTests.cpp` | Zonas mortas, ações, buffer, foco, remapeamento, 1ª/3ª pessoa, colisão da câmera |
| `agi_input_tap_tests` | `InputTapTests.cpp` | Input que começa e termina entre dois frames: toque, soltar e apertar de novo, troca de fonte, foco, eventos aleatórios contra a definição, um toque = um salto de 15 a 240 FPS pelo laço de tick fixo, antecedência do salto antes de pousar. `--report` |
| `agi_playground_level_tests` | `PlaygroundLevelTests.cpp` + `PlaygroundLevel.cpp` | O personagem percorre o nível real do Playground; prensa; 100 s de caminhada aleatória |
| `agi_asset_scene_tests` | `AssetAndSceneTests.cpp` + `VillageAssetBuilder.cpp` | Round-trip GLB, hierarquia, assets CC0 reais, deduplicação do `AssetCache`, frustum culling, hot-swap |
| `agi_village_level_tests` | `VillageLevelTests.cpp` + builder | 8 rotas a pé pelo `.scene` real; bloqueios conferidos pelo nome do colisor |
| `agi_village_collision_tests` | `VillageCollisionAuditTests.cpp` + builder | Colisor × modelo (≤ 4 cm), dinâmicos (≤ 1 cm), terreno físico × malha (≤ 2 cm, sem buracos), repouso, 6 recargas. `--report` imprime tudo |
| `agi_arcana_tests` | `ArcanaTests.cpp` | Manifestações sobre o mundo e o personagem reais: telecinese (alvo, massa, colisão, soltura, arremesso, alvo removido, 60/120/240 Hz), campos (entrada e saída, sobreposição, fim, sono, personagem, nenhum resíduo), corte de energia (30 a 240 Hz, parede fina), aprimoramento, os três artefatos, reinício, 2.000 rajadas sem alocação. `--report` |
| `agi_sword_combat_tests` | `SwordCombatTests.cpp` | Tempos dos ataques de 30 a 240 Hz, janela ativa, um acerto por corpo por golpe, nada através de parede, varredura contra o controle que só olha o fim do tick, comando lembrado, encadeamento, defesa; golpe não permitido recusado no instante em que começaria, número por ataque (v0.6.1). `--report` |
| `agi_contact_impact_tests` | `ContactImpactTests.cpp` | `PhysicsWorld::impacts` (v0.6.1): só quem pede é ouvido e ouvir não muda a simulação (bit a bit), velocidade de fechamento e massa efetiva de uma queda, movimento relativo, corpo cinemático, contato persistente nunca listado, corpo rápido listado uma vez em 10 subpassos, sem alocação. `--report` |
| `agi_rpg_core_tests` | `RpgCoreTests.cpp` | `RpgWorld` (v0.6.1): identidade e reúso de slot, atributos e extremos, recursos e números inválidos, recuperação de 30 a 240 Hz, efeitos (substituir, renovar, acumular, expirar, anular, sem deriva em 10 mil ciclos), ordem do dano, guarda sem stamina, um golpe um dano, quarenta fontes num combatente dentro de uma janela (v0.6.2), morte única, regra de impacto, 12 mil ticks sem alocação. `--report` |
| `agi_elements_tests` | `ElementsTests.cpp` | `ElementWorld` e as manifestações elementais do `ArcanaWorld` sobre a física real (v0.6.2): três substâncias sob o mesmo calor, combustão e o seu fim, água contra fogo, propagação limitada, congelar, aderência e deslizamento, gelo que vira água, condução por metal, madeira molhada e poças de águas diferentes, pulso limitado, vento como força, vento e fogo, exposição de um corpo vivo, robustez numérica, saturação, projéteis, zonas e rajadas sob as três espadas, lista de eventos cheia sem mudar resultado, regime sem alocação. `--report`, `--bench` |
| `agi_elements_village_tests` | `ElementsVillageTests.cpp` + os mesmos de `agi_rpg_village_tests` | Elements no mesmo jogo, no `.scene` real (v0.6.2): os cinco experimentos da entrega como conjurações comuns, as três espadas em projéteis elementais e o que elas não desfazem, resistência, vulnerabilidade e imunidade que ainda conduz, boneco de madeira em chamas, frio que deixa lento, corpo em chamas removido, reinício, recarga, ticks ociosos sem alocação. `--report`, `--only GRUPO`, `--bench` |
| `agi_arcana_village_tests` | `ArcanaVillageTests.cpp` + `ArcanaGame.cpp`, `PlaygroundLevel.cpp`, builder | O jogo do executável no `.scene` real, sem janela: cada mecânica na área de experimentação, as três espadas, reinício da experimentação, 3 recargas e reconstrução do Playground com tudo ativo; sem ninguém conjurando, a caminhada é bit a bit a de antes. `--report` |
| `agi_rpg_village_tests` | `RpgVillageTests.cpp` + os mesmos (harness comum em `VillageYardHarness.hpp`) | O RPG Core no mesmo jogo (v0.6.1): stamina paga quando o golpe começa de 30 a 240 Hz, recusa na hora e no turno do comando lembrado, um golpe num combatente de dois corpos, os cinco alvos, emissor que fere, guarda (de costas, sem stamina), corte refletido atribuído, fila de eventos cheia em 4.800 ticks sem mudar carga, vida ou stamina, custos de mana, telecinese até a mana acabar, aprimoramento e anulação, impactos e arremesso atribuído, queda, derrota, reinício, recarga, corrida, tick ocioso sem alocação. `--report`, `--bench` |
| `agi_gravity_stability_tests` | `GravityStabilityTests.cpp` | Gravidade que não é `-Y` (v0.6.6): borda dos campos (a oscilação da borda dura reproduzida e a borda que desvanece), levitação que repousa e dorme, sono só com suporte (P17), `isGrounded` e `isSupported` em teto e parede, guarda de emenda sob gravidade lateral em 24 fases de entrada, anular um campo não desfaz consequência. `--report` |
| `agi_joint_tests` | `JointTests.cpp` | Juntas (v0.6.6): distância, fixa, dobradiça com limites e motor, corrediça; porta trancada sob impacto, corrente, razões de massa, sono e wake-up através de juntas, remoção de corpo e de junta, handles obsoletos, colisão entre ligados, custo proporcional às juntas ativas. `--report` |
| `agi_sensor_tests` | `SensorAndContactEventTests.cpp` | Sensores e eventos de contato (v0.6.6): entrada e saída uma vez por passo com subpassos de CCD, filtros, remoção de corpo e de sensor (com o motivo), teleporte, corpo adormecido dentro, início e fim de contato, sem alocação em regime, ouvir não muda a simulação. `--report` |
| `agi_collider_tests` | `ColliderTests.cpp` | Cápsula, casco convexo e composto (v0.6.6): construção e rejeição de cascos, volume, centro de massa e inércia contra a forma analítica, todo par tipo × tipo repousa, raio, sobreposição e varreduras nas formas novas, formas destruídas, golden intactos. `--report`, `--bench` |
| `agi_collision_integrity_tests` | `CollisionIntegrityTests.cpp` | CCD por varredura e contratos de integridade (v0.6.6): bola de 4 cm contra parede de 3 cm de 150 a 900 m/s (subpassos atravessam, varredura para), movimento relativo e angular, cinemático, impactos múltiplos, penetração inicial, personagem empurrado contra parede fina, porta trancada, telecinese contra parede, lâmina e barreira. `--report` |
| `agi_collision_lab_tests` | `CollisionLabTests.cpp` + `agi_collision_lab` | A bancada do `agi_village` sem janela (v0.6.6): repouso e custo parado, as três portas, alavanca, grade e placa de pressão, zona, corpos conectados e colisores soltos, os dois disparos do estande, corredor, lâmina atrás de parede, construir e destruir. `--report`, `--bench` |
| `agi_telekinesis_throw_tests` | `TelekinesisThrowTests.cpp` | O arremesso da telecinese com a varredura (padrão desde o fechamento da v0.6.6) e sem ela: o padrão é o varrido; paredes de 10, 3 e 1 cm a 17 e 50 m/s; contra a pilha de caixotes: impacto relatado, profundidade no toque, momento e energia de caixote e pilha, giro do caixote (regressão dos 13,9 rad/s), como a pilha termina. `--report`, `--trace` |
| `agi_blade_clearance_tests` | `BladeClearanceTests.cpp` | A lâmina e o que é sólido, gate da v0.6.7: quanto da lâmina desenhada fica além de parede, porta trancada, canto, em golpe rápido, começando colado e andando contra a parede; nada atrás é atingido; um resolvedor de referência sobre as consultas atuais fica na tolerância. `--gate` afirma o contrato da v0.6.7 no motor e **falha até lá** (não está no CTest). `--report` |

Há também um smoke de benchmark registrado em `benchmarks/CMakeLists.txt`
(`agi_benchmarks --warmup 2 --samples 5 --filter math.mat4_multiply_1k`),
presente quando `AGI_BUILD_BENCHMARKS=ON`.

## Executáveis com modo sem pessoa

| Executável | Opções | Serve para |
| --- | --- | --- |
| `agi_playground` | `--smoke-frames N --screenshot arq.bmp [--pose X Y Z YAW PITCH] [--third-person]` | Roteiro pelo caminho real de input; registra o tempo médio da física e do personagem |
| `agi_village` | as mesmas, mais `--reload-check N`, `--collision-debug`, `--scene arquivo` | Passeio roteirizado; recarga com contagem de entidades, corpos e recursos GPU, e sem magia residual |
| `agi_village` | `--smoke-frames N --arcana-demo NOME [--demo-time S] [--screenshot arq.bmp]` | Roteiro de uma mecânica pelo caminho real de input (telekinesis, gravity, combat, slash, enhance, nullify, reflect, absorb; v0.6.1: rpg-attack, rpg-guard, rpg-defeat, rpg-mana, rpg-throw); termina no fim do roteiro e registra o estado final, com vida, mana, stamina e o último dano |
| `agi_physics_demo` | `--headless-steps N`, `--cells`, `--props`, `--dynamic`, `--brute` | Passo da física em mundo grande, sem renderizar |

## Contagens registradas por entrega

v0.3.0: 10 · v0.4.0: 11 · v0.5.0: 15 · v0.5.1: 16 · v0.5.2: 18 · v0.5.3: 19, e 20 com `agi_input_tap_tests` · v0.6.0: 23 · v0.6.1: 26 · v0.6.6: 42 na integração, 44 depois do checkpoint de fechamento (por perfil).
Sob ASan os benchmarks ficam de fora (um a menos). Ao relatar, dê a contagem
que **você** obteve; não copie a de um handoff.
