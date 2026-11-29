---
name: agi-inventory
description: "Inventory & Equipment da AGI Engine (v0.6.4): InventoryWorld e o que um portador carrega (HolderId, ItemId, CarriedItem), o catálogo (Catalog, ItemDef, DefId, VisualId), itens soltos no mundo ligados a corpos (LooseItem, take, drop), equipamento como efeitos vestidos do RPG Core (equip, kEffectWorn), consumíveis (use), peso e sobrecarga, conhecimento de um objeto e a descrição apresentada (reveal, present: fundação de Legados), persistência (save, restore) e a ligação em ArcanaGame (activateItem, dropItem, takeAimedItem, refreshWeapon, itens do .scene) e na interface (páginas de inventário e de armas). Use ao alterar ou depurar engine/src/inventory ou sandbox/src/arcana/InventoryContent.cpp, ao criar item, arma, armadura ou consumível, ao colocar itens no cenário, ou ao investigar item duplicado ou sumido, bônus de equipamento em dobro, armadura que não reduz o dano, item que não se pega, save recusado, descrição que revela o que o personagem não sabe. Dano: agi-rpg-core; .scene: agi-assets; telas: agi-ui."
---

# AGI — Inventory & Equipment

Caminhos relativos à raiz do repositório. Regras, tabelas de itens, controles e
limites estão em `docs/V0_6_4_INVENTORY_AND_EQUIPMENT.md`; o contrato, nos
comentários de `engine/include/agi/inventory/Inventory.hpp`. Aqui fica o que
governa uma mudança.

## Escopo

| Camada | Onde | Conhece |
| --- | --- | --- |
| Regras e estado | `engine/src/inventory/Inventory.cpp` | `core`, o tipo `BodyHandle` e `rpg::RpgWorld` |
| Itens experimentais, visuais, chaves do `.scene` | `sandbox/src/arcana/InventoryContent.cpp` | o catálogo |
| O que o jogo faz com um item; corpos; arma em mãos | `sandbox/src/arcana/ArcanaGame.cpp` (seção *Inventory & equipment*) | todos os sistemas |
| Modelo de um item largado, arquivo de save, teclas | `sandbox/src/village/VillageApp.cpp` | cena, janela, disco |
| Telas | `sandbox/src/ui/PlayerUi.cpp` (`drawInventory`) | só consultas |

**Não existem:** economia, crafting, durabilidade, contêineres, inventário de
NPC jogável (desde a v0.6.5 as pessoas do pátio social têm portador, só para
receber o que lhes é devolvido ou dado), segunda mão, itens em favoritos e
atalhos, modelo da arma na mão, investigação de Legados (só `reveal` e uma
ação de bancada). Propriedade (de quem é um item) é social, não do inventário:
ver `agi-social`.

## Invariantes

- **Quatro coisas separadas.** Definição (`ItemDef`, por `DefId`), instância
  (`ItemId`), representação (`VisualId`, que o motor nunca lê) e conhecimento
  (por portador e indivíduo). Não ponha caminho de modelo, cor ou ícone numa
  definição, nem regra de jogo no motor.
- **A tela mostra `present()`, nunca a definição.** Nome, fatos e propriedades
  ocultas saem da projeção do que o portador sabe. Ler `def.facts` ou
  `def.trueName` direto numa tela vaza o que o personagem não descobriu.
- **Ids são para sempre.** `DefId`, `VisualId` e o `bit` de um fato vão para o
  save. Não renumere nem reaproveite. `ItemId` nunca é emitido duas vezes.
- **Um indivíduo mantém a identidade.** Largado e recolhido, é o mesmo
  `ItemId` (o conhecimento sobre ele continua valendo). Só o que empilha troca
  de registro.
- **Equipamento tem um escritor.** Os modificadores chegam ao combatente como
  efeitos `rpg::kEffectWorn`, um grupo por lugar (`kWornGroupBase + lugar`),
  escritos por `InventoryWorld::syncSlot`. Nada mais escreve nesses grupos, e
  a base do combatente continua sendo só da progressão.
- **Um modificador por (propriedade, operação) numa peça.** É a regra de
  substituição do RPG Core dentro de um grupo; `Catalog::define` recusa o resto.
