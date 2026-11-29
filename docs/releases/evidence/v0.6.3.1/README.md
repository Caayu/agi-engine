# Evidência — v0.6.3.1 Player Experience Foundation

Tudo aqui foi produzido em 2026-11-29 pelo executável e pelos testes da árvore
final, nesta máquina: Ryzen 7 5800X, Radeon RX 7700 XT, Windows 11, monitor
1920×1080, MSVC 19.44 (VS 2022 Build Tools), build serial. Documento da
entrega: [v0.6.3.1](../../../V0_6_3_1_PLAYER_EXPERIENCE.md); continuidade:
[handoff](../../../handoffs/v0.6.3.1.md).

**As capturas são saídas reais de `agi_village` (`--screenshot`, leitura do
backbuffer). Nenhuma é mockup, montagem ou imagem gerada. Elas existem para
que o responsável avalie a qualidade visual.** Foram refeitas depois da
correção que pôs `F` conjurar e `R` encerrar sob a magia equipada; a medição
de uso mais abaixo é anterior a essa linha do HUD (seis retângulos e dois
textos curtos a mais).

## Capturas

Cada linha de [`captures.log`](captures.log) traz os argumentos exatos e o que
o executável registrou naquela execução.

| Arquivo | O que mostra |
| --- | --- |
| `01_hud_exploration.png` | HUD no Círculo Rúnico logo ao entrar: três barras cheias, o que está equipado com as teclas, dicas do canto, mira e a linha de boas-vindas |
| `02_hud_resources_in_use.png` | As três barras em uso, por regras reais: mana e stamina esvaziadas pelo laboratório e voltando sozinhas, vida em 46/100 depois de dois cortes de um emissor; alvo na mira; última mensagem do jogo |
| `03_hud_bars_faded_at_rest.png` | A mesma vista de `01` alguns segundos depois: recursos cheios e sem uso, barras ausentes |
| `04_magic_menu.png` | Menu de magia, categoria *Todas*: lista, técnica equipada, custo, perícia e grau, disponibilidade, sustentação e alcance (as duas linhas que se sobrepunham), favorito, atalhos |
| `05_magic_gravity_modes.png` | Categoria *Gravidade*: as sete modalidades como entradas próprias, com duração e alcance |
| `06_favorites.png` | Painel compacto de favoritos: três técnicas, a equipada, a que tem o atalho `1`, custo de cada uma |
| `07_weapons_and_artifacts.png` | Armas e artefatos, com o foco levado por três setas até a espada de absorção: energia armazenada e capacidade atuais |
| `08_progression_notice.png` | Aviso de aprendizado no alto, depois de usar a estação de ensinamentos com `E`; a dica `E Usar estação` sob a mira |
| `09_laboratory.png` | Laboratório: lista de comandos experimentais e o aviso sobre perfis |
| `10_pause.png` | Pausa: entradas e resumo dos controles |
| `11_magic_menu_1920x1080.png`, `_2560x1440`, `_3840x2160` | O mesmo menu de `04` nas outras três resoluções validadas |
| `12_hud_resources_in_use_1920x1080.jpg`, `_2560x1440`, `_3840x2160` | O mesmo HUD de `02` nas outras três resoluções (JPEG, qualidade 92, pelo peso) |
| `13_magic_menu_1024x768_scale125.png` | 4:3 com a escala do jogador em 125%: a linha de atalhos passa para cima dos botões |

As resoluções acima de 1920×1080 foram renderizadas com a janela maior que o
monitor; o tamanho de cada imagem é o do backbuffer (conferido: 2560×1440 e
3840×2160 exatos).

Reproduzir uma delas, da raiz do repositório:

```powershell
.\build\player-ui\sandbox\Release\agi_village.exe --smoke-frames 20 --pose 36 2.45 0 90 2 --ui-page magic --resolution 3840 2160 --screenshot build/magic.bmp
```

## Pausa e input no laço real

- [`ui_check.log`](ui_check.log): `agi_village --ui-check`, **aprovado**
  (270 frames; passos e o que cada um confere estão no handoff).
- [`ui_check_negative_control.log`](ui_check_negative_control.log): o mesmo
  roteiro com a espera do `UiInputGate` desligada (alteração temporária, não
  commitada): falha do frame 102 em diante em "the click used in the menu never
  becomes an attack" e "a movement key held through the menu does not move the
  character", código de saída 1.
- [`reload_check.log`](reload_check.log): três recargas do cenário com um menu
  aberto; entidades, corpos, malhas e texturas de volta aos mesmos números.

## Testes

| Perfil | Build | CTest |
| --- | --- | --- |
| Release | 0 avisos | 32/32 (57 s); repetido depois da correção do HUD: 32/32 |
| Debug | 0 avisos | 32/32 (265 s); depois da correção do HUD, `agi_ui_tests` e `agi_village_ui_check` repetidos: aprovados |
| Profiling | 0 avisos | 32/32 (80 s) |
| Distribution | 0 avisos | 32/32 (69 s) |
| Release + ASan (profiling OFF) | 0 avisos | 31/31 (405 s), nenhum relatório do ASan |

