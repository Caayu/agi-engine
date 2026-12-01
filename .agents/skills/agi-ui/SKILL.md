---
name: agi-ui
description: "Interface em espaço de tela da AGI Engine (v0.6.3.1): ui::Canvas (retângulos, molduras, imagens, texto Latin-1, quebra de linha e clipping em coordenadas lógicas), ui::Renderer (atlas de fonte, PSO alpha, passe UiPass depois do mundo) e a camada do jogo em sandbox/src/ui: PlayerUi (HUD de três barras, menus de magia, favoritos, armas e artefatos, laboratório, pausa), SelectionId, UiInputGate e a pausa por menu no laço do agi_village. Use ao criar ou alterar HUD, menu, lista, botão, dica de tecla ou notificação, ao ligar um sistema novo à interface (inventário, equipamento), ao mexer em escala e resolução da UI, ou ao investigar texto sobreposto, cortado ou ilegível, elemento fora da tela, clique de menu que vira ataque, movimento preso depois de fechar um menu, jogo que avança com menu aberto, alocação por frame na UI. Regras de jogo, custos e repertório: agi-arcana, agi-rpg-core, agi-progression; input do personagem e laço de tick: agi-responsive-gameplay; device, fences e shaders: agi-rendering."
---

# AGI — interface (HUD e menus)

Caminhos relativos à raiz do repositório. O que a entrega decidiu, os controles
e os limites estão em `docs/V0_6_3_1_PLAYER_EXPERIENCE.md`; aqui fica o que
governa uma mudança.

## Escopo

`engine/include/agi/ui/Ui.hpp`, `engine/src/ui/Ui.cpp`,
`engine/src/renderer/UiRenderer.cpp`, `shaders/Ui.hlsl` e
`sandbox/src/ui/PlayerUi.cpp`, mais a ligação em
`sandbox/src/village/VillageApp.cpp`. **Não existem:** árvore retida de
widgets, layout automático, temas, animação declarativa, fonte própria,
texto fora do Latin-1, ícones desenhados (os sigilos são retângulos),
remapeamento geral de teclas, itens em favoritos e atalhos. As páginas de
inventário e de armas (v0.6.4, `drawInventory`) seguem as regras de `agi-inventory`. O painel de `F1` (`DemoOverlay`,
uma janela Win32) é diagnóstico e não faz parte desta camada. A página de
conversa (`UiPage::Dialogue`, First Playable) desenha `ArcanaGame::dialogue()` e
escolhe por `ArcanaGame::chooseDialogue`; nada de regra de diálogo na UI.

## Como está montado

- **`ui::Canvas`**: armazenamento retido, desenho imediato. A cada frame
  `begin(largura, altura, escala)` zera a geometria; `rect`, `frame`, `image`,
  `text` e `wrappedText` acrescentam quadriláteros a um vetor reservado
  (65.536 vértices) e a lotes por textura, na ordem em que foram pedidos, que é
  a ordem de transparência. `clip` recorta posição **e** UV na CPU.
- **`ui::Renderer`**: criado uma vez em `onInit`. Rasteriza a Segoe UI do
  Windows por GDI num atlas RGBA de 1024² (glifos de 32 px, com mips), cria a
  assinatura e a PSO alpha. `render` copia os vértices para a arena de upload
  do frame e faz um draw por lote, dentro de `GpuPassId::UiPass`, depois de
  `Renderer::renderScene` e antes de `endFrame`. Sem profundidade, luz,
  neblina ou tone mapping.
- **`PlayerUi`**: `update` (input próprio, por eventos) → `advance` (só
  apresentação: preenchimento e opacidade das barras, idade dos avisos) →
  `draw`. Com um menu aberto o HUD não é desenhado.
- **Escala**: coordenadas lógicas. `VillageApp::onUpdate` usa
  `min(largura/1280, altura/720)` vezes a escala do jogador (85% a 125%); em
  16:9 a tela lógica tem sempre 1280 × 720, e mais larga ou mais alta fora disso.

## Invariantes

- **A UI lê, o jogo decide.** Custo, duração, alcance, sustentação, requisito
  e estado vêm de `ArcanaGame::abilityEntry`, `abilityDuration`,
  `abilityReach`, `holdManaPerSecond`, `RpgWorld::resource` e
  `resourceMax`. Nenhum número de jogo é copiado para `PlayerUi.cpp`. Um dado
  novo na tela pede uma consulta nova no sistema dono, não um cálculo aqui.
