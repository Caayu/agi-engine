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

## 6.6B — Juntas

`PhysicsWorld` resolve restrições entre dois corpos (pelo menos um dinâmico)
junto com os contatos. Tipos e campos em `engine/include/agi/physics/Joint.hpp`;
contratos no comentário de `PhysicsWorld.hpp` (seção *Joints*); solver em
`engine/src/physics/Joints.cpp`.

| Junta | O que mantém | Opcional |
| --- | --- | --- |
| `Distance` | distância entre duas âncoras dentro de `[lowerLimit, upperLimit]`: iguais = haste rígida; mínimo 0 = amarra que só puxa | — |
| `Fixed` | pose relativa inteira (solda) | — |
| `Hinge` | âncoras juntas e um eixo comum; livre para girar em torno dele | limites (rad, dentro de ±π) e motor (rad/s, limitado em N·m) |
| `Slider` | um eixo de translação, sem rotação | limites (m) e motor (m/s, limitado em N) |

**Como é resolvido.** Impulsos sequenciais com as linhas que andam juntas em
bloco (3×3 para as âncoras, 3×3 ou 2×2 para a rotação), *warm start* com os
impulsos do subpasso anterior e correção de posição por projeção das poses
(nenhuma velocidade é criada para corrigir deriva). Limites são linhas
especulativas: um limite a uma distância `d` deixa os corpos se aproximarem a
`d / dt`, de modo que uma porta chega ao batente sem ricochetear de uma
penetração.

**Quem tem a última palavra.** Nas passadas de velocidade as juntas vêm antes
dos contatos (nada fica se movendo para dentro do que toca). Nas passadas de
posição vêm depois (afastar dois corpos nunca deixa uma dobradiça aberta nem
uma porta trancada entreaberta; cede quem está livre). Com um limite engatado,
a folga das âncoras é fechada só por translação, para não desfazer a rotação
já corrigida.

**Sono, wake-up e remoção.**

- Corpos unidos por junta formam uma ilha, por mais distantes que estejam. Um
  corpo pendurado conta como sustentado e adormece.
- Um corpo adormecido acorda quando o corpo a que está ligado acorda, se move
  (cinemático), é teleportado, editado ou removido, e quando uma junta dele é
  criada, editada (`getJointMut`) ou removida.
- Remover um corpo remove as juntas dele (os `JointHandle` ficam obsoletos) e
  acorda o que pendia delas. `clear()` invalida todas.
- Corpos unidos não colidem entre si, salvo `collideConnected`.
- Custo: uma leitura de atividade por junta por subpasso; o solver só roda nas
  juntas com corpo acordado (64 placas penduradas, uma balançando: 1 junta
  resolvida por passo, 0 alocações).

**Medições** (`agi_joint_tests --report`, Release, 120 Hz, 16 iterações):

| Caso | Resultado |
| --- | --- |
| Pêndulo de haste, 2 m, 10° | erro de comprimento 2,4e-7 m; período 2,8423 s (teoria 2,8424); amplitude 0,346 m depois de 20 s (partiu de 0,347) |
| Amarra de 3 m, corpo em queda livre | comprimento máximo 3,0005 m |
| Solda solta de 3 m, massas 333 : 17, 333 : 3,3 e 333 : 0,2 kg | pior desvio 0,00 mm e 0,005° durante o impacto; 0 em repouso |
| Porta de 102 kg empurrada a 4 m/s, limites 0 a 100° | abre até 100,04°; folga na dobradiça 0,000 mm; adormece aberta |
| **Porta trancada** (limites 0 a 0) atingida por caixote de 140 kg a 15 m/s | abre 0,115° no máximo; o caixote não passa (afunda até 8 cm na folha no primeiro contato, 12,5 cm por passo, e é devolvido) |
| Porta empurrada por motor de 4 kN·m contra um batente | para no batente; 9 mm de penetração no golpe, menos de 6 mm em repouso; dobradiça 0,000 mm |
| Motor de dobradiça, 50 N·m sobre 44,9 kg·m² | 2 rad/s em 1,792 s (o limite de torque dá 1,797); travado num limite: 0,0000° de deriva em 2 s |
| Grade de 3,8 t em corrediça, motor e limites 0 a 1,6 m | sobe a 1,6000 m, volta a 0,0000 m; desvio lateral 0,000 mm |
| Corrente de 4 elos com carga de 1×, 10× e 100× a massa de um elo | pior folga 0,55 · 2,14 · 14,7 mm balançando; 0,06 · 0,08 · 0,57 mm depois de 6 s |

**Limites conhecidos.**

- Razões de massa: uma corrente com a ponta 100× mais pesada abre 1,5 cm
  enquanto balança (não se desfaz). É o limite do método com 16 iterações;
  aumentar `velocityIterations` reduz.
- Ângulo de dobradiça medido em (−π, π]: limites que deem mais de meia volta
  para cada lado não são suportados.
- Uma porta trancada não se abre, mas um corpo rápido ainda afunda na folha no
  primeiro contato (CCD discreto); a unidade 6.6E trata disso.
- Não há junta esférica com limite de cone, mola, quebra por força, nem
  correntes prontas para cordas, veículos ou *ragdolls* (fora do escopo).
- Juntas não são salvas nem declaradas em `.scene`; quem cria é o código.
