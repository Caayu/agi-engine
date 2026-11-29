# v0.6 — Arcana & Combat Foundation

Primeira fundação jogável de magia sistêmica e combate. Continuidade e
validação: [handoff v0.6.0](handoffs/v0.6.0.md); números e capturas:
[evidência](releases/evidence/v0.6.0/README.md). Contratos completos estão nos
cabeçalhos (`engine/include/agi/arcana/Arcana.hpp`,
`engine/include/agi/combat/SwordCombat.hpp`); em divergência, o cabeçalho vence.

> **Atualização `v0.6.1` (2026-11-28):** vida, dano, custos de stamina e mana,
> resistências e derrota entraram com o [RPG Core](V0_6_1_RPG_CORE.md). O que
> este documento diz das manifestações, da espada e dos artefatos continua
> valendo; o item "não há vida, dano, custo" das limitações é o retrato da
> v0.6.0. As constantes `kPlayerCaster` e afins saíram: o número de conjurador
> vem de `rpg::RpgWorld` (`ArcanaGame::playerCaster()`).

**Nenhum valor aqui é balanceamento.** Forças, tempos, alcances e capacidades
são padrões experimentais para jogar e ajustar. Nomes de habilidades e espadas
são internos e provisórios; nenhuma mitologia foi definida.

## Como abrir

```powershell
cmake -S . -B build/v060 -G "Visual Studio 17 2022" -A x64
cmake --build build/v060 --config Release --parallel 1 -- /nr:false
.\build\v060\sandbox\Release\agi_village.exe      # da raiz do repositório; tecla 9 leva à área de Arcana
```

## Controles (teclado e mouse)

| Ação | Tecla |
| --- | --- |
| Ataque leve · ataque forte · defesa | clique esquerdo · botão do meio ou `4` · clique direito (segurar) |
| Trocar de espada (aço, anulação, reflexão, absorção) | `X` |
| Trocar de habilidade (telecinese, campo gravitacional, corte de energia, aprimoramento) | `Tab` |
| Tipo de campo (reduzida, aumentada, zero, invertida, redirecionada, atração, repulsão) | `Z` |
| Conjurar a habilidade selecionada (telecinese: pegar e soltar) | `F` |
| Encerrar o efeito da habilidade selecionada | `H` |
| Objeto seguro: distância · girar · arremessar | roda do mouse · setas · `E` |
| Reiniciar a experimentação (o jogador fica onde está) | `0` |
| Recarregar o cenário | `F5` / `Backspace` |
| Painel de controles | `F1` |

Mudaram em relação à v0.5.3: os botões do mouse passaram a ser a espada
(empurrar ficou só no `E`, criar barril só no `1`) e o impulso de teste foi de
`F` para `L`. Controle: só os gatilhos (direito ataca, esquerdo defende); o
resto do conjunto é teclado e mouse, e nada disso foi testado com controle físico.

## Área de experimentação (Círculo Rúnico, tecla `9`)

Objetos do `assets/village/nordic_village.scene`, achados pelo nome:

| O quê | Onde | Para quê |
| --- | --- | --- |
| 3 caixas pequenas (16,5 kg), parede de 6 caixas (76,5 kg cada) | oeste e sudoeste do altar | erguer, girar, arremessar contra a parede |
| 2 barris (318 kg), barril grande (621 kg) | leste do altar | resposta lenta; o grande só é arrastado |
| 3 pedras-alvo e uma banqueta | norte do altar | golpes contados; a banqueta é lançada |
| Levitador e sua caixa suspensa | nordeste | telecinese de outro conjurador, para anular ou absorver |
| 2 lajes | noroeste e na raia do emissor | barreiras: arremessos e cortes param nelas |
| 2 emissores com raias no chão | 30 m ao sul do círculo | disparam um corte em quem entra na raia; o segundo é *lacrado* (só a anulação o encerra) |

## Regras

**Manifestação.** Toda magia ativa é um registro em `ArcanaWorld`, com
identidade geracional, conjurador de origem, responsável atual, intensidade,
duração, energia e elegibilidade (anulável, refletível, absorvível). Enquanto
existe, age sobre a simulação; quando termina, para de agir no mesmo tick.
Terminar nunca desfaz o que já aconteceu: o que foi arremessado continua
voando, o que caiu fica onde caiu.

**Telecinese.** Mola criticamente amortecida entre o corpo e o ponto de
sustentação (a mira, à distância escolhida), com ganhos implícitos: estável em
qualquer frequência e tick. Limitada em força (6.000 N), torque e velocidade de
transporte; a velocidade cai com a massa (o que sobra da força depois do peso
precisa conseguir frear), então nada passa do ponto. O corpo continua sendo um
corpo: colide, empurra e é empurrado. Uma sustentação por conjurador e por
corpo; o vínculo rompe além de 17,5 m.

**Campos gravitacionais.** Esferas de 4 m por 14 s, até três por conjurador (o
mais antigo é substituído). Um corpo, ou o personagem, está num campo enquanto
seu centro está dentro dele. Regra de sobreposição, recalculada do zero a cada
tick: entre os campos *direcionais* que o contêm, vale o conjurado por último
(substitui a gravidade do mundo); todo campo de *atração* ou *repulsão* que o
contém soma sua aceleração, até 60 m/s². Sair de todos os campos, ou o fim
deles, devolve a gravidade do mundo na hora.

