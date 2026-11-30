# Evidência — v0.6.7C-R1 World Collision & Gravity Integration Hardening

Causas, correções, medidas e limites:
[v0.6.7C-R1](../../../V0_6_7C_R1_WORLD_COLLISION.md). Estado:
[handoff](../../../handoffs/v0.6.7C-R1.md).

## Como foi capturado

Tudo no executável real, sem pessoa, por roteiro de entrada (teclas e botões
reais, o olhar da câmera) com tempo de quadro escolhido pelo roteiro:

```powershell
.\build\dev\sandbox\agi_village.exe --script docs\releases\evidence\v0.6.7C-R1\roteiros\telhado.txt --probe-log build\results\telhado.csv --smoke-frames 520 --screenshot build\results\telhado.bmp --resolution 1280 720 --no-vsync
```

`--collision-debug` liga a vista de colisão (`F3`). O CSV tem uma linha por
quadro: personagem, gravidade, estado da espada, e a distância da espada
desenhada e dos olhos ao que é **sólido** e aos **triângulos desenhados**
(`sandbox/src/village/VillageProbe.hpp` descreve as colunas e os comandos).

- **Antes**: `agi_village` da `8a9e311` mais a sonda (os commits `a9b92ad` e
  `002785e`, que não mudam o jogo), preset `dev-profiling` porque o `dev`
  estava aberto no playtest.
- **Depois**: preset `dev`, código final desta entrega.

## Capturas

| Arquivo | Roteiro, quadro | O que mostra |
| --- | --- | --- |
| [antes/01-telhado-house_sw.png](antes/01-telhado-house_sw.png) | `telhado` (de pé sobre a caixa da casa), 150 | O quadro da gravação aos 4,5 s: telhas enchendo a vista, a lâmina cortada pelo telhado |
| [antes/02-telhado-house_sw-f3.png](antes/02-telhado-house_sw-f3.png) | idem, `F3` | A cápsula sob o telhado desenhado; o volume da espada livre: não há colisor onde está a telha |
| [depois/01-telhado-house_sw.png](depois/01-telhado-house_sw.png) | `telhado`, 150 | De pé sobre a água do telhado, olhando para ela: a espada cede à telha |
| [depois/02-telhado-house_sw-f3.png](depois/02-telhado-house_sw-f3.png) | idem, `F3` | Os colisores do telhado, do sótão e dos beirais |
| [depois/03-campo-lateral-sob-o-beiral-f3.png](depois/03-campo-lateral-sob-o-beiral-f3.png) | `campo-lateral`, 520, `F3` | O roteiro da gravação: parado sob o beiral da empena, em vez de atravessá-la |
| [depois/04-reorientacao-na-parede.png](depois/04-reorientacao-na-parede.png) | `reorientacao`, 430 | Reorientação pessoal: de pé na parede sul, um ataque leve sob o beiral |
| [depois/05-espada-colada-ao-corpo-1a-pessoa.png](depois/05-espada-colada-ao-corpo-1a-pessoa.png) | `canto-salao`, 160 | A espada colada ao corpo (`Withdrawn`), primeira pessoa olhando para cima: não se vê |
| [depois/06-espada-colada-ao-corpo-olhando-para-baixo.png](depois/06-espada-colada-ao-corpo-olhando-para-baixo.png) | idem, olhando para baixo | A lâmina junto ao corpo, na borda de baixo da vista |
| [depois/07-espada-colada-ao-corpo-3a-pessoa.png](depois/07-espada-colada-ao-corpo-3a-pessoa.png) | idem, terceira pessoa | No canto a câmera está dentro do volume do corpo: a espada aparece muito perto dela |
| [depois/08-espada-colada-ao-corpo-f3.png](depois/08-espada-colada-ao-corpo-f3.png) | idem, `F3` | Pose pedida, volume da espada, postes e vigas do canto |

## Medições

- [antes/telhado.csv](antes/telhado.csv), [antes/parede.csv](antes/parede.csv),
  [antes/campo-lateral.csv](antes/campo-lateral.csv): os três roteiros antes.
- [depois/](depois/): os cinco roteiros a 120 quadros por segundo, e
  [depois/resumo.txt](depois/resumo.txt) com as 25 execuções (120, 60, 240,
  quadros irregulares, terceira pessoa).
