# Evidência — v0.6.1 RPG Core

Executado em 2026-11-28 sobre a árvore de código de `0ae6a2d` (o commit de
versão), em Ryzen 5800X, RX 7700 XT,
Windows 11, VS 2022 BuildTools 14.44, build serial. Contexto:
[handoff v0.6.1](../../../handoffs/v0.6.1.md); regras:
[v0.6.1 — RPG Core](../../../V0_6_1_RPG_CORE.md). **Nada aqui é playtest:** são
testes, roteiros sem pessoa e capturas.

## Matriz

| Perfil | Build | CTest |
| :--- | :--- | :--- |
| Release | 0 avisos | 26/26 |
| Debug | 0 avisos | 26/26 |
| Profiling | 0 avisos | 26/26 |
| Distribution | 0 avisos | 26/26 |
| ASan (Release, profiling OFF, sem benchmarks) | 0 avisos | 25/25, nenhum relatório do sanitizador |

Nenhum teste pulado. Os cinco golden hashes da física são os mesmos nos quatro
perfis e os mesmos da v0.6.0. Depois da matriz entrou um teste (`b2d224b`,
combatente de dois corpos): `agi_rpg_village_tests` foi recompilado e
reexecutado nos quatro perfis e sob ASan; a suíte inteira não foi repetida.

## Relatórios dos testes novos

Saída de `--report` em Release, com os números em que as asserções se apoiam:

- [`rpg_core_tests_report.txt`](rpg_core_tests_report.txt)
- [`contact_impact_tests_report.txt`](contact_impact_tests_report.txt)
- [`rpg_village_tests_report.txt`](rpg_village_tests_report.txt)

| Medido | Valor |
| :--- | :--- |
| Recuperação: 60 de stamina gastos, 2,5 s depois, a 30 · 60 · 120 · 240 Hz e com ticks irregulares | 74,0000 · 74,0000 · 74,0000 · 73,9999 · 74,0000 |
| Efeitos aplicados e removidos 10.000 vezes (por expiração e à mão) | os 26 valores efetivos bit a bit iguais aos iniciais |
| 12.000 ticks de gasto, dano, efeitos e reinícios (`RpgWorld`) | 0 alocações |
| Ataque leve e forte no alvo comum a 30 · 60 · 120 · 240 Hz | 12 e 30 de dano, 10 e 28 de stamina, um acerto por golpe, em todas |
| O mesmo golpe leve e o mesmo corte em cada alvo | comum 12,0 e 18,0 · blindado 4,8 e 18,0 · protegido 12,0 e 7,2 · vulnerável 24,0 e 18,0 · imune 12,0 e 0,0 |
| Um golpe leve num combatente de dois corpos | a lâmina toca os dois, o combatente perde 12; sem a identidade do golpe (controle) perderia 24 |
| Golpe leve aprimorado | 21,6 (× 1,80) |
| Corte do emissor: sem defesa · defendido · com metade da stamina do bloqueio | 18,0 · 4,5 (13,5 detidos por 16,2 de stamina) · 11,2 (6,7 detidos, guarda rompida) |
| Corte refletido | 16,2 no emissor, atribuído ao jogador, criado pelo emissor; 4 reflexões derrotam o emissor (60 de vida), que não dispara mais |
| Fila de eventos da Arcana cheia em todos os 4.800 ticks (422.342 descartados) contra fila lida | carga, vida e stamina idênticas tick a tick; carga 100/100; derrota aos 25,09 s após 11 disparos nas duas; uma morte em cada |
| Telecinese parada: 16,6 kg · 76,7 kg | 2,16 · 2,75 mana/s (regra: 2 + 6 × esforço) |
| Telecinese com 3 de mana | cede em 1,39 s; a caixa, que estava a 4,96 m, cai e adormece |
| Caixa a 12 m/s no alvo comum: 16,6 kg · 76,7 kg | 5,6 · 26,9 de dano (toda a energia daria 5,7 · 27,3); 5 s encostada depois: nenhum dano a mais |
| Caixa de 16,6 kg arremessada por telecinese (17 m/s) num alvo a 9 m | 7,0 de dano contundente, atribuído a quem arremessou |
| Caixa de 76,5 kg caindo 3 m sobre o jogador | 10,2, uma vez; 6 s depois: nenhum dano a mais |
| Correr contra um barril de 318 kg parado | 0 |
| Queda de 12 m (pouso a 18,82 m/s) · salto · queda de 2 m | 50,6 · 0 · 0 |
| Sem defesa na raia do emissor | derrotado aos 13,12 s, no sexto corte; depois disso o emissor não dispara |
| Depois de recarregar a cena | o jogador conjura sob o número 11 (era 2); o número antigo não resolve para ninguém |
| 2.400 ticks ociosos do jogo inteiro | 0 alocações |
| `PhysicsWorld::impacts`: pilha de 10 caixas e uma bola, 5 s, ouvindo tudo contra não ouvindo nada | 72 impactos contra 0; poses e velocidades idênticas bit a bit |
| Queda de 2 m de 249,6 kg | fecha a 6,21 m/s (queda livre 6,26), massa efetiva 249,6 kg, 4.815 J |
| Duas esferas de 340 kg de frente a 5 m/s cada | fecha a 10,00 m/s, massa efetiva 170,2 kg, 8.508 J (o par tinha 8.508 J) |
| Pilha de 3 sobre prateleira cinemática e caixa deslizando, 6 s acordadas | 0 impactos |
| Bola de 12 cm a 60 m/s contra parede (10 subpassos de CCD) | 1 impacto, a 60,0 m/s |

