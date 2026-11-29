---
name: agi-progression
description: "Organic Progression da AGI Engine (v0.6.3): como um personagem evolui pelo que pratica, aprende e adquire. ProgressionWorld e o estado por personagem (CharacterId, CharacterState: origem e crescimento permanentes, pontos de prática por perícia, conhecimento, desbloqueios, usos de fonte), o catálogo de definições (Catalog, SkillDef, AspectRule, KnowledgeDef, UnlockDef, SourceDef), a prática por resultado (PracticeReport, PracticeAward: estágio, esforço, desafio, repetição, limite por ação, frescor), os fatores de proficiência (factor: custo, sustentação, intensidade, duração, capacidade), as fontes (acquire, preview, AcquireResult), saber contra poder usar (checkUse), persistência (save, restore, RestoreStatus) e a ligação em ArcanaGame (practise, practiseHit, castIntensity, abilityCost, estações, perfis, repertoire). Use ao alterar ou depurar engine/src/progression ou sandbox/src/arcana/ProgressionContent.cpp, ao criar perícia, técnica, fonte ou efeito de proficiência, ao decidir o que conta como prática, ou ao investigar progresso em dobro ou ausente, exploit de repetição, custo ou intensidade multiplicados duas vezes, bônus temporário que virou permanente, recompensa duplicada após recarga, save recusado. Atributos, recursos e efeitos temporários: agi-rpg-core; manifestações e espadas: agi-arcana; matéria: agi-elements."
---

# AGI — Organic Progression

Caminhos relativos à raiz do repositório. Fórmulas, tabelas de perícias e de
fontes, valores e controles estão em `docs/V0_6_3_ORGANIC_PROGRESSION.md`; o
contrato, nos comentários de `engine/include/agi/progression/Progression.hpp`.
Aqui fica o que governa uma mudança.

## Escopo

| Camada | Onde | Conhece |
| --- | --- | --- |
| Regras e estado de progressão | `engine/src/progression/Progression.cpp` | `core` e `rpg::RpgWorld`, mais nada |
| Conteúdo experimental (perícias, técnicas, fontes, perfis) | `sandbox/src/arcana/ProgressionContent.cpp` | o catálogo |
| O que o jogo vale como prática; custos e intensidade | `sandbox/src/arcana/ArcanaGame.cpp` (seção *Progression*) | todos os sistemas |
| Teclas, arquivo de save, roteiros | `sandbox/src/village/VillageApp.cpp` | janela e disco |

`ProgressionWorld` não inclui Arcana, Elements, espada, janela nem `.scene`. O
jogo relata; a engine responde na chamada. Nenhuma fila de eventos participa.

## O que é estado e o que é derivado

Quatro coisas são estado por personagem (`CharacterState`), e só elas:
valores permanentes (`origin` + `growth`, por `rpg::Stat`), pontos de prática
por perícia, conhecimento (um bit por definição) e desbloqueios (idem), mais os
usos de cada fonte. **Nível, controle, eficiência e domínio são curvas** sobre
isso (`levelForPoints`, `factor`, `checkUse`): não crie um campo para eles. Não
existe nível global.

## Invariantes

- **O personagem não é o combatente.** `CharacterId` é escolhido pelo jogo e
  sobrevive a recarga, reinício e save; `CombatantHandle` é do momento. Depois
  de `RpgWorld::clear` ou `create`, o jogo chama `bind` de novo e o combatente
  novo recebe os mesmos valores. Nada é concedido outra vez no caminho.
- **A base tem um escritor.** Para um combatente vinculado, só
  `ProgressionWorld::sync` escreve `Combatant::base` (por
  `RpgWorld::setBases`), a partir de `origin + growth` e de mais nada. Nunca
  leia um valor efetivo de volta: é o que impede um efeito temporário de virar
  permanente. Conjunto de atributos da bancada entra por `setOrigin`.
- **Máximo que cresce não restaura.** A regra é do RPG Core; aqui só se
  respeita. A única hora em que uma reserva maior vem cheia é o nascimento de
  um combatente (`ArcanaGame::bind` chama `RpgWorld::reset`).
- **Só resultado é prática.** `stageWeight` é `{0, 0, 1}`: tentativa e
  execução sem efeito valem zero por padrão. O resultado vem de dado
  autoritativo do mesmo tick (`DamageResult`, `Manifestation::load`,
  `ElementContact`, `ArtifactOutcome`, stamina realmente drenada), nunca de
  `ArcanaWorld::events`, `ElementWorld::events` ou `Feedback`.
- **Uma ação, um limite.** Todo relato de uma mesma conjuração, sustentação ou
  golpe leva a mesma `PracticeReport::action` (serial da manifestação, número
  do ataque). Sem isso, o que fica ativo rende para sempre.
- **Cada multiplicador entra uma vez, num lugar.** Intensidade:
  `ArcanaGame::castIntensity` (ArcanePower × fator de Intensidade, limitado).
  Custo: `abilityCost`. Sustentação da telecinese: `sustainHold`. O dano de uma
  manifestação usa a intensidade que ela carrega desde a conjuração; não
  multiplique de novo na resolução.
- **Custo nunca é irrelevante.** Todo `AspectRule` de redução tem `limit`
  (60% a 70% nas perícias atuais); princípios somam dentro do mesmo limite.
- **Fonte é o id.** `SourceDef::id` é a identidade; a pedra do cenário só diz
  onde ela está. Usos são por personagem. Uma fonte que só daria o que o
  personagem já tem responde `NothingNew` e não gasta uso.
- **Ids são para sempre.** Saves nomeiam definições pelo `DefId`. Não
  renumere nem reaproveite; a ordem de registro pode mudar à vontade.
