# Testes CTest da AGI Engine (v0.5.3)

Fonte: `tests/CMakeLists.txt`. São 18 executáveis e 19 testes CTest em `tests/`
(um executável é registrado duas vezes), mais o smoke do benchmark: 20 no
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

Há também um smoke de benchmark registrado em `benchmarks/CMakeLists.txt`
(`agi_benchmarks --warmup 2 --samples 5 --filter math.mat4_multiply_1k`),
presente quando `AGI_BUILD_BENCHMARKS=ON`.

## Executáveis com modo sem pessoa

| Executável | Opções | Serve para |
| --- | --- | --- |
| `agi_playground` | `--smoke-frames N --screenshot arq.bmp [--pose X Y Z YAW PITCH] [--third-person]` | Roteiro pelo caminho real de input; registra o tempo médio da física e do personagem |
| `agi_village` | as mesmas, mais `--reload-check N`, `--collision-debug`, `--scene arquivo` | Passeio roteirizado; recarga com contagem de entidades, corpos e recursos GPU |
| `agi_physics_demo` | `--headless-steps N`, `--cells`, `--props`, `--dynamic`, `--brute` | Passo da física em mundo grande, sem renderizar |

## Contagens registradas por entrega

v0.3.0: 10 · v0.4.0: 11 · v0.5.0: 15 · v0.5.1: 16 · v0.5.2: 18 · v0.5.3: 19, e 20 com `agi_input_tap_tests` (por perfil).
Sob ASan os benchmarks ficam de fora (um a menos). Ao relatar, dê a contagem
que **você** obteve; não copie a de um handoff.
