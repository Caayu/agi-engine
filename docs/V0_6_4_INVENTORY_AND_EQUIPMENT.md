# v0.6.4 — Inventory & Equipment

Estado: **implementado**, com playtest humano pendente. Versão declarada
`0.6.4`. Handoff: [v0.6.4](handoffs/v0.6.4.md). Direção de design:
AGI Knowlogy, IDEA-0020 (Inventário e equipamento) e IDEA-0025 (Legados).

Todo número, nome de item e texto deste documento é **experimental**: serve
para experimentar o sistema, não é conteúdo nem cânone. A espada antiga, o seu
nome e a sua história são um exemplo de bancada.

## O que existe

O jogador coleta, inspeciona, equipa, desequipa, usa e larga itens. Há armas,
armaduras, consumíveis, pilhas, peso, capacidade de carga e persistência. Os
itens estão ligados ao RPG Core (defesa, atributos, recursos, efeitos), à
física (um item no chão é um corpo rígido), à progressão (o inventário é do
personagem, não do combatente) e à interface existente.

**Não existe:** economia e comércio (o valor é só um número), crafting,
durabilidade, contêineres e baús, inventário de NPC, escudo e segunda mão,
itens como favoritos ou atalhos (`1` a `8` continuam só de magia), modelo da
arma na mão (o desenho em primeira pessoa é sempre o da espada), animação de
uso, sistema de investigação de Legados (só o contrato e uma ação de bancada).

## Quatro coisas separadas

| Coisa | Onde | O que é |
| --- | --- | --- |
| Definição | `inventory::ItemDef`, por `DefId` estável | a verdade inteira sobre um tipo de coisa |
| Instância | `inventory::CarriedItem` / `LooseItem`, por `ItemId` | uma coisa (ou pilha) que existe: carregada ou no mundo |
| Representação | `VisualId` na definição; `sandbox::ItemVisual` | o que se vê: hoje um arquétipo do `.scene`; depois, AGI Forge |
| Conhecimento | por portador e por indivíduo (`knownFacts`) | o que o personagem sabe sobre aquele objeto |

O motor (`agi::inventory`) não lê `VisualId`, modelo, cena, janela nem regra de
jogo. A descrição mostrada ao jogador é `InventoryWorld::present(portador,
item)`: uma **projeção do conhecimento**, nunca a definição. `DefId`,
`VisualId` e os bits de fato são para sempre: saves os nomeiam.

`ItemId` é emitido uma vez e nunca reutilizado. Um indivíduo (arma, armadura,
tudo que tem fatos) mantém o `ItemId` ao ser largado e recolhido. Coisas
intercambiáveis (`maxStack > 1`) juntam-se às pilhas do portador; parte de uma
pilha largada é um registro novo.

## Regras

**Peso e capacidade.** Capacidade em kg = `30 + 3 × Força` efetiva (60 kg com
Força 10). Carregar mais é permitido e tem preço: velocidade −50% (um efeito
vestido de `MoveSpeed`) e o jogo recusa a corrida (`ArcanaGame::canSprint`). A
Força do momento decide: um elixir de força ou um efeito que expira mudam a
capacidade no tick seguinte (`InventoryWorld::update`).

**Equipamento.** Cinco lugares: mão, cabeça, tronco, mãos, pés. Equipar troca
o que estava no lugar; a mesma ação sobre algo equipado o tira. Os
modificadores de uma peça chegam ao combatente como efeitos do RPG Core com a
marca `rpg::kEffectWorn`, um grupo por lugar, escritos só por `agi::inventory`.
Um efeito vestido **não** termina com a morte nem com `RpgWorld::reset`, não é
anulado por `dispel` e pode ser posto num morto; só quem o pôs o tira. A base
do combatente continua com um único escritor (a progressão).

**Arma.** A arma na mão é um item. A definição diz o tipo de dano, a fração do
dano da regra (`CombatRules::lightDamage`/`heavyDamage`) e a fração do custo de
stamina, e qual artefato ela é, se for. A lâmina de aço é ×1, cortante: o
golpe da v0.6. Sem nada na mão o golpe é de punho (contundente, ×0,35 do dano,
×0,7 do custo) e o corte de energia é recusado. As quatro espadas da v0.6 são
itens que o personagem de bancada já carrega; as três de artefato são
*vinculadas* (`kItemBound`): não podem ser largadas.

