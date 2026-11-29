# v0.6.3 — Organic Progression

O personagem evolui pelo que pratica, aprende e adquire, sobre o
[RPG Core](V0_6_1_RPG_CORE.md), a [Arcana](V0_6_ARCANA_AND_COMBAT.md) e os
[Elements](V0_6_2_ELEMENTS.md). Continuidade e validação:
[handoff v0.6.3](handoffs/v0.6.3.md); números e capturas:
[evidência](releases/evidence/v0.6.3/README.md). O contrato completo está em
`engine/include/agi/progression/Progression.hpp`; em divergência, o cabeçalho
vence.

**Nenhum valor aqui é balanceamento.** Curvas, pesos, custos e limites são
padrões experimentais para jogar e ajustar. **Nenhum nome é cânone:** as
estações, as técnicas novas e as fontes são marcadores de bancada. Não há
professor, lugar, vestígio, demônio nem missão no jogo; as estações
representam *tipos de fonte*, não conteúdo que exista. Não há nível global,
classe nem escalonamento de inimigos.

## Como abrir

```powershell
cmake -S . -B build/v063 -G "Visual Studio 17 2022" -A x64
cmake --build build/v063 --config Release --parallel 1 -- /nr:false
.\build\v063\sandbox\Release\agi_village.exe      # da raiz do repositório; U leva à bancada de Progressão
```

## Controles novos (teclado)

Os das versões anteriores continuam como estavam.

| Ação | Tecla | Observação |
| --- | --- | --- |
| Ir à bancada de Progressão | `U` | quatro estações a leste do Círculo Rúnico |
| Usar a estação na mira | `J` | a menos de 5 m; aprende, treina ou adquire o que ela ainda tiver para o personagem |
| Trocar de habilidade | `Tab` | agora passa só pelo que o personagem **conhece** |
| Tipo da zona ancorada | `Z` | fogo ou frio, com a Zona ancorada selecionada (nas outras, continua trocando o tipo de campo) |
| **Bancada** (não é gameplay) | | |
| Próximo perfil de progressão | `O` | bancada → iniciante → experiente |
| Salvar a progressão em arquivo | `,` | `build/saves/village_progression.agisave`, ou `--progression-file ARQ` |
| Carregar a progressão | `.` | recusada por inteiro se o arquivo não servir |

`N` (conjunto de atributos) continua existindo: agora escreve a *origem* do
personagem, e o que ele desenvolveu fica por cima. `0` reinicia a
experimentação e **não** toca na progressão. Controle (gamepad): nada novo foi
ligado.

## Bancada de Progressão (tecla `U`)

Quatro pedras em `x = 61`, voltadas para oeste (`.scene`, seção 7d). Um
marcador gira sobre a que ainda tem algo a dar, fica apagado na que exige algo
antes e cinza na que se esgotou. A linha *Estação na mira* do painel `F1` diz o
que vem a seguir e o que falta.

| Estação (`.scene`) | Tipo de fonte | O que oferece, na ordem |
| --- | --- | --- |
| `progress_station_knowledge` | conhecimento | lições: campo gravitacional (exige Telecinese grau 1), aprimoramento, corte de energia (Espada grau 1), fogo, gelo, raio (Fogo grau 1), água, vento, **Singularidade** (exige conhecer o campo gravitacional), **princípio da economia de sustentação** (Telecinese grau 2) |
| `progress_station_training` | treinamento | *condicionamento*: Vontade +1 e mana máxima +5, até 5 vezes; a n-ésima exige `60 × n` pontos de prática conquistados |
| `progress_station_capacity` | capacidade | três parcelas, uma vez cada: mana máxima +15 |
| `progress_station_unique` | aquisição única | a capacidade *Ancoragem* e a técnica **Zona ancorada**, uma vez |

A estação dá a primeira das suas fontes que o personagem ainda pode adquirir.
Fonte esgotada, ou que só daria o que ele já tem, é pulada; se só restarem
fontes com requisito, ela diz qual é o primeiro que falta.

**Perfis (`O`).** Pontos de partida para comparar, não classes:

| Perfil | Atributos | Conhece | Prática e crescimento |
| --- | --- | --- | --- |
| bancada (padrão) | os do conjunto `N` (10 em tudo) | as nove habilidades da v0.6.0 à v0.6.2 | nada: é o personagem da v0.6.2 |
| iniciante | Força 11, Vigor 11, Inteligência 8, Vontade 8 (mana 88, arcano ×0,94) | só Telecinese | nada |
| experiente | os do conjunto `N`, mais Vontade +3, Inteligência +2, Força +1, Vigor +1 | as nove, Singularidade e o princípio | graus: Telecinese 4, Espada 4, Gravidade 3, Corte 3, Fogo 3, Atletismo 3, Aprimoramento 2, Frio 2, Eletricidade 2, Artefatos 2, Água 1, Vento 1; as três parcelas já adquiridas |