A stamina impressa ao fim do teste de golpes (66,1 a 66,7) difere entre as
taxas porque a leitura cai a uma fração de tick de distância do início da
recuperação; os valores afirmados (90 e 62, antes de ela começar) são exatos.

## Roteiros no executável (caminho real de input)

```powershell
.\build\v061\sandbox\Release\agi_village.exe --smoke-frames 30000 --arcana-demo NOME --screenshot arq.bmp
```

| Roteiro | Estado final registrado pelo executável |
| :--- | :--- |
| `rpg-attack` | 3 leves e 3 fortes (um forte recusado no meio, por stamina): alvo comum 0/100, derrotado; 100 de dano causado, 1 derrota; stamina 23,8 |
| `rpg-guard` | 3 cortes aparados com aço (4,5 cada), depois `F9` e um quarto: "GUARDA ROMPIDA: faltou stamina", 7,4 de dano; vida 79,1; igual em 3ª pessoa |
| `rpg-defeat` | sem defesa a 4 m do emissor: derrotado no sexto corte (`--demo-time 14.5`); com `0` aos 16 s: vida, mana e stamina 100, vivo |
| `rpg-mana` | 3 campos (75 de mana), telecinese com o resto: "mana esgotada: a telecinese cedeu e o objeto foi solto", mana 0, os 3 campos ainda ativos |
| `rpg-throw` | caixa de 17 kg arremessada a 17,0 m/s: "alvo vulnerável: impacto de 17 kg a 15,9 m/s tirou 7 (contundente) · vida 93/100" |
| os 8 da v0.6.0 | mesmo estado final de antes, agora com o custo: `gravity` mana 75, `slash` mana 88, `enhance` mana 70, `combat` stamina 62 e alvo 58/100, `absorb` carga 100/100 e 4,5 de dano no quinto corte |

`agi_village --reload-check 6`: 6 recargas, cada uma de volta a 328 entidades,
195 corpos, 38 vínculos, 64 malhas e 44 texturas GPU, sem manifestação,
override de gravidade ou modificador residual. `agi_playground
--smoke-frames 600`: OK.

## Capturas

| Arquivo | O que mostra |
| :--- | :--- |
| `01_target_defeated.png` | fim do `rpg-attack`: barra do alvo vazia, anel de derrota e estilhaços de dano; stamina do jogador baixa |
| `02_guard_broken_first_person.png` | fim do `rpg-guard` em 1ª pessoa |
| `03_guard_broken_third_person.png` | o mesmo em 3ª pessoa: barras no canto, arco da guarda, emissores com barra de vida |
| `04_player_defeated.png` | `rpg-defeat` aos 14,5 s: vista emoldurada em vermelho, barra de vida vazia |
| `05_mana_exhausted_crate_dropped.png` | fim do `rpg-mana`: barra de mana vazia, a caixa no chão |
| `06_thrown_crate_reaches_target.png` | `rpg-throw` aos 3,05 s: a caixa chegando ao alvo vulnerável; marcadores coloridos e barras de vida sobre os alvos |
| `07_yard_targets_and_vitals.png` | janela interativa na área de Arcana: barras cheias e os alvos com seus marcadores |
| `08_panel_f1_controls.png` | painel `F1` com as linhas do RPG, a bancada e os alvos (popup Win32, fora do backbuffer) |
| `09_panel_hud.png` | painel compacto |

As capturas 01 a 06 foram convertidas do BMP que o executável grava; 07 a 09
vêm de `PrintWindow` sobre o executável aberto. Capturas não demonstram
responsividade nem sensação de jogo.

## Medições de uso (Release, sem build concorrente; não é benchmark)

| O quê | v0.6.0 (`build/v060`) | v0.6.1 |
| :--- | :--- | :--- |
| Vilarejo, `--smoke-frames 3000`, 3 execuções alternadas: Arcana e combate por tick | 11,1 · 11,5 · 13,3 µs | 12,5 · 13,0 · 13,3 µs |
| idem: personagem | 9,8 · 10,0 · 11,1 µs | 11,2 · 11,7 · 11,5 µs |
| idem: física | 29,2 · 29,4 · 31,3 µs | 29,5 · 30,7 · 30,1 µs |
| Tick ocioso do jogo, sem janela (`agi_rpg_village_tests --bench`, 24.000 ticks, 3 execuções) | não medido | 5,73 · 5,75 · 5,69 µs |
| `RpgWorld::update` sozinho, 8 combatentes e 1 efeito (240.000 chamadas, 3 execuções) | não existia | 19 · 20 · 19 ns |

A v0.6.0 roda a cena dela (3 alvos), a v0.6.1 a nova (5). A diferença na
camada de Arcana (≈ 1 µs nas duas primeiras execuções, nenhuma na terceira)
fica dentro da dispersão da própria v0.6.0 (11,1 a 13,3 µs): **não é medição de
regressão nem de ausência dela.** Sem campanha de benchmark (fora do escopo).
Uma primeira versão punha `RigidBody::reportImpacts` no fim da estrutura; ele
foi movido para o preenchimento ao lado de `hasGravityOverride`, onde não muda
o tamanho do corpo.

## Não executado

ASan com profiling ON (o profiler não mudou); roteiros e smokes do executável
em Debug, Profiling e Distribution (só Release); campanha de benchmark com controle A/A; qualquer teste com controle
físico; medição de latência com instrumento; playtest humano.
