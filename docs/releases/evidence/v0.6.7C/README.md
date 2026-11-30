# Evidência — v0.6.7C Gravity Reorientation

Regras e limites: [reorientação gravitacional](../../../V0_6_7C_GRAVITY_REORIENTATION.md).
Estado: [handoff](../../../handoffs/v0.6.7C.md).

## Capturas (executável real)

`agi_village` (preset `dev`, Release), 1280 × 720, sem pessoa, pelas teclas
reais (`F` conjura, `R` encerra, `W`, botão do mouse). O que cada execução
registrou está em [capturas.txt](capturas.txt).

| Arquivo | Comando (`--ui-page ... --smoke-frames F`) | O que mostra |
| --- | --- | --- |
| [01-menu-gravidade.png](01-menu-gravidade.png) | `gravity`, 3 | A técnica no menu de magia, categoria *Gravidade* |
| [02-conjurada-parede-leste.png](02-conjurada-parede-leste.png) | `gravlab-0-east-cast`, 300 | Conjurada na parede leste: de pé nela, *Reorientação · tempo* no HUD, mana gasta |
| [03-marca-na-queda.png](03-marca-na-queda.png) | `gravlab-0-east-cast`, 70 | Meio segundo depois de conjurar: caindo e girando, a mensagem do custo |
| [04-conjurada-teto.png](04-conjurada-teto.png) | `gravlab-0-up-cast`, 300 | Conjurada no teto |
| [05-encerrada-de-volta.png](05-encerrada-de-volta.png) | `gravlab-0-east-cast-end`, 340 | Encerrada com `R`: de volta ao chão, de pé, gravidade do mundo |
| [06-ataque-na-parede-norte.png](06-ataque-na-parede-norte.png) | `gravlab-0-north-cast-walklate-light`, 320 | Sob a magia, um ataque no alvo da parede norte (1 corpo atingido) |

## Roteiro de playtest

**Não executado por uma pessoa.**

```powershell
.\build\dev\sandbox\agi_village.exe
```

`F10` → *Bancada de gravidade: ir até lá*. A chegada já equipa a
**Reorientação** (no jogo normal: `M` → *Gravidade* → *Reorientação
gravitacional*). `F` conjura na superfície da mira, `R` encerra. `H` devolve
a gravidade do mundo em qualquer situação.

| # | Faça | O que observar |
| --- | --- | --- |
| 1 | Mire uma parede e `F` | Paga 18 de mana, cai para ela e fica de pé; o HUD mostra *Reorientação* e o tempo; a mana desce devagar (2/s) |
| 2 | Na parede: ande, corra, salte, ataque o alvo dela | Tudo como no chão; a espada não entra em nada |
| 3 | De lá, mire o teto e `F`; depois outra parede | Paga de novo a cada vez; só uma reorientação existe |
| 4 | `R` na parede, andando | Você cai para o chão **de onde está, com o embalo que tinha**; nada de tranco |
| 5 | `F` correndo, e `F` no alto de um salto | A conjuração sai na hora; o movimento continua |
| 6 | Mire o céu (fora do salão), o próprio chão, uma parede a mais de 40 m | Recusa com mensagem, sem gastar |
| 7 | `F10` → *Esvaziar mana e stamina*, depois `F` | Recusa por mana, sem gastar; a barra pisca |
| 8 | Fique de pé numa parede até a mana acabar ou passarem 30 s | Cede sozinha e você volta |
| 9 | `X` → espada de **anulação**; conjure; erga a guarda (botão direito) | A reorientação acaba e você cai |
| 10 | O mesmo com a de **absorção** | Acaba e a espada ganha carga; com a espada cheia, não acaba |
| 11 | O mesmo com a de **reflexão** e com a comum | Nada acontece |
| 12 | `M` → *Gravidade invertida*, conjure o campo sob você; dentro dele, equipe a Reorientação e conjure numa parede; depois `R` | Na parede enquanto a reorientação dura; ao encerrar, o **campo** é que manda (você sobe), não o chão |
| 13 | No vilarejo, conjure na parede de uma casa | Funciona fora da bancada |
| 14 | `G` com a magia ativa | A tecla de bancada encerra a magia e assume, sem custo |

O que só você pode dizer: se o custo e a sustentação fazem sentido, se a
duração é curta ou longa, se faz falta ver a face antes de conjurar, e se as
teclas de bancada devem sair.

## Performance

`agi_rpg_village_tests --bench`, preset `bench`, 7 processos por variante,
intercalados, base duas vezes, prioridade alta e afinidade fixa: base 2.366 ns
(2.309 a 2.384) e 2.376 ns (2.327 a 2.665); nova 2.349 ns (2.330 a 2.428).
Sem diferença distinguível.

## Testes

Matriz de fechamento (2026-11-30), `tools/agi.ps1 -Preset P -Test '*'`, sobre o código final:

| Preset | Build | CTest |
| --- | --- | --- |
| `dev` (Release) | 86,6 s, sem avisos | 50 de 50 em 40,8 s |
| `dev-debug` | 41,3 s | 50 de 50 em 89,7 s |
| `dev-profiling` | 94,6 s | 50 de 50 em 39,3 s |
| `dev-distribution` | 63,3 s | 50 de 50 em 39,1 s |
| `asan` | 54,6 s | 49 de 49 em 146,2 s (sem o alvo de benchmarks, como sempre) |

Nenhum teste pulado (conferido nos cinco logs). Eram 48 por preset na
`v0.6.7B`; os dois novos são `agi_gravity_shift_tests` e
`agi_reorientation_village_tests`. A suíte inclui o gate da lâmina, os dois
testes de gravidade da `v0.6.7B`, a validação GPU e o `agi_village
--ui-check`, que agora conjura e encerra a magia pelas teclas reais. Logs em
`build/<preset>/logs/` (não versionados).

Relatórios dos dois testes novos: [medicoes.txt](medicoes.txt).