## O modelo: o que é estado e o que é derivado

O pedido distingue seis dimensões. Quatro coisas são estado por personagem
(`progression::CharacterState`), porque nenhuma delas pode ser deduzida das
outras; o resto é curva sobre elas.

| Dimensão | Representação | Por quê |
| --- | --- | --- |
| **Capacidade** (limites físicos e mágicos) | **estado**: valores permanentes dos próprios `rpg::Stat`, em duas parcelas, `origin` (de onde partiu) e `growth` (o que desenvolveu) | é o que o RPG Core já chama de atributo e de valor inato; uma escala nova concorreria com ele |
| **Proficiência** (eficiência pela prática) | **estado**: pontos de prática por perícia | só a história do que foi praticado a determina |
| **Conhecimento** (o que compreende) | **estado**: um bit por técnica ou princípio | aprende-se por fonte, não por repetição |
| **Desbloqueio** (o que antes não existia) | **estado**: um bit por capacidade, mais os usos de cada fonte | precisa de identidade para não ser dado duas vezes |
| **Controle** (precisão e estabilidade) | derivado: o grau da perícia (`levelForPoints`), lido como requisito de uso (`KnowledgeDef::minLevel`) e como fator de sustentação e de duração | um segundo número por perícia repetiria o primeiro |
| **Domínio** (desenvolvimento de uma técnica) | derivado: grau da perícia a que a técnica pertence, mais o que se conhece dela (princípios) | hoje cada disciplina tem uma ou duas técnicas; ver [limites](#simplificações-e-critérios) |

Não existe nível de personagem. Nenhuma fonte, lição ou técnica exige um.

### Identidade e autoridade

- **O personagem não é o combatente.** `progression::CharacterId` é um número
  escolhido pelo jogo (o jogador é `kPlayerCharacter = 1`), não um handle.
  Recarregar a cena ou reiniciar cria um `rpg::Combatant` novo; o jogo chama
  `ProgressionWorld::bind` e o combatente novo recebe os mesmos valores
  permanentes. Nada é concedido de novo no caminho.
- **A base tem um escritor.** Para o combatente vinculado, só a progressão
  escreve `Combatant::base` (`RpgWorld::setBases`), a partir de
  `origin + growth`. `RpgWorld` continua sendo a única autoridade sobre
  valores **efetivos**; a progressão nunca lê um deles. É isso que impede um
  efeito temporário de virar permanente.
- **Definições ficam à parte do estado** (`progression::Catalog`), nomeadas por
  `DefId` estável. O runtime genérico não conhece nenhum nome de conteúdo: o
  catálogo do vilarejo está em `sandbox/src/arcana/ProgressionContent.cpp`.

### Recursos máximos

| Situação | O que acontece com a quantia atual |
| --- | --- |
| O máximo cresce (parcela, treino, atributo pela prática) | **mantém a quantia**: mana 40 de 100 vira 40 de 115. Nada é restaurado; a recuperação normal segue no espaço novo |
| O máximo encolhe (origem menor, outro perfil) | limitada ao novo máximo; se ele voltar, nada é devolvido |
| Nasce um combatente (recarga, criação) | nasce descansado, nos máximos que o personagem tem |
| Reinício da experimentação (`0`) | todos descansados; é a regra da bancada desde a v0.6.1 |

Limites de crescimento permanente por tipo de `Stat`
(`ProgressionConfig::growthCap`): atributos +30 (e nunca acima de 100), vida,
mana e stamina máximas +300, recuperações +10/s, defesa física +200, poderes e
escalas +0,5, resistências +0,5. O custo de sustentação não cresce. Pedir além
do limite dá o que cabe e diz quanto deu.

## Prática

O jogo relata o que aconteceu (`PracticeReport`) e recebe a resposta na mesma
chamada (`PracticeAward`). O relato sai de resultado autoritativo do mesmo
tick, nunca de fila de eventos.

```text
pontos = esforço × peso do estágio × 10
         × fator de desafio × fator de repetição
         → limitado por ação → pesado pelo frescor
```

| Termo | Regra | Padrão |
| --- | --- | --- |
| **Estágio** | tentativa (aceita e paga), execução (rodou e não alcançou nada que importe), resultado (efeito confirmado pela simulação) | pesos `0`, `0`, `1`: só resultado é prática |
| **Esforço** | quanto foi feito; 1 é um uso efetivo comum; no máximo 4 por relato | ver tabela abaixo |
| **Desafio** | o pedido sobre o que o personagem consegue (1 no limite): `0,15 + 0,85 × desafio`, entre 0,15 e 1,25 | |
| **Repetição** | cada ação nova de um mesmo tipo (perícia, contexto) feita há pouco vale 0,85 da anterior, nunca menos de 0,30; a lembrança se desfaz com constante de 30 s | a mesma coisa de novo vale menos; variar e espaçar devolvem o valor |
| **Limite por ação** | uma conjuração, sustentação ou golpe dá no máximo 30 pontos, fique ativo o quanto ficar | identidade: serial da manifestação, número do ataque |
| **Frescor** | por perícia: 150 pontos valem inteiros; além disso cada ponto vale 0,25; voltam 1,5 por segundo | limita o ritmo, não proíbe treinar |

O que conta como prática em cada perícia, e de onde vem o dado:

| Perícia | Resultado que conta | Fonte autoritativa | Esforço · desafio |
| --- | --- | --- | --- |
| Telecinese | peso sustentado, por tick | `Manifestation::load` da sustentação | carga × dt · carga |
| | objeto arremessado que feriu alguém | `DamageResult` de impacto, atribuído a quem o moveu | dano ÷ 12 · 1 |
| Gravidade | massa acordada sob o campo, 0,25 s depois de conjurado e a cada segundo | `overlapSphere` do próprio campo | (0,4 na primeira leitura, 0,15 nas seguintes) × massa ÷ 200 × força do campo · massa ÷ 400 |
| Corte de energia | corte que feriu; corte que empurrou um objeto | `ArcanaWorld::slashContacts`, `DamageResult` | dano ÷ 12 · 1; objeto 0,5 · 0,5 |
| Fogo, Frio, Eletricidade, Água | projétil num alvo vivo; matéria alterada; água ou gelo no chão | `ArcanaWorld::elementContacts`, `ElementWorld::inspect`, `patchAt` | 1 · 1; 0,5 · 0,5; 0,3 · 0,3 |
| | calor, frio ou carga que feriram | `ElementWorld::exposures`, `electricHits` → `DamageResult` | dano ÷ 12 · 1 (uma ação por vítima) |
| Vento | corpos dinâmicos na coluna da rajada | `overlapCapsule` ao conjurar | 0,35 por corpo · massa ÷ 300 |
| Aprimoramento | o que o corpo faz enquanto dura: golpe que feriu, corrida, salto | os mesmos resultados de Espada e Atletismo | metade deles · 1 |
| Espada | golpe que tirou vida; objeto golpeado; golpe aparado | `SwordFighter::hits` → `DamageResult` (`applied`, `blocked`) | dano ÷ 12 · 1; objeto 0,5 · 0,5; bloqueado ÷ 12 · 1 |
| Artefatos de antimagia | manifestação alheia anulada, refletida ou absorvida; corte refletido ou descarga que feriu | `ArtifactOutcome` (`foreign`), `DamageResult` | 1,2 por manifestação · 1; a própria magia desfeita 0,3 · 0,3 |
| Atletismo | stamina realmente gasta correndo; salto | retorno de `RpgWorld::drain`; `CharacterEvents::jumped` | gasto ÷ 60 · 0,6; salto 0,1 · 0,6 |

O que **não** conta: conjurar no vazio, projétil em rocha nua, corte numa
parede, rajada que não move nada, campo sem nada dentro, golpe no ar, golpe em
alvo derrotado, golpe que não tirou vida. A conjuração é paga do mesmo jeito.

## Graus e o que eles mudam

Grau 0 a 10. Do grau `L` ao `L + 1`: `100 × 1,5^L` pontos (grau 1 aos 100,
2 aos 250, 3 aos 475, 5 aos 1.319, 10 aos 11.333).

Cada perícia melhora só o que faz sentido para ela (`AspectRule`):

| Perícia | Atributo que desenvolve | Por grau | Limite |
| --- | --- | --- | --- |
| Telecinese | Vontade | sustentação −5%, força +5% | 50%, 150% |
| Gravidade | Vontade | custo −4%, duração +6% | 60%, 160% |
| Aprimoramento | Constituição | custo −3%, duração +8% | 70%, 180% |
| Corte de energia | Inteligência | custo −4%, intensidade +3% | 60%, 130% |
| Fogo, Frio, Eletricidade, Vento | Inteligência | custo −4%, intensidade +3% | 60%, 130% |
| Água | Inteligência | custo −4% | 60% |
| Espada | Força | stamina dos golpes −3%, stamina da defesa −3% | 70%, 70% |
| Artefatos de antimagia | Vontade | capacidade da espada de absorção +8% | 180% |
| Atletismo | Vigor | stamina da corrida −4% | 60% |

**Nenhum custo se torna irrelevante:** no último grau de tudo, fogo ainda
custa 60% (8,4 de 14 de mana). O princípio da economia de sustentação soma
−10% à sustentação da telecinese, dentro do mesmo limite.

**Cada multiplicador entra uma vez, num lugar** (em `ArcanaGame`):

| Grandeza | Composição | Onde |
| --- | --- | --- |
| Intensidade conjurada | `ArcanePower` (atributo) × fator de intensidade (proficiência), entre 0,25 e 4 | `castIntensity` |
| Custo de conjurar | preço da regra × fator de custo | `abilityCost` |
| Sustentação da telecinese | pedido da sustentação × `SustainCost` (Vontade) × fator de sustentação | `sustainHold` |
| Dano de uma manifestação | regra × intensidade que ela carrega desde a conjuração | `resolveSlashContacts` (não reaplica atributo nem proficiência) |
| Preço da guarda | `blockStaminaPerDamage` × fator de sustentação da Espada | `DamageRequest::guardCostScale` |

A manifestação guarda a intensidade com que nasceu (seu retrato); subir de
grau não muda as que já existem.

**Atributos pela prática.** Metade dos pontos de cada perícia (um quarto, em
Artefatos) alimenta o atributo dela. O primeiro ponto custa 300, e cada um
seguinte 1,5 vez o anterior; no máximo 5 pontos por atributo por esse caminho.
Destreza e Percepção continuam sem regra e não crescem.

## Conhecer não é conseguir usar

Uma técnica passa por quatro perguntas, e a recusa diz qual falhou:

1. **Conhece?** Senão, nem entra na roda do `Tab`.
2. **Tem a capacidade única que ela exige?** (`KnowledgeDef::unlock`)
3. **Tem controle?** O grau mínimo da perícia (`minLevel`).
4. **A reserva comporta?** Custo acima do **máximo** de mana é falta de
   capacidade (descansar não resolve); acima só do que há agora é mana
   insuficiente.

| Técnica nova | Como se obtém | O que exige para usar | O que faz |
| --- | --- | --- | --- |
| Singularidade | lição | Gravidade grau 1; 130 de mana (124,8 no grau 1) | atração de 42 m/s² num raio de 6,5 m por 5 s (`castGravityField`, modo `Attract`) |
| Zona ancorada | fonte única | a capacidade *Ancoragem*; 32 de mana | zona de fogo ou de frio onde se mira, sem projétil, por 6 s (`castElementZone`) |

## Os quatro caminhos de aquisição de poder

A engine oferece o contrato; o conteúdo não existe.

| Direção criativa | Contrato técnico | Na bancada |
| --- | --- | --- |
| Ressonância Primordial | `SourceKind::Capacity`: parcela de capacidade permanente, usos limitados por personagem | estação de ressonância: três parcelas de mana máxima |
| Reconstrução da Essência | `SourceKind::Training`: várias vezes, com requisitos que crescem a cada uso (`requirePractice(pontos, porUso)`) | estação de treinamento: condicionamento |
| Vestígios das Entidades | `SourceKind::Unique`: capacidade com identidade estável, dada uma vez (`grantUnlock`); uma segunda fonte que dê a mesma responde *nada de novo* | estação do vestígio: Ancoragem |
| Compreensão das Leis | `SourceKind::Knowledge`: técnicas e princípios (`grantKnowledge`), com requisitos | estação de ensinamentos: dez lições |

Requisitos disponíveis: grau de uma perícia, valor **permanente** de um stat,
conhecer algo, ter uma capacidade, pontos de prática conquistados. Concessões:
crescimento permanente, conhecimento, desbloqueio, pontos de prática
ensinados (que não contam como prática conquistada).

## Artefatos de antimagia

Uma perícia própria, separada da magia convencional. **Nada mudou no que as
três espadas podem fazer:** elegibilidade, número de reflexões e regras de
absorção são os da v0.6.2. Conta como prática agir sobre a magia **de outro**;
desfazer a própria vale um décimo. A evolução demonstrada é uma só e
configurável: a espada de absorção comporta 8% mais por grau (100 → 180 no
grau 10). Custo narrativo da espada, drenagem, sintonia e pactos não existem.

## Persistência do estado de progressão

`ProgressionWorld::save` grava um personagem em bytes; `restore` valida tudo
antes de mudar qualquer coisa. **É o estado de progressão e só ele:** onde o
jogador está, o pátio, os alvos e o mundo não entram. Save do jogo continua
futuro (`v0.7.x`).

Formato (versão 1, little-endian, cerca de 500 bytes para o personagem do
vilarejo): assinatura `AGIP`, versão, id do personagem, prática total; por
stat, origem e crescimento; por atributo, medidor e pontos vindos da prática;
por perícia, pontos e frescor; listas de conhecimento, desbloqueios e usos de
fonte; soma FNV-1a de 64 bits. Definições vão pelo `DefId`, não pela posição:
o catálogo pode crescer e mudar de ordem.

Recusado, com o motivo (`RestoreStatus`): dados curtos, assinatura, versão ou
soma erradas, contagem que não bate, bytes sobrando, personagem 0, definição
desconhecida ou repetida, número não finito ou negativo, e qualquer valor que
este build não poderia ter escrito (crescimento além do limite, pontos além do
último grau, uso além do máximo da fonte). O jogo recusa também o save de
**outro personagem**. A soma detecta dano acidental; não é assinatura contra
adulteração.

Não é salvo, de propósito: ações em andamento e a lembrança de repetição
(são do momento). O frescor é salvo como está no instante.

## Repertório e seleção (contrato para o menu futuro)

Sem menu ainda. O que ele vai usar já existe:

- `ArcanaGame::repertoire()` devolve as onze habilidades em ordem de menu, cada
  uma como `AbilityEntry`: categoria (`AbilityCategory`: movimento e gravidade,
  corpo, armas, elementos), perícia e grau, se é conhecida, se a capacidade foi
  adquirida, se há controle, o custo de agora, se cabe na reserva máxima e na
  atual. São as mesmas respostas que conjurar dá.
- `PlayerCommands::selectAbility` seleciona direto pelo número (o caminho de um
  menu, de um favorito ou de um atalho); o que não se conhece é recusado.

Favoritos, atalhos configuráveis, navegação por controle e a decisão sobre
pausar ou desacelerar o tempo durante a seleção estão no
[roadmap](MASTER_ROADMAP.md) como proposta e questão em aberto.

## Simplificações e critérios

- **Resultado ou nada.** Execução sem efeito vale zero por padrão
  (`stageWeight`). É uma escolha dura e configurável; o custo dela é que um
  primeiro contato com uma habilidade só ensina se alcançar algo.
- **Dano como medida.** Em combate, o esforço é a vida realmente tirada. Um
  alvo vulnerável ensina mais por golpe do que um blindado; alvo que não
  revida vale o mesmo que um que revidaria (não há inimigos com IA).
- **Desafio só onde há medida física.** Telecinese (carga), gravidade e vento
  (massa) têm desafio real; nas outras é 1 para alvo vivo e fração fixa para
  objeto e chão.
- **Domínio por disciplina.** Duas técnicas da mesma perícia compartilham o
  grau. Um contador por técnica é uma extensão do formato, não foi feito.
- **Repetição por tipo de situação**, não por alvo: segurar dois caixotes
  iguais é a mesma coisa de novo. O tipo é uma classe grosseira (faixa de
  massa, elemento, o que foi atingido).
- **Treino parado é lento, não proibido.** Ficar em guarda diante do emissor
  rende prática de Espada a cada corte aparado. O teto é o do frescor: 1,5
  ponto por segundo em regime (valor derivado das regras, não medido); nada o
  impede.
- **Ritmo de bancada.** O grau 1 vem em menos de um minuto de prática real
  (cerca de 40 s de jogo no experimento A); é rápido de propósito, para se ver o efeito.
- **Sem escalonamento.** Nada no jogo lê o grau do jogador para ajustar um
  alvo ou um emissor.

## Limites de armazenamento

| O quê | Limite | Quando enche |
| --- | --- | --- |
| Perícias, conhecimentos, desbloqueios, fontes | 32, 64, 64, 128 | `Catalog::add*` devolve `false` |
| Personagens | 256 | `createCharacter` devolve `false`; `restore` devolve `StoreFull` |
| Ações acompanhadas por personagem | 48 | a ação a mais não ganha nada e é contada (`ProgressionStats::actionsRefused`) |
| Tipos de situação lembrados | 24 | o mais antigo é esquecido |
| Campos do jogador acompanhados | 8 | o mais antigo deixa de ser lido |

## Experimentos, como validados

`agi_progression_village_tests --report` (Release; cada um joga o `ArcanaGame`
do executável no `.scene` real, por comandos). Os mesmos sete rodam pelo input
real em `agi_village --arcana-demo progress-a` a `progress-g`.

| | Experimento | Medido |
| --- | --- | --- |
| A | Prática significativa: o barril de 318 kg sustentado repetidas vezes | grau 1 de Telecinese após 5 sustentações (cerca de 40 s de jogo). A mesma sustentação passa de 5,12 para 4,72 mana/s (92,3%): força ×1,05 (carga 0,519 → 0,495) e sustentação ×0,95, cada uma uma vez |
| B | Repetição artificial | 30 fogos em rocha nua: 420 de mana, **0 ponto**. 10 fogos em alvos e madeira: 139 de mana, 111,7 pontos. 8 s segurando 16,5 kg: 0,54 ponto; 318 kg: 24,9. Oito golpes no mesmo alvo: 4,00 pelo primeiro, 1,40 pelo último |
| C | Conhecimento e capacidade | Singularidade aprendida na estação; recusada por falta de controle; após 5 campos, Gravidade grau 1; recusada por falta de capacidade (125 de mana, reserva máxima 100); três parcelas, reserva 145, descanso; conjurada por 124,8, 6 de 6 caixotes erguidos em 1,5 s |
| D | Desenvolvimento permanente | mana 40 de 100 → 40 de 145 com as três parcelas; treino recusado sem prática e concedido depois (Vontade 11, mana máxima 150). Com Força +8 temporária e aprimoramento ativos: Força permanente 10; depois de expirarem, de um reinício e de uma recarga: Vontade 11, mana máxima 150, Força 10 |
| E | Desbloqueio único | Ancoragem adquirida; vinte tentativas seguintes e uma depois de recarregar a cena: nada. A zona ancorada funciona: caixote a 328 °C em 3 s |
| F | Proficiência e custo | fogo: 14,00 de mana, intensidade 1,000 → 12,32, intensidade 1,155 (`ArcanePower` 1,06 × 1,09). Corte no alvo comum 18,00 → 20,80 de dano. Campo 14,0 → 16,52 s. Ataque leve 10 → 8,8 de stamina. Guarda: 13,5 detidos nos dois casos, por 16,20 → 14,26 de stamina |
| G | Persistência | 513 bytes; restaurado sobre um iniciante, depois de uma recarga e em outro jogo: o mesmo estado, e salvo de novo os mesmos bytes. Byte danificado, dados truncados, vazios e de outro personagem: recusados sem mudar nada |

## Roteiro de experimentação manual

1. `9` leva ao Círculo, com Telecinese selecionada. Vá ao barril a leste do
   altar, `F` para pegar, mire para cima e segure dez segundos. A linha
   *Último ganho* cresce e para em 30 (limite por ação). Solte, `0`, repita:
   por volta da quinta vez, **grau 1**; segure de novo e veja a mana cair mais
   devagar.
2. Mesmo lugar, o caixote pequeno: segure dez segundos. Quase nada.
3. `I` (fogo) e conjure dez vezes no chão de pedra: *execução: sem resultado*.
   Vá à área de Elementos (`5`) e conjure nos alvos: os pontos aparecem.
4. `U`, mire na primeira pedra, `J`: aprende a Singularidade. `Tab` até ela,
   `F`: falta controle. Pratique campos de gravidade sobre os caixotes do
   Círculo até o grau 1; `F` de novo: falta capacidade.
5. `U`, terceira pedra, `F9` (esvazia a mana), `J` três vezes: a reserva cresce
   e a mana não volta. `F8`, volte aos caixotes, `F`: Singularidade.
6. `U`, segunda pedra, `J`: treino (exige prática). `M` aplica um efeito
   temporário: compare *Capacidade* (permanente) com as barras.
7. `U`, quarta pedra, `J` duas vezes. `Tab` até a Zona ancorada, `Z` troca fogo
   e frio, `F` num caixote.
8. `O` duas vezes (experiente): o mesmo fogo custa 12,3 e sai mais forte. `X`
   até a espada de absorção: carga `0/116`.
9. `,` salva; `O` muda de perfil; `.` restaura.
