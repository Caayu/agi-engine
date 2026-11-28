# Character controller, câmera e input — decisões que já foram tomadas

Condensado de `docs/V0_5_CHARACTER_AND_PLAYGROUND.md` e dos handoffs v0.5.0 a
v0.5.3. Antes de mudar uma regra abaixo, confirme que o caso que a motivou
continua coberto por teste.

## Dentro de `CharacterController::update`

Ordem: agachar/levantar (só levanta se couber) → despenetração de estáticos e
cinemáticos → sonda de chão → carona no chão móvel → forças e impulsos externos
→ velocidade (chão: aceleração e frenagem; ar: gravidade e controle aéreo) →
salto → movimento → sonda de chão no referencial futuro → peso sobre o corpo de
apoio → proxies.

| Regra | Motivo medido ou observado |
| --- | --- |
| Varredura própria sobre `overlapAabb` + `SpatialQuery::castCapsule`, sem *skin width* | Um personagem vive encostado: o corpo já tocado precisa bloquear o movimento contra ele e ser ignorado no movimento ao longo ou para longe, **por corpo** |
| No chão, movimento em plano; o que não é andável vira parede vertical | Rampa muda a altura, não a velocidade horizontal; nada íngreme é escalado |
| Borda só é chão se o espelho sob ela tiver até um degrau de altura | Escadas sobem pela quina; borda sobre vão é abandonada na hora, sem "escorrer" |
| `stepHeight` medido até a superfície | Medido até os pés, obstáculo mais alto era escalado em duas etapas |
| A sonda de chão olha além de contatos em que não dá para ficar de pé (até quatro corpos) | Um obstáculo com altura próxima do raio da cápsula (0,34 a 0,44 m) toca a lateral da calota antes do piso; a sonda tomava essa borda por "chão alto demais" e o personagem ficava "no ar" parado sobre o piso, sem pulo. Sem chão andável ao alcance vale o primeiro contato, para a borda sobre um vão continuar escorregando (v0.5.3, `7a3c190`) |
| No ar, superfície inclinada que daria altura vira parede | Salto de 1,15 m passava 1,25 m deslizando na borda |
| Anda com o chão pelo deslocamento que ele **terá** no passo seguinte | Deriva de 1,7 µm em 10 s numa plataforma a 3 m/s |
| Empurrão = momento do primeiro impacto + `pushForce` por tick; peso real no corpo de apoio | Interação com dinâmicos sem arremessar nem atravessar |
| Quatro esferas cinemáticas 4 cm para dentro da cápsula | Para dinâmicos colidirem com o personagem; depende do orçamento de impulso cinemático da física |
| Salto: deslocamento pela velocidade média do tick, buffer 120 ms, coyote 100 ms, corte ao soltar | Ápice 1,1499 m para 1,15 m configurado, sem depender do tamanho do passo |

Padrões atuais (`CharacterConfig`): cápsula 0,35 × 1,80 m (1,10 agachado),
80 kg; andar 4,6, correr 7,6, agachado 2,2 m/s; aceleração 42, frenagem 38,
controle aéreo 14 m/s²; gravidade × 1,5; inclinação máxima 50°; degrau 0,30 m.
Foram escolhidos por análise, não por playtest.

## Câmera (`CharacterCamera`)

- Roda por frame sobre o personagem interpolado; nem o tick nem a taxa de
  quadros aparecem como tremor.
- 1ª pessoa: altura dos olhos segue a postura suavemente; degraus são
  amortecidos por `stepSmoothingOffset()` do controlador (só visual).
- 3ª pessoa: o braço é varrido por esfera contra estáticos e cinemáticos;
  encurta **na hora** ao ser obstruído e volta suavemente; o corpo é ocultado
  quando a câmera chega perto demais; o corpo vira para o movimento.
- Alternar vista leva 0,28 s e só desloca o ponto de vista.
- Chão que gira: some `groundYawDelta()` ao yaw da vista, no tempo interpolado.

## Input (`InputMap`, `Gamepad`, `Window`)

- Ações e eixos são números do jogo ligados a até quatro fontes; remapear é
  `clearAction` + `bindAction`. Ligações são dados.
- `consumePress(ação, janela)` entrega um toque uma vez dentro da janela.
- Bordas vêm dos eventos, não de dois níveis: `InputSystem::frameEvents()`
  guarda até 64 mudanças por frame em ordem e `InputMap::update` reproduz o
  frame por ação (fontes como estavam no início, eventos em ordem, gamepad
  por último). Ação ligada a várias fontes fica ativa enquanto alguma estiver
  apertada: toque de uma enquanto outra segura não é press; soltar uma e
  depois apertar outra é, e a ordem dentro do frame decide.
- Gamepad XInput: zona morta radial com reescala (sem salto na borda); slot
  vazio é sondado ≈ 1 vez por segundo.
- `setCursorCaptured` esconde e confina o cursor e usa movimento bruto (`WM_INPUT`).
- O caminho XInput foi exercitado só por testes com estado sintético: nunca
  houve teste com controle físico.

## Input: o que foi medido (v0.5.3, `tests/InputTapTests.cpp`)

| Medida | Resultado |
| --- | --- |
| Toques de 4 a 80 ms, 8 fases, de 15 a 240 FPS, antes da correção | 68 de 256 perdidos: 19/32 a 15 FPS, 16 a 20, 13 a 30, 8 a 60, 5 a 90, 4 a 120, 3 a 144, 0 a 240. Nenhum duplicado |
| Os mesmos, depois | 0 perdidos, 0 duplicados; cada toque é um salto |
| 1.500 eventos aleatórios em 3 fontes, de 10 a 1.000 FPS, contra a definição | 0 divergências, quadro a quadro |
| Apertar antes de pousar (buffer de 120 ms) | Garantido até 74 ms a 20 FPS, 90 a 30, 108 a 60, 116 a 120 e 240 |

A última linha não é perda de input: o toque é entregue ao primeiro tick do
frame que o vê, que simula um instante que o relógio já passou, então a
antecedência tolerada encolhe até um frame. Igualar isso entre taxas exigiria
carimbo de tempo nos eventos e mexe em valor de jogo: decisão do responsável.

Limites que ficaram: um press por ação por frame; gamepad por polling (toque
de botão mais curto que um frame não é visto; nunca testado com controle
físico); a duração de uma tecla segurada é contada em frames (análise, não medido).

## Defeitos de sandbox já corrigidos (não reintroduza)

- Cursor capturado que escapava do centro; painel que interceptava o mouse;
  câmera sem a velocidade própria do personagem (`4c701bf`).
- Tecla duplicada: o limite de FPS do vilarejo foi para `F6` quando `F3` virou
  a visão de colisores. Confira a tabela de controles antes de ligar uma tecla.

## Registrado como refinamento, não como defeito

Mantle/ledge grab deliberado; limiar de "poleiro"; materiais de superfície
(gelo, lama); câmera alinhada a `up` arbitrário; sombra do corpo em 1ª pessoa;
interpolação de poses como serviço da engine (hoje é de cada aplicação);
personagens colidirem entre si. Nenhum está implementado.
