# v0.6.7C — reorientação gravitacional como magia

> **Errata de 2026-11-30 (decisão posterior, prevalece):** a gravidade lateral
> está **REPROVADA NA VALIDAÇÃO HUMANA — INVESTIGAÇÃO ADIADA** e congelada.
> Qualquer aprovação dela citada abaixo está invalidada. O texto fica como
> história. [Status](GRAVITY_LATERAL_STATUS.md).

Terceira unidade da `v0.6.7`. A gravidade própria do personagem, que a
[`v0.6.7B`](V0_6_7B_DIRECTIONAL_GRAVITY.md) entregou como capacidade da engine
e tecla de bancada, passa a ser uma **habilidade arcana**: manifestação,
custo, duração, encerramento voluntário e antimagia. **Implementada e
validada por testes; playtest humano não feito.** A versão no código continua
0.6.6. Estado: [handoff v0.6.7C](handoffs/v0.6.7C.md). Capturas e roteiro:
[evidence/v0.6.7C](releases/evidence/v0.6.7C/README.md).

## O que a magia é, e o que ela não é

A magia **escolhe uma gravidade**. Ela não move, não gira e não segura o
personagem: quem cai, gira, pousa, anda e combate é o controlador, pelas
regras da `v0.6.7B`, que não foram tocadas. Por isso não há nada de novo a
dizer sobre paredes, tetos, quinas ou a espada: valem as mesmas provas.

| Camada | Onde | O que faz |
| --- | --- | --- |
| Manifestação | `arcana::ManifestationKind::GravityShift`, `ArcanaWorld::castGravityShift` | Guarda uma direção e uma intensidade. Enquanto vive, `ArcanaWorld::update` escreve a gravidade própria do personagem do conjurador; quando acaba, retira o que escreveu |
| Habilidade | `Ability::Reorientation` em `ArcanaGame` | Acha a superfície na mira, cobra, conjura, sustenta, encerra, relata prática |
| Controlador | `CharacterController` (`v0.6.7B`) | Tudo o que acontece ao corpo |

## Regras

- **Conjurar** (`F` com a magia equipada). A superfície é o primeiro corpo
  estático ou cinemático na mira, até `reorientReach` (40 m). A gravidade do
  jogador passa a apontar contra a normal dela. Corpos dinâmicos não são
  superfície: a mira passa por eles.
- **Custo.** `reorientMana` (18) pago uma vez, quando a manifestação existe.
  `reorientManaPerSecond` (2 mana/s) enquanto durar. Os dois recebem os
  fatores que toda magia recebe (perícia de Gravidade, custo de sustentação
  do personagem).
- **Duração.** `reorientDuration` (30 s), alongada pela perícia de Gravidade.
  Zero: até ser encerrada ou faltar mana.
- **Conjurar de novo** para outra superfície, de onde estiver: paga de novo e
  **substitui** (um conjurador tem um "para baixo" só).
- **Encerrar** (`R` com a magia equipada), a qualquer momento, em qualquer
  superfície.
- **Recusas**, sempre sem custo e ditas na tela: nada firme na mira; a
  superfície mirada já é o chão que a gravidade atual dá; mana insuficiente;
  técnica desconhecida.
- **Prática.** Conjurar é uma tentativa; ficar de pé na superfície escolhida é
  o resultado, uma vez por reorientação (perícia de Gravidade).

Todos os números estão em `CombatRules` e `ArcanaGameConfig`
(`sandbox/src/arcana/ArcanaGame.hpp`) e em `ArcanaConfig` (`shiftEnergy`,
`maxShiftScale`). **O balanceamento é provisório**: são valores para
experimentar, não uma proposta de equilíbrio.

## Quando acaba

Por qualquer caminho, o efeito é o mesmo e é um só: a camada própria é
retirada e o personagem tem **a gravidade que resta** (a de um campo, se
estiver num, ou a do mundo), **de onde está e com a velocidade que tem**.
Nenhum caminho o reposiciona ou altera o momento dele.

