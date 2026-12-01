# v0.6.6 — Physics Advanced

Contratos, limites e tolerâncias da fundação física entregue na `v0.6.6`.
Estado da entrega, decisões e evidências: [handoff v0.6.6](handoffs/v0.6.6.md).
Regras de trabalho na área: skill [`agi-physics`](../.agents/skills/agi-physics/SKILL.md).
O cabeçalho `engine/include/agi/physics/PhysicsWorld.hpp` vence este documento
quanto ao que o código faz hoje.

> **Implementado e testado; playtest humano pendente.** Só o que está numa
> seção abaixo existe. Não existem: malha de triângulos estática e
> *heightfield* (avaliados e adiados, seção 6.6D), fluidos, destruição, tecidos,
> veículos, cordas, *ragdolls* e a locomoção do jogador em parede e teto
> (`v0.6.7`). Onde procurar: o que a física garante sob gravidade arbitrária
> (6.6A), contratos das juntas (6.6B), dos sensores e eventos (6.6C), a
> **matriz de combinações de colisores suportadas** (6.6D), os dois mecanismos
> de CCD e os **limites e tolerâncias** (6.6E), a bancada e o **roteiro de
> playtest** (6.6F).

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

## 6.6C — Sensores e eventos de contato

Não há callbacks: tudo é lista ou estado lido depois de `stepFixed`. Tipos em
`engine/include/agi/physics/Sensor.hpp`, contratos no comentário de
`PhysicsWorld.hpp` (seções *Sensors* e *Contact events*), implementação em
`engine/src/physics/Sensors.cpp` sobre `detail::PairTracker`.

### Sensores

Um sensor é um volume (caixa ou esfera) que os corpos atravessam e que sabe
quais estão dentro dele. **Não é um corpo:** não aparece em `bodies()`, não
gera par nem manifold, não é atingido por `raycast` nem por consultas de
sobreposição, e um mundo sem sensores não paga nada.

| Pergunta | Resposta |
| --- | --- |
| Entrou? Saiu? | `sensorEvents()`: `Enter` e `Exit`, válidos até o próximo `stepFixed` |
| Está dentro? (*stay*) | É estado, não evento: `sensorContains(sensor, corpo)` e `sensorOverlaps(sensor, out)` |
| O que é "dentro"? | Sobreposição exata das duas formas (os predicados das consultas), nas poses de cada subpasso |
| Identidade do par | `SensorHandle` + `BodyHandle` (geracionais) e o `userData` do sensor |
| Deduplicação | No máximo um `Enter` e um `Exit` por par por passo, quantos subpassos houver |
| CCD | Cada subpasso é olhado: uma bola a 60 m/s (0,5 m por passo, 10 subpassos) atravessando um sensor de 10 cm dá um `Enter` e um `Exit` no mesmo passo |
| Corpo adormecido | Continua dentro, sem evento e sem custo. Um sensor nunca acorda um corpo |
| Sensor criado, movido (`setSensorPose`) ou editado (`getSensorMut`) | O passo seguinte olha tudo o que está nele, adormecidos inclusive. Mover é teleporte: o caminho não é varrido |
| Corpo teleportado, criado ou editado | Olhado onde está no passo seguinte (também cinemático parado e estático). Sem varredura |
| Corpo removido dentro de um sensor | `Exit` com `reason = BodyRemoved` no passo seguinte, com o handle (obsoleto) que ele tinha |
| Sensor removido | `Exit` com `reason = SensorRemoved` para cada corpo que estava dentro, com o `userData` |
| Sensor desligado (`enabled = false`) | Fica vazio (`Exit` para o que estava dentro); religado, o que está dentro entra |
| Filtro | `QueryFilter`: por padrão corpos cinemáticos e dinâmicos de qualquer categoria; `ignoreBody` exclui um corpo. Estáticos só se pedidos |
| Personagem | É visto pelos proxies cinemáticos (`CharacterController::proxyBodies()`, categoria `kCharacterCollisionCategory`): "o personagem está dentro" = algum proxy está |
| `clear()` | Remove os sensores e descarta os eventos ainda não lidos |

**Custo.** Por subpasso, só com sensores no mundo: cada corpo que se move
sozinho (dinâmico acordado, cinemático em movimento) consulta uma árvore pequena
só de sensores; corpos e sensores editados são olhados uma vez. Corpos parados e
sensores parados não custam nada. Nenhuma alocação em regime estacionário (bola
caindo por um sensor por 20 s: 58 eventos, 0 alocações).

