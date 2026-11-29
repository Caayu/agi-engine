---
name: agi-rpg-core
description: "RPG Core da AGI Engine (v0.6.1): RpgWorld e seus combatentes (CombatantHandle, ActorId), atributos e propriedades derivadas (Stat), vida, mana e stamina (spend, drain, restore, recuperação), efeitos temporários (EffectDesc, StackRule, dispel), o caminho único de dano (DamageRequest, applyDamage: defesa ativa, defesa física, resistência, imunidade, morte), impacto físico convertido em dano (ImpactDamage, PhysicsWorld::impacts) e a ligação em ArcanaGame (custos, derrota, bancada). Use ao alterar ou depurar engine/src/rpg, ao mudar fórmula, custo, dano, resistência ou bloqueio, ao dar vida a um novo participante, ao criar um efeito, ou ao investigar dano em dobro ou ausente, recurso fora dos limites, custo cobrado duas vezes, ação recusada sem aviso, efeito que não expira, morto que age ou morre de novo, golpe atribuído a quem não o deu. Manifestações, artefatos e a espada são de agi-arcana; contatos e solver, de agi-physics; personagem e input, de agi-responsive-gameplay."
---

# AGI — RPG Core

Caminhos relativos à raiz do repositório. Fórmulas, unidades, limites, custos e
valores experimentais estão em `docs/V0_6_1_RPG_CORE.md`; o contrato, nos
comentários de `engine/include/agi/rpg/RpgWorld.hpp`. Aqui fica o que governa
uma mudança.

## Escopo

| Camada | Onde | Conhece |
| --- | --- | --- |
| Combatentes, atributos, recursos, efeitos, dano | `engine/src/rpg/RpgWorld.cpp` | `core` e o tipo `BodyHandle`, mais nada |
| Evidência de impacto | `PhysicsWorld::impacts` em `engine/src/physics/PhysicsWorld.cpp` | física |
| Custos, resolução de dano, derrota, bancada | `sandbox/src/arcana/ArcanaGame.cpp` | RPG Core, Arcana, espada, física |
| Barras e marcadores | `sandbox/src/arcana/ArcanaVisuals.cpp` | cena |

`RpgWorld` não inclui Arcana, espada, janela, renderer, input nem `.scene`, e
nenhum deles o inclui. `ArcanaGame` é o único lugar onde se encontram.

## O que um combatente é

Um registro `Combatant` num `SlotMap`, igual para jogador, alvo, emissor e o
que vier: sem hierarquia. Identidade: `CombatantHandle` geracional e um
`ActorId` que `RpgWorld` emite e nunca reutiliza (é o `CasterId` da Arcana).
Corpo é vínculo explícito e opcional (`linkBody`, `combatantOfBody`): vários
corpos podem ser o mesmo combatente, e um corpo sem vínculo não tem vida.

## Invariantes

- **Efetivo é derivado, nunca editado.** `derive` recalcula tudo a partir de
  `Combatant::base` e da lista inteira de efeitos. Nenhum efeito escreve na
  base; nenhum código multiplica ou divide um valor efetivo. Percentuais da
  mesma propriedade somam.
- **Recursos dentro dos limites, sempre.** Quantia não finita ou negativa não
  faz nada. `spend` é tudo ou nada. Vida não é gasta nem drenada: só
  `applyDamage` a tira, então vida zero é morte.
- **Máximo que muda não cura:** o atual mantém a quantia e é limitado.
- **A base de quem progride tem um escritor (v0.6.3).** Para o combatente do
  jogador, `Combatant::base` é escrita só pela progressão, por
  `RpgWorld::setBases`, a partir dos valores permanentes do personagem. Não
  chame `setBase` nele: o conjunto de atributos da bancada entra pela origem
  do personagem (skill `agi-progression`).
- **Recuperação independe do tick:** num tick só conta a parte depois da espera
  (`RpgConfig::regenDelay`).
- **Todo dano passa por `applyDamage`**, na ordem ofensiva, defesa ativa,
  defesa física, resistência, imunidade, vida, morte. Uma etapa nova entra
  nessa função, nunca ao lado dela.
- **Um golpe, um dano:** `DamageRequest::hitKey` nomeia o golpe; repetido dentro
  de `hitWindow` volta `Duplicate`. Um golpe respondido nunca é esquecido antes
  da sua janela, com quantas fontes forem (v0.6.2): os oito lugares do
  combatente são o caminho rápido, e o que não cabe fica numa lista de
  `RpgWorld` (`overflowHitCount`).
- **Morto:** não toma dano, não morre de novo, não gasta, não recupera, não
  recebe efeito. Só `RpgWorld::reset` o traz de volta.
- **Resultado na chamada.** `DamageResult`, o retorno de `spend`/`drain` e os
  resultados de Arcana (`slashContacts`, `guardOutcome`, `ArtifactOutcome`)
  decidem. `ArcanaWorld::events` e `Feedback` só contam: podem ser perdidos.
- **Custo no instante em que a ação é aceita, uma vez:** stamina em
  `SwordEvents::attackStarted`, mana depois de o `cast...` devolver um handle.
  Conferir com `canSpend` antes; nada entre a conferência e o pagamento gasta.
  Desde a v0.6.3 o preço é o de `CombatRules` vezes o fator da perícia, lido
  uma vez (`ArcanaGame::abilityCost`; a guarda, por `DamageRequest::guardCostScale`).
- **Dano por impacto vem de evidência da física**, convertida por
  `ImpactDamage::fromEnergy`. Joule e N·s nunca são pontos de vida diretamente.

