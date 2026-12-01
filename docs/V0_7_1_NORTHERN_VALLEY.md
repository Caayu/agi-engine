# The Northern Valley — demonstração imersiva (sobre o First Playable v0.7.1)

**Estado: implementada na branch `feat/first-playable-living-village`; aguarda a
avaliação do responsável. Nada aqui está aprovado por passar nos testes**
([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)).
Responde à reprovação visual da primeira demo (Knowlogy,
`knowledge/history/2026-11-30-LIVING_VILLAGE_ART_REJECTED.md`) e à proposta *The Northern
Valley — Immersion Prototype* (`knowledge/roadmaps/FIRST_PLAYABLE_LIVING_VILLAGE.md`). Não
integrada à `main`, sem nova versão no CMake (continua 0.6.6), gravidade lateral não
tocada, AGI Motion e Forge não tocados.

## Direção de arte (definida antes de construir)

- **Lugar:** um vale norueguês isolado no fim de tarde. Floresta fria de espruces e
  pinheiros ao sul, um ombro rochoso de onde se vê o vale, um lago que segue para um
  fiorde entre montanhas nevadas, uma fazenda-aldeia modesta à beira d'água, uma
  cumeeira de floresta ao norte com um anel de pedras velhas.
- **Escala:** natureza grande, construções humanas pequenas e próximas umas das outras
  (8–15 m), à maneira de um *tun* nórdico em volta de um pátio com poço e um pinheiro velho.
- **Materiais:** toras escurecidas com cantos entalhados, telhados de turfa com capim,
  fundações de pedra com musgo, tábuas gastas; granito com líquen; agulhas e musgo no
  chão da floresta. Nada pintado, nada brilhante, nada de cores saturadas.
- **Paleta:** verdes musgo e oliva, marrons de madeira velha, cinzas frios de pedra e
  montanha, azul-acinzentado de lago e névoa; laranja só no fogo, azul só na magia.
- **Luz:** sol baixo a oeste-sudoeste (24°), sombras longas das árvores, névoa que
  se deita no fundo do vale e esquenta em direção ao sol; dentro, a lareira e velas
  num salão escuro. Exterior frio e silencioso × interior quente.
- **Som:** vento que cresce com a altura, pássaros discretos nos prados, a floresta,
  a água do lago na margem, a lareira e a forja de perto, passos de terra, pedra ou
  tábua. Silêncio relativo no fundo do vale.
- **Mistério:** pedras de vigia que seguram lobos e geada; a da trilha da floresta está
  apagada; na cumeeira, a pedra rachada do anel arde em azul; machado, lanterna e saco
  largados no chão.

## O que o jogador encontra (5 a 10 minutos, sem sequência obrigatória)

1. **A trilha da floresta** (início): espruces altos, mudas no sub-bosque, rochas com
   musgo, tocos, troncos caídos, samambaias, luz entrando onde o dossel abre; o pico
   aparece entre as copas. Mais à frente, à beira da trilha, uma pedra de vigia
   apagada com uma tigela de oferenda.
2. **O mirante:** a trilha sai num ombro rochoso; entre dois espruces de moldura, o vale
   se abre: a aldeia, o lago, o fiorde e as montanhas. Nenhuma cutscene: é a composição.
3. **A entrada:** a trilha desce em zigue-zague até um caminho entre cercas skigard;
   Torvald, o guarda, ferido, junto à pedra de vigia que ainda brilha.
4. **A aldeia:** pátio com poço e o pinheiro velho; a ferraria aberta de Eirik (forja
   acesa, bigorna no toco, rebolo, cocho, peças à venda na mesa); casas de família com
   lenha, cepo com machado, banco, escada, carroça; a horta cercada de Solveig com
   varal de ervas e poções na mesa; o depósito sobre estacas; o celeiro e o cercado;
   a casa de barcos, o cais e o varal de peixe no lago.
5. **A taverna (Salão da Lareira):** porta aberta, lareira longa ao centro com fogo de
   toras, mesas com refeição pela metade, a espada velha esquecida numa mesa, balcão,
   barris, prateleiras com jarras, crânio na parede, roca, bancos fixos; Ragnhild atrás
   do balcão.
6. **A cumeeira:** a trilha sobe atrás do salão, passa pela porta de Halvard e some
   entre os pinheiros até o anel de pedras com a pedra rachada em azul.

As conversas (as mesmas de antes, ajustadas ao lugar) dão os fios: lenhadores sumidos,
pedras de vigia apagadas, nobres comprando mana, a luz azul. Halvard agora liga a pedra
apagada que o jogador viu na chegada à trilha da cumeeira.

## Jogo × laboratório

- `agi_village` (sem opções) abre o vale. **Fora do jogo:** F10, F1, F3, F5, as teclas da
  bancada de gravidade (G/H/N/J), o laboratório no menu de pausa, as dicas de teclas
  permanentes. A HUD mostra as barras e o que acabou de mudar; as quatro teclas do canto
  só nos primeiros 45 s. O viajante começa com a espada na cintura (`X` saca).
  Derrotado: `Enter` desperta na entrada da floresta.