### Eventos de contato

Para corpos com `RigidBody::reportContacts`:

- `contactEvents()`: `Begin` quando o corpo começa a tocar outro (existe um
  manifold em algum subpasso do passo) e `End` quando um passo inteiro passa sem
  manifold. `Begin` traz o maior impulso normal de um subpasso daquele passo.
- `contactPairs(out)` e `areTouching(a, b)`: os pares que estão se tocando
  agora (a persistência é estado).
- Um par em que nada é simulado (os dois dormindo, ou dormindo sobre um
  estático) **continua se tocando**: adormecer não é `End`.
- Remover um dos corpos é um `End` com `bodyRemoved`, no passo seguinte.
- Um par que tocou e se separou dentro de um passo dá `Begin` e `End` nele.
- Corpos unidos por junta sem `collideConnected` não se tocam (não há manifold).

`PhysicsWorld::impacts()` (v0.6.1) **não mudou** e continua sendo a evidência
que o RPG Core converte em dano: ele diz com que força; estes eventos dizem se.

**Medições** (`agi_sensor_tests --report`, Release):

| Caso | Resultado |
| --- | --- |
| Bola de borracha solta de 1,8 m | 12 `Begin`, 11 `End`; primeiro impulso 406 N·s (`m·v` = 219: a restituição devolve); adormece tocando, sem evento |
| Seis bolas arremessadas juntas a cada 2,5 s, 20 s | 360 eventos, 0 alocações |
| Cena de 12 corpos caindo, com e sem sensores, com e sem `reportContacts` | poses finais idênticas bit a bit nos quatro casos |

**Limites conhecidos.**

- Formas de sensor: caixa e esfera (cápsula entra com a 6.6D). Sensor não tem
  forma de casco nem de malha.
- Movimento de sensor e teleporte de corpo não são varridos.
- Um corpo que passa do teto de 16 subpassos de CCD pode pular um sensor fino
  (o mesmo limite do CCD discreto); a 6.6E trata dos corpos com varredura.
- Um contato em repouso que perca o manifold por um passo (penetração zerada
  por arredondamento) dá `End` e `Begin` de novo: não há histerese.
- `isGrounded` e os eventos de contato não substituem `CharacterEvents`: o
  personagem não é um corpo dinâmico.

## 6.6D — Colisores avançados

Três formas novas: **cápsula**, **casco convexo** e **composto**. Caixa e esfera
mantêm os caminhos especializados de sempre (golden hashes inalterados). O
`Collider` continua com 20 bytes: a referência à forma compartilhada ocupa os
três bytes que eram preenchimento, e o corpo não cresceu.

| Forma | Como se cria | O que é |
| --- | --- | --- |
| `Box`, `Sphere` | `Collider::makeBox`, `makeSphere` | como antes |
| `Capsule` | `Collider::makeCapsule(raio, meiaAltura)` | segmento no eixo Y local varrido por uma esfera |
| `Hull` | `CollisionShapes::createHull(pontos)` → `CollisionShapes::collider(id)` | poliedro convexo de até 32 vértices, em torno do centro de massa |
| `Compound` | `CollisionShapes::createCompound(filhos)` → `collider(id)` | até 16 filhos convexos (caixa, esfera, cápsula, casco) em poses fixas |

Formas de casco e composto ficam num registro por processo
(`engine/include/agi/physics/CollisionShapes.hpp`): imutáveis, compartilhadas
por qualquer número de corpos. `ShapeBuild::centerOfMass` diz onde o centro de
massa ficou no espaço do modelo: um corpo cujo modelo deve ficar em `P` com
rotação `R` vai em `P + R·centerOfMass`. Um colisor cuja forma foi destruída se
comporta como vazio (não colide com nada); não lê memória liberada.

**O casco não é a malha visual.** O construtor reduz qualquer nuvem aos pontos
extremos em 64 direções e, se o casco ainda tiver mais de 32 vértices, aos 32
mais afastados entre si: o resultado fica *dentro* do casco verdadeiro (uma
esfera de 600 pontos vira 32 vértices com 79% do volume). Recusa, com motivo,
nuvens sem volume (planas, colineares), menos de quatro pontos e valores não
finitos.

### Matriz de contato (narrowphase)

Cada célula diz o algoritmo e quantos pontos o manifold pode ter. A matriz é
simétrica.

