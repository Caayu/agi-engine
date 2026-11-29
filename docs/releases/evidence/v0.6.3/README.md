# Evidência — v0.6.3 Organic Progression

Gerada em 2026-11-29 sobre a árvore da branch `feat/v0.6.3-organic-progression`
(código de `83496de`), Ryzen 7 5800X, RX 7700 XT, VS 2022 BuildTools
14.44, Release, janela 1600 × 900. Nada aqui é playtest: são testes sem
janela, roteiros pelo input real e capturas.

## Relatórios dos testes

| Arquivo | Comando |
| :--- | :--- |
| [progression_tests_report.txt](progression_tests_report.txt) | `agi_progression_tests --report` |
| [progression_village_tests_report.txt](progression_village_tests_report.txt) | `agi_progression_village_tests --report` |
| [benches.txt](benches.txt) | `agi_progression_tests --bench`, `agi_progression_village_tests --bench`, `agi_rpg_village_tests --bench`, `agi_elements_village_tests --bench`, sem nada mais rodando |

## Roteiros pelo input real

`agi_village --smoke-frames 200000 --arcana-demo NOME --screenshot X.bmp`, da
raiz do repositório. O estado final é o que o executável registra no log ao
terminar (linhas `progression [...]`, `selected ...` e `last message`).

| Roteiro | O que as mãos fazem | Estado final registrado |
| :--- | :--- | :--- |
| `progress-a` | seis vezes: pegar o barril de 318 kg, erguer, segurar 11 s, soltar, `0`; depois a mesma sustentação | Telecinese grau 1 com 174,1 pontos, toda a prática em Telecinese; 8.412 relatos, 0 ações recusadas; segurando 318 kg |
| `progress-b` | doze fogos em rocha nua (com `F8` entre eles), depois três num alvo vivo | Fogo com 55,0 pontos, todos dos três últimos; 50 relatos, 23 com ganho: os outros 27 são as 15 tentativas (uma por conjuração) e as 12 execuções na rocha, que não renderam nada |
| `progress-c` | `J` na estação de ensinamentos; `Tab` até a Singularidade, `F` (falta controle); sete campos invertidos sob os caixotes; `F` (falta capacidade); três parcelas, `F8`, `F` | conhece a Singularidade; Gravidade grau 1 (173,4 pontos); mana máxima +45; conjurada por 124,80 de mana ("atração de 42 m/s² num raio de 6.5 m por 5.3 s") |
| `progress-d` | `F9`, quatro `J` na estação de ressonância, `J` no treino (recusado), oito fogos num alvo, `J` no treino, `M` | Vontade +1, mana máxima +50; fontes: três parcelas 1/1 cada, condicionamento 1/5; 80,0 pontos de prática |
| `progress-e` | `J` três vezes na estação do vestígio, `F5` (recarga da cena), `U`, `J` | capacidade única *Ancoragem* e a técnica *Zona ancorada*; fonte 1/1; última mensagem: "nada mais a adquirir aqui" |
| `progress-f` | fogo para o céu; `O`, `O` (experiente), `I`, fogo de novo | "Fogo: projétil de fogo lançado por 12 de mana (intensidade 1.16)"; custo 12,32 (era 14,00); capacidade da espada de absorção 116 |
| `progress-g` | `O`, `O`, `J` no vestígio, `,` (salvar), `O` (outro perfil), `.` (carregar) | `SAVED: 507 bytes`, `LOAD: ok`; perfil *restaurado*, com os graus do experiente e a *Ancoragem* |

## Capturas

| Arquivo | O que mostra |
| :--- | :--- |
| `01_barrel_held_after_practice.png` | `progress-a` ao fim: o barril de 318 kg sustentado depois do grau 1 |
| `02_singularity_cast_with_larger_reserve.png` | `progress-c` ao fim: os caixotes puxados pela Singularidade; a barra de mana quase vazia numa reserva maior |
| `03_stations_unique_source_spent.png` | `progress-e` ao fim: a estação do vestígio com o marcador cinza (esgotada) e a de ressonância com o marcador girando (disponível) |
| `04_panel_station_under_crosshair.png` | o painel do executável em execução (`PrintWindow`) com a estação de ressonância na mira: a linha *Estação na mira* e as três de *Progressão* |
| `05_panel_after_acquiring_capacity.png` | o mesmo depois de `J`: "mana máxima +15 permanente ... a reserva cresce, nada é restaurado"; *Capacidade: mana máx. 115 (+15 permanente)* |
| `06_panel_f1_controls.png` | o painel com `F1`: os controles, com as linhas de PROGRESSÃO e da bancada |

## Medições de uso

Sem builds nem testes concorrentes. Servem para notar regressão; não são
orçamento nem prova de performance de um jogo completo.

| Medição | Valor |
| :--- | :--- |
| `ProgressionWorld::practice`, um relato de ação sustentada | 40,7 e 41,1 ns |
| `ProgressionWorld::factor`, com um princípio conhecido | 16,3 e 16,2 ns |
| `ProgressionWorld::advance` | 2,9 ns |
| `save` + `restore` de um personagem (339 bytes no catálogo de teste) | 1,70 e 1,74 µs |
| Tick ocioso só do jogo (14 combatentes), execuções alternadas com o executável da v0.6.2 | v0.6.3: 8,49 · 8,54 · 8,56 µs; v0.6.2: 8,79 · 8,47 · 8,41 µs. A dispersão da v0.6.2 sozinha cobre a diferença |
| Tick só do jogo **sustentando o barril** (um relato de prática e uma cobrança por tick) | 1,13 µs nas duas execuções; ocioso, na mesma medição, 8,26 e 8,16 µs (ver P25 no [backlog](../../../PERFORMANCE_BACKLOG.md)) |
| Tick inteiro do vilarejo em repouso (jogo + personagem + física) | 39,2 e 39,4 µs, dos quais `ElementWorld::update` 0,49 µs. Mais cedo na sessão: 37,8 µs em `d438588` e 37,9 µs com a progressão, medidos um após o outro |
| Tick inteiro com a pilha em chamas, pulsos e rajadas | 69,0 e 67,1 µs. Mais cedo: 65,1 µs em `d438588` e 64,4 µs com a progressão |
| `agi_village --smoke-frames 3000` (caminhada com corrida), 3 execuções de cada | jogo 15,8 · 15,8 · 16,5 µs por tick; executável da v0.6.2: 15,5 · 15,2 · 15,4 µs. Física 32,9 a 33,6 µs contra 31,9 a 32,3 µs (a cena tem 4 corpos a mais) |
| Alocações em regime | 0 (200.000 relatos e consultas; 1.200 ticks ociosos e 480 sustentando o barril no vilarejo) |

As duas linhas de tick inteiro foram medidas em dois momentos da sessão, e a
máquina não estava igual nos dois (o tick ocioso do jogo foi de 8,45 para
8,59 µs entre eles): compare cada par medido junto,
não um momento com o outro.