- **Equipar nunca conjura** (`ArcanaGame::equipAbility`, `equipSword`): só
  muda a seleção validada, e pode ser chamado em pausa.
- **`SelectionId { domain, definition, variant }` é a identidade persistente.**
  Nunca serialize índice de linha, ponteiro ou o valor do enum `Ability`.
  Definições 100 a 110 são de magia; 101 tem variantes 0 a 6, 110 tem 0 e 1.
  Os domínios `Equipment` e `Consumable` continuam reservados: a v0.6.4 trouxe
  o inventário, mas não itens em favoritos nem em atalhos.
- **Menu aberto = nenhum tick.** `VillageApp::simulate` retorna com o
  acumulador zerado; o frame que abre e o que fecha também não simulam. Não
  existe compensação pelo tempo passado no menu.
- **`UiInputGate`**: depois de qualquer frame de menu, o jogo só volta a
  receber input quando teclado, mouse e controle estiverem soltos, e esse
  frame neutro também é descartado. Tecla ou botão que já vinha apertado do
  menu não vira movimento, ataque nem conjuração.
- **As teclas na tela são as teclas ligadas.** Dica de HUD e rodapé de menu
  mudam junto com `PlayerUi::configureInput` e `VillageApp::setupInput`. Em
  `--arcana-demo` os bindings históricos voltam e o HUD não nomeia tecla
  (`setKeyHints`).
- **HUD: três barras, mais nada junto delas.** Mana à esquerda, vida no
  centro, stamina à direita (`PlayerUi::barRect`), mesmo tamanho, mesma linha,
  sem número, nome ou ícone. Cheia e parada, a barra some; gasto, dano,
  recuperação ou recusa a trazem de volta no mesmo frame. O que é desenhado
  segue o recurso com uma transição curta, nunca o substitui.
- **Zero alocação com a tela aquecida.** Texto dinâmico vai para um buffer na
  pilha (`snprintf`); nada de `std::string` ou `std::format` em `draw`,
  `advance` e `update`.
- **Recurso GPU morre por fence.** `ui::Renderer::shutdown` (ou o destrutor)
  devolve PSO, assinatura e atlas à fila diferida do device. `render` recusa
  outra geração do device e frame fechado, e devolve falha se o upload falhar.
- **Shader em dois lugares:** `shaders/Ui.hlsl` e `kUiShader` em
  `engine/src/renderer/UiShader.hpp` têm o mesmo código.

## Antes de mexer

1. Abra a tela real: `agi_village --smoke-frames 20 --pose 36 2.45 0 90 2
   --ui-page magic --screenshot arq.bmp` (páginas: `magic`, `gravity`,
   `favorites`, `equipment`, `inventory`, `armor`, `legacy`, `lab`, `pause`;
   roteiros `hud`, `progress` e `pickup`).
   `--resolution W H` e `--ui-scale N` reproduzem os outros tamanhos.
2. Texto ao lado de texto: meça com `Canvas::textWidth` em vez de fixar `x`.
   Fundo atrás de texto quebrado: `wrappedHeight` antes, `wrappedText` depois,
   com a mesma largura.
3. Centralização vertical de texto numa caixa de altura `H`, tamanho `s`:
   `y = topo + H/2 - 0,68 s` (a célula do glifo começa acima da maiúscula).
4. Texto sobre o mundo leva sombra (a função local `label` de `PlayerUi.cpp`);
   texto sobre painel não.

## Erros conhecidos

- **Posições fixas para linhas condicionais:** alcance e sustentação da
  telecinese caíam na mesma linha. Linhas que podem faltar usam um cursor que
  só avança quando a linha é desenhada.
- **Rótulo com `x` fixo ao lado de um valor que cresce:** "STAMINA 100 / 100"
  entrava na barra. Hoje as barras não têm rótulo.
- **HUD desenhado sob o painel:** aparecia fantasma através dos 94% de
  opacidade e por fora do painel de favoritos.
- **Rodapé único para todos os menus:** anunciava `F: favorito` em Armas e no
  Laboratório. O rodapé é por página.
- **A mesma frase duas vezes:** o aviso de progressão também é a última
  mensagem do jogo; com o aviso na tela a mensagem igual não é repetida.
