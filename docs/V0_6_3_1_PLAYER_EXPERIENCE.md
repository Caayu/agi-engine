# v0.6.3.1 — Player Experience Foundation

Entrega intermediária pedida em 2026-11-29 depois da experimentação humana da
v0.6.3: a quantidade de teclas, a seleção sequencial de habilidades e a falta
de uma interface convencional tornavam o jogo difícil de testar. A referência
de organização é *Skyrim*; desenho, sigilos e código são próprios. Não inclui
inventário, mecânicas novas, VFX, PBR nem ferramentas da Forge.

Continuidade, autoria de cada parte e validação: [handoff](handoffs/v0.6.3.1.md).
Capturas e números: [evidência](releases/evidence/v0.6.3.1/README.md).
**Não houve playtest humano completo.** O responsável jogou alguns minutos em
2026-11-29, apontou a falta da tecla de conjurar no HUD (corrigida) e disse ter
gostado; cada tela, a pausa e os controles ainda pedem a avaliação dele.

## Fundação visual

`engine/include/agi/ui/Ui.hpp` separa o `ui::Canvas`, em coordenadas lógicas,
do `ui::Renderer` D3D12.

- **Canvas:** retângulos, molduras (`frame`), imagens RGBA, texto e texto
  quebrado (`wrappedText`, medido antes por `wrappedHeight`) compartilham um
  vetor de vértices reservado e lotes por textura, na ordem de desenho, que é a
  ordem de transparência. `clip` recorta posições **e UVs** na CPU. A geometria
  é refeita a cada frame; não há árvore retida de widgets nem layout automático.
- **Texto:** UTF-8 restrito ao Latin-1. Travessões, aspas tipográficas e o
  marcador de lista são dobrados para o Latin-1; o resto vira `?`. Códigos de
  controle não desenham nada. Sem shaping, bidi ou escrita CJK.
- **Renderer:** na inicialização cria a PSO alpha, a assinatura e um atlas
  RGBA de 1024² com mips. A GDI rasteriza a Segoe UI instalada pelo Windows a
  32 px; **nem a fonte nem o atlas são distribuídos**. `render` copia os
  vértices para a arena de upload do frame, protegida pelas fences existentes,
  e faz um draw por lote no passe `UiPass`, depois do mundo e antes de
  `endFrame`: sem profundidade, iluminação, neblina ou tone mapping. Nada é
  criado, compilado ou carregado ao abrir um menu, e a UI não espera a GPU.
  `shutdown` (ou o destrutor) devolve os três recursos à fila diferida do
  device. `shaders/Ui.hlsl` e a cópia embutida `kUiShader` têm o mesmo código
  (conferido por `.agents/skills/agi-rendering/scripts/check-shader-parity.ps1`).
- **Escala:** `min(largura/1280, altura/720)` vezes a escala do jogador (85% a
  125%, teclas `+` e `-` num menu), sem deixar a tela lógica com menos de 660
  de altura. Em 16:9 a tela lógica é sempre 1280 × 720; num formato mais largo
  ou mais alto ela cresce nesse eixo. O texto em 4K é o glifo de 32 px
  ampliado: legível, mais suave que nativo.
- **Tokens:** fundo quase preto azulado, texto marfim, secundário cinza
  azulado, destaque bronze; vida vermelha, mana azul, stamina verde. Linhas
  finas e sigilos geométricos próprios, feitos de retângulos.