## Antes de mexer

1. Rode `agi_rpg_core_tests --report` e `agi_rpg_village_tests --report` e leia
   os números de antes.
2. Propriedade nova: entra em `Stat`, ganha limite em `limitsOf`, fórmula em
   `derive` e linha na tabela do documento. Só com uma consequência concreta:
   Destreza e Percepção estão declaradas e sem regra de propósito.
3. Fonte nova de dano: monte um `DamageRequest` (causa, tipo, quem responde,
   quem criou, `hitKey`) e passe por `ArcanaGame::resolve`. Não calcule
   redução fora de `applyDamage`.
4. Efeito novo: um `EffectDesc` por propriedade, mesmo `group`; escolha a
   `StackRule` e diga se é `kEffectMagical`. Não crie tipo de efeito.
   `kEffectWorn` (v0.6.4) é do que o combatente veste: morte, `reset` e
   `dispel` não o tiram, e pode ser posto num morto. Quem o escreve é
   `agi::inventory` (ver `agi-inventory`); não use a marca para outra coisa.
   `RpgWorld::physicalFactor` é a fração de um golpe físico que a defesa deixa passar.
5. Ação nova com custo: o valor vai para `CombatRules`, a recusa passa por
   `ArcanaGame::refuse` (mensagem e barra piscando no mesmo tick).

## Erros conhecidos

- **Unicidade de dano dependia de um cache de oito lugares.** Até a v0.6.1 a
  nona fonte dentro de uma janela tomava o lugar do golpe mais perto de
  expirar, que podia então ser respondido de novo. Corrigido em `rememberHit`:
  nada vivo é despejado. Não volte a limitar essa memória por capacidade.
- **Dano elemental não é calculado aqui nem em Elements.** Exposição (K·s) e
  carga viram `DamageRequest` em `ArcanaGame::resolveElements`, com causa
  `Exposure` ou `Discharge` (skill `agi-elements`). Imunidade a dano não muda o
  que a matéria faz: o imune a eletricidade continua conduzindo.
- **Estado essencial lido de fila limitada.** Na v0.6.0 a carga da espada de
  absorção e a contagem de golpes saíam de `ArcanaWorld::events`, que descarta
  quando enche. Hoje vêm de resultados; `agi_rpg_village_tests` enche a fila em
  todos os ticks e compara com uma execução normal.
- **Proxies do personagem só existem depois do primeiro `update`.** O jogo os
  vincula no tick seguinte (`ArcanaGame::linkPlayerBodies`); um teste que
  confere o vínculo após um único tick falha.
- **A telecinese cobra sustentação já no tick em que pega:** a mana depois de
  pegar é um pouco menos que o máximo menos o preço.
- **Alvo na frente de alvo.** O corte para no primeiro corpo, e a lâmina do
  golpe arcano alcança 1,8 m: um alvo a menos de 1 m da linha entre o jogador
  e outro leva o golpe no lugar dele. Ao posicionar fixtures no `.scene`,
  confira as linhas de aproximação (`agi-assets`).
- **Caixa baixa não bloqueia corte na altura do peito**, e mirar no centro do
  alvo a 9 m faz o arremesso passar por cima ou por baixo: nos testes, meça
  onde o corpo passou antes de concluir que o dano falhou.
- **A última mensagem do tick é a consequência.** `readEvents` roda antes de
  `resolveSlashContacts`; invertido, "espada saturada" escondia o dano tomado.

## Performance

`RpgWorld::update` mediu 30 ns por tick com 14 combatentes e 1 efeito (Release,
Ryzen 5800X, `agi_rpg_village_tests --bench`, v0.6.2); o tick ocioso do jogo
inteiro, 9,0 a 9,4 µs (na v0.6.1, com 8 combatentes e sem a camada de matéria: 19 ns
e 5,7 µs). Nenhuma alocação por tick em regime (os dois testes conferem).
`derive` só roda quando algo muda. Servem para notar regressão, não como
orçamento.

## Validação

`agi_rpg_core_tests` (regras sobre `RpgWorld`), `agi_contact_impact_tests` (a
lista de impactos e que ouvi-la não muda a simulação), `agi_rpg_village_tests`
(o jogo no `.scene` real), mais `agi_arcana_tests`, `agi_sword_combat_tests` e
`agi_arcana_village_tests` se a mudança os toca. Roteiros pelo caminho real de
input: `agi_village --arcana-demo rpg-attack` (e `rpg-guard`, `rpg-defeat`,
`rpg-mana`, `rpg-throw`). **Custos, danos e a leitura da recusa só se validam
jogando.**

## Pronto quando

- a regra é jogável no vilarejo e aparece no painel `F1` e no documento;
- existe teste pelo caminho do jogo, com o número medido, incluindo o caso
  recusado e o caso extremo (zero, máximo, não finito, alvo morto ou removido);
- nenhum estado essencial passou a depender de evento ou de `Feedback`;
- valores novos estão em `RpgConfig` ou `CombatRules`, marcados como
  experimentais e pendentes de playtest.

## Referências

- `engine/include/agi/rpg/RpgWorld.hpp`, `engine/src/rpg/RpgWorld.cpp`
- `sandbox/src/arcana/ArcanaGame.hpp`, `sandbox/src/arcana/ArcanaGame.cpp`
- `tests/RpgCoreTests.cpp`, `tests/RpgVillageTests.cpp`, `tests/ContactImpactTests.cpp`, `tests/VillageYardHarness.hpp`
- `docs/V0_6_1_RPG_CORE.md`, `docs/handoffs/v0.6.1.md`