| | Esfera | Caixa | Cápsula | Casco | Composto |
| --- | --- | --- | --- | --- | --- |
| **Esfera** | centros (1) | ponto mais próximo da caixa (1) | eixo × centro (1) | feição mais próxima; dentro: face mais rasa (1) | por filho |
| **Caixa** | | SAT de 15 eixos + recorte (4) | feição mais próxima; deitada numa face: 2 pontos | SAT de poliedros + recorte (4) | por filho |
| **Cápsula** | | | segmento × segmento; paralelas: 2 pontos | feição mais próxima; deitada numa face: 2 pontos | por filho |
| **Casco** | | | | SAT com mapa de Gauss + recorte (4) | por filho |
| **Composto** | | | | | par de filhos a par de filhos (até 16 manifolds por par de corpos) |

- **Poliedro × poliedro**: eixos separadores (normais das faces dos dois e os
  pares de arestas que formam face da diferença de Minkowski, achados no mapa
  de Gauss). O contato é a face incidente recortada contra a de referência: até
  quatro pontos num plano, que é o que deixa as coisas repousarem.
- **Redondo × poliedro**: feições mais próximas exatas enquanto estão
  separados; eixos separadores só quando o eixo da cápsula já está dentro.
- GJK e EPA **não** são usados: com 32 vértices por forma, enumerar feições é
  exato e mais simples de confiar do que uma iteração a calibrar. Registrado
  como alternativa se o custo de cascos grandes pesar (ver *Custo*).

Oráculo: 4.000 pares aleatórios de caixas colididos como caixas e como cascos
dos mesmos cantos concordam em todos os casos de acerto ou erro, e a
profundidade difere em 0,7 mm no máximo quando escolhem o mesmo eixo.

### O que cada forma suporta

| Caminho | Caixa, esfera | Cápsula | Casco | Composto |
| --- | --- | --- | --- | --- |
| Massa, centro de massa, tensor de inércia | sim | sim (cilindro + esfera) | sim (eixos principais; um casco em forma de caixa tem a inércia da caixa) | sim (eixos paralelos sobre os filhos) |
| AABB, broadphase | sim | exato | caixa local orientada (limite, não exato) | caixa local orientada |
| Solver, juntas, sono, impactos, eventos de contato | sim | sim | sim | sim (um manifold por par de filhos; *warm start* por filho) |
| `raycast` | sim | sim | sim | sim (o filho mais próximo) |
| `overlapSphere`, `overlapCapsule`, `overlapBox` | sim | sim | sim | sim (algum filho) |
| `sphereCast`, `capsuleCast` | sim | sim | sim | sim (por filho) |
| Dentro de um sensor | sim | sim | sim | sim |
| **Forma** de sensor | sim | sim | não | não |
| CCD por subpassos (raio característico) | sim | raio | raio interno do casco | maior raio interno entre os filhos |
| Resistência ao rolamento | esfera | sim (rola como esfera do mesmo raio) | não | não |
| Personagem anda sobre / é barrado por | sim | sim; **um tronco redondo não é degrau** (o degrau exige topo andável) | sim (rampa de casco: 0,438 m em x = 7, esperado 0,40 mais a cápsula) | sim, com a ressalva abaixo |
| Colisor em `.scene` | sim | **não** | sim, desde a `v0.6.7C-R1` (`archetype_hull`, `archetype_cone`, `archetype_model_hull`) | **não** |
| `CollisionDebugView` (`F3`) | sim | 6.6F | 6.6F | 6.6F |

**Ressalvas.**

- Composto é o único colisor não convexo. Consultas que devolvem *um* ponto
  mais próximo (`closestSegmentBody`, usado pelo personagem para se afastar e
  achar o chão) devolvem o do filho mais próximo. Para um personagem encostado
  ao mesmo tempo no piso e numa parede do **mesmo** composto isso é uma
  aproximação; pisos e paredes em corpos separados não têm o problema.
- `ElementWorld`, `ArcanaVisuals` e o afastamento profundo do personagem
  (`deepSeparation`) só conhecem esfera e caixa: para as formas novas usam a
  caixa envolvente (`Collider::halfExtents`), que as contém.
- Um par de compostos com mais de 16 pares de filhos em contato ao mesmo tempo
  fica com os 16 primeiros.
- Formas não são escaláveis por instância: cada tamanho é uma forma.
- Destruir uma forma em uso é erro de quem chama (o corpo vira fantasma).