- **A arma é lida, nunca sincronizada à mão.** Depois de qualquer mudança da
  mão principal, `ArcanaGame::refreshWeapon` relê a definição (tipo de dano,
  frações, artefato). `m_sword` é derivado disso.
- **Entregar mantém a identidade.** `InventoryWorld::give` passa um indivíduo
  com o mesmo `ItemId` (tirando-o do corpo, se vestido) e junta pilhas às do
  receptor; quem entregou a arma da mão precisa de `refreshWeapon`.
- **Uma coisa fica num lugar só.** Pegar remove o corpo; `restore` devolve os
  corpos do que o save diz que é carregado para quem chamou remover.
- **Nada varre o mundo.** `update()` compara a Força de cada portador; a busca
  do item na mira roda a 20 Hz (`kItemScanPeriod`), e o comando de pegar
  consulta de novo no próprio tick.
- **Defesa física só para dano físico.** Armadura é `Stat::Armor`; fogo, frio,
  raio e arcano passam por resistências. Os emissores do vilarejo disparam
  dano arcano e elemental: armadura não muda nada contra eles.

## Antes de mexer

1. Rode `agi_inventory_tests --report` e `agi_inventory_village_tests --report`
   (um grupo: `--only scene|pickup|weapons|armour|consumables|drop|burden|legacy|persistence|physics|steady`).
2. Item novo: `DefId` em `InventoryContent.hpp`, definição em
   `registerInventoryContent`, visual em `kVisuals`, chave em `kSceneKeys`. Um
   visual novo pede arquétipo no `.scene` e modelo em `VillageAssetBuilder.cpp`.
3. Item no cenário: objeto **dinâmico** `item_<chave>[_x<n>][_<n>]`, na altura
   em que repousa (`0.01` sobre o chão) e longe de colisores estáticos. Rode
   `agi_village_collision_tests`: ele mede queda e deslize de cada um.
4. Campo novo no save: versão nova em `kSaveVersion`, leitura da antiga
   mantida, teste de corrupção atualizado (os deslocamentos estão no teste).
5. Tela: todo número vem de `ArcanaGame` (`blowDamage`, `blowStamina`), de
   `RpgWorld` (`stat`, `physicalFactor`) ou do inventário. Nada calculado em `PlayerUi.cpp`.

## Erros conhecidos

- **Itens criados 5 cm acima do chão** reprovaram a auditoria de colisão (queda
  maior que 3 cm), e a couraça posta sobre o colisor de um lampião deslizava.
- **Busca do item na mira a cada tick** dobrou o tick ocioso (11 para 20 µs).
- **`E` com um corpo seguro por telecinese pegava o item** que estava seguro:
  com as mãos ocupadas a mira não aponta item nenhum.
- **"A bota não mudou o dano que recebo"** (relato do responsável): os
  emissores causam dano arcano, e +6 de defesa tira 6% de um golpe físico. A
  tela de inventário passou a mostrar a defesa total e a redução, e o
  laboratório tem um golpe físico de teste.
- **Script que troca `\n` num fonte:** dentro de `node -e "..."` no Git Bash a
  expressão vira quebra de linha real e achata o arquivo. Use o `patch.js`.

## Validação

`agi_inventory_tests` (regras sobre um `RpgWorld` real, toda truncagem e todo
bit trocado de um save), `agi_inventory_village_tests` (o jogo real no
`.scene`), `agi_ui_tests` (a página pelo caminho de eventos, seis tamanhos,
sem alocação), `agi_village_collision_tests` (itens em repouso), e os quatro
testes antigos do vilarejo, que precisam passar **sem alteração**: o
personagem de bancada com a lâmina de aço é o da v0.6.3. Capturas:
`agi_village --smoke-frames 20 --pose 36 2.45 0 90 2 --ui-page
inventory|armor|legacy|equipment --screenshot arq.bmp`. **Pesos, sensação das
armas e conforto da lista só se validam jogando.**

## Referências

- `engine/include/agi/inventory/Inventory.hpp`, `engine/src/inventory/Inventory.cpp`
- `sandbox/src/arcana/InventoryContent.hpp`, `sandbox/src/arcana/ArcanaGame.hpp`
- `tests/InventoryTests.cpp`, `tests/InventoryVillageTests.cpp`
- `docs/V0_6_4_INVENTORY_AND_EQUIPMENT.md`, `docs/handoffs/v0.6.4.md`
