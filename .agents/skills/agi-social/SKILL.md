---
name: agi-social
description: "Identity & Karma da AGI Engine (v0.6.5): identidade persistente (identity::Registry, CharacterId), acontecimentos objetivos (social::Event, KindDef, chaves, janelas de soma), testemunhas (Perception: distância, cone, oclusão por raio, identificação, audição preparada), conhecimento e crença por mente (Knowledge, Claim, Belief), opinião pelos valores de cada mente (Values, groupStanding), lei por região (Jurisdiction, judge, lawStanding), rumores (tell, share, assertClaim), propriedade, karma experimental (tallyKarma), save e a ligação no jogo (VillageSociety, SocialText, SocialBench, SocialContent). Use ao alterar engine/src/identity, engine/src/social ou sandbox/src/social, ao criar tipo de acontecimento, lei, pessoa ou valor, ou ao investigar testemunha que vê através da parede, opinião que muda sem conhecimento, rumor que cresce ou volta à origem, multa que a guarda não devia saber, roubo contado duas vezes, save social recusado. Dano: agi-rpg-core; itens: agi-inventory; telas: agi-ui.
---

# AGI — Identity & Karma

Caminhos relativos à raiz do repositório. Regras, fórmulas, tabelas, o pátio e
os cenários estão em `docs/V0_6_5_IDENTITY_AND_KARMA.md`; o contrato, nos
comentários de `engine/include/agi/social/Social.hpp` e
`engine/include/agi/identity/Identity.hpp`. Aqui fica o que governa uma mudança.

## Escopo

| Camada | Onde | Conhece |
| --- | --- | --- |
| Identidade | `engine/src/identity/Identity.cpp` | só `core` |
| Regras sociais | `engine/src/social/Social.cpp` | `core`, matemática, identidade, consultas da física |
| Integração com o jogo | `sandbox/src/social/VillageSociety.cpp` | física, RPG Core, inventário, o social |
| Palavras | `sandbox/src/social/SocialText.cpp` | só consultas |
| Ações do laboratório | `sandbox/src/social/SocialBench.cpp` | `VillageSociety` |
| Pessoas, grupos, lei, donos, conversas | `sandbox/src/social/SocialContent.cpp` | o registro e o mundo social |
| Ganchos | `sandbox/src/arcana/ArcanaGame.cpp` (`resolve`, `updateSword`, `takeAimedItem`, `interact`) | chama `VillageSociety`, nada mais |

Conversas (First Playable) são de `sandbox/src/dialogue` e só leem esta camada
(`VillageDialogue`); os cinco habitantes (ids 109–113) estão em `SocialContent`.
**Não existem:** IA de NPC, facções além dos três grupos de exemplo,
missões, economia, audição real (o contrato existe; `Perception::hearing` é 0
no vilarejo), save do mundo (o inventário dos NPCs e o chão não são salvos).

## Invariantes

- **Sete coisas separadas.** Acontecimento, percepção, conhecimento, crença,
  opinião, lei e rumor não se misturam. Um rumor muda `Knowledge`, nunca
  `Event`; legalidade é `SocialWorld::judge`, nunca um campo do acontecimento.
- **Sem onisciência.** Uma opinião só muda por `deriveBelief` de uma peça de
  conhecimento daquela mente. O que a lei sabe é o que membros ativos da
  autoridade acreditam (`lawStanding`), inclusive um engano. Nunca leia
  `events()` para decidir o que um NPC sabe ou faz.
- **Nada por tick.** `SocialWorld::advance` só move o relógio; a percepção roda
  dentro de `record`, com uma `overlapSphere` e raios. Não ponha varredura de
  mentes no tick.
- **Ids para sempre.** `CharacterId`, `GroupId`, `KindId`, `RegionId` vão para o
  save; `EventId` nunca é emitido de novo, nem depois de carregar. Uma lápide
  (`LifeState::Removed`) não volta.
- **Um golpe, um acontecimento.** Golpes repetidos somam dentro de
  `KindDef::mergeWindow`; a mesma `key` é `Duplicate`; o mesmo roubo de novo
  (largou e pegou) é `Duplicate` pelo registro de `Property`.
- **Confiança decai, fontes contam uma vez.** `tell` multiplica pela confiança e
  por `hopDecay`; recusa além de `maxHops`, abaixo de `minConfidence`, de volta
  à origem; a mesma fonte de primeira mão por outra boca é `Echo`.
- **Opinião é soma recalculada.** `refreshOpinion` soma as contribuições na
  ordem do conhecimento: o mesmo estado dá o mesmo número, e `restore` refaz o
  número salvo. Não acumule incrementos.
- **Karma é do projetista.** `tallyKarma` lê o registro objetivo; nenhuma mente,
  lei ou fala o usa. A página social o mostra marcado como tal.
- **O jogo só chama ganchos.** Regra nova vai para `agi::social`; ligação para
  `VillageSociety`; palavra para `SocialText`. A HUD pergunta
  `VillageSociety::offerFor`, a mesma decisão que `interact` toma.

## Antes de mexer

1. Rode `agi_social_tests --report` e `agi_social_village_tests --report` (um
   grupo: `--only scene|witnessed|unwitnessed|rumour|contradiction|divergence|theft|help|death|persistence|steady`).
2. Pessoa ou objeto novo no pátio: `SocialContent.cpp` (`socialPeople`,
   `socialOwnedObjects`) e o `.scene` (`social_person_<key>`, estático; item
   dinâmico a 0,01 do chão). Rode `agi_village_collision_tests` e confira, no
   relatório do teste do pátio, quem vê o quê: a geometria decide.
3. Tipo de acontecimento novo: id a partir de `kFirstCustomKind`,
   `SocialWorld::defineKind`, regra em `Jurisdiction` se for o caso.
4. Campo novo no save: versão nova em `kSaveVersion`, leitura da antiga mantida,
   deslocamentos do teste de corrupção (`testPersistence`) atualizados.
5. Tela: todo texto vem de `SocialText.cpp` (buffers, sem alocar) ou de consultas.

## Erros conhecidos

- **Mira lida antes do tick.** `ArcanaGame::aimedPerson` usa a mira do último
  tick: um teste que vira a câmera precisa de um tick antes de perguntar.
- **Contador de ids depois de carregar.** Um save refeito depois de carregar só
  difere no próximo id (ele nunca volta): compare o estado sem esse campo.
- **Mesmo falante, uma história.** Quem já contou uma versão a alguém não conta
  outra a essa pessoa (`Duplicate`); a mentira de bancada de Ulf vai a quem ele
  ainda não falou.
