# v0.6.7D — Dodge & Camera Refinement

**Estado: implementada; aguarda a validação manual do responsável. Nada aqui
está aprovado por ter passado nos testes** ([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)).
Branch `feat/v0.6.7d-dodge-camera`, criada da ponta de
`fix/v0.6.7c-r2-gravity-continuity` (que contém a R1, cujos colisores e beiral
o responsável mandou preservar); integrada à `main` com R1 e R2 por
fast-forward a pedido dele (2026-11-30). A gravidade lateral continua reprovada e
congelada ([status](GRAVITY_LATERAL_STATUS.md)): esta entrega não a toca.
Handoff: [v0.6.7D](handoffs/v0.6.7D.md).

Prioridades pedidas, nesta ordem: resposta dos comandos, fluidez do movimento,
coerência física e colisão, conforto da câmera (1ª e 3ª pessoa), performance.
Referência de sensação: Avowed (resposta imediata, esquiva curta e legível,
combate sem trava de animação), sem copiar mecânicas.

## A esquiva

**Tecla:** `Alt` (no polegar, ao lado do salto; a janela já impede o menu do
sistema). Vai para onde `WASD` aponta naquele instante, relativo à vista; sem
direção, é um passo para trás. Uma direção dada até 60 ms depois do `Alt`
ainda vale (a tecla que chega um quadro atrasada é a que se quis).

**O movimento é do controlador** (`CharacterController::dodge`, motor, sem
nada de jogo):

- Começa **no mesmo tick** em que o comando é aceito, já na velocidade de pico:
  nada acelera até ela. Mantém o pico por 35% da duração e desce até a
  velocidade de saída por `1 - smoothstep` (sem tranco onde a queda começa nem
  onde termina). Padrões: 3,0 m em 0,32 s, pico 12,2 m/s, saída 3,5 m/s.
- **A saída é entregue ao andar:** com a tecla ainda apertada o personagem
  segue andando sem parar (a velocidade nunca cai abaixo de 3,5 m/s);
  soltando, freia como ao andar.
- **A distância não depende da taxa de ticks:** cada tick anda a integral
  exata do perfil (3,047 / 3,018 / 3,003 m a 60 / 120 / 240 Hz, a diferença é
  o resto do último tick à velocidade de saída).
- **É um movimento como andar:** desliza em parede (a 45° desliza 2,1 m ao
  longo dela), para em quina, sobe degrau, empurra corpo dinâmico pela força
  limitada de sempre, e segue por cima de uma borda (mesma distância
  horizontal, a gravidade cuida do resto; não é lançado). Penetração medida:
  zero em parede, quina, degrau e caixa.
- **Começa** no chão ou dentro do coyote time; não no ar, nem sem peso.
  Encadeia a partir de 0,24 s da anterior.
- **Termina antes** por salto (que sai com no máximo a velocidade de corrida:
  a arrancada não vira salto longo; salto e `Alt` no mesmo tick: esquiva
  primeiro, salto no tick seguinte), por impulso de fora acima de 2,5 m/s
  (vento não interrompe), por teleporte e por perda de peso.
- `CharacterConfig::dodge*` (todos os números), `CharacterMoveState::Dodging`
  ("esquivando" no `F1`), `CharacterEvents::dodged/dodgeEnded/dodgeInterrupted`.
- Escalada por `speedScale` (o frio e o choque encurtam a esquiva; o
  aprimoramento alonga). No gelo a esquiva é inteira: a aderência não a reduz.

**As regras são do jogo** (`ArcanaGame::updateDodge`):

- **Custo:** 15 de stamina (`CombatRules::dodgeStamina`, vezes o fator de custo
  da perícia de Atletismo), pago quando começa. Sem stamina: recusada na hora,
  com a mensagem e a barra piscando; o aperto não volta sozinho.
- **Buffer:** um aperto espera 0,2 s pelo momento em que a esquiva pode
  começar (o pouso, o ponto de encadeamento).
- **Quebra o que a espada fazia:** preparação, corte e guarda
  (`SwordFighter::interrupt`). O ataque vai para a sua recuperação **a partir da
  pose em que estava**: a espada sólida é levada de onde está, nunca
  recolocada. Uma recuperação em curso continua.
- **Ataque pedido durante a esquiva não se perde:** fica guardado e é dado à
  espada a 0,20 s da esquiva (`dodgeAttackAfter`): o golpe sai da última
  passada. A guarda não sobe durante a esquiva e volta depois, se o botão
  continua apertado.
- Telecinese segurada e magias sustentadas continuam durante a esquiva.

## A câmera

**Terceira pessoa — o boom** (`CharacterCamera`):

- Continua entrando **no mesmo quadro** diante de parede ou de qualquer coisa
  em que a câmera esteja: nunca se vê através de algo nem de dentro.