- [roteiros/](roteiros/): os roteiros. `telhado.txt` começa 1,9 m mais alto que
  o de antes (o lugar de antes é hoje dentro do sótão sólido).

| Roteiro | Antes | Depois |
| --- | --- | --- |
| `telhado` | lâmina além da telha em 348 de 520 quadros, até 1,30 m; sólido mais próximo a 21 cm | 0 quadros; +4 mm do sólido e do desenhado |
| `parede` | 295 de 900 quadros atravessando, até 1,34 m de lâmina; olhos a 20 cm do desenhado | 0 quadros; +4 mm; olhos a 35 cm |
| `campo-lateral` | atravessa empena e telhado; olhos a 2,4 cm de um triângulo | para sob o beiral; 0 quadros |

## Roteiro de playtest

**Não executado por uma pessoa.**

```powershell
.\build\dev\sandbox\agi_village.exe
```

`F3` mostra colisores, o volume da espada, a pose pedida e o contato. `M` abre
a magia (*Gravidade lateral* e *Gravidade invertida* são os campos; a
*Reorientação gravitacional* é a pessoal). `H` devolve a gravidade do mundo.

| # | Faça | O que observar |
| --- | --- | --- |
| 1 | A cena da gravação: do portão sul, vá até a casa a oeste (`house_sw`), `M` → *Gravidade lateral*, `F` diante da empena | Você cai para a empena e fica de pé nela; subindo, **para sob o beiral** em vez de atravessar a empena |
| 2 | Chegue ao telhado (Reorientação mirando a água do telhado, ou *Gravidade invertida* e sair do campo sobre a casa) | Anda-se **sobre as telhas**, sobe-se à cumeeira, desce-se ao beiral e cai-se dele |
| 3 | No telhado: olhe para baixo, gire rápido, ataque leve e forte nas telhas | A lâmina **nunca entra na telha**: cede, ou o corte termina nela |
| 4 | No chão, encostado à parede da casa: ande ao longo dela, corra, salte sob o beiral, gire | Nada de madeira enchendo a vista (os postes e venezianas são sólidos); a espada cede e **volta à posição como um movimento**, não num salto |
| 5 | Reorientação (`M` → *Gravidade* → *Reorientação gravitacional*) na parede de uma casa; na parede, ande, ataque, olhe em volta | A espada acompanha o corpo durante o giro, sem ficar para trás |
| 6 | Entre no salão do Jarl: porta, pilares, cantos atrás dos postes, olhando para cima | A espada cede; num canto apertado ela pode ir **para junto do corpo** (olhe para baixo para vê-la). Ataque ali: **recusado, com mensagem, sem custo** |
| 7 | No salão, *Gravidade invertida*: vá ao teto | Há teto (vigas e telhado); não se cai para o céu |
| 8 | Agache (`C` ou `Ctrl`) e levante junto a paredes, sob os beirais e no salão; com o campo de visão largo do laboratório (`F10`) olhe para cima sob um telhado | A vista nunca corta uma parede ou um teto. (No vilarejo não há passagem de 1,2 m para atravessar agachado correndo: esse caso está só no teste) |
| 9 | Terceira pessoa (`V`) sob o telhado da ferraria e dentro do salão | A câmera não entra no teto |
| 10 | *Gravidade lateral* no chão aberto: pare **na borda** do campo, ande ao longo dela, entre e saia devagar | O corpo inclina e **para**; não treme. Atravessar ainda gira 90° em 0,4 s |
| 11 | Torre de vigia e moinho | A torre é colunas e deque (passa-se entre as colunas sobre a base); o moinho é redondo onde é desenhado |
| 12 | Pedras rúnicas (alvos e estações), `E`/ataque mirando o pedestal, a laje e a ponta | A mesma estação e o mesmo alvo nos três |

O que só você pode dizer: se a folhagem dos pinheiros deve ser sólida; se a
espada colada ao corpo é aceitável como último recurso (e em terceira pessoa);
se o giro ao cruzar a borda de um campo é brusco demais (é ajuste de taxa, não
defeito corrigido aqui); se as pedras e props em caixa incomodam.

## Testes

Regressões novas, que falhavam antes: `agi_village_surface_tests`,
`agi_blade_recovery_tests`, `agi_world_integration_tests`. Matriz completa e
ASan: no [handoff](../../../handoffs/v0.6.7C-R1.md).