### Custo (medido, `agi_collider_tests --bench`, Release, Ryzen 5800X, duas execuções)

| Par | ns por par |
| --- | --- |
| caixa × caixa (especializado) | 384 · 497 |
| cápsula × cápsula | 130 · 105 |
| cápsula × caixa | 467 · 665 |
| casco(caixa) × casco(caixa), 8 vértices | 1.848 · 1.635 |
| esfera × casco(32) | 1.919 · 2.173 |
| cápsula × casco(32) | 3.595 · 4.140 |
| casco(32) × caixa | 7.343 · 8.102 |
| casco(32) × casco(32) | 44.331 · 44.063 |

O custo de casco × casco cresce com o produto das arestas (90 × 90 pares no pior
caso). **Use cascos pequenos** (8 a 16 vértices) para objetos que se empilham;
32 vértices é para peças isoladas. Oportunidades registradas no
[Performance Backlog](PERFORMANCE_BACKLOG.md) (P32).

### Adiado: malha de triângulos estática e *heightfield*

Avaliados e **não implementados** nesta entrega. Motivo, dependências e
viabilidade:

| | |
| --- | --- |
| Não há consumidor | O terreno do vilarejo é feito de caixas conferidas contra a malha desenhada (0 buracos em 89.401 amostras); não existe *pipeline* que produza mapa de alturas nem malha de colisão |
| O personagem ainda não está pronto para corpo côncavo | O `CharacterController` trata um ponto de contato por corpo. Um piso e uma parede na mesma malha exigem contatos por triângulo na detecção de chão e no afastamento: trabalho da `v0.6.7` (Motion). Sem isso, declarar "suporte a malha" seria falso para o caso que mais importa |
| O que esta entrega já deixou pronto | Vários manifolds por par de corpos com identificador de feição (o composto usa); `convex::Polytope` aceita um triângulo como poliedro de duas faces; registro de formas; descarte por caixa de filho |
| O que falta | BVH sobre os triângulos (a `DynamicAabbTree` com reconstrução SAH serve); marcação de arestas ativas para não haver colisão-fantasma em emendas internas; fusão de manifolds entre triângulos; a malha em cada consulta (raio: BVH + Möller–Trumbore; sobreposições e *casts* por triângulo); face única. *Heightfield* é o mesmo caminho com triângulos implícitos |
| Quando | Junto com o terreno real do *First Playable* ou com a `v0.6.7`, o que vier primeiro. Decisão do responsável |

## 6.6E — CCD avançado e integridade de colisão

### Dois mecanismos de colisão contínua, os dois com limite explícito

| | Subpassos (padrão, desde a `v0.2`) | Varredura (`RigidBody::sweptCcd`, `v0.6.6`) |
| --- | --- | --- |
| Como | O passo inteiro é dividido para que o corpo mais rápido ande no máximo 45% do seu raio interno (nunca menos de 5 cm) por subpasso | Só o corpo marcado é avançado ao longo do próprio trajeto contra tudo com que pode colidir, por avanço conservativo |
| Quem paga | Todos os corpos do mundo | Só o corpo varrido |
| Limite | 16 subpassos; além disso pode atravessar algo fino | 24 avanços por par e 4 impactos por subpasso; além disso o corpo **para** onde chegou com segurança (perde tempo, não atravessa) |
| Movimento | Linear | Linear e angular, dos dois corpos (o outro pode ser estático, cinemático ou dinâmico) |
| Resposta | Contato do solver | Contra estático ou cinemático: impulso no instante do toque (restituição e atrito dos dois materiais, no contato que a narrowphase acha ali). Contra **dinâmico**: o corpo para no toque, com a velocidade que trazia, e o solver responde no subpasso seguinte. Nos dois casos o impacto sai em `impacts()` e nos eventos de contato |

Os subpassos continuam sendo o padrão e o *fallback*: nada do que existia mudou
de comportamento. A varredura é escolha de quem cria o corpo: projéteis,
objetos arremessados, o que é pequeno e rápido ou comprido e girando.

**Como a varredura funciona** (`engine/src/physics/ContinuousCollision.cpp`).
Entre o solver de velocidade e a integração de poses, para cada corpo marcado
que andaria mais de 1 cm no subpasso: a qualquer instante os dois corpos estão a
uma distância e não conseguem fechá-la mais rápido que a velocidade relativa
mais o que os giros somam nos pontos mais afastados; avança-se até esse
instante com segurança, e de novo, até tocar ou o subpasso acabar. A distância
vem de `convex::separation` (exata para formas redondas; para dois poliedros, a
maior folga num eixo separador, que nunca passa da distância real).

