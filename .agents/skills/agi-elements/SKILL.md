---
name: agi-elements
description: "Elements da AGI Engine (v0.6.2): matéria como calor, água, gelo, carga e vento. ElementWorld e o estado por corpo (ElementObject), substâncias e propriedades (Substance, SubstanceProps, ElementConfig), água e gelo no chão (SurfacePatch), fontes (HeatSourceDesc, WindDesc, DischargeDesc, addWater), resultados (exposures, electricHits), manifestações elementais do ArcanaWorld (ElementBolt, ElementZone, WindGust) sob as três espadas, conversão em dano em ArcanaGame e a área de Elementos do vilarejo. Use ao alterar ou depurar engine/src/elements, ao criar ou ajustar substância, efeito ou manifestação elemental, ao mexer no gelo ou na aderência do personagem, ou ao investigar coisa que não pega fogo ou não apaga, fogo que se espalha demais, poça que não congela, raio que não conduz ou acerta duas vezes, vento que não empurra, dano elemental em dobro, ausente ou mal atribuído, estado que não volta ao repouso. Magia em geral: agi-arcana; dano: agi-rpg-core; atrito e forças: agi-physics; .scene: agi-assets."
---

# AGI — Elements

Caminhos relativos à raiz do repositório. Propriedades, modelos, simplificações,
valores e controles estão em `docs/V0_6_2_ELEMENTS.md`; os contratos, nos
comentários de `engine/include/agi/elements/Elements.hpp`. Aqui fica o que
governa uma mudança.

## Escopo

| Camada | Onde | Conhece |
| --- | --- | --- |
| Substância de um corpo | `engine/include/agi/physics/PhysicsMaterial.hpp` (`Substance`) | nada |
| Matéria: estado, fontes, resultados | `engine/src/elements/Elements.cpp` | física |
| Manifestações elementais | `engine/src/arcana/Arcana.cpp` (`castElementBolt`, `castElementZone`, `castWindGust`) | física, personagem, Elements |
| Conversão em dano, habilidades, área | `sandbox/src/arcana/ArcanaGame.cpp` (`resolveElements`, `castElement`, `bindMatter`) | todos |
| Feedback visual | `sandbox/src/arcana/ArcanaVisuals.cpp` (`drawElements`) | cena |

`ElementWorld` não inclui Arcana, RPG, personagem, janela nem `.scene`. Não tem
vida nem dano.

## A ideia que não pode se perder

Não há tabela de combinações entre elementos. Há propriedades da matéria e
fontes que agem sobre elas; o resto decorre. Antes de escrever uma regra do
tipo "se fogo encontra X, então Y", procure a propriedade que faria isso
acontecer sozinho (calor latente, capacidade, condutividade, absorção, força da
chama) e mexa nela.

## Invariantes

- **Elements reporta física; o RPG Core decide o dano.** Kelvin-segundo e
  unidade de carga nunca são pontos de vida aqui. A conversão vive em
  `CombatRules` e passa por `ArcanaGame::resolve`.
- **Substância vem do material, nunca do modelo.** `Substance` é do
  `PhysicsMaterial` do corpo (token do `.scene`); `bind` com `setSubstance` é a
  única exceção, e é explícita.
- **Só existe estado para o que está fora do equilíbrio.** `touch` cria o
  registro quando uma fonte alcança o corpo; `stepObject` o descarta no repouso.
  Ficam os vinculados (`kObjectPinned`) e os que o corpo sozinho não conta
  (queimado, derretido). Nunca percorra `PhysicsWorld::bodies` aqui: corpos são
  achados por `overlapSphere`, `overlapAabb` e `overlapCapsule` em torno de
  fontes, corpos acesos e poças.
- **Calor é integrado exatamente.** Tudo o que troca calor com um corpo entra
  em `feed` como condutância para uma temperatura; `applyHeat` leva à média
  ponderada por `exp`. Não some nem subtraia graus à mão: uma taxa grande
  estoura. Calor entregue de uma vez vai em `heatIn`, em joules.
- **Encerrar a magia remove a fonte e só ela.** `ArcanaWorld::end` chama
  `releaseElemental`; fogo aceso, calor dado, água no chão e corpo empurrado
  ficam. Uma espada só toca manifestações.
- **Atribuição viaja com a consequência.** `Attribution` (responsável, autor)
  vai da manifestação à fonte, ao corpo aquecido, ao fogo (`ignitedBy`) e à
  exposição. Um fogo responde a quem o acendeu.
- **Um pulso alcança cada coisa uma vez**, pelo caminho mais forte
  (`addPulseNode`), e o jogo usa o número do pulso como identidade do dano.
  Os corpos de um combatente são um objeto só (`addBody`).
- **Resultados não são eventos.** `exposures` e `electricHits` valem pelo
  último `update` e nunca descartam. `ElementWorld::events` é apresentação e
  pode encher.
- **Estruturas limitadas dizem quando enchem** (`ElementStats`): nada
  autoritativo é recusado em silêncio.
- **Gelo no chão é um corpo.** A poça congelada cria um corpo estático de
  `PhysicsMaterial::ice`; o atrito do solver e a aderência do personagem
  (`CharacterConfig::slipperyFriction`) vêm daí, não de uma regra de gelo.

## Antes de mexer

1. Rode `agi_elements_tests --report` e `agi_elements_village_tests --report`
   e leia os números de antes. Para um grupo só:
   `agi_elements_village_tests --only A` (também `B`, `C`, `D`, `E`, `swords`,
   `matter`, `rpg`, `lifecycle`).
