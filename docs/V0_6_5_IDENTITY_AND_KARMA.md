# v0.6.5 — Identity & Karma

Estado: **implementado**, com playtest humano pendente. Versão declarada
`0.6.5`. Handoff: [v0.6.5](handoffs/v0.6.5.md). Direção de design: AGI
Knowlogy, IDEA-0021 (Identidade, karma e reputação): identidade, ações, karma e
reputação separados por pessoa ou grupo; testemunhas, rumores e evidência
decidem o que os NPCs sabem; nada de onisciência nem de barra moral única.

Todo nome, valor, lei e número deste documento é **experimental**: serve para
experimentar o sistema, não é conteúdo nem cânone. As pessoas do pátio social
são representações de bancada (caixas com um rosto), não personagens do jogo.

## O que existe

A fundação social do RPG: uma identidade persistente para personagens; um
registro objetivo do que aconteceu; testemunhas decididas por distância, campo
de visão, oclusão física e alcance de identificação; conhecimento próprio de
cada personagem, com fonte, confiança e crença atual; reputação individual e
coletiva que nasce só do que cada um sabe; leis locais separadas da moral;
rumores com origem, confiança, decaimento e limites; propriedade de itens com
roubo e devolução; ajuda e proteção reconhecidas; persistência de tudo isso; e
um pátio no vilarejo onde os nove cenários pedidos se jogam.

**Não existe:** IA de NPC (ninguém anda, conversa, foge ou ataca por conta
própria: as ações dos NPCs são da bancada), diálogos (as falas são uma frase
derivada do conhecimento), facções além de três grupos de exemplo, missões,
economia (multa é um número que ninguém cobra), agendas, simulação persistente
do mundo, percepção auditiva real (o contrato existe e está desligado), LLM.

## Sete coisas separadas

| Coisa | Onde | O que é |
| --- | --- | --- |
| Identidade | `identity::Registry`, por `CharacterId` | quem alguém é enquanto o jogo existir: tipo, nome, grupos, se está no mundo, o ator que o joga agora |
| Acontecimento | `social::Event`, por `EventId` | o que aconteceu de fato: tipo, autor, alvo ou dono, objeto, lugar, hora. Nunca muda por crença |
| Percepção | `SocialWorld::record` | quem pôde notar, decidido uma vez, quando o acontecimento é registrado |
| Conhecimento | `social::Knowledge`, por mente e acontecimento | como soube (viu, sofreu, ouviu, fez, contaram), quão certo está de que aconteceu, as versões sobre quem fez, com fontes |
| Crença | `Knowledge::belief` | o que a mente conclui das versões: confirmado, acredita, versões em conflito, não confirmado, autor desconhecido |
| Opinião | `social::Opinion`, por mente e pessoa | soma do que cada ato acreditado vale **para aquela mente** |
| Lei | `social::Jurisdiction`, por região | o que é crime ali e em que circunstâncias não é; julgado do acontecimento, nunca guardado nele |

E duas projeções: a **reputação coletiva** (`groupStanding`: média das
opiniões dos membros que têm alguma) e o que **a lei sabe** (`lawStanding`:
crimes que algum membro ativo da autoridade acredita que a pessoa cometeu,
verdade ou não). O **karma** (`tallyKarma`) é uma métrica experimental do
registro objetivo, para quem projeta: nenhuma mente, lei ou rumor a lê, e
ninguém no mundo a conhece.

## Identidade

`identity::CharacterId` (u64) é escolhido pelo jogo, salvo e nunca reutilizado.
`progression::CharacterId` passou a ser o mesmo tipo, e um portador de
inventário que é um personagem usa o mesmo número (`kPlayerHolder ==
kPlayerCharacter == 1`). O combatente (`rpg::CombatantHandle`), os corpos e o
número de ator (`rpg::ActorId`) são do momento: uma recarga os refaz e o
personagem continua. O registro guarda o ator atual de cada personagem
(`setActor`, `byActor`); como o RPG Core nunca reutiliza um número de ator, um
golpe é atribuído a quem o deu mesmo que o combatente já não exista.

Estado de vida: **ativo**; **morto** (`Deceased`: não percebe, não conta, não
aprende; o que sabia e o que se sabe dele ficam; a bancada revive); **removido**
(`Removed`: lápide; o id continua resolvendo, para que acontecimentos que o
nomeiam mantenham o sentido; o conhecimento e as opiniões dele são esquecidos;
nunca volta, nem por um save).