| Arma | Dano | Tipo | Stamina | Peso |
| --- | --- | --- | --- | --- |
| Lâmina de aço (e os três artefatos) | ×1,00 | cortante | ×1,00 | 3,0 kg |
| Machado de ferro | ×1,30 | cortante | ×1,35 | 4,5 kg |
| Maça de ferro | ×1,20 | contundente | ×1,25 | 5,0 kg |
| Adaga | ×0,65 | perfurante | ×0,55 | 0,8 kg |
| Espada antiga (Legado) | ×1,10 | cortante | ×1,00 | 3,2 kg |

**Armadura** é a defesa física do RPG Core (dano físico × 100 / (100 + defesa)).
**Ela só age em dano físico** (corte, perfuração, contusão). No vilarejo, os
emissores disparam corte de energia (arcano), fogo, gelo e raio: contra eles a
defesa física não muda nada, e só queda e objeto arremessado são físicos. Por
isso a tela de inventário mostra a defesa total e a fração de um golpe físico
que ela tira (`RpgWorld::physicalFactor`), e o laboratório tem *Receber golpe
físico de teste* (30 de corte, que diz quanto passou). Uma bota sozinha (+6)
tira 6%; o conjunto de ferro (110) tira 52%.

**Decisão do responsável (2026-11-29):** a defesa física fica separada das
resistências mágicas. Armadura convencional protege de dano físico;
resistência mágica é propriedade específica de um material, de um encantamento
ou de um equipamento (como o manto rúnico), nunca consequência da defesa
física. Uma integração mais profunda dos equipamentos com Elements
(propriedades térmicas, elétricas e de material) é direção futura e **não**
faz parte desta entrega.

| Peça | Lugar | Efeito | Peso |
| --- | --- | --- | --- |
| Gorro de couro / Elmo de ferro | cabeça | defesa +8 / +22 | 0,6 / 2,5 kg |
| Gibão de couro | tronco | defesa +28 | 3,5 kg |
| Couraça de ferro | tronco | defesa +70, velocidade −6% | 14 kg |
| Manto de lã rúnica | tronco | defesa +6, resistência a frio +40%, arcana +15% | 2,0 kg |
| Manoplas de ferro | mãos | defesa +12 | 1,8 kg |
| Botas de couro | pés | defesa +6, velocidade +4% | 1,2 kg |

**Consumíveis.** Usar gasta um e age na hora: poção de vida +50, de mana +60,
tônico de fôlego +70 de stamina, pão +12 de vida e +25 de stamina, elixir de
força +6 de Força por 60 s (um efeito temporário comum, que não acumula). O
que não devolveria nada e não tem efeito **não é gasto**. Mortos não usam nada.

**Itens no mundo.** Um objeto dinâmico do `.scene` chamado `item_<chave>`,
`item_<chave>_<n>` ou `item_<chave>_x<quantidade>_<n>` é um item no chão; a
chave nomeia uma definição em `sandbox/src/arcana/InventoryContent.cpp`. O
corpo pesa o que o item pesa (mínimo 0,5 kg), cai, é empurrado e pode ser
segurado e arremessado por telecinese. Pegar remove o corpo; largar cria um à
frente do jogador, com o modelo que a definição nomeia. Recarregar o cenário
repõe os itens do `.scene` e **não** mexe no que o personagem carrega.

**Persistência.** `InventoryWorld::save`/`restore`: o que o portador carrega,
veste e sabe (mágica `AGIV`, versão 1, FNV-1a). A restauração valida tudo antes
de tocar em qualquer coisa; uma coisa fica num lugar só (o que o save diz que
é carregado deixa de estar no chão). Não é um save do jogo: o que está no mundo
não entra. No laboratório, *Salvar/Carregar progressão e inventário* grava
`build/saves/village_inventory.agisave` ao lado do arquivo de progressão.

## Legados (IDEA-0025): só a fundação

A definição pode ter até 16 **fatos** (autoria, origem, história, nome,
propriedades). Ninguém os conhece ao olhar: a descrição observável é outro
campo. Cada modificador pode pender de um fato, de duas maneiras: **passivo**
(age sempre; só aparece na descrição quando o fato é conhecido) ou **latente**
(só age depois de conhecido). Um fato pode **corrigir** outro: conhecidos os
dois, só o novo é apresentado. Um fato do tipo *nome* troca o nome mostrado.