Nenhum teste pulado: `agi_gpu_validation`, `agi_gpu_diagnostics` e
`agi_ui_tests` rodaram com Debug Layer e validação GPU e terminaram com 0
ERROR/CORRUPTION. O ASan não compila os benchmarks, daí 31. Depois da suíte
completa de Release e de Debug, `VillageApp.cpp` recebeu o roteiro de captura
`absorber`; o executável foi recompilado e `agi_village_ui_check` repetido nos
dois (aprovado), e a suíte Release inteira foi repetida no fim (a contagem
acima). Os outros binários de teste de Debug não dependem desse arquivo.
Profiling, Distribution e ASan rodaram inteiros já sobre a árvore final.

Os golden hashes da física não mudaram (`agi_golden_physics_tests` aprovado
nos quatro perfis). Nenhum teste existente foi alterado ou enfraquecido.
[`ui_tests.log`](ui_tests.log) é a saída de `agi_ui_tests` em Release.

## Medição de uso da UI

**Não é campanha de benchmark.** Médias por frame registradas pelo próprio
executável, Release, 600 frames por execução, VSync desligado, três execuções
por caso, máquina sem outro build ou teste. Dados brutos:
[`ui_measurements.txt`](ui_measurements.txt).

| Tela | Montar geometria (CPU) | Submeter (CPU) | Passe na GPU, 1280×720 | Passe na GPU, 3840×2160 | Draws | Vértices | Upload por frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| HUD | 9,1 a 9,6 µs | 3,0 a 3,7 µs | 2,7 µs | 10 a 13 µs | 1 | 1.362 | 43,6 kB |
| Magia | 21,9 a 23,3 µs | 6,8 a 7,1 µs | 36,2 µs | 200 a 203 µs | 1 | 4.182 | 133,8 kB |
| Favoritos | 11,6 a 12,2 µs | 3,7 a 4,4 µs | 23,3 µs | 140 a 142 µs | 1 | 1.848 | 59,1 kB |
| Armas | 12,1 a 12,5 µs | 4,6 a 5,3 µs | 34,0 µs | 190 a 191 µs | 1 | 2.574 | 82,4 kB |
| Laboratório | 16,4 a 17,4 µs | 6,1 a 6,9 µs | 35,7 µs | 198 a 200 µs | 1 | 3.768 | 120,6 kB |
| Pausa | 13,4 a 14,0 µs | 5,1 a 5,8 µs | 34,4 a 34,5 µs | 192 a 194 µs | 1 | 2.964 | 94,8 kB |

- O custo de CPU não muda com a resolução (a geometria é lógica). O de GPU
  acompanha a área coberta: nos menus, o véu e o painel de tela cheia.
- `agi_ui_tests` (Release, contador de alocações ligado): **0 alocações** em
  2.000 frames de navegação aquecida no menu de magia (entrada + geometria:
  20 a 24 µs por frame) e **0 alocações** em 2.000 frames de HUD com barras
  animando e linha de status trocando (7,5 a 7,9 µs por frame). É o mesmo
  cenário que o agente anterior mediu, mais o do HUD. Debug e Profiling
  repetem a asserção; Distribution e ASan não contam alocações.
- Memória fixa: atlas RGBA 1024² com mips (4 MiB mais um terço), vetor de
  vértices reservado para 65.536 vértices de 32 bytes (2 MiB). Nada cresce com
  o uso.

## Recursos GPU: o que foi revisado

- Atlas, PSO e assinatura nascem em `ui::Renderer::initialize` e voltam para
  a fila diferida do device em `shutdown` ou no destrutor; o `agi_village`
  chama `shutdown` antes do device. O teste encerra o renderer com um frame
  recém-submetido e exige 0 erros da Debug Layer.
- `render` recusa frame fechado e device de outra geração, valida a textura
  de cada lote e devolve falha se a arena de upload não atender; o executável
  fecha em vez de seguir sem UI.
- Nenhum recurso da UI depende do tamanho da janela: o resize com menu aberto
  é exercitado no `--ui-check` e, sob validação GPU, em `agi_ui_tests`.
- Um descriptor de SRV a mais (o atlas), dentro do limite de 256.

## Não executado

- Playtest humano completo. O responsável jogou alguns minutos e disse ter
  gostado; não é uma avaliação de cada tela.
- Profiling, Distribution e ASan depois da correção do HUD (rodaram inteiros
  antes dela; a mudança é uma linha de desenho em `PlayerUi::drawHud`).
- Exibição em painéis 1440p e 4K reais; controle físico; alt-tab real por roteiro.
- Campanha de benchmark; PIX, RGP ou captura de GPU de terceiros.
- Contagem de alocações dentro do `agi_village` (a asserção vive em `agi_ui_tests`).