- O avanço termina **um pouco dentro** do outro corpo (40% da folga do solver),
  não um pouco antes: o subpasso seguinte encontra ali um contato comum. Parar
  antes não deixaria nada para a narrowphase ver.
- Se o que foi atingido é estático ou cinemático, a varredura responde ali e o
  corpo segue com o que resta do subpasso (vários impactos num subpasso, por
  exemplo num canto). Se é **dinâmico**, o corpo fica onde tocou, sem impulso, e
  o solver responde no subpasso seguinte: só ele sabe o que mais segura o outro
  corpo (uma dobradiça, uma parede atrás) ou toca os dois (os outros caixotes de
  uma pilha). *Até o fechamento da `v0.6.6` a varredura respondia sozinha, como
  se o primeiro corpo tocado fosse livre e o único: um caixote arremessado numa
  pilha tocava dois caixotes de uma vez, era respondido pelo que tocava com uma
  tira da face, nessa tira, e saía girando a 13,9 rad/s com o caixote que tinha
  atingido em cheio ainda parado (`agi_telekinesis_throw_tests`).*
- Depois que os dois se tocam, só uma esfera no centro do corpo (metade do raio
  interno) continua sendo varrida.

**Garantia, com as palavras certas:** o **centro** de um corpo varrido não
atravessa aquilo com que colide. Um corpo comprido que encosta uma ponta e
gira a outra através de algo fino dentro de um passo **não** é pego. Corpo
cinemático movido por velocidade não é varrido; teleporte não é movimento.

### Medições (`agi_collision_integrity_tests --report`, Release)

| Caso | Subpassos | Varredura |
| --- | --- | --- |
| Bola de 4 cm contra parede de 3 cm a 60 m/s | para (10 subpassos) | para, 1 subpasso |
| Idem a 150, 400 e 900 m/s | **atravessa** (16 subpassos) | para; impacto relatado a 150,0 · 400,0 · 900,0 m/s; sai a 33 · 88 · 198 m/s |
| Caixa, cápsula, casco e composto a 200 m/s, girando, contra placa de 2 cm | — | o centro fica a 9,4 · 1,7 · 10,4 · 10,7 cm antes da placa |
| Duas bolas a 300 m/s de frente (fecham 5 m por passo) | — | não se cruzam; saem a ∓70 m/s (∓67 quando a varredura respondia sozinha) |
| Bola a 250 m/s contra parede cinemática vindo a 40 m/s | — | não passa; sai a −103,5 m/s |
| Bola a 200 m/s contra placa livre de 26 kg | — | não passa; momento 822,05 → 822,05 kg·m/s |
| Bola de borracha a 350 m/s numa sala de paredes de 4 cm, 5 s | — | 50 impactos; nunca passa de 1,949 m (parede a 2,0, raio 0,05) |
| Barra de 2 m girando a 80 rad/s com um poste no caminho, 1 s | gira 12,7 rad (atravessa o poste) | gira 4,4 rad no total: nunca completa a volta |
| 120 caixotes assentando e uma bola a 170 m/s | 16 subpassos, 3.425 µs por passo | 1 subpasso, 319 µs por passo |
| Porta trancada, caixote de 140 kg a 15 m/s | o caixote afunda 79,5 mm na folha | **1,2 mm**; a porta abre 0,115° nos dois casos |

### Contratos de integridade verificados

Cada linha é um teste que falha se o contrato quebrar. "Envelope" é o que foi
exercitado; fora dele nada é prometido.

