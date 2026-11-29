# v0.6.1 — RPG Core

Fundação sistêmica de RPG: combatentes, atributos, vida, mana, stamina,
efeitos temporários e um único caminho de dano, ligados à espada, à Arcana e à
física da [v0.6.0](V0_6_ARCANA_AND_COMBAT.md). Continuidade e validação:
[handoff v0.6.1](handoffs/v0.6.1.md); números e capturas:
[evidência](releases/evidence/v0.6.1/README.md). Contratos completos estão nos
cabeçalhos (`engine/include/agi/rpg/RpgWorld.hpp`, `PhysicsWorld.hpp`,
`Arcana.hpp`, `SwordCombat.hpp`); em divergência, o cabeçalho vence.

**Nenhum valor aqui é balanceamento.** Atributos, fórmulas, custos e danos são
padrões experimentais para jogar e ajustar. Os sete atributos são uma proposta,
não cânone. Não há classes, níveis, experiência, inventário nem save.

## Como abrir

```powershell
cmake -S . -B build/v061 -G "Visual Studio 17 2022" -A x64
cmake --build build/v061 --config Release --parallel 1 -- /nr:false
.\build\v061\sandbox\Release\agi_village.exe      # da raiz do repositório; tecla 9 leva à área de Arcana
```

## Controles novos ou alterados (teclado e mouse)

