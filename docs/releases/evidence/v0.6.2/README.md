# Evidência — v0.6.2 Elements

Gerada em 2026-11-29 sobre a árvore de `ac89d2d`, Ryzen 7 5800X, RX 7700 XT,
VS 2022 BuildTools 14.44, Release, janela 1600 × 900. Nada aqui é playtest:
são testes sem janela, roteiros pelo input real e capturas.

## Relatórios dos testes

| Arquivo | Comando |
| :--- | :--- |
| [elements_tests_report.txt](elements_tests_report.txt) | `agi_elements_tests --report` |
| [elements_village_tests_report.txt](elements_village_tests_report.txt) | `agi_elements_village_tests --report` |
| [rpg_core_tests_report.txt](rpg_core_tests_report.txt) | `agi_rpg_core_tests --report` |
| [benches.txt](benches.txt) | `agi_elements_tests --bench`, `agi_elements_village_tests --bench`, `agi_rpg_village_tests --bench`, sem nada mais rodando |

## Roteiros pelo input real

`agi_village --smoke-frames 60000 --arcana-demo NOME [--demo-time S] --screenshot X.bmp`.
O estado final é o que o executável registra no log ao terminar.

| Roteiro | O que as mãos fazem | Estado final registrado |
| :--- | :--- | :--- |
| `elements-a` | três fogos no bloco de gelo, depois um raio na pedra entre o gelo, o ferro e o alvo | gelo a 26%; poça de 23,3 kg a 100 °C, raio 1,95 m, condutividade 0,25; alvo comum 95,6/100 por "descarga conduzida" |
| `elements-b` | água na pedra, gelo, andar sobre ela, fogo | aos 6,9 s: 8,0 kg de gelo a −25 °C, poça congelada; ao fim: 7,8 kg de água a 100 °C, sem gelo |
| `elements-c` | um fogo no caixote, um na pedra, um no ferro | cinco segundos depois de a magia acabar: caixote a 510 °C em chamas (85% do combustível), pedra a 178 °C, ferro a 27 °C; nenhuma fonte de calor |
| `elements-d` | uma rajada nas quatro massas | rajada de 70 m/s; deslocamentos medidos em `agi_elements_village_tests` (2,11 m, 1,58 m, 0, 0) |
| `elements-e` | fogo, gelo, raio, água, vento e mais dois raios no mesmo ponto em 5 s | alvo comum 92,6/100, alvo imune a eletricidade 90,4/100 (só calor e frio); nada recusado, 0 kg de água perdida |
| `elements-reflect` | emissores em modo fogo, espada de reflexão em guarda | emissor 55,3/60 por "projétil de fogo refletido", a 134 °C; jogador 100/100 |
| `elements-nullify` | fogo no caixote, espada de anulação pelo coração da zona | aos 4,0 s (a zona duraria até 4,75 s): 0 zonas, caixote a 357 °C em chamas |

## Capturas

| Arquivo | O que mostra |
| :--- | :--- |
| `01_fire_zone_melting_ice.png` | `elements-a` aos 3,0 s: a zona de fogo sobre o bloco de gelo, já menor, e a poça sob ele |
| `02_pulse_through_meltwater.png` | `elements-a` ao fim: os arcos do pulso pela água do degelo |
| `03_wet_floor_frozen.png` | `elements-b` aos 6,9 s: a poça congelada |
| `04_wood_burning_stone_hot_iron_cool.png` | `elements-c` ao fim: chamas no caixote, contorno quente na pedra, o ferro sem marca; ao fundo as poças e a pista |
| `05_gust_on_four_masses.png` | `elements-d` aos 1,75 s: a rajada sobre as quatro massas |
| `06_fire_frost_water_wind_at_once.png` | `elements-e` aos 3,35 s: zonas de fogo e de frio sobrepostas, água, o alvo aquecido |
| `07_fire_bolt_reflected_onto_emitter.png` | `elements-reflect` ao fim |
| `08_zone_nullified_crate_burns_on.png` | `elements-nullify` ao fim |
| `09_panel_hud_elements_yard.png` | o painel do executável em execução na área de Elementos (janela capturada com `PrintWindow`): as linhas *Matéria na mira* e *Elementos* |
| `10_panel_f1_controls.png` | o mesmo painel com `F1`: os controles, com as linhas de ELEMENTOS |

## Medições de uso

Duas execuções de cada bench (os dois valores estão na tabela; a segunda está em `benches.txt`), uma dos smokes, sem builds nem testes concorrentes. Servem para notar
regressão; não são orçamento nem prova de performance de um jogo completo.

| Medição | Valor |
| :--- | :--- |
| `ElementWorld::update`, laboratório em repouso (24 corpos, 1 poça, 1 ator) | 0,92 e 0,95 µs |
| `ElementWorld::update`, laboratório movimentado (média de 25 estados ativos) | média 5,3 e 5,8 µs; pior tick 16 e 58 µs |
| Tick inteiro do vilarejo em repouso (jogo + personagem + física) | 38,8 e 42,7 µs, dos quais `ElementWorld::update` 0,50 e 0,59 µs |
| Tick inteiro com a pilha em chamas, pulsos e rajadas | 67,2 e 67,4 µs, dos quais `ElementWorld::update` 2,4 µs |
| Tick ocioso só do jogo (14 combatentes) | 9,0 e 9,4 µs (v0.6.1, 8 combatentes, sem matéria: 5,7 µs) |
| `agi_village --smoke-frames 3000` (caminhada) | física 40,9 µs, personagem 16,5 µs, jogo (Arcana, combate, RPG, Elements) 26,4 µs por tick |
| Memória do `ElementWorld` | 93 KB em repouso; 228 KB com os 512 estados em uso |
| Alocações em regime | 0 (4.800 ticks movimentados; 2.400 ticks ociosos no vilarejo) |

O aumento do tick ocioso do jogo (5,7 → 9,0 a 9,4 µs) é **medido, com causa não
isolada**: a entrega acrescentou seis combatentes, seis alvos, a atualização da
matéria (0,6 µs) e os resultados novos a resolver.

## Matriz e ASan

Resultados no [handoff](../../../handoffs/v0.6.2.md#validação).