`InventoryWorld::reveal(portador, item, fato)` é todo o contrato de que um
sistema de investigação vai precisar. O conhecimento é do portador e persiste:
continua lá quando o objeto é largado e recolhido. Não há especialistas,
diálogos, missões nem custo de identificação. Para experimentar, o laboratório
tem *Legados: estudar um objeto (bancada)*, que revela o próximo fato da
espada antiga (salão do Jarl): a descrição cresce, uma crença é corrigida, o
nome muda, e a última descoberta acorda uma propriedade (Vontade +4).

## Controles (jogo normal)

| Tecla | Faz |
| --- | --- |
| `E` | pega o item na mira (até 3,4 m); antes disso, usa a estação na mira ou arremessa o corpo seguro; senão empurra |
| `I` | inventário completo (categorias: tudo, armas, armaduras, consumíveis, diversos) |
| `X` | armas e artefatos (a mesma lista, só armas) |
| no menu: `Enter`, `E` ou clique | equipa, desequipa ou usa |
| no menu: `R` | larga um; `Shift+R` larga a pilha inteira |
| no menu: setas, roda | navegar; esquerda e direita trocam a categoria |
| `Esc`, ou a tecla que abriu | fecha |

Controle: direcional navega, `A` seleciona, `Y` larga. O tempo para com o menu
aberto; equipar, usar e largar valem em pausa e não avançam o relógio. O HUD
mostra a arma em mãos, o nome do item na mira com `E Pegar`, e
*Sobrecarregado* enquanto durar. Magia e combate não mudaram de tecla.

**Onde estão os itens** (21 no `nordic_village.scene`): seis logo depois do
spawn, dos dois lados da estrada sul; armas, armaduras de ferro, lingotes e a
bigorna diante da forja; consumíveis e uma bolsa de moedas ao sul da barraca
leste do mercado; a espada antiga e o manto rúnico no fundo do salão do Jarl.
O laboratório (`F10`) tem *Forja*, *Mercado*, *Receber kit de itens (bancada)*
e *Receber golpe físico de teste*.

## Performance (medição de uso, não orçamento)

Release, Ryzen 7 5800X. `InventoryWorld::update` 3 ns; `present` 25 ns (43
registros). Zero alocação por tick, por consulta e por frame de menu
(`agi_inventory_tests`, `agi_inventory_village_tests`, `agi_ui_tests`).

A busca do item na mira (um raycast e um sphereCast) custava mais que o resto
do tick ocioso: `agi_rpg_village_tests --bench` foi de ~11 µs para ~20,5 µs com
a busca a cada tick (três execuções intercaladas contra o build da v0.6.3.1).
Por isso ela roda a 20 Hz (`ArcanaGame::kItemScanPeriod`) e o comando de pegar
consulta de novo no próprio tick. O número depois da correção está no
[handoff](handoffs/v0.6.4.md). Não houve campanha A/B consolidada.

## Validação

- `agi_inventory_tests`: catálogo, pilhas, identidade, peso e carga,
  equipamento pelo RPG Core (morte, reset, combatente novo), consumíveis,
  itens soltos, Legados, save e restore, toda truncagem e todo bit trocado.
- `agi_inventory_village_tests`: o mesmo pelo jogo real no `.scene`
  (`--only scene|pickup|weapons|armour|consumables|drop|burden|legacy|persistence|physics|steady`,
  `--report`, `--bench`).
- `agi_ui_tests`: a página de inventário pelo caminho real de eventos, em seis
  tamanhos e três escalas, sem alocação.
- Capturas: `agi_village --smoke-frames 20 --pose 36 2.45 0 90 2 --ui-page
  inventory|armor|legacy|equipment --screenshot arq.bmp`; HUD com um item na
  mira: `--smoke-frames 90 --pose -2.2 0.05 -22.8 0 40 --ui-page pickup`.

**Só uma pessoa julga:** se os pesos, a capacidade e a lentidão do excesso são
bons de jogar; se as armas se sentem diferentes; se a lista e os controles são
confortáveis; a leitura dos itens no chão em movimento.