- **Coisa fina cruzando a linha** (poste, lanterna, viga varrida pela órbita;
  até 45 cm de profundidade ao longo da linha) com a câmera ela mesma livre é
  tolerada por até 0,12 s (`occlusionTolerance`, `thinOccluder`): um poste que
  passa não faz a câmera saltar para dentro e para fora. Se fica, a câmera
  entra.
- **A volta é criticamente amortecida** (`distanceRecoveryRate`, 8 rad/s): sai
  do repouso e chega sem passar do ponto, ~0,6 s. Antes era exponencial a 5/s,
  mais rápida no primeiro quadro: em quina, algo que entra e sai da linha
  bombeava a câmera ~10 cm por quadro; agora menos de 1 cm (medido).
- **Esquiva em 3ª pessoa:** o corpo mantém para onde olhava (passo de lado ou
  para trás, não um giro para correr) e o rig acompanha com um atraso de até
  ~0,25 m que é recuperado em ~0,3 s (`dodgeTrail`); fora da esquiva a câmera
  continua rígida no corpo, bit a bit.

**Primeira pessoa:** na esquiva os olhos descem até 6 cm e o campo de visão abre
até 2°, ambos como o seno do progresso (nada entra ou sai de uma vez). A mira
não muda: vem do corpo, não da câmera.

**O que não mudou e não muda:** guinada e arfagem continuam aplicadas inteiras
no quadro em que são pedidas; nenhuma suavização entre input e movimento.

## Como testar (playtest)

Executável: o comando de teste está no [handoff](handoffs/v0.6.7D.md#como-testar).
Em campo aberto (por exemplo a bancada de Progressão, `F10`, ou o vilarejo):

1. **Resposta:** `Alt` parado, andando e correndo, em cada direção (`WASD` e
   diagonais) e sem direção (para trás). A esquiva deve sair no mesmo instante.
   Aperte `Alt` e logo depois uma direção: a esquiva deve ir para ela.
2. **Fluidez:** segure `W` e esquive para a frente: o andar deve continuar sem
   parada. Esquive e solte tudo: deve frear curto.
3. **Combate:** `Alt` no meio de um ataque forte (botão do meio) cancela o golpe;
   clique esquerdo durante a esquiva: o golpe sai no fim dela; segure o botão
   direito (defesa), esquive: a defesa cai e volta sozinha.
4. **Stamina:** esquive várias vezes seguidas: o HUD desconta 15 por esquiva;
   sem stamina a esquiva é recusada com aviso e a barra pisca.
5. **Encadear:** dois `Alt` rápidos: a segunda sai quando a primeira chega a
   0,24 s.
6. **Colisão:** esquive contra paredes, quinas, caixas, degraus e da borda de
   um patamar. Nada deve atravessar; caixa leve é empurrada.
7. **Espada sólida:** esquive com a espada encostada numa parede e logo depois
   ataque: a lâmina não pode atravessar nada.
8. **Câmera 3ª pessoa (`V`):** gire a câmera rente a postes, lanternas e
   quinas de casas; ande por becos estreitos; esquive de lado e para trás. A
   câmera não deve atravessar paredes, nem saltar para dentro e para fora,
   nem oscilar.
9. **Câmera 1ª pessoa:** esquive e observe o leve mergulho; mouse sempre
   imediato.
10. **Contra disparos:** no Círculo Rúnico (`F10`), esquive dos cortes dos
    emissores.

Roteiro automático pelas teclas reais (não substitui o playtest):
`agi_village --script docs\releases\evidence\v0.6.7D\roteiros\esquiva.txt
--smoke-frames 960 --third-person` (espera-se `VILLAGE DODGE: 6 dodge(s) paid`).

## Validação automatizada

`agi_dodge_tests` (controlador e câmera: perfil, 60/120/240 Hz, entrega ao
andar, janela de direção, parede, 45°, quina, degrau, borda, recusas,
interrupções, agachado, `speedScale`, caixa, determinismo, mergulho, FOV,
corpo em 3ª pessoa, atraso do rig), `agi_dodge_village_tests` (no vilarejo
real: custo, recusa, ataque forte cancelado, ataque guardado, guarda, buffer,
paredes de um beco) e `testThirdPersonBoomComfort` em `agi_input_camera_tests`
(poste que passa, poste que fica, volta sem overshoot, parede que pisca,
câmera dentro de algo). `--report` imprime as medidas.

## Fora desta entrega e decisões em aberto

Não foram decididos nem feitos, por serem mecânica de combate que o
responsável conduz: **quadros de invulnerabilidade** (a esquiva hoje evita
apenas fisicamente: sai do caminho do golpe ou do disparo), esquiva no ar,
esquiva perfeita/contra-ataque, prática de Atletismo pela esquiva (a regra de
prática por resultado pede definir o que é "resultado" de uma esquiva). Também
não: botão no controle (gamepad), animação (sem esqueleto até a integração do
AGI Motion), som, efeitos visuais. Todos os números são provisórios.