| Problema | Contrato | Envelope testado |
| --- | --- | --- |
| Jogador atravessando paredes | O eixo da cápsula nunca fica a menos de um raio da face de uma parede estática | Correr e saltar num canto de paredes de 5 cm por 6 s; lançado a 60 m/s (0,5 m por tick); empurrado por impulso a cada tick por 2 s: eixo em 3,650 m com a face em 4,0 e raio 0,35 |
| Objetos empurrando o personagem através de obstáculos | Geometria estática tem a última palavra: ser empurrado para fora de um corpo cinemático é um movimento varrido contra o que é estático. O personagem fica na parede, `events().crushed` avisa e o cinemático passa | Laje cinemática a 1,5 m/s contra o personagem encostado na parede: eixo em 3,650 m. **Antes desta entrega: 5,04 m, isto é, 1,04 m além da parede** (defeito corrigido em `CharacterController::depenetrate`) |
| Burla física de porta trancada | Uma porta trancada (dobradiça com limites sem folga) não abre nem deixa passar | Caixote de 140 kg a 15 m/s: 0,115°; personagem correndo contra ela por 5 s: 0,030°, eixo a 2,610 m com a folha em 2,96 |
| Telecinese através de paredes | O corpo seguro ou arremessado fica do seu lado | Caixote de 16,5 kg com o ponto de sustentação 2 m atrás de paredes de 10 e 3 cm por 5 s, depois arremessado a 17 m/s: com subpassos o centro chega a 2,769 m (face em 3,0); com varredura a 2,914 m (afunda 1,2 cm sob 6 kN, não atravessa) |
| Arma causando dano através de geometria | Um alvo só é atingido se nada sólido estiver entre o ombro e o ponto atingido **nem** entre a base da lâmina e esse ponto | Parede de 6 cm e porta trancada entre os dois: 0 golpes em ataque leve e forte (11 e 16 poses da varredura bloqueadas); alvo encostado numa parede atrás dele: atingido |
| Arma rápida ignorando obstáculo na rotação | A varredura da lâmina (já existente) cobre o arco em poses a menos de uma espessura de lâmina; cada pose passa pelo teste acima | Ataques leve e forte |
| Mudança gravitacional | Coberto na 6.6A (sono, suporte, borda do campo) | — |
| Cinemático contra o que não cede | **Comportamento inalterado:** o contato cede no limite de impulso e o cinemático passa, em vez de esmagar. Novo: `PhysicsWorld::kinematicBlocks()` lista esses contatos para quem dirige o corpo parar ou inverter | Grade descendo sobre um caixote: avisada com a face de baixo a 0,587 m (o topo do caixote está a 0,60); parada ali, o caixote fica inteiro |

**Barreiras que se movem** (`kBarrierCollisionCategory`). Geometria estática
sempre barra a lâmina. Um corpo cinemático ou dinâmico só barra se tiver uma
categoria que a arma trata como barreira (`SwordConfig::blockerCategories`, por
padrão a de barreira): um caixote no caminho é golpeado; uma porta no caminho
está no caminho. Uma tábua solta sem a categoria continua sendo um objeto comum.

### Limites e tolerâncias

- **Penetração numérica tolerável × atravessamento.** O solver deixa 3 mm de
  folga (`penetrationSlop`); contatos em repouso ficam nessa ordem. Sob carga
  extrema foram medidos 1,2 cm (caixote prensado por 6 kN de telecinese) e
  9 mm no golpe de uma porta motorizada no batente. Atravessamento é o centro
  do corpo passar para o outro lado: é isso que os contratos acima impedem.
- Nenhuma promessa de ausência universal de *tunneling*: corpo não varrido além
  de 16 subpassos, a ponta de um corpo comprido girando em torno de um contato,
  cinemático rápido contra dinâmico parado e teleportes ficam de fora.
- **Telecinese varrida por padrão** (`ArcanaConfig::sweepHeldBodies`, decisão
  do responsável no fechamento, 2026-11-29, pela integridade do que é
  arremessado). Contrato da configuração ligada, em
  `agi_telekinesis_throw_tests` e `agi_arcana_village_tests`: o centro do
  caixote não chega à face de paredes de 10, 3 e 1 cm a 17 e a 50 m/s; ele para
  no toque dentro da folga do solver (1,2 mm); o impacto relatado é a
  velocidade com que chegou (16,9 de 17,0 m/s); o mundo não paga subpassos pela
  velocidade dele (1, contra 3 a 17 m/s e 9 a 50 m/s); momento e energia: nada é
  criado, a pilha recebe 129% do momento que veio (o caixote volta, madeira com
  madeira) e o caixote sai sem tombar (0,13 rad/s); a pilha assenta e dorme. O
  golpe é o do solver, como sem varredura: o topo da pilha do vilarejo anda
  1,41 m (1,43 m sem). A configuração desligada continua testada como era.