| Como acaba | Motivo registrado |
| --- | --- |
| `R` | `Released` |
| O tempo | `Expired` |
| Falta de mana para o tick | `Exhausted` (com a recusa de mana na tela) |
| Outra reorientação do mesmo conjurador | `Replaced` |
| Espada de anulação erguida em guarda | `Nullified` |
| Espada de absorção erguida em guarda, com espaço | `Absorbed` (a espada ganha `shiftEnergy`, 30) |
| Derrota do jogador, reinício dos experimentos, recarga, teleporte do laboratório | `Released` ou `Reset` |

Medido: encerrada andando no teto, um tick depois o personagem está a menos
de 9 cm de onde o próprio movimento o levaria e com a mesma velocidade; o
maior deslocamento num tick em todos os encerramentos testados foi 13,9 cm (a
queda), nunca um salto.

## Antimagia

Usa os contratos que já existiam, sem regra nova:

- A reorientação é **carregada pelo personagem**, como o aprimoramento. Logo
  vale a regra do aprimoramento: **erguer em guarda** uma espada de antimagia
  retira o que está conjurado em quem a ergue
  (`ArcanaWorld::applyGuardToWielder`).
- **Nullifier**: encerra. **Absorber**: encerra e absorve a energia, se
  couber; se não couber, a manifestação fica exatamente como estava (regra
  existente). **Reflector**: nada, porque só o que viaja pode ser devolvido
  (regra existente). Espada comum: nada.
- Uma lâmina passando pelo corpo de quem está reorientado **não** a alcança,
  como não alcança um aprimoramento. Não há no jogo quem empunhe antimagia
  contra o jogador; quando houver, a regra a decidir é a do aprimoramento
  também.
- Retirada num tick, a reorientação não é sentida nesse tick (a guarda é
  aplicada antes da gravidade).

## Campos regionais e manifestações concorrentes

- A gravidade própria **vence** a de qualquer campo para quem a carrega, e só
  para ele: os corpos do campo continuam sob o campo.
- O campo continua valendo por baixo. Encerrada a reorientação dentro de um
  campo invertido, o personagem vai para o teto, não para o chão.
- Um campo conjurado durante a reorientação não muda nada para quem está
  reorientado e é sentido quando ela acaba.
- Reorientação e campo do mesmo jogador vivem juntos; `R` encerra a técnica
  equipada, não a outra.
- A de outro conjurador não é a deste personagem.
- **Bancada e magia nunca escrevem ao mesmo tempo.** `G`, `N`, `J` e a
  sequência da bancada encerram a magia antes de agir; conjurar a magia
  solta a bancada; `H` devolve a gravidade do mundo, de quem quer que a
  tivesse mudado. `ArcanaWorld` só retira a gravidade própria que ele mesmo
  escreveu (o valor é comparado).

## Onde se joga

- **Menu de magia** (`M`), categoria *Gravidade*: *Reorientação
  gravitacional*, com custo, duração e alcance lidos do jogo. Pode ser
  favorita e atalho como as outras.
- **Bancada de gravidade** (`F10`, primeira linha): chegar lá **equipa a
  Reorientação**. O salão fechado da `v0.6.7B` é a bancada: seis faces,
  rampas, pilar, degrau, alvos no chão, na parede e no teto.
- O HUD mostra *Reorientação · tempo restante* e a linha de gravidade; a
  superfície escolhida ganha uma marca enquanto a magia vive.
- `G`/`H`/`N`/`J` continuam como **versão de bancada, sem custo**, para
  comparar.
- O `Tab` histórico (`--arcana-demo`) percorre as onze técnicas anteriores e
  não chega nesta: os roteiros antigos contam passos de `Tab`.

## Resultados

`agi_gravity_shift_tests --report` e `agi_reorientation_village_tests
--report` (Release):