**Corte de energia.** Sai da lâmina quando a janela ativa do golpe arcano abre
(0,08 s depois do comando). Voa a 24 m/s por 28 m, movido por *shape cast*:
para no primeiro corpo (empurra os dinâmicos, termina nos estáticos) ou
personagem, em qualquer taxa de tick.

**Aprimoramento físico.** 10 s de velocidade ×1,35, salto ×1,6 e golpes ×1,8.
Os valores do personagem nunca são multiplicados: a cada tick os modificadores
saem da manifestação ativa, e sem ela são a identidade. Conjurar de novo
substitui, não acumula.

**Espada.** Leve 0,10 + 0,12 + 0,24 s (preparação, janela ativa,
recuperação); forte 0,30 + 0,16 + 0,44 s e três vezes o impulso. Um comando
dado com a espada ocupada é lembrado e começa no primeiro instante permitido
(encadeia depois de 0,10 s de recuperação do leve); só é descartado se passarem
0,35 s. A defesa interrompe a recuperação (a do forte, depois de 0,14 s). Na
janela ativa a lâmina é varrida pelo arco, cada corpo é atingido uma vez por
golpe e nada é atingido através de parede. Defender com qualquer espada apara
um corte vindo de frente (passa 25% do empurrão).

**Artefatos** (o contato é o golpe da lâmina, ou a defesa):

| Espada | O que faz | Em quê |
| --- | --- | --- |
| Anulação | encerra a manifestação | corte tocado pela lâmina ou aparado; campo cujo *núcleo* a lâmina alcança; telecinese cujo corpo a lâmina toca; aprimoramento do próprio portador, ao erguer a defesa |
| Reflexão | redireciona para onde o portador mira, mantendo a mesma manifestação sob nova responsabilidade | só cortes de energia; no máximo 3 vezes por corte, perdendo 10% a cada uma. Objeto arremessado por telecinese é física comum: não reflete |
| Absorção | encerra e guarda a energia (corte 25, campo 40, telecinese 15, aprimoramento 30) | o mesmo que a anulação, enquanto couber em 100. Sem espaço, recusa: a manifestação segue intacta e a defesa só apara |

*Descarga (experimento, fora do cânone):* com a espada de absorção e pelo menos
20 de carga, o ataque forte libera tudo num corte de intensidade
`1 + 2 × carga / 100`. `ArcanaGameConfig::allowDischarge` desliga.

## Arquitetura

| Camada | Onde | Depende de |
| --- | --- | --- |
| Arcana: manifestações, regras, artefatos, eventos | `engine/.../arcana/Arcana.{hpp,cpp}` | física, `CharacterController` |
| Combate: fases da espada e varredura da lâmina | `engine/.../combat/SwordCombat.{hpp,cpp}` | física |
| Jogo: seleção, comandos, alvos, emissores, levitador, reinício | `sandbox/src/arcana/ArcanaGame.{hpp,cpp}` | Arcana, combate |
| Feedback: espada, sustentações, campos, cortes, impactos | `sandbox/src/arcana/ArcanaVisuals`, `sandbox/src/common/ShapeBatch` | cena |

Arcana e combate não se conhecem; nada nos três primeiros níveis conhece
janela, renderer ou dispositivo. Por tick fixo: `ArcanaGame::tick` (espada,
depois `ArcanaWorld::update`) → `CharacterController::update` →
`PhysicsWorld::stepFixed`. Comandos são consumidos por tick
(`InputMap::consumePress`), como o salto.

Apoios novos na engine: `RigidBody::gravityOverride` (gravidade local por
corpo, com os golden hashes intactos), `RigidBody::applyTorque` e
`CharacterModifiers`. Detalhes em [Arcana Readiness](ARCANA_READINESS.md).

## Limitações

- **Nenhum playtest humano.** A sensação de combate, de telecinese e de câmera
  não foi avaliada por ninguém.
- O personagem mantém `+Y` como "para cima": num campo invertido ele sobe e
  volta quando o campo acaba, sem andar no teto; no chão ele resiste à
  gravidade lateral (só é levado no ar). A câmera não acompanha a gravidade.
- O levitador não alcança sua caixa além de 14 m (um golpe forte pode levá-la
  mais longe); `0` devolve.
- Não há vida, dano, custo de conjuração nem recarga: o receptor de impacto só
  conta golpes. Isso é do RPG Core.
- Feedback visual é geometria temporária (cubos esticados), sem transparência;
  em terceira pessoa a espada fica pouco visível atrás do personagem.
- Corpo flutuando em gravidade zero adormece no ar quando para (backlog P17):
  desejado para levitação, mas um campo que mude a gravidade em menos de
  0,1 m/s² não o acorda.

## O que avaliar jogando

Peso e alcance dos dois ataques; a janela de encadeamento; se a defesa responde
a tempo contra os emissores; velocidade e amortecimento da telecinese com
caixas e barris; força do arremesso; raio, duração e intensidades dos campos;
legibilidade de cada efeito em primeira e terceira pessoa; a escolha das teclas.