- **Limitações preservadas por decisão do responsável (2026-11-29).** Ficam
  como estão, declaradas: **(1)** a garantia da varredura é do **centro** do
  corpo, não do corpo inteiro; **(2)** corpo **cinemático rápido** e teleporte
  não são varridos; **(3)** a **lâmina** é barrada por **raios** (ombro → ponto,
  base → ponto), não por volume: uma fresta mais estreita que a lâmina deixa
  passar o golpe, e a lâmina ainda atravessa obstáculos **visualmente** (gate
  da `v0.6.7`: [a lâmina e o que é sólido](V0_6_7_BLADE_COLLISION.md));
  **(4)** juntas, sensores, cápsulas, cascos e compostos **não são
  serializados**: nada no `.scene`, nada no save.
- Um tronco redondo não é degrau para o personagem (6.6D).

## 6.6F — Bancada de integridade de colisão

Uma bancada pequena e permanente (`sandbox/src/lab/CollisionLab.{hpp,cpp}`,
biblioteca `agi_collision_lab`): só usa a API pública da física e não sabe nada
do jogo que a hospeda. O `agi_village` a constrói numa plataforma própria, 160 m
ao norte da entrada e 40 m acima do chão (`VillageApp::buildCollisionLab`), dá
aos corpos algo para serem desenhados e chama `CollisionLab::tick` uma vez por
tick fixo, antes de `PhysicsWorld::stepFixed`.

Parada, a bancada não roda nada: 51 corpos, 11 juntas e 2 sensores, tudo
dormindo; `tick` 126 ns e `stepFixed` 155 ns (`agi_collision_lab_tests --bench`,
Release, mundo só com a bancada).

| Estação | Onde (x, z locais) | O que tem |
| --- | --- | --- |
| Portas | (−9, −5) | Uma porta livre, uma que fecha sozinha (motor), uma trancada (limites sem folga). As folhas são barreiras para a lâmina |
| Mecanismo | (−3, −5) | Alavanca que fica onde é virada; grade em corrediça vertical; placa de pressão. A grade sobe com a alavanca para cima **ou** com a placa pisada |
| Zona | (2, −5) | Sensor esférico que conta entradas e saídas, e uma bola para rolar por ele |
| Colisores | (7, −5) | Tronco (cápsula), pedra (casco de 12 pontos), dois caixotes de casco empilhados, um L e uma mesa (compostos), uma rampa (casco estático), uma laje no alto |
| Conectados | (7, 0) | Corrente de quatro elos, martelo soldado, bola numa amarra |
| Corredor | (−9, 1) | Parede de 5 cm, canto e três degraus de 20 cm |
| Lâmina | (0, 1) | Um boneco em campo aberto e um atrás de uma parede de 6 cm |
| Estande | z = 5,8 | Lançador, placa de 2 cm e uma parede atrás dela |

**Visualização (`F3`).** O `CollisionDebugView` desenha os colisores como são
(cápsula, casco pelas arestas, composto filho a filho), as **juntas** em
amarelo (as duas âncoras, a linha entre elas, o eixo livre), os **sensores** em
verde-azulado (magenta com algo dentro), os **pontos de contato** do último
subpasso com a normal em branco e a **trajetória** do último disparo em âmbar.
O painel de `F1` mostra a linha de estado da bancada quando o jogador está nela.

Capturas (bancada pausada, sem pessoa): [visão geral](releases/evidence/v0.6.6/lab-overview.png),
[portas com `F3`](releases/evidence/v0.6.6/lab-doors-debug.png),
[corpos conectados com `F3`](releases/evidence/v0.6.6/lab-connected-debug.png).

### Roteiro de playtest humano

Roteiro curto das oito estações, com controles e resultado esperado. O
responsável abriu o executável no dia da entrega e **não encontrou a bancada**
(as linhas dela estavam no fim da lista do `F10`); isso foi corrigido e o
caminho pelo menu agora é exercitado por `agi_village --ui-check`. Um playtest
completo ainda não aconteceu.

```powershell
.\tools\agi.ps1 -Target agi_village
```

```powershell
.\build\dev\sandbox\agi_village.exe
```

`F10` abre o laboratório: as **cinco primeiras linhas** são da bancada. A
primeira leva até lá (chega-se no canto noroeste, de frente para as portas); as
outras quatro disparam os dois tipos de projétil, trancam ou destrancam a
terceira porta e viram a alavanca. `F3` liga a visualização.

**Controles.** `WASD` anda, o mouse olha, `Shift` corre, `Espaço` salta. Botão
esquerdo, do meio e direito: ataque leve, forte e defesa. `M` escolhe a magia e
`F` conjura; com a telecinese, `F` pega e solta, a roda aproxima e afasta, as
setas giram e `E` arremessa; `R` encerra o que a magia tem ativo. `F10` é o
laboratório (pausa), `F3` os colisores, `F1` o painel, `V` troca a câmera.