- **Mensagem do jogo com tecla antiga** ("0 reinicia"): texto de `say` não
  cita tecla; quem cita é a dica, que conhece o binding.
- **Glifo de código de controle:** um `\t` desenhava um bloco branco (o texel
  sólido do atlas). `Canvas::text` ignora códigos abaixo de 32.
- **Janela maior que o monitor encolhida em silêncio:** uma captura 3840×2160
  num monitor 1080p saía com 2119 linhas até `WM_GETMINMAXINFO` ser tratado.
- **`--pose` deixava o jogo pausado sem tecla para retomar** quando `P` saiu
  dos bindings normais: a pose só pausa capturas (`--smoke-frames`).
- **Roteiro que termina cedo passa por aprovado:** `--ui-check` falha se não
  chegar ao último frame (`VillageApp::uiCheckFailed`).
- **Linha nova que ninguém acha** (v0.6.6): as cinco linhas da bancada de
  colisão entraram no fim da lista do laboratório, que tem 60 linhas e mostra
  11; o responsável abriu o `F10`, viu a tela de sempre e concluiu que não era
  uma versão nova. O que uma entrega acrescenta para ser experimentado vai no
  **topo** da lista, com rótulo que cabe na coluna (até ~40 caracteres), e o
  `--ui-check` chega lá pelas teclas reais (`F10`, `Enter`) e usa cada linha.
  Olhe a captura `--ui-page lab` antes de entregar.

## Performance

Medição de uso, não orçamento (Release, 1280×720, RX 7700 XT, v0.6.3.1; os
números estão na evidência): montar a geometria custa de 9 µs (HUD) a 23 µs
(menu de magia) por frame e submeter de 3 a 7 µs, com **um** draw e de 1,4 mil
a 4,2 mil vértices. O passe na GPU custa 2,7 µs no HUD e 36 µs no menu, e sobe
com a área coberta: o véu de tela cheia leva o menu a 200 µs em 4K (P28 do
backlog). O atlas ocupa
4 MiB mais mips e o vetor de vértices 2 MiB reservados. Segunda textura no
canvas quebra o lote: cada troca é um draw.

## Validação

- `agi_ui_tests`: seleção por identidade, favoritos e persistência, canvas
  (clipping, quebra, molduras), todas as telas em seis tamanhos dentro da tela,
  geometria e fade das barras, zero alocação em 2.000 frames de menu e de HUD
  (`--bench` para só isso), pixels do passe real sob Debug Layer e validação
  GPU, resize e destruição com trabalho pendente. Código 77 = gate aberto.
- `agi_village_ui_check` (`agi_village --ui-check`): no laço do executável,
  telecinese sustentada, menu por cima com movimento e clique apertados,
  navegação, equipar, fechar, retomada, input novo, troca de menu, perda de
  foco e redimensionamento. Controle negativo: desligar a espera do
  `UiInputGate` faz o roteiro falhar em "clique vira ataque" e "movimento preso".
- `scripts/check-shader-parity.ps1` de `agi-rendering` se o shader mudou.
- Capturas nas quatro resoluções (1280×720, 1920×1080, 2560×1440, 3840×2160),
  **abertas e olhadas**. Tela que só tem teste de limites pode ter texto sobre texto.
- Estética, leitura em movimento e conforto dos controles só uma pessoa julga.

## Pronto quando

- a tela nova aparece numa captura real em 1280×720 e em 3840×2160, sem
  sobreposição nem corte, e a captura foi olhada;
- todo número mostrado vem de uma consulta do sistema dono;
- `agi_ui_tests` e `agi_village_ui_check` passam, sem alocação nova;
- as teclas mostradas são as ligadas, e o documento de controles foi atualizado;
- o relato diz que a qualidade visual não foi avaliada por uma pessoa.

## Referências

- `engine/include/agi/ui/Ui.hpp`, `engine/src/ui/Ui.cpp`, `engine/src/renderer/UiRenderer.cpp`, `engine/src/renderer/UiShader.hpp`
- `sandbox/src/ui/PlayerUi.hpp`, `sandbox/src/ui/PlayerUi.cpp`, `sandbox/src/village/VillageApp.cpp`
- `tests/UiTests.cpp`, `docs/V0_6_3_1_PLAYER_EXPERIENCE.md`, `docs/handoffs/v0.6.3.1.md`
- `docs/GPU_LIFETIME.md`, `docs/releases/evidence/v0.6.3.1/README.md`
