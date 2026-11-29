# Física — defeitos já encontrados e o que ensinaram

Extraído dos handoffs v0.4 a v0.5.3 e do Performance Backlog. Cada linha é um
caso real: use para reconhecer o sintoma antes de procurar a causa de novo.
Números e reprodução: `docs/releases/evidence/v0.5.1/README.md`,
`docs/V0_5_CHARACTER_AND_PLAYGROUND.md` (seção A).

## Solver e contatos

| Sintoma | Causa real | Correção | Onde |
| --- | --- | --- | --- |
| Corpo prensado entre plataforma cinemática e estático sai a ~2.000 m/s; CCD satura em 16 subpassos | Cinemático tem massa infinita: prensar contra algo que não cede é um par de restrições sem solução, e o impulso acumulado cresce a cada iteração e a cada passo | Orçamento de impulso por **manifold** cinemático–dinâmico; manifold que termina no limite **cedeu** e a correção de posição o ignora | `PhysicsWorld::limitKinematicPush`, `PhysicsConfig::kinematicPushAcceleration`, `ContactManifold::normalImpulseLimit` |
| O limite acima dobrava a cada passo | A velocidade de aproximação era lida depois do warm start, que realimentava o próprio limite | Ler velocidades antes de qualquer warm start | `preStepConstraints` |
| Cadeia empurrador → caixas → parede a 13 m/s com empurrador a 2,5 m/s | A velocidade de impacto de um manifold incluía o warm start dos manifolds anteriores do passo | `preStepConstraints` em duas passadas | idem |
| Prensa a 0,2 cm/s afunda a caixa 118 mm sem ceder | Decaimento do warm start (×0,85) equilibrava o impulso abaixo do orçamento; a gravidade do passo contava como separação | Warm start integral; gravidade fora do teste de separação | `PhysicsWorld.cpp` |
| Coluna de 8 caixas e pirâmide de 11 desabam sozinhas | Mesma causa da linha anterior | Mesma correção | idem |
| Bola rola 4,3 / 2,4 / 1,8 m com 8 / 16 / 32 iterações | Resistência ao rolamento aplicada por iteração | Fração do total do passo por iteração | `kRollingResistancePerPass` |

O valor do rolamento (uma bola a 4 m/s para em 2,4 m) é uma escolha de jogo
ainda não avaliada jogando. Não ajuste por conta própria.

## Sono

| Sintoma | Causa real | Correção |
| --- | --- | --- |
| Cena em repouso custa ≈ 2 ms por passo | Corpos adormecidos geravam pares, manifolds e 16 iterações de solver contra estáticos | Sono por ilha; pares só a partir dos corpos ativos quando são menos de um quarto; passo vazio sem nada ativo |
| Caixa fica no ar depois que a de baixo é removida | Nada acordava um corpo quando o suporte mudava | Wake-up por remoção, teleporte, criação, edição por `getBodyMut`, filtro, plataforma que começa a andar, mudança de gravidade |
| Corpo levitado para no ar e "congela" | O critério de sono olha só velocidades (0,045 m/s e 0,065 rad/s por 0,6 s) | Por contrato; para queda muito lenta use `canSleep = false` enquanto o efeito durar |

Alternativas descartadas, com motivo (não reabra sem dado novo): filtro local
sem ilhas; terceira árvore só de adormecidos; cedência geométrica da prensa.
Ver "Decisões e descartes registrados" em `docs/PERFORMANCE_BACKLOG.md`.

## Broadphase e consultas

- Descida por corpo a partir da raiz custou 210 µs em 1.024 corpos; descida
  simultânea árvore × árvore, 148 µs.
- Árvore incremental pura degrada depois de carga em lote; a reconstrução SAH
  por limiar resolve. Depois de criar muitos corpos, chame `updateBroadphase()`.
- Abaixo de 256 corpos o laço quadrático empacotado vence: `Auto` já escolhe.
- Um corpo com máscara zero não colide com nada e some das consultas com filtro padrão.

## Limites que continuam valendo

- Um cinemático sustenta ≈ 25 corpos da massa do que ele toca (250 / 9,81);
  acima disso a pilha afunda nele. O teste cobre 4.
- Ilha grande acorda inteira (P16); acordar é a frio, sem impulsos guardados (P15).
- Objeto dinâmico de cenário é uma caixa: um barril rola como caixa (cápsula,
  casco e composto existem desde a v0.6.6, mas não no `.scene`).
- `activeManifolds()` mostra só o último subpasso de CCD. Eventos de contato e
  sensores existem desde a v0.6.6: `docs/ARCANA_READINESS.md`, seções D e E.
- v0.6.6: corrente com razão de massa 100:1 estica 1,5 cm; casco × casco de 32
  vértices custa 44 µs por par (P32); composto tem um ponto mais próximo por
  corpo nas consultas; malha estática e *heightfield* não existem.

## Achados que eram falsos

Uma avaliação externa afirmou três coisas que o código não fazia:
`SlotMap::clear()` reiniciando gerações, ausência de `gravityScale` por corpo e
solver alterando velocidades de adormecidos. Os três foram refutados lendo o
código e escrevendo teste. Trate qualquer diagnóstico recebido como hipótese.