As oito estações, na ordem em que aparecem a partir da chegada (portas à
frente; o resto, para leste e para sul). Cerca de dez minutos.

| # | Estação | O que fazer | Resultado esperado |
| --- | --- | --- | --- |
| 1 | **Portas** (três, à frente na chegada) | Ande contra a primeira e a segunda. Corra contra a terceira; `F10` → *trancar ou destrancar a porta 3* e repita | A primeira abre e para a 100°. A segunda abre e **volta sozinha**. A terceira, trancada, **não cede** (0,1°); destrancada, abre. Nenhuma folha atravessa o batente nem se solta da dobradiça |
| 2 | **Mecanismo** (alavanca, grade, placa amarela) | `F10` → *virar a alavanca*, duas vezes. Depois empurre o caixote para cima da placa, ou suba nela | A grade **sobe e fica** com a alavanca para cima, desce com ela para baixo; sobe enquanto houver algo na placa. Com `F3` a placa fica magenta quando pisada. A grade não treme no fim do curso |
| 3 | **Zona** (esfera verde-azulada com `F3`, uma bola ao lado) | Empurre ou golpeie a bola para dentro e para fora da esfera | O painel `F1` conta **uma entrada e uma saída** por passagem, nunca duas; a esfera fica magenta com algo dentro |
| 4 | **Colisores** (tronco, pedra, mesa, L, dois caixotes, rampa, laje no alto) | Empurre e empilhe; pegue com a telecinese e solte de cima; suba a rampa. `M` → *Gravidade invertida*, `F` sobre a estação | Tronco rola e **para**; a mesa repousa nas quatro pernas; nada afunda no chão. Com a gravidade invertida as peças sobem até a laje ou param na borda do campo, **sem oscilar**, e descem inteiras quando o campo acaba |
| 5 | **Conectados** (corrente, martelo soldado, bola na amarra) | Golpeie a corrente e a bola; arraste o martelo com a telecinese | Os elos **não se separam** (com `F3`, as duas cruzes amarelas de cada junta ficam juntas); a bola nunca passa do comprimento da amarra; o martelo se move como uma peça só |
| 6 | **Corredor** (parede de 5 cm, canto, três degraus) | Corra e salte contra a parede fina e no canto; suba os degraus; segure um caixote com a telecinese mirando através da parede e arremesse-o nela | O personagem **não atravessa** e a câmera nunca vê o outro lado; sobe os três degraus; o caixote fica do lado de cá, prensado ou quicando |
| 7 | **Lâmina** (um boneco em campo aberto, outro atrás de uma parede de 6 cm) | Golpeie o boneco de fora (leve e forte). Golpeie o de trás **de frente para a parede**; depois dê a volta e golpeie de novo. Tente também através da porta trancada | O de fora é atingido. O de trás **não se mexe** através da parede; dando a volta, é atingido. **Limite conhecido:** a lâmina ainda atravessa a parede **visualmente** (gate da `v0.6.7`) |
| 8 | **Estande** (ao sul: lançador, placa de 2 cm, parede ao fundo) | `F10` → *tiro varrido*; `F10` → *tiro com subpassos*. Com `F3` a trajetória fica em âmbar | O varrido **para na placa** e quica de volta. O de subpassos **atravessa** a placa e bate na parede do fundo. É o mesmo projétil a 250 m/s; a diferença é só `sweptCcd` |

O que só uma pessoa pode dizer, e vale anotar: se o peso das portas e a
velocidade da grade fazem sentido; se a porta que fecha sozinha atrapalha; se a
parada do projétil na placa é legível; se o arremesso da telecinese (agora
varrido) dá o golpe que se espera; onde o objeto para na borda de um campo
gravitacional. Sair da plataforma é cair no vazio: `F10` → primeira linha
volta.

**Limites da bancada.** Não tem modelos nem texturas: os corpos são desenhados
com a própria forma de colisão. Sair da plataforma é cair no vazio (`F10` volta).
Juntas, sensores e formas novas não existem no `.scene`: a bancada é montada em
código. O roteiro acima não tem versão `--arcana-demo`; a versão sem janela é
`agi_collision_lab_tests`, e `agi_village --ui-check` entra na bancada pelo
menu real e opera as quatro ações (os dois tiros, a tranca, a alavanca).