## Acontecimentos

| Tipo | Impacto moral (dano · propriedade · cuidado) | Notado a (× alcance de visão) | Som (m) | Soma ocorrências em |
| --- | --- | --- | --- | --- |
| Agressão | −1 · 0 · 0 | 1,0 | 15 | 10 s |
| Morte | −3 · 0 · 0 | 1,0 | 20 | — |
| Roubo | 0 · −1 · 0 | 0,7 (discreto) | 0 | — (regra própria) |
| Ajuda | 0 · 0 · +1 | 1,0 | 0 | 30 s |
| Proteção | 0 · 0 · +1,5 | 1,0 | 0 | 30 s |
| Dano à propriedade | 0 · −0,6 · 0 | 1,0 | 12 | 15 s |
| Devolução | 0 · +0,8 · 0 | 1,0 | 0 | — |

Um jogo define os seus a partir de `kFirstCustomKind` (32). Duplicação: um
acontecimento com a mesma `key` é `Duplicate`; mais golpes do mesmo autor no
mesmo alvo dentro da janela são o mesmo acontecimento (`count`, `magnitude`
somados, e quem se virou nesse meio-tempo passa a ver); o mesmo objeto roubado
de novo por quem já o tinha roubado (largado e pego) é o mesmo roubo.
Circunstâncias: *combinado* (`kCircSanctioned`, dito por quem registra), e,
achadas no próprio registro, *legítima defesa* (o alvo agrediu o autor há menos
de 30 s) e *defesa de outro* (o alvo agredia um terceiro há menos de 30 s; o
jogo registra então uma Proteção desse terceiro). O registro tem limite
explícito (`maxEvents`, 4096): cheio, recusa com `Full` e conta
(`Stats::refusedFull`); nada é descartado em silêncio.

## Testemunhas

Quando um acontecimento é registrado (e só então: nada roda por tick), uma
`overlapSphere` da física em volta do lugar, com o raio do maior alcance de
visão (ou de audição) das mentes, acha os corpos candidatos; cada corpo é
ligado à sua mente por um índice ordenado. O alvo é sempre candidato (sente o
que lhe fazem). Para cada candidato ativo, em ordem de id:

1. **distância** ao lugar ≤ alcance de visão × visibilidade do tipo;
2. **campo de visão**: o lugar dentro do cone (110° por padrão);
3. **oclusão**: um `raycast` dos olhos ao lugar; vê se nada para antes (com
   35 cm de folga) ou se o que parou é parte do ato (corpos do autor, do alvo,
   do objeto);
4. **identificação**: viu, e o autor está a até o alcance de identificação ×
   (1 − ocultação), dentro do cone e com linha de visão até ele.

Resultado por candidato: viu e reconheceu, viu sem reconhecer, sofreu sem ver
quem, ouviu, longe demais, olhava para outro lado, vista bloqueada, fora do
mundo (`lastWitnesses`). **Audição** está preparada: `Perception::hearing`
multiplica o alcance sonoro do tipo; ouvir dá certeza 0,6, nenhum rosto, sem
oclusão nem acústica. No vilarejo é 0 (desligada).

## Conhecimento e crença

Cada mente guarda, por acontecimento, o quanto está certa de que ele aconteceu
(`happened`) e até 3 versões de quem fez (`Claim`), cada uma com seu apoio
(0..1), se é dos próprios olhos (`direct`) e as fontes de primeira mão em que
se apoia (até 4). Guarda também quem lhe contou (até 4) e a distância em
passos de uma fonte de primeira mão (`hops`). A crença deriva disso,
deterministicamente:

| Crença | Quando | Peso na opinião |
| --- | --- | --- |
| Confirmado | a versão mais forte é dos próprios olhos | 1 |
| Acredita | apoio ≥ 0,5 e ≥ 0,25 acima da segunda | o apoio |
| Versões em conflito | a segunda tem ≥ 0,2 e está a menos de 0,25 da primeira | 0 |
| Não confirmado | o resto | 0 |
| Autor desconhecido | nenhuma versão (viu sem reconhecer, sofreu pelas costas) | 0 |

Quem não percebeu nem ouviu falar não sabe e não pensa nada. Memória limitada
(`maxKnowledge`, 128 por mente): cheia, uma peça nova só entra no lugar de uma
mais fraca, e o que se viu nunca é empurrado por boato (`knowledgeEvicted`,
`knowledgeRefused`).

## Opinião (reputação individual)

O valor de um ato acreditado para a mente `m`:

```
simpatia  = 2                       se o ato foi contra m
          = 1 + afeição             afeição em [0, 1] pela pessoa afetada
          = 1 + 2 × afeição         afeição em [-1, 0): desprezo faz do mal um prazer
moral     = (valores.dano × impacto.dano × circunstância
           + valores.propriedade × impacto.propriedade
           + valores.cuidado × impacto.cuidado) × simpatia
legal     = −valores.lei × severidade da regra (× 0,5 para infração; 0 se lícito)
valor     = 25 × moral + 10 × legal
```

Circunstância: legítima defesa ×0,15, defesa de outro ×0,25, combinado ×0,1.
Afeição = opinião sobre a pessoa / 100 + 0,5 × lealdade por grupo em comum +
consideração entre grupos diferentes (`setGroupRegard`), limitada a [−1, 1]. A
opinião sobre alguém é a soma desses valores × peso da crença, sempre
recalculada na ordem do conhecimento: o mesmo estado dá o mesmo número, e um
save restaura exatamente o número salvo. Os `Values` (dano, propriedade,
cuidado, lei, lealdade) são o contrato que personalidades futuras vão
preencher. A HUD e as falas traduzem a opinião em hostil (≤ −40), desconfiado
(≤ −10), neutro, amistoso (≥ 10), grato (≥ 40).

## Lei do vilarejo (bancada)

| Ato | Veredito | Multa | Severidade | Lícito quando |
| --- | --- | --- | --- | --- |
| Agressão | crime | 40 | 1 | legítima defesa, defesa de outro, combinado, ou contra um fora da lei |
| Morte | crime | 300 | 3 | legítima defesa, ou contra um fora da lei |
| Roubo | crime | 60 | 1 | — |
| Dano à propriedade | infração | 15 | 0,5 | — |

Legalidade e moral são separadas: bater em Ulf é lícito e Ulf odeia; uma
agressão combinada é lícita e ainda pesa um pouco para quem a viu; o roubo
agrada a Ulf (lei −1). A guarda do Jarl é a autoridade: `lawStanding` soma o
que os membros dela acreditam, inclusive um erro (se a guarda acredita num
boato que culpa Bjorn, é Bjorn quem responde).

## Rumores

`tell(fala, ouve, acontecimento)` passa o que quem fala acredita: a certeza de
que aconteceu e a sua versão mais forte, cada uma × confiança de quem ouve em
quem fala (0,7 para um estranho, ±0,3 pela afeição, mínimo 0,2) × 0,8 por
passo. Recusas: além de 3 passos (`TooFar`); abaixo de 0,15 (`TooWeak`); quem
ouve está na origem da história (`Circular`, também em ciclos de três); o mesmo
falante de novo (`Duplicate`); a mesma fonte de primeira mão por outra boca
(`Echo`, nada se soma). Só uma fonte de primeira mão nova reforça
(`Reinforced`, por "ou" probabilístico). `share` conta até 8 peças em ordem de
acontecimento. `assertClaim` é afirmar algo, verdadeiro ou não: quem afirma é
a raiz da versão, e o que ele próprio sabe não muda; decidir mentir é de uma
mente futura. Rumores mudam conhecimento, nunca acontecimentos. Uma rodada de
conversas repetida converge: no vilarejo, da terceira rodada em diante nada
novo é contado.

## Propriedade

Posse é do inventário; propriedade é social (`social::Property`: objeto, dono,
quem o tomou sem direito, o roubo). Os objetos são `ItemId` (indivíduos mantêm
o id ao passar de mão em mão). `InventoryWorld::give` (novo) entrega um item a
outro portador mantendo a identidade; `restore` agora também tira de outro
portador um item que o save diz ser do jogador (uma coisa num lugar só). Pegar
um item com dono é roubo; devolvê-lo (E no dono) é Devolução, ligada ao roubo
que responde; golpear um item com dono é dano à propriedade. Pilhas que se
juntam às do jogador perdem o vínculo com o dono (só indivíduos têm dono no
pátio).

## Integração com o resto

Regras de domínio em `engine/src/identity` e `engine/src/social`; integração em
`sandbox/src/social/VillageSociety.cpp`; palavras em `SocialText.cpp`; ações
de bancada em `SocialBench.cpp`; conteúdo em `SocialContent.cpp`. O
`ArcanaGame` tem um `VillageSociety` e só o chama:

| Onde | Chamada | O que vira |
| --- | --- | --- |
| `ArcanaGame::bind` | `bind(corpos, jogador)` | pessoas do `.scene` viram combatentes (com matéria e impactos como os outros), mentes e portadores; donos dos itens |
| `ArcanaGame::tick` | `advance(dt, olho)` | o relógio social e onde o jogador olha; nada mais |
| `ArcanaGame::resolve` | `onDamage` | agressão ou morte entre pessoas (o jogador é uma), proteção de quem o golpeado agredia |
| `updateSword`, objeto sem vida | `onObjectStruck` | dano à propriedade |
| `takeAimedItem` | `beforeTake`, `onTaken` | roubo, registrado só se o item foi de fato pego |
| comando `interact` | `interact` | devolver, dar algo que cura (ajuda), ou ouvir uma fala |
| `resetExperiment` | `reset` | todos de pé, Hilda ferida de novo; o que se sabe fica |

Arcana (corte de energia, raios, objetos arremessados por telecinese) chega por
`resolve` como qualquer dano. A progressão não mudou: o personagem dela é o
mesmo `CharacterId`. A ordem por tick não mudou.

## O pátio social

A sudeste do planalto do santuário (laboratório: *Pátio social*, chega em
(56, −41) olhando para o sul). Oito pessoas, uma casa que esconde e as
mercadorias de Bjorn:

| Pessoa | Papel | Onde / olha para | Valores (dano, propr., cuidado, lei, lealdade) |
| --- | --- | --- | --- |
| Ingrid | guarda (autoridade) | (47, −50), para Leif | 1 · 1 · 0,8 · 1,2 · 0,8 |
| Leif | aldeão | (52, −47), norte | padrão 1 · 1 · 1 · 0,5 · 0,5 |
| Astrid | fala com todos | (55, −52), leste (vê pouco) | 0,8 · 0,8 · 1 · 0,4 · 0,6 |
| Ulf | fora da lei | (57, −45), para Leif | 0,4 · 0,2 · 0,3 · −1 · 1 |
| Bjorn | ferreiro, dono | (47, −58), para as mercadorias | 0,8 · 1,6 · 0,8 · 0,6 · 0,5 |
| Hilda | ferida (35 de vida) | (61, −46), norte | 1 · 0,8 · 1,4 · 0,5 · 0,5 |
| Sigrid | aldeã | (52, −56), leste, para a casa | padrão |
| Tove | aldeã | (66,5; −56), leste, de costas para o pátio | padrão |

Todos veem até 18 m e reconhecem até 10 m. Mercadorias de Bjorn: machado e
adaga diante dele, elmo de ferro atrás das costas.

## Controles e laboratório

No jogo normal, **`E` numa pessoa** (até 3,4 m) devolve o que é dela, dá algo
que cura a quem está ferido (abaixo de 70% da vida) ou ouve o que ela tem a
dizer; o HUD mostra nome, papel, vida e o que o `E` fará. Golpes, magia e
pegar itens funcionam como antes. Laboratório (`F10`):

| Linha | Faz |
| --- | --- |
| Pátio social: testemunhas e reputação | leva ao pátio |
| Estado social: quem sabe o quê | página com cada pessoa: opinião, o que sabe e como, o que a lei sabe, o último acontecimento e quem o percebeu, o karma experimental |
| Social: uma rodada de conversas (boatos) | cada par de `socialConversations()` conta o que sabe |
| Social: Ulf culpa outro pelo que você fez | Ulf afirma a Hilda, Sigrid e Ingrid que foi Bjorn (ou Leif) |
| Social: Ulf ataca Hilda / Ulf ataca você | um golpe de Ulf pelo caminho único de dano: algo de que proteger, ou contra o que se defender |
| Social: apagar o estado social | esquece acontecimentos, conhecimento e opiniões (donos continuam donos) |
| Salvar / Carregar progressão, inventário e estado social | `build/saves/village_social.agisave` ao lado dos outros dois |

A página social é da bancada: jogando, o jogador não saberia o que os outros
sabem. Captura: `agi_village --smoke-frames 150 --pose 52 2.45 -45.4 180 15
--ui-page social --screenshot arq.bmp` (golpeia Leif pelo botão real, depois
Ulf ataca Hilda, uma rodada de conversas, a mentira, a página); HUD com uma
pessoa na mira: mesma pose com `--ui-page pickup`.

## Os nove cenários