2. Substância nova: entra em `Substance` (e em `kSubstanceCount`), ganha preset
   em `PhysicsMaterial` se for de cena, linha em `ElementConfig::ElementConfig`,
   nome em `substanceName` e token em `SceneManifest.cpp`.
3. Fenômeno novo: primeiro tente com as fontes que existem. Só crie um tipo de
   fonte se ele não for calor, carga, água nem ar em movimento.
4. Manifestação elemental nova: siga `agi-arcana` (tipo, `cast...`, limite por
   conjurador, caso em `sweepArtifact`) e diga na tabela de elegibilidade do
   documento o que cada espada faz com ela. O que ela mantém no `ElementWorld`
   sai em `releaseElemental`.
5. Valor novo vai para `ElementConfig`, `ArcanaConfig` ou `CombatRules`, com a
   unidade e o porquê, marcado como experimental.
6. Mudou a área de Elementos no `.scene`: `agi_village_collision_tests`
   (skill `agi-assets`) e confira as contagens de alvos e props em
   `tests/ArcanaVillageTests.cpp` e `tests/RpgVillageTests.cpp`.

## Erros conhecidos

- **Raio no chão molhado não conduzia.** O corpo atingido era o terreno
  (pedra, condutividade zero) e o pulso morria nele. Um corpo grande demais
  para ser objeto (`maxLumpedExtent`) é chão: o pulso entra na poça que houver
  no ponto (`resolvePulse`).
- **Água no chão a 261 °C.** A ebulição limitada por taxa deixava a poça
  superaquecer sob uma zona de fogo. Água no chão é ela mesma o que tem
  temperatura: fica em 100 °C e ferve a uma taxa limitada (`poolBoilRate`).
- **Personagem aquecido em dobro.** Os corpos de colisão do personagem são
  cinemáticos ligados ao ator; fontes e chamas os achavam e depois achavam o
  ator. Fontes ignoram corpos de ator (o ator é alcançado pela cápsula).
- **Chama jovem que o vento não apagava.** Só com resfriamento, a inércia
  térmica e o crescimento da chama venciam a brisa. O vento também arranca a
  chama (`windStripPerSpeed`), mais quanto mais nova ela é.
- **Caixote de 77 kg que a rajada não movia.** De topo, mostrava 0,14 m² ao
  vento e o atrito ganhava. O arrasto usa a área projetada: a orientação
  importa. Na cena, os caixotes da fileira do vento ficam de lado.
- **Projétil que caía antes do ponto mirado.** Saía da mão, 15 cm abaixo do
  olho, paralelo à mira. `castElement` aponta o projétil para o ponto sob a mira.
- **Pista de gelo no caminho de um teste antigo.** O teste que compara a
  caminhada com e sem a camada de jogo atravessava a pista. Gelo de cena só
  existe com `ElementWorld`: ao posicionar água ou gelo, confira as rotas dos
  testes de nível.
- **Contagem de "ativos" nunca zero.** Um corpo parado dentro de uma poça
  molha, seca e molha de novo: fica sempre ativo. Testes medem contra essa
  linha de base, não contra zero.

## Performance

Medições de uso (Release, Ryzen 7 5800X), para notar regressão, não como
orçamento: `ElementWorld::update` ≈ 0,5 a 0,6 µs com a área em repouso (15 registros,
3 poças) e ≈ 2,4 µs com a pilha em chamas, pulsos e rajadas; 5,3 a 5,8 µs com
25 estados ativos no laboratório (duas execuções). Nenhuma alocação por tick em regime (os dois
testes conferem). `agi_elements_tests --bench` e
`agi_elements_village_tests --bench` repetem a medição.

## Validação

`agi_elements_tests` (o `ElementWorld` e as manifestações sobre a física real),
`agi_elements_village_tests` (os cinco experimentos, as espadas, o RPG e o
ciclo de vida no `.scene` real), mais `agi_rpg_core_tests` se a deduplicação
mudar e `agi_arcana_village_tests` e `agi_rpg_village_tests` se o jogo mudar.
Roteiros pelo input real: `agi_village --arcana-demo elements-a` (e
`elements-b` a `elements-e`, `elements-reflect`, `elements-nullify`) com
`--smoke-frames 60000`; `agi_village --reload-check 6` confere que nenhum
estado de matéria sobrevive a uma recarga. **Tempos, danos, custos e a leitura
visual só se validam jogando.**

## Pronto quando

- o efeito é jogável na área de Elementos (laboratório, `F10`; a tecla `5` só em `--arcana-demo`), aparece nas linhas
  *Matéria na mira* e *Elementos* do painel e no documento da entrega;
- existe teste que mostra o efeito pelas propriedades (com o número medido), o
  que persiste depois de a magia acabar, o caso saturado e o caso não finito;
- nenhum resultado passou a depender de evento; nenhuma varredura do mundo
  entrou no tick;
- valores novos estão em configuração, com unidade, marcados como experimentais.

## Referências

- `engine/include/agi/elements/Elements.hpp`, `engine/src/elements/Elements.cpp`
- `engine/include/agi/arcana/Arcana.hpp`, `sandbox/src/arcana/ArcanaGame.hpp`
- `tests/ElementsTests.cpp`, `tests/ElementsVillageTests.cpp`, `tests/VillageYardHarness.hpp`
- `docs/V0_6_2_ELEMENTS.md`, `docs/handoffs/v0.6.2.md`
