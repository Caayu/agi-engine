# v0.6.6 — Physics Advanced

Contratos, limites e tolerâncias da fundação física entregue na `v0.6.6`.
Estado da entrega, decisões e evidências: [handoff v0.6.6](handoffs/v0.6.6.md).
Regras de trabalho na área: skill [`agi-physics`](../.agents/skills/agi-physics/SKILL.md).
O cabeçalho `engine/include/agi/physics/PhysicsWorld.hpp` vence este documento
quanto ao que o código faz hoje.

> **Em construção.** Este documento cresce unidade a unidade (6.6A a 6.6F). Só o
> que está numa seção abaixo foi implementado e testado; o que ainda não tem
> seção não existe.

## 6.6A — Gravidade e estabilidade

### O que a física garante sob uma gravidade que não é `-Y`

| Contrato | Onde | Antes (`v0.6.5`) |
| --- | --- | --- |
| A gravidade de um corpo é `RigidBody::effectiveGravity(config().gravity)`: o vetor próprio (`gravityOverride`) ou o do mundo, vezes `gravityScale`. Integração, restituição e impactos já a usavam | `RigidBody.hpp` | igual |
| `PhysicsWorld::isGrounded(h)` responde contra **a gravidade do próprio corpo**: um corpo que cai para uma parede ou um teto está apoiado nela. Corpo sem peso não tem chão (`false`) | `PhysicsWorld.cpp` | `+Y` do mundo sempre |
| `PhysicsWorld::isSupported(h, up)`: o mesmo teste contra uma direção escolhida por quem chama. É o contrato que a locomoção em paredes e tetos da `v0.6.7` usa para corpos rígidos | `PhysicsWorld.cpp` | não existia |
| A guarda de emenda da narrowphase de caixas (contato raso, menos de 1,5 cm, entre uma caixa estática e uma móvel) prefere a face que **sustenta o corpo móvel contra a gravidade dele**; sem gravidade própria usa a do mundo; sem nenhuma, não age | `Narrowphase.cpp`, `supportUp` | face `+Y` da estática |
| Um corpo só adormece se estiver **em repouso de fato**: se a gravidade dele mais as forças aplicadas no passo o moveriam (mais de `0,01 m/s²`), os contatos do subpasso precisam devolver pelo menos metade desse empurrão. Corpo sem peso pode dormir onde flutua | `PhysicsWorld::updateSleeping` | adormecia no ar abaixo de ≈ 0,075 m/s² (backlog P17) |

Para a gravidade padrão (`-Y`) as três mudanças produzem os mesmos bits de
antes: os cinco golden hashes não mudaram.

O que **não** mudou e continua assumindo `+Y` fora da física: a vista da
`CharacterCamera`, a queda d'água do `ElementWorld`, o conteúdo do vilarejo e do
Playground. O `CharacterController` já não lia `+Y` (usa `up()`). A tabela
completa está em [Arcana Readiness, seção G](ARCANA_READINESS.md).

### A borda de um campo gravitacional

Um campo de `ArcanaWorld` vale inteiro até `raio − borda` e cai linearmente a
zero no raio, com `borda = min(raio, max(fieldEdgeMin, fieldEdgeFraction × raio))`
(padrão: 15% do raio, no mínimo 0,30 m). A gravidade que um corpo sente é
contínua ao atravessar a borda.

Onde o campo **se opõe** ao que há fora dele (o topo de um campo invertido, o
lado de cima de um campo repulsor), as duas gravidades se cancelam em algum
ponto dentro da borda. Ali a borda freia o movimento **ao longo dessa oposição**
com `fieldEdgeDamping` vezes o amortecimento crítico da mola que o desvanecimento
cria (`2·ζ·sqrt(|Δg| / borda)`), proporcional ao quanto as duas se opõem. O que
cai para cima chega ao repouso na borda e adormece lá.

| Situação | O que acontece |
| --- | --- |
| Caixote sob campo invertido (raio 4 m, centro a 1 m do chão) | sobe, passa 0,24 m da borda, para a 4,69 m (a borda vai de 4,4 a 5,0 m) e adormece em 3,2 s |
| Mesmo caso com a borda dura (`fieldEdgeFraction = fieldEdgeMin = 0`) | quica entre o chão e 9,6 m; depois de 25 s ainda percorre 4,7 m e nunca dorme |
| Movimento de lado através da borda | não é freado (6,0000 m/s antes e depois) |
| Campo que só enfraquece, reforça ou inclina a gravidade (sem oposição) | nada é freado: uma bola atravessa um campo sem peso com a energia que a gravidade lhe dá no caminho (10,20 m/s medidos contra 10,20 calculados) |
| Campo encerrado (expirado, anulado, absorvido) | só a gravidade do campo sai: pose e velocidade continuam de onde estavam; o que estava dormindo na borda acorda e cai |

O personagem recebe a mesma gravidade e o mesmo freio (como mudança de
velocidade). Números medidos por `agi_gravity_stability_tests --report`.

**Limites conhecidos.**

- O freio é dissipativo por desenho: o momento ao longo da oposição é absorvido
  pela borda (o campo está ancorado no mundo). `fieldEdgeDamping = 0` devolve
  uma borda conservativa, que oscila para sempre.
- Objetos apoiados no chão dentro da borda **inferior** de um campo invertido
  recebem só parte da inversão e podem não sair do chão. Com o centro perto do
  chão (o caso do vilarejo) isso só afeta a faixa externa de 0,6 m do raio.
- No máximo quatro bordas sobrepostas num mesmo ponto entram no cálculo do
  freio; as demais só desvanecem.
- Um campo que mude a gravidade de um corpo adormecido em menos de 0,1 m/s² não
  o acorda (`kSleeperGravityTolerance`, inalterado).