| | Como | O que se vê |
| --- | --- | --- |
| A | golpear Leif de frente | Leif, Ingrid e Ulf reconhecem; Bjorn vê sem reconhecer (12 m); Astrid, Hilda, Sigrid, Tove nada sabem; a guarda sabe de 1 crime (40) |
| B | golpear Tove por trás | ela sofreu sem ver quem; ninguém sabe que foi o jogador; ninguém pensa nada; "Alguém me atacou pelas costas" |
| C | o mesmo golpe | Sigrid e Astrid estavam no alcance e olhando: vista bloqueada pela casa |
| D | rodada de conversas depois de A | Astrid acredita (de Ingrid e Leif), e dela Hilda, Bjorn, Tove; boato pesa menos que o que se viu (Ingrid −47, Astrid −28) |
| E | Ulf culpa Bjorn | Ingrid continua confirmando o que viu; Hilda fica com versões em conflito e para de culpar alguém; Sigrid só ouviu de Ulf: não confirmado |
| F | um golpe em Leif | Ingrid −47, Leif −55, Ulf +12; vilarejo −51 (2 sabem), foras da lei +12 |
| G | pegar o machado diante de Bjorn, o elmo pelas costas dele | roubo visto por Bjorn (−86); o elmo, ninguém viu quem; devolver os dois (E em Bjorn): +42 |
| H | E em Hilda com uma poção | ela recupera 50 e fica grata (+70); Ulf ataca Hilda e o jogador golpeia Ulf: defesa de outro, lícito, Proteção registrada |
| I | salvar, apagar, carregar | o mesmo estado, byte a byte salvo o contador de ids; uma recarga do cenário mantém tudo |

Os números são do teste (`agi_social_village_tests --report`), com os valores acima.

## Persistência

`SocialWorld::save`/`restore` (mágica `AGIS`, versão 1, FNV-1a): relógio,
próximo id, estado de vida de cada personagem, acontecimentos, propriedade e o
conhecimento de cada mente (com as contribuições, para que as opiniões voltem
exatamente). Conteúdo (tipos, leis, mentes, valores, percepção) não entra.
Tudo é verificado antes de qualquer mudança; uma lápide não volta; os ids
emitidos depois de carregar são sempre novos. Não é um save do jogo: o
inventário dos NPCs e o que está no chão não entram (ver limitações).

## Performance (medição de uso, não orçamento)

Release, Ryzen 7 5800X. `record` com 7 mentes, consulta espacial e raios:
2,8 µs; golpe somado a uma agressão existente: 1,8 µs; `tell` recusado: 58 ns
(`agi_social_tests --bench`). Zero alocação em 6.000 ticks ociosos com
consultas e golpes somados (`agi_social_tests`), em 3.000 ticks no pátio
(`agi_social_village_tests`) e em 2.000 navegações da página social
(`agi_ui_tests`). Tick ocioso do jogo (`agi_rpg_village_tests --bench`, três
execuções alternadas com o executável da v0.6.4): 1,87 · 1,89 · 1,88 µs contra
1,84 · 1,85 · 1,84 µs; a diferença vem dos 8 combatentes novos
(`RpgWorld::update` de 31 para 45 ns). O mundo social só soma um relógio por
tick. Oportunidades registradas no [backlog](PERFORMANCE_BACKLOG.md) (P30, P31).

## Validação

- `agi_social_tests`: identidade, validação de acontecimentos, chaves, janelas,
  registro cheio, testemunhas (alcance, cone, oclusão, identificação, capuz,
  audição), ausência de onisciência, divergência de opinião, lei e moral,
  circunstâncias, rumores (decaimento, duplicado, circular, ciclo de três, eco,
  reforço, cadeia máxima, convergência, contradição, mentira contra o que se
  viu, engano em que a lei acredita), propriedade e karma, limites de memória,
  save, 894 truncagens e 2.682 bits trocados recusados, regime sem alocação.
- `agi_social_village_tests`: os cenários A a I pelo jogo real, morte e
  reinício, recarga do cenário, ticks ociosos
  (`--only scene|witnessed|unwitnessed|rumour|contradiction|divergence|theft|help|death|persistence|steady`,
  `--report`, `--bench`).
- `agi_inventory_tests`: `give` e a restauração entre portadores.
- `agi_ui_tests`: a página social em 6 tamanhos × 3 escalas, sem alocação.

**Só uma pessoa julga:** se o que cada um sabe parece justo jogando, se os
números de opinião e confiança dão reações críveis, se as falas ajudam, se o
pátio é legível, se o `E` contextual é confortável.