- **Restaurar é tudo ou nada.** `restore` valida o blob inteiro antes de tocar
  em qualquer coisa e recusa o que este build não poderia ter escrito.
- **Nada varre o mundo.** `advance` só anda um relógio; frescor e repetição
  são recalculados quando chega um relato. Os campos gravitacionais do jogador
  são amostrados uma vez por segundo, só os dele (`practiseFields`).

## Antes de mexer

1. Rode `agi_progression_tests --report` e
   `agi_progression_village_tests --report` (um grupo: `--only A` até `G`,
   `bench`, `systems`, `novice`, `lifecycle`, `repertoire`, `tick`, `steady`).
2. Perícia nova: `DefId` novo em `ProgressionContent.hpp`, linha em `kSkills`
   com só os aspectos que fazem sentido para ela, etiqueta em `skillTag`, e um
   ponto no jogo que relate **resultado** dela. Perícia sem relato é escala morta.
3. Técnica nova: `KnowledgeDef` (com `minLevel` e `unlock` se pedir controle
   ou capacidade única), valor em `Ability`, linha em `kAbilityRows`, preço em
   `abilityCost`, caso em `castSelected` e em `endSelected`. Passe por
   `mayUse` e `affordable`: eles dizem qual das perguntas falhou.
4. Fonte nova: `SourceDef` com `maxUses >= 1`, requisitos e concessões; entra
   na lista de uma estação. Crescimento respeita `ProgressionConfig::growthCap`.
5. Algo novo que vale como prática: chame `ArcanaGame::practise` onde o
   resultado é resolvido, com `action` (identidade), `context` (o tipo de
   situação, para a repetição) e um literal em `what`. Não passe `std::string`
   nem `std::format` ali: roda por tick.
6. Efeito novo de proficiência: um `Aspect` existente, lido uma vez onde a
   ação é cobrada ou conjurada. Aspecto novo só se nenhum dos cinco servir.
7. Campo novo no save: versão nova em `kSaveVersion`, leitura da antiga
   mantida, teste de corrupção atualizado (os deslocamentos estão no teste).

## Erros conhecidos

- **Arremesso por telecinese não contava como prática.** `noteMover` guardava
  quem moveu o corpo, não com quê. Hoje leva a perícia (`Mover::skill`); todo
  `noteMover` novo precisa dizer qual.
- **Combatente recriado nascia com a reserva antiga.** Depois de uma recarga,
  mana 100 de 115: o combatente nasce cheio na fórmula e só então recebe os
  valores permanentes. `bind` chama `RpgWorld::reset` depois de vincular.
- **Corte da descarga da espada contava como Corte de energia.** A descarga é
  do artefato: os seriais ficam em `m_dischargeSerials`.
- **Alvo derrotado contava como alvo vivo** para um projétil: `practiseBolt`
  pergunta `isAlive`, não se o corpo tem combatente.
- **Mensagem de nível sumia.** `resolve` fala depois de `practise`; o aviso
  fica em `m_notice` e é dito no fim do tick.
- **Trocar de perfil passando pelo iniciante muda a habilidade selecionada**
  (ele não conhece a anterior): em roteiro, selecione de novo depois de `O`.
- **Mana logo acima do valor antigo depois de crescer o máximo** é a
  recuperação normal agindo no espaço novo, não restauração: em teste, compare
  no mesmo tick.
- **`effectCount()` nunca é zero no vilarejo** (a proteção do alvo protegido).

## Performance

Medições de uso (Release, Ryzen 7 5800X), para notar regressão, não como
orçamento: `practice()` ≈ 40 ns, `factor()` ≈ 16 ns, `advance()` ≈ 3 ns
(`agi_progression_tests --bench`). O tick ocioso do jogo ficou dentro do ruído
da v0.6.2 (`agi_rpg_village_tests --bench`). Nenhuma alocação por relato nem
por tick, parado ou sustentando (os dois testes conferem). `describeProgression`
aloca texto e só roda para o painel.

## Validação

`agi_progression_tests` (regras sobre um `RpgWorld` real, toda truncagem e
todo bit trocado de um save), `agi_progression_village_tests` (os sete
experimentos no `.scene` real), mais `agi_rpg_village_tests`,
`agi_arcana_village_tests` e `agi_elements_village_tests`, que precisam passar
**sem alteração**: o personagem de bancada sem prática é o da v0.6.2. Roteiros
pelo input real: `agi_village --arcana-demo progress-a` a `progress-g` com
`--smoke-frames 200000`; `agi_village --reload-check 6` confere que a
progressão atravessa recargas sem duplicar. **Ritmo, custos e a leitura do
painel só se validam jogando.**

## Pronto quando

- o efeito é jogável na bancada (tecla `U`), aparece nas três linhas de
  *Progressão* do painel e no documento;
- existe teste pelo caminho do jogo com o número medido, o caso sem resultado,
  o caso repetido e o caso saturado;
- os três testes antigos do vilarejo passam sem terem sido tocados;
- nada novo depende de evento, varre o mundo ou aloca por tick;
- valores novos estão em `ProgressionConfig`, `PracticeRules`, `CombatRules`
  ou no catálogo, marcados como experimentais.

## Referências

- `engine/include/agi/progression/Progression.hpp`, `engine/src/progression/Progression.cpp`
- `sandbox/src/arcana/ProgressionContent.hpp`, `sandbox/src/arcana/ArcanaGame.hpp`
- `tests/ProgressionTests.cpp`, `tests/ProgressionVillageTests.cpp`, `tests/VillageYardHarness.hpp`
- `docs/V0_6_3_ORGANIC_PROGRESSION.md`, `docs/handoffs/v0.6.3.md`