- `agi_village --lab` é o vilarejo de bancadas com tudo como antes. Os roteiros
  `--arcana-demo`, `--ui-check`, `--perf-csv` e as capturas `--ui-page` antigas entram em
  laboratório sozinhos (`--game` força o vale). As bancadas continuam construídas no
  vale, 2,4 km abaixo do chão, fora de todo caminho: nada da engine foi retirado.

## O que mudou no motor (mínimo, isolado)

| Área | Mudança | Por quê |
| --- | --- | --- |
| Renderer | `Material::Shading` Sky, Unlit, Splat (atlas 2×2 com variação de escala), Foliage; vento por vértice (também na sombra); névoa de altura com dispersão para o sol; até 8 luzes pontuais extras (as mais próximas); até 4 zonas de ambiente | céu fotográfico, fogo e runas que emitem luz, chão com mistura de materiais, árvores que não ficam pretas nem brilhantes, interior que não é iluminado pelo céu, várias fontes de luz quente |
| Cena | `heightfield` (compostos de cascos convexos por célula, sem mudar a física), `sound`, `ambient_zone`, `fog_height`, `wind`, `archetype_shading`, `archetype_wind`, `point_light` repetido | terreno irregular com sólido = desenhado |
| Áudio | `agi::audio::AudioMixer` (XAudio2): laços com volume suavizado, sons curtos com tom | não havia nenhum áudio |
| Jogo | modo jogo/laboratório, `ValleyAmbience`, passos por superfície | separação pedida |

`PerFrameCB` passou a 3 × 256 B; os testes da arena de upload contam isso.

## Validação

| O quê | Resultado |
| --- | --- |
| Suíte `dev` (Release) inteira | 58/58 antes do teste novo; depois `agi_valley_tests`, `agi_dialogue_*`, `agi_ui_tests` verdes (ver o fechamento no handoff) |
| `agi_valley_tests` (novo, rótulo `village`) | 5 habitantes presentes, nada de bancada no vale; 3.967 raios: chão sólido difere do desenhado em 0,2 mm no pior caso; 11 itens parados em 3 s (pior 1,2 cm); o controlador real anda da floresta até dentro da taverna em 65 s sem ser barrado |
| Achados corrigidos pelo teste | o banco fixo da taverna atravessava a porta a 0,6 m; peças da ferraria sobrepostas e o peitoral dentro da mesa; poções 3 cm acima da mesa |
| Paridade de shaders | `check-shader-parity.ps1` OK |
| Executável real | carga sem erro, 9.846 corpos; capturas em `docs/releases/evidence/v0.7.1-northern-valley/` |
| Medição indicativa (uma execução, 1600×900, vsync 120 Hz, RX 7700 XT) | quadro 8,33 ms (vsync); GPU mediana 3,29 ms (sombra 1,17, forward 2,06); 1.274 draws, 1,2 milhão de triângulos; CPU de update 0,26 ms (física 87 µs, personagem 73 µs) |

**Não validado por mim:** sensação ao jogar, o som (o mixer inicia e carrega 104 fontes,
mas eu não ouço), o vento em movimento, cintilação de folhagem, Debug/ASan/Profiling/
Distribution e gates de GPU, gravação contínua (não há gravador de tela neste ambiente).

## Limitações reais da engine que afetaram a arte

- **Sem instancing nem LOD:** árvores e capim são cartões fundidos em blocos; de perto
  um espruce é um feixe de 4 cartões (vistas reais do modelo), não volume. Folhagem
  rala ao longe porque o mip do alfa recortado afina.
- **Só cor base (sem normal map, rugosidade, AO):** madeira, pedra e turfa são planas à
  luz rasante; o lago é um plano liso sem reflexo nem ondas.
- **Uma sombra direcional de 140 m:** além disso, nada projeta sombra; luzes pontuais não
  projetam sombra (a lareira "atravessa" paredes no raio dela).
- **Sem partículas:** fogo são cartões emissivos que balançam com o vento; sem fumaça,
  faíscas, neblina volumétrica, poeira.
- **Sem animação esquelética integrada (AGI Motion):** os habitantes estão em pose; ninguém
  anda, vira ou gesticula; sem braços em primeira pessoa (soco não é desenhado).
- **Interiores sem oclusão de céu de verdade:** resolvido por zona de ambiente desenhada à mão.
- **Som sem 3D:** volume por distância e paredes, sem direção estéreo; passos de madeira
  usam a gravação de pedra mais grave (não havia passos de madeira CC0 à mão).

## Problemas conhecidos

- Pedras eretas castanhas ao sol e cinzentas à sombra; as runas são cartões planos.
- Encostas muito íngremes do paredão oeste ainda lisas de perto; árvores distantes
  repetem silhuetas.
- O cercado da horta da Solveig passa perto da porta; entra-se pelo lado oeste.
- Cartões de capim aparecem em tufos isolados em parte do prado.
- O céu do panorama tem o sol na linha do horizonte; a luz direcional está a 24° para
  dar sombras legíveis (o brilho do céu fica abaixo do sol da cena).
- As conversas ainda citam o Jarl e a fortaleza do fiorde (fora do mapa, coerente) e
  nomes provisórios, não cânone.

## Como refazer

`tools/valley/README.md`. Licenças: [`assets/LICENSES.md` §7](../assets/LICENSES.md).