Os da v0.6.0 continuam ([tabela](V0_6_ARCANA_AND_COMBAT.md#controles-teclado-e-mouse)).

| Ação | Tecla | Observação |
| --- | --- | --- |
| Ataque leve · forte | clique esquerdo · botão do meio ou `4` | custam stamina quando o golpe começa |
| Conjurar | `F` | custa mana quando a manifestação passa a existir |
| Correr | `Shift` | gasta stamina; a zero, só volta com 15 |
| Reiniciar a experimentação | `0` | revive e descansa todos, inclusive o jogador |
| **Bancada** (não é gameplay) | | |
| Curar 25 de vida | `F7` | derrotado não é curado |
| Restaurar vida, mana e stamina | `F8` | não ressuscita |
| Esgotar mana e stamina | `F9` | para sentir a recusa e a guarda sem stamina |
| Próximo conjunto de atributos | `N` | equilibrado → físico → arcano |
| Próximo efeito temporário de teste | `M` | 20 s, mágico (a espada de anulação o remove) |

Controle (gamepad): nada novo foi ligado; continua só nos gatilhos e sem teste
com controle físico. **Não há paridade com teclado e mouse.**

## Bancada (Círculo Rúnico, tecla `9`)

| Fixture | Onde | Como combatente |
| --- | --- | --- |
| `arcana_target_2` alvo comum | centro, ao norte do altar | 100 de vida |
| `arcana_target_1` alvo blindado | oeste do comum | defesa física 150: dano físico × 0,4 |
| `arcana_target_3` alvo protegido | leste do comum | resistência arcana 60% **por um efeito mágico**: a espada de anulação o remove |
| `arcana_target_4` alvo vulnerável | noroeste | resistência a corte −100%: corte em dobro |
| `arcana_target_5` alvo imune | noroeste, além do anterior | imune a dano arcano |
| `arcana_target_stool` banqueta | diante dos alvos | objeto comum: conta golpes, não tem vida |
| emissores (2) | 30 m ao sul | 60 de vida; ferem quem entra na raia; derrotados, param |
| caixas e barris | oeste e leste do altar | telecinese e impacto |

Sobre cada alvo: um marcador na cor do que ele é e a barra de vida. No canto
inferior esquerdo da vista: vida, mana e stamina, desenhadas a cada frame. O
painel `F1` traz os números, o alvo na mira, o último dano causado e recebido,
os efeitos ativos e a última mensagem.

## Regras

### Combatente e identidade

Um combatente é um registro em `rpg::RpgWorld` (`Combatant`), o mesmo para
jogador, alvo, emissor e futuros inimigos e NPCs: não há hierarquia de classes.
Identidade de runtime: `CombatantHandle` geracional (um handle de alguém
removido resolve para nada, mesmo se o índice for reutilizado). Não é
identidade de save.

**Número de ator.** `RpgWorld` emite um `ActorId` por combatente (e, a pedido,
para quem age sem ser combatente, como o levitador), contando para cima e
**nunca reutilizando**. É o mesmo número que a Arcana chama de `CasterId`: uma
manifestação deixada por alguém que já não existe aponta para ninguém, não
para quem veio depois. As constantes `kPlayerCaster` e afins da v0.6.0 saíram;
use `ArcanaGame::playerCaster()`.

**Corpo.** O vínculo com a física é explícito e opcional
(`RpgWorld::linkBody`): um combatente pode não ter corpo, ou ter vários (as
quatro esferas do personagem, `CharacterController::proxyBodies()`). Um corpo
sem vínculo é só um corpo: a caixa não precisa de vida para ser atingida.

**Atribuição.** Todo dano leva quem responde por ele agora (`instigator`), quem
o criou (`origin`), a causa, o tipo e o número de reflexões; o alvo guarda o
último em `Combatant::lastDamage`. Um corte refletido é golpe do refletor e
continua sendo corte do emissor.

### Atributos

Domínio `[0, 100]`; `10` é a referência (um adulto comum), onde os poderes
valem exatamente 1.

| Atributo | Consequência nesta versão |
| --- | --- |
| Força | poder dos golpes de espada (dano e impulso) |
| Vigor | stamina máxima e sua recuperação |
| Constituição | vida máxima e sua recuperação lenta |
| Inteligência | mana máxima e intensidade do que é conjurado (corte, telecinese) |
| Vontade | recuperação de mana e custo de sustentar um efeito |
| Destreza, Percepção | **candidatos declarados, sem regra**: nada os lê |

### Valor fundamental, efetivo e derivado

Tudo o que se pergunta a um combatente é um `Stat`. O valor fundamental
(`base`) nunca é escrito por um efeito. O efetivo é sempre recalculado do zero,
a partir da base e da lista inteira de efeitos, só quando algo que o alimenta
muda:

```
efetivo = clamp( (valor + Σ efeitos fixos) × clamp(1 + Σ efeitos percentuais, 0, 10), mínimo, máximo )
```

`valor` é a base (atributos) ou a fórmula abaixo mais o que o combatente tem de
inato (propriedades derivadas). Percentuais sobre a mesma propriedade **somam**,
não se multiplicam. Como nada parte do valor efetivo anterior, aplicar e
remover um efeito dez mil vezes devolve cada número bit a bit (teste).

| Propriedade | Fórmula (A = atributo efetivo) | Em A = 10 | Limites |
| --- | --- | ---: | --- |
| Vida máxima | `40 + 6 × Constituição` | 100 | 1 a 100.000 |
| Mana máxima | `40 + 6 × Inteligência` | 100 | idem |
| Stamina máxima | `40 + 6 × Vigor` | 100 | idem |
| Recuperação de vida | `0,1 × Constituição` por s | 1/s | 0 a 1.000 |
| Recuperação de mana | `2 + 0,3 × Vontade` por s | 5/s | idem |
| Recuperação de stamina | `10 + 1 × Vigor` por s | 20/s | idem |
| Poder físico | `1 + 0,03 × (Força − 10)` | 1 | 0,25 a 4 |
| Poder arcano | `1 + 0,03 × (Inteligência − 10)` | 1 | 0,25 a 4 |
| Custo de sustentação | `1 − 0,02 × (Vontade − 10)` | 1 | 0,4 a 1,6 |
| Defesa física | inato + efeitos (pontos) | 0 | 0 a 10.000 |
| Velocidade, salto | 1 (escala entregue ao personagem) | 1 | 0,1 a 8 |
| Resistência por tipo | inato + efeitos (fração) | 0 | −1 a 1, usada em `[−1; 0,9]` |

Todas lineares e limitadas: nos extremos do domínio (0 e 100 em tudo) cada
valor é finito e está dentro do seu limite (teste).

### Recursos

Vida, mana e stamina (o recurso; **Vigor** é o atributo que o alimenta).

- Sempre `0 ≤ atual ≤ máximo`. Quantias não finitas ou negativas não fazem nada.
- `spend` é tudo ou nada; `drain` tira o que houver e devolve quanto tirou
  (custo sustentado); `restore` devolve até o máximo.
- **Vida não é moeda:** só `applyDamage` a tira, então vida zero é sempre morte.
- **Máximo que muda:** o valor atual mantém a quantia e é limitado ao novo
  máximo. Aumentar o máximo não cura.
- **Recuperação:** cada recurso espera um tempo depois de gasto (vida: depois de
  ferida): 5 s, 1,5 s e 0,8 s. Passado o tempo, sobe à taxa da tabela. Num tick
  só conta a parte dele que vem depois da espera, então a quantia recuperada
  não depende do tamanho do tick: 60 de stamina gastos e 2,5 s depois dão 74,00
  a 30, 60, 120 e 240 Hz e com ticks irregulares (medido).
- Mortos não gastam, não recuperam e não são curados.

### Custos

| Ação | Custo | Quando |
| --- | ---: | --- |
| Ataque leve | 10 stamina | quando o golpe começa, uma vez |
| Ataque forte | 28 stamina | idem |
| Correr | 6 stamina/s | enquanto corre; a zero para, e volta com 15 |
| Bloquear | 1,2 stamina por ponto de dano detido | no impacto |
| Telecinese | 4 mana + `(2 + 6 × esforço)` mana/s × custo de sustentação | ao pegar; por tick enquanto segura |
| Campo gravitacional | 25 mana | quando o campo existe |
| Corte de energia | 12 mana | quando o corte sai da lâmina |
| Aprimoramento | 30 mana | quando existe |

`esforço` é a força pedida à telecinese sobre a força que ela tem
(`Manifestation::load`, de 0 a 1): segurar parado 16,6 kg custa 2,16 mana/s e
76,7 kg, 2,75 mana/s (medido). A descarga da espada de absorção gasta a carga,
não mana, e a carga nunca vira mana.

**Um comando lembrado não é um golpe aceito.** A espada pergunta se o golpe pode
ser pago no instante em que ele começaria, não quando a tecla foi apertada
(`SwordInput::*Allowed`). Se não pode, o comando é descartado ali, uma vez, com
mensagem e a barra do recurso piscando: recusa de jogo, não input perdido.

**Conjurar é uma transação:** confere-se que dá para pagar, conjura-se, e só se
paga se a manifestação existe. Um lançamento recusado (sem alvo, fora de
alcance, sem mana) não custa nada e não substitui nenhuma manifestação que já
existia. Fixtures (emissores, levitador) conjuram sem custo.

**Sem mana, a telecinese cede** no tick em que o custo não fecha
(`EndReason::Exhausted`). O que ela segurava volta a ser um corpo qualquer.

### Dano

Um só caminho, `RpgWorld::applyDamage`, nesta ordem:

1. **Validação:** alvo existente e vivo, componentes finitos e não negativos, e
   a identidade do golpe (abaixo).
2. **Ofensiva:** cada componente × intensidade da fonte; componentes físicos de
   um golpe de espada × poder físico de quem bate, lido na hora. O poder
   arcano entra na intensidade da manifestação quando ela é conjurada, e vai
   com ela (reflexão incluída).
3. **Defesa ativa** (se a guarda estava erguida e voltada para o ataque): cada
   tipo perde uma fração (`blockEfficiency`: corte e perfuração 0,8,
   contusão 0,5, arcano 0,75, elementais 0 até a v0.6.2), ao preço de
   1,2 stamina por ponto detido. **Sem stamina para tudo, detém só a fração que
   consegue pagar** e a guarda é relatada como rompida.
4. **Defesa física**, nos componentes físicos: `× 100 / (100 + defesa)`. Defesa
   100 corta à metade; nenhuma quantidade zera.
5. **Resistência** do tipo: `× (1 − R)`, R em `[−1; 0,9]`. Negativa é
   vulnerabilidade (no máximo o dobro). **Imunidade é um estado explícito**
   (um bit por tipo), não uma resistência que chegou a 1.
6. A soma sai da vida, nunca abaixo de zero.
7. Em zero, o alvo morre, uma vez.

Nenhuma etapa roda duas vezes e nada é aleatório. O resultado
(`DamageResult`: pedido, após ofensiva, bloqueado, mitigado, aplicado, vida,
stamina gasta, guarda rompida, morto) volta na própria chamada.

**Um golpe, um dano.** Cada pedido pode levar a identidade do golpe (`hitKey`:
quem bateu e o número do ataque; a série da manifestação; o corpo que atingiu).
Enquanto o alvo lembra dela (`hitWindow`), o mesmo golpe é recusado como
duplicado. É isso que faz um golpe contar uma vez num combatente de vários
corpos e uma caixa encostada não ferir a cada tick. Memória de 8 golpes por
combatente.

| Fonte | Dano base | Tipo |
| --- | ---: | --- |
| Ataque leve · forte · lâmina do golpe arcano | 12 · 30 · 8 | cortante |
| Corte de energia | 18 × intensidade | arcano |
| Corpo que atinge um combatente | pela energia (abaixo), até 80 | contundente |
| Queda do jogador | pela energia (abaixo), até 80 | contundente |

Perfurante, fogo, frio e elétrico existem como tipos (contrato para a v0.6.2);
nada os produz ainda.

### Dano por consequência física

Joules, N·s e pontos de vida são grandezas diferentes. A física só fornece
evidência; a conversão é uma regra de jogo explícita e limitada.

**Evidência** (`PhysicsWorld::impacts()`, novo): para um corpo com
`RigidBody::reportImpacts`, cada contato em que algum ponto fecha acima de
1 m/s é listado com, no centro da área de contato e **antes** da resposta do
solver: velocidade de fechamento ao longo da normal `v` (sem a gravidade do
próprio passo), massa efetiva `m_ef = 1 / (1/m_A + 1/m_B + termos de rotação)`
e a velocidade com que cada lado vinha. A energia `E = ½ · m_ef · v²` é a do
movimento **relativo** na normal, não a de um dos corpos: dois corpos andando
juntos não têm nenhuma. Ler isso não altera a simulação (hashes golden
intactos; mundo que escuta = mundo que não escuta, bit a bit).

**Conversão** (`rpg::ImpactDamage`): `dano = min(80, 0,005 × max(E − 60 J, 0))`.

| Caso (medido no vilarejo) | Dano |
| --- | ---: |
| Caixa de 16,6 kg a 12 m/s num alvo | 5,6 |
| Caixa de 76,7 kg a 12 m/s num alvo | 26,9 |
| Caixa de 16,6 kg arremessada por telecinese (17 m/s) num alvo a 9 m | 7,0 |
| Caixa de 76,5 kg caindo 3 m sobre o jogador | 10,2 |
| Queda do jogador de 12 m (pousa a 18,8 m/s) | 50,6 |

**Proteções:** só conta se o *outro* corpo vinha a pelo menos 2,5 m/s (andar ou
correr contra uma caixa não é ser atingido por ela); contato em repouso, pilha
e deslize nunca são listados; o mesmo corpo não fere o mesmo combatente de novo
em 0,35 s; abaixo de 60 J é esbarrão; nenhum impacto passa de 80.
**Atribuição:** o corpo responde por quem o arremessou, soltou ou golpeou nos
últimos 6 s; sem isso, o dano é de ninguém.

**Queda:** `E = ½ · m · (v² − 10²)` com a velocidade de pouso do
`CharacterController`, pela mesma regra. Um salto (5,8 m/s) e dois metros de
queda não ferem. Telecinese e campos gravitacionais não ferem por existirem:
ferem pelo que a física faz depois.

### Efeitos temporários

Um efeito modifica uma propriedade de um alvo: grupo (como o jogo o chama),
origem, propriedade, operação (fixo ou percentual), magnitude, duração.

- **Mesmo grupo, propriedade e operação no mesmo alvo:** `Replace` (o novo toma
  o lugar), `Refresh` (mantém a magnitude, recomeça a duração) ou `Stack`
  (outra instância até `maxStacks`; além disso, renova a mais antiga).
- **Expiração** no mesmo instante simulado em qualquer taxa de tick.
- **Anulação** (`RpgWorld::dispel`): encerra os efeitos marcados como mágicos.
  Não desfaz dano, cura nem movimento que eles já causaram.
- **Morte** encerra todos os efeitos do morto; nenhum pode ser posto nele.
- Até 256 efeitos; cheio, recusa sem alterar nada.

**O aprimoramento é uma coisa só.** Sua vida mágica continua sendo a
manifestação da Arcana (duração, anulação, absorção); suas influências são
três efeitos no jogador (velocidade +35%, salto +60%, poder físico +80%), e a
Arcana deixou de escrever os modificadores do personagem
(`ArcanaConfig::driveCharacterModifiers`). Encerrar um encerra o outro, nos
dois sentidos. A espada de anulação, erguida em guarda, tira do portador tudo
o que é mágico; a lâmina tira do que ela toca (o alvo protegido perde a
proteção).

Queimadura, congelamento, choque, umidade e lentidão cabem neste formato e
**não foram implementados**. Temperatura e condutividade são propriedades do
ambiente, não atributos de RPG.

### Morte e reinício

Vivo ou derrotado. O derrotado não toma dano, não morre de novo, não recupera,
não é curado, não ataca, não defende, não conjura e não se move. Com ele
encerram o que ele sustentava (telecinese) e o que estava nele
(aprimoramento, efeitos). **O que já foi lançado segue sem ele:** campo
gravitacional até expirar, corte em voo até o alcance. Nada do que ele já fez à
física é desfeito. Emissores não atiram em derrotados e, derrotados, não atiram.

`0` reinicia a experimentação: todos de pé e descansados, efeitos, carga e
contadores zerados, proteção do alvo protegido de volta; o jogador fica onde
está e mantém os atributos. Recarregar o cenário (`F5`) cria combatentes novos,
com handles e números novos.

### O que decide e o que só conta

A fila de eventos da Arcana é limitada e descarta o que não cabe. Na v0.6.0 a
carga da espada de absorção e a contagem de golpes saíam dela. Agora:

| O que decide (autoritativo) | De onde vem |
| --- | --- |
| Dano, morte, stamina de bloqueio | `RpgWorld::applyDamage` devolve na chamada |
| Custo pago ou recusado | `RpgWorld::spend` / `drain` devolvem na chamada |
| Carga absorvida pela lâmina | `ArtifactOutcome` de `ArcanaWorld::sweepArtifact` |
| Carga absorvida pela guarda | `ArcanaWorld::guardOutcome()` |
| Corte que alcançou algo | `ArcanaWorld::slashContacts()`: no máximo um por corte, com lugar reservado para todos |
| Golpe de lâmina | `SwordFighter::hits()` |
| Impacto físico | `PhysicsWorld::impacts()`: nunca descarta |

Eventos da Arcana e `Feedback` do jogo servem só para mensagem, efeito visual
e som. Com a fila de eventos **cheia em todos os 4.800 ticks** de um roteiro
(422.342 eventos descartados), carga, vida e stamina ficaram idênticas, tick a
tick, a uma execução em que todo evento foi lido, e houve uma morte em cada.

## Arquitetura

| Camada | Onde | Depende de |
| --- | --- | --- |
| RPG Core: combatentes, atributos, recursos, efeitos, dano | `engine/.../rpg/RpgWorld.{hpp,cpp}` | `core` e o tipo `BodyHandle` |
| Física: lista de impactos | `engine/.../physics/PhysicsWorld.{hpp,cpp}` | — |
| Combate: golpe permitido, número do ataque | `engine/.../combat/SwordCombat.{hpp,cpp}` | física |
| Arcana: resultados de `update()` | `engine/.../arcana/Arcana.{hpp,cpp}` | física, `CharacterController` |
| Jogo: custos, resolução de dano, morte, bancada | `sandbox/src/arcana/ArcanaGame.{hpp,cpp}` | os quatro acima |
| Feedback: barras, marcadores, explosões | `sandbox/src/arcana/ArcanaVisuals.cpp` | cena |

O RPG Core não conhece Arcana, espada, janela, renderer, input nem `.scene`;
Arcana e combate não o conhecem. O encontro é `ArcanaGame`, e só ele.

Por tick fixo: plataformas cinemáticas → `ArcanaGame::tick` →
`CharacterController::update` → `PhysicsWorld::stepFixed`. Dentro de
`ArcanaGame::tick`: (1) impactos e queda do passo anterior; (2) bancada e
reinício; (3) morte; (4) comandos e custos, espada, emissores,
`ArcanaWorld::update`; (5) resultados desse update viram dano e carga;
(6) `RpgWorld::update` e modificadores do personagem a partir dos atributos
efetivos.

## Limitações

- **Nenhum playtest humano**, nem desta entrega nem da v0.6.0. Custos, danos,
  tempos de recuperação e a legibilidade do HUD não foram avaliados por ninguém.
- O bloqueio reduz o dano pela stamina, mas o **empurrão** de um corte aparado
  continua os 25% da v0.6.0 mesmo com a guarda rompida. Não há quebra de
  postura nem animação.
- Só o jogador é alcançado por cortes como personagem (`CharacterLink` é um por
  `update`). Alvos e emissores são corpos estáticos.
- O impacto físico usa a energia no centro da área de contato: um objeto que
  bate de quina e gira transfere menos do que a conta de massa × velocidade
  sugere (caixa arremessada: 7,0 de 11,6 possíveis). Não há dano por
  esmagamento lento nem por corpo adormecido.
- A varredura da lâmina continua amostrada (até 48 passos por tick) e usa a
  pose do tick corrente; um comando lembrado por vez. Nenhum defeito de dano
  foi encontrado por causa disso.
- A memória de golpes guarda 8 fontes por combatente: com mais de 8 corpos
  atingindo o mesmo alvo em 0,35 s, a mais antiga pode ferir de novo.
- HUD: barras são caixas iluminadas a 30 cm da câmera (o renderer não tem 2D
  nem material sem luz); geometria mais próxima que isso as esconde. O painel
  de texto atualiza 5 vezes por segundo.
- Correr gasta stamina também fora de combate: é regra experimental e pode
  incomodar a exploração (`CombatRules::sprintCostsStamina` desliga).
- Custo: `RpgWorld::update` mede 19 ns por tick com 8 combatentes; a camada de
  Arcana e combate do executável mediu 12,5 a 13,3 µs contra 11,1 a 13,3 µs da
  v0.6.0 no mesmo dia (3 execuções alternadas; medição de uso, sem campanha).

## O que avaliar jogando

Se a recusa por stamina ou mana é lida como recusa e não como comando perdido;
custo do ataque forte e do bloqueio; se o emissor ameaça na medida certa
(6 cortes derrotam); tempo de recuperação de cada recurso; quanto a telecinese
dura; se arremessar algo pesado vale o esforço; se correr gastando stamina
atrapalha; se as barras e o painel bastam para entender o que aconteceu.