Alternativas avaliadas e não adotadas: [Dear ImGui (MIT)](https://github.com/ocornut/imgui)
serve a ferramentas, não a uma UI de jogo com identidade própria, e traria um
sistema inteiro para uma necessidade pequena; [FreeType (FTL/GPL)](https://freetype.org/license)
seria necessário para fonte própria ou portabilidade, que esta versão não pede.
A GDI já era dependência (Win32). A [FAQ de fontes da Microsoft](https://learn.microsoft.com/en-us/typography/fonts/font-faq)
foi consultada: nenhum arquivo de fonte é copiado e o atlas gerado não é
empacotado. Uma distribuição com tipografia própria precisa de uma fonte com
licença de redistribuição. **Nenhuma dependência foi incorporada nesta versão.**

## HUD

Refinado em 2026-11-29 a pedido do responsável, com *Skyrim* como referência
de disposição e de economia.

- **Três barras e mais nada junto delas:** mana à esquerda, vida no centro,
  stamina à direita, na mesma linha, do mesmo tamanho, separadas, cada uma
  desenhada sobre o mundo (sem painel comum). Sem número, porcentagem, nome,
  ícone ou título. Barra fina, fundo escuro translúcido, contorno claro de um
  pixel e um halo escuro que a mantém legível sobre neve e céu. Posição e
  tamanho são proporcionais à tela (`PlayerUi::barRect`).
- **Preenchimento:** proporcional ao recurso lido de `RpgWorld::resource` e
  `resourceMax` a cada frame. O que é desenhado segue o valor com uma
  transição curta (constante de tempo de 1/14 s) e chega a ele; a mana encolhe
  para a esquerda, a stamina para a direita e a vida para o meio.
- **Presença:** uma barra cheia e sem uso há 1,6 s some em 0,7 s. Gasto, dano,
  recuperação ou recusa a trazem de volta inteira no mesmo frame. Uma ação
  recusada por falta de um recurso acende o contorno da barra dele em bronze.
- **O que está nas mãos:** no canto superior esquerdo, magia e arma equipadas,
  cada uma ao lado da tecla que abre o seu menu (`M`, `X`); o que acabou de ser
  equipado fica em bronze por um instante. Sob o nome da magia, as duas teclas
  que agem sobre ela: `F` conjurar, `R` encerrar (equipar não conjura, e sem
  essa linha nada na tela dizia como lançar; faltou na primeira versão do HUD
  e foi apontado pelo responsável ao jogar). A espada de absorção mostra aqui a
  energia e a capacidade atuais.
- **O que está ativo:** abaixo, a telecinese sustentada com a mana por segundo
  do esforço atual (`ArcanaGame::holdManaPerSecond`), os efeitos temporários
  com o tempo que resta e as manifestações com duração.
- **Mira e interação:** mira em espaço de tela; sob ela, a tecla e a ação do
  que está na mira (`E` usar estação, `F` segurar, `E` arremessar e `F` soltar)
  ou o nome e a vida do alvo.
- **Mensagens:** a última coisa dita pelo jogo ou pelo aplicativo aparece por
  cerca de 5 s acima das barras. Aprendizado e progressão têm lugar próprio, no
  alto ao centro, por 7 s, e não são repetidos embaixo.
- **Modo discreto** (`H` num menu): esconde as dicas de tecla fixas; as barras
  e o que está equipado continuam.

A decisão anterior desta mesma entrega ("sem interpolação que esconda o valor",
barras sempre visíveis com número) foi substituída por esta.

## Menus

Todos pausam o jogo. Com um menu aberto o HUD não é desenhado.

- **Magia (`M`):** categorias Todas, Manipulação, Gravidade, Elementos,
  Aprimoramentos e Favoritos. Técnicas desconhecidas são omitidas. Uma técnica
  conhecida e ainda indisponível continua selecionável e diz o que falta
  (capacidade, controle, reserva máxima, mana atual). Os sete campos
  gravitacionais e as duas zonas ancoradas são entradas próprias: ninguém
  percorre uma lista com `Tab`, `Z` ou `I`. Cada entrada mostra nome,
  descrição, sigilo, custo com a progressão já aplicada, sustentação, duração e
  alcance quando existem, perícia, grau e requisito, estado equipado, favorito
  e atalho. Os números vêm de `ArcanaGame::abilityEntry`, `abilityDuration`,
  `abilityReach` e `holdManaPerSecond`: a apresentação não copia preço.
- **Favoritos (`Q`):** painel compacto, do tamanho do que lista. Equipar,
  remover e associar a um dos oito atalhos. No jogo, a tecla do atalho equipa
  direto. Clique direito num atalho troca a tecla dele (`1` a `8` ou teclado
  numérico; `Esc` cancela).
- **Armas e artefatos (`X`):** aço, anulação, reflexão e absorção, com o que
  cada uma faz e a energia e a capacidade atuais da de absorção.
- **Pausa (`Esc`):** retomar, os outros menus, sair, e o resumo dos controles.
- **Laboratório (`F10`):** os comandos de experimentação, fora da interface do
  jogador: sete lugares, quatro estações, vida e recursos, reinício, perfis,
  atributos, efeito, emissores, recarga do cenário, save e load da progressão,
  criação de props, gravidade global, impulso, câmera lenta, campo de visão,
  sensibilidade, inversão, oscilação, ombro, limite de FPS, VSync, culling e
  colisores. Executar fecha o menu e o que foi feito é dito no HUD. Trocar de
  perfil substitui a progressão, e o painel avisa.

`equipAbility` muda só a seleção validada e pode ser chamado em pausa: equipar
nunca conjura. `equipSword` respeita a fase ativa do golpe, e a UI diz que é
preciso aguardar. As regras de anulação, reflexão e absorção não mudaram.

## Controles desta versão

| Ação | Tecla / botão |
| --- | --- |
| Movimento / câmera | `WASD` / mouse |
| Saltar / correr / agachar | `Espaço` / `Shift` / `Ctrl` (`C` alterna) |
| Esquivar (desde a v0.6.7D) | `Alt`, na direção de `WASD`; sem direção, para trás ([v0.6.7D](V0_6_7D_DODGE_AND_CAMERA.md)) |
| Primeira / terceira pessoa | `V` |
| Menu de magia / favoritos / armas e artefatos | `M` / `Q` / `X` |
| Equipar um favorito sem abrir menu | `1` a `8` (configuráveis) |
| Conjurar a magia equipada | `F` (telecinese: segurar e soltar) |
| Encerrar o que a magia equipada tem ativo | `R` |
| Telecinese: distância / rotação / arremesso | roda / setas / `E` |
| Interagir | `E`: usa a estação na mira; arremessa o que a telecinese segura; fora disso, empurra |
| Ataque leve / forte / defesa | botão esquerdo / do meio / direito |
| Pausa, fechar menu | `Esc` |
| Laboratório (pausa) | `F10` |
| Diagnóstico (não pausa) | `F1` painel, `F3` colisores, `F2` culling, `F4` VSync, `F6` limite de FPS |
| Num menu | setas, mouse e roda navegam; `Enter` ou clique escolhe; `F` marca favorito; `1` a `8` associam o atalho; `+` e `-` mudam a escala; `H` alterna o HUD discreto |

Controle: `Back` abre a magia, `LB` os favoritos, `Start` a pausa (e por ela
armas e laboratório); direcional navega e troca de categoria, `A` escolhe, `X`
marca favorito. No jogo, `RB` conjura, `X` interage e os gatilhos atacam e
defendem; movimento, câmera, salto e agachar continuam como eram. **Não há
paridade completa nem validação com um controle físico.**

`--arcana-demo NOME` é o modo de compatibilidade: reinstala os bindings da
v0.6.3 (`Tab`, `Z`, `I`, `J`, dígitos, `F7` a `F9`...) para que os roteiros
existentes continuem passando por `InputSystem` e `InputMap` sem serem
reescritos, e o HUD não nomeia tecla nesse modo. Os documentos das versões
anteriores descrevem esses bindings históricos. O que cada tecla antiga fazia
está no menu de magia, no de armas ou no laboratório.

## Pausa, foco e input

- `M`, `Q`, `X`, `F10` e `Esc` param **todo** o tick: plataformas, Arcana,
  Elements, RPG, progressão, personagem e física. O frame que abre e o que
  fecha um menu não simulam, e o acumulador do tick é zerado: não existe
  compensação pelo tempo passado no menu. A UI segue pelo tempo de frame. A
  câmera não recebe input e é atualizada com delta zero. `F1` sozinho não pausa.
- Perder o foco da janela abre a pausa; recuperá-lo não a fecha.
- `UiInputGate`: depois de qualquer frame de menu o jogo só volta a receber
  input quando teclado, mouse e controle estiverem soltos, e esse frame neutro
  também é descartado (pode conter um toque completo). O input de jogo é
  atualizado desabilitado durante a transição, o que esvazia os comandos
  pendentes. Consequência: tecla de movimento ou botão que vinha apertado do
  menu não move nem ataca até ser solto e apertado de novo. Fora desse
  contexto os eventos sub-frame continuam intactos.
- Um roteiro (`--smoke-frames`, `--ui-check`) é o seu próprio teclado e mouse:
  a janela deixa de repassar o input do sistema (`Window::setDeviceInputEnabled`).

## Persistência e integração futura

- `SelectionId { domain, definition, variant }` é estável. Não serializar
  índice de linha, ponteiro ou o valor do enum `Ability`. Definições de magia
  100 a 110 são explícitas; o campo gravitacional (101) tem variantes 0 a 6 e a
  zona ancorada (110), 0 e 1.
- Preferências locais em `build/saves/village_ui.cfg` (ou `--ui-config ARQ`),
  formato `AGI_UI 1`: escala, HUD discreto, 18 favoritos e 8 pares de seleção e
  tecla. O arquivo é validado inteiro antes de mudar qualquer estado;
  seleção desconhecida é recusada. Recarregar o cenário preserva favoritos e
  atalhos. **Não é save do mundo nem parte do save de progressão.**
- **Para a v0.6.4 (Inventory & Equipment):** os domínios `Equipment` e
  `Consumable` de `SelectionDomain` estão reservados e sem conteúdo. O
  inventário deve trazer a sua consulta e o seu comando de equipar e reusar o
  que existe: `Canvas`, o passe, listas com foco e rolagem, clipping, botões,
  dicas de tecla, favoritos e atalhos por `SelectionId`, pausa e
  `UiInputGate`. Não é preciso outra infraestrutura de UI. O que a camada ainda
  não tem está na skill `agi-ui` (`.agents/skills/agi-ui/SKILL.md`).

## Reprodução

```powershell
cmake -S . -B build/player-ui -G "Visual Studio 17 2022" -A x64
cmake --build build/player-ui --config Release --parallel 1 -- /nr:false
ctest --test-dir build/player-ui -C Release --output-on-failure --timeout 90
.\build\player-ui\sandbox\Release\agi_village.exe
.\build\player-ui\sandbox\Release\agi_village.exe --ui-check
.\build\player-ui\sandbox\Release\agi_village.exe --smoke-frames 20 --pose 36 2.45 0 90 2 --ui-page magic --screenshot build/player-ui/magic.bmp
```

- `--ui-page magic|gravity|favorites|equipment|lab|pause` abre o menu no
  primeiro frame; `--ui-page hud|progress` roda um roteiro curto pelo próprio
  jogo (o laboratório esvazia mana e stamina; a estação de ensinamentos é
  usada com `E`). `--resolution W H` e `--ui-scale N` reproduzem tamanhos.
- `agi_ui_tests`: identidade e seleção direta, custo derivado, técnica
  indisponível, favoritos e persistência, toques sub-frame, `UiInputGate`,
  canvas, todas as telas em seis tamanhos e três escalas com tudo o que é
  clicável inteiro na tela, geometria e presença das barras, zero alocação em
  2.000 frames de menu e de HUD, e os pixels do passe real sob Debug Layer e
  validação GPU, com resize e encerramento com trabalho pendente.
- `agi_village --ui-check` (no CTest: `agi_village_ui_check`): a pausa e a
  retomada sobre uma telecinese sustentada, no laço do executável.

## Limitações

- Texto: só Latin-1, uma fonte, um tamanho de rasterização (suave em 4K).
- Sigilos são três variações de retângulos, não ícones por técnica.
- O laboratório é uma lista única de 39 entradas com rolagem, sem grupos.
- Remapeamento só das teclas de atalho; o resto é fixo.
- Controle: sem atalhos de favorito nem acesso direto a armas e laboratório.
- O painel `F1` continua sendo uma janela Win32 à parte.
- O véu de tela cheia dos menus é o custo de GPU dominante em 4K (ver evidência).

Sequência preservada: v0.6.4 Inventory & Equipment, v0.6.5 Identity & Karma,
v0.6.6 Physics Advanced, v0.6.7 Motion Advanced, v0.7.x First Playable.