| Cenário | Medido |
| --- | --- |
| Conjuração para a parede | de pé nela em 89 ticks (0,74 s) na sala de 10 m; no pátio do teste do jogo, 0,833 s |
| Custo | 18,0 de mana uma vez; 4,00 de mana em 2 s de pé na parede (2,00 mana/s) |
| Entradas inválidas (sem conjurador, direção nula, NaN, infinito, escala negativa ou acima do teto, duração NaN, intensidade nula) | todas recusadas; nada conjurado, nada sentido |
| Conjurar correndo e no alto de um salto | a velocidade que tinha continua (diferença de um tick de gravidade) |
| Encerrar andando no teto e na parede | sem deslocamento além do próprio movimento; cai e fica de pé |
| Duração de 1, 2 e 3 s | acaba no tick certo |
| Mana esgotada | cede sozinha, com a recusa na tela |
| Nullifier e Absorber em guarda | encerram; o Absorber ganha 30 de carga; cheio, não encerra |
| Reflector, espada comum, lâmina varrida pelo corpo | não encerram |
| Campo invertido por baixo | a reorientação vence para o portador; o caixote do campo fica no teto; encerrada, o portador vai para o teto |
| Outro conjurador | não afeta este personagem |
| Ataque pedido durante a queda e o giro | executado; stamina paga; o golpe termina |
| 60 / 120 / 240 Hz | mesmo custo (18,03 / 18,02 / 18,01); de pé no mesmo instante (0,833 s nos três) |
| `agi_village --ui-check`, teclas reais | `F` conjura e cobra; de pé na parede; sustentar custa; `R` devolve; sem mana, recusa sem custo |

A locomoção e a espada não mudaram: os testes da `v0.6.7B` e o gate da
lâmina passam como estavam.

## Performance

Benchmark curto, proporcional: o tick ocioso do jogo no vilarejo
(`agi_rpg_village_tests --bench`, preset `bench`, 7 processos por variante,
intercalados, base duas vezes): base 2.366 e 2.376 ns, nova 2.349 ns. Sem
diferença. A manifestação custa uma busca por conjurador por tick
(`ArcanaWorld::find`) enquanto existe um personagem ligado.

## Limitações

- **Balanceamento provisório**, todo ele.
- **Antimagia de terceiros** não alcança a reorientação (regra herdada do
  aprimoramento); só o próprio portador a retira com a guarda.
- **A superfície precisa de um raio até ela.** Não há pré-visualização da
  face mirada antes de conjurar; a marca aparece depois.
- **Mirar o próprio chão é recusado**; não existe "gravidade mais forte para
  baixo" nesta magia. A intensidade é fixa (`reorientScale`, 1 g).
- **Sem variantes** no menu (uma só técnica).
- **A magia vence campos radiais por inteiro** (limite da `v0.6.7B`,
  mantido).
- **A lista de favoritos tem 18 lugares** e há 19 técnicas: o formato salvo
  (`AGI_UI 1`) não foi mudado.
- **Sem gamepad** dedicado: usa o botão de conjurar que já existe.
- Tudo o que a `v0.6.7B` lista como limite do controlador continua valendo
  (sem espaço para girar, quina convexa, terceira pessoa).

## Contratos que mudaram

- `ManifestationKind` tem um oitavo tipo; `kManifestationKindCount` é 8.
- `Ability` tem um décimo segundo valor; `kAbilityTotal` é 12 e
  `kAbilityCycle` (11) é o que `nextAbility` percorre.
- O catálogo de progressão tem um décimo terceiro saber
  (`knowledge::Reorientation`); os perfis *bancada* e *experiente* o conhecem.
- **Um teste existente teve três números atualizados**
  (`ProgressionVillageTests.cpp`): contava 12 saberes, 3 técnicas de
  movimento e usava o índice 11 como "técnica inexistente". Nenhuma asserção
  foi removida ou afrouxada; uma foi acrescentada.

## Em aberto (decisões de quem joga)

- Custo, sustentação, duração e alcance.
- Se a antimagia de um inimigo deve alcançar a reorientação.
- Se a magia deve ter intensidades (leve, pesada) ou só direção.
- Se as teclas de bancada (`G`, `H`, `N`, `J`) saem do jogo normal agora que
  a magia existe.

## Reprodução

```powershell
.\tools\agi.ps1 -Target agi_gravity_shift_tests,agi_reorientation_village_tests,agi_village -Test '^(agi_gravity_shift_tests|agi_reorientation_village_tests|agi_gravity_frame_tests|agi_gravity_lab_tests|agi_blade_clearance_tests|agi_village_ui_check)$'
```

```powershell
.\build\dev\sandbox\agi_village.exe
```

Capturas: `agi_village --ui-page gravlab-0-east-cast[-end] --smoke-frames F
--screenshot arq.bmp --resolution 1280 720` (`-cast` troca a tecla de bancada
pela magia; `-end` a encerra com `R`).
