# Evidências — v0.6.7C-R2 (continuidade gravitacional, aterrissagem, câmera)

> **Errata de 2026-11-30 (decisão posterior, prevalece):** a gravidade lateral
> está **REPROVADA NA VALIDAÇÃO HUMANA — INVESTIGAÇÃO ADIADA** e congelada. Os
> playtests, próximos passos e planos de integração abaixo que dependam dela
> estão suspensos; nada aqui está aprovado por causa dos testes. O texto fica
> como história. [Status](../../../GRAVITY_LATERAL_STATUS.md).
>
> **Rastreabilidade:** o `build\dev\sandbox\agi_village.exe` indicado para o
> playtest, escrito às 15:11 (anterior ao código da R2) e não religado por estar
> aberto, não contém a R2. Há indício, não prova, de que a gravação da
> reprovação o mostra: a R2 pode nunca ter sido vista por uma pessoa. Isso não
> altera a reprovação.

O que foi medido e por quê: [v0.6.7C-R2](../../../V0_6_7C_R2_GRAVITY_CONTINUITY.md).
Estado e validação: [handoff](../../../handoffs/v0.6.7C-R2.md).

Tudo aqui saiu do `agi_village` real, no vilarejo, diante da `house_sw`, com a
*Gravidade lateral* da gravação de 2026-11-30 15:39, pelas teclas reais.
`antes/` é a R1 (`c2355a6`) com o log por tick já ligado; `depois/` é a R2.

## Arquivos

| Pasta | Arquivo | O que é |
| --- | --- | --- |
| `roteiros/` | `*.txt` | As cenas: `expira` (de pé na empena até o campo expirar), `expira-baixo` (o mesmo, baixo na parede), `borda` (sai do campo andando ao longo da parede), `expira-60`, `-240`, `-irregular` (taxas de quadro), `expira-terceira` (3ª pessoa), `expira-mira` (gira a vista durante a troca) |
| `antes/`, `depois/` | `CENA.ticks.csv` | **Uma linha por tick fixo**: gravidade e de quem é (`source`: `w` mundo, `f` campo, `p` própria; `field`, `field_depth`, `field_weight`), `up` e `up` desejado, erro e velocidade do giro, velocidade, apoio e normal, giro recusado, pouso e velocidade, olhos, vista como foi desenhada, comandos, vida |
| | `CENA.frames.csv` | Uma linha por frame: vista (`look`, `camup`), olhos contra o sólido e o desenhado, espada; `frame_dt` é a duração do próprio frame |
| | `CENA.resumo.txt` | As linhas `PROBE` da execução |
| | `expira.png`, `expira-terceira.png` | O último frame |

Os CSVs trazem só os trechos em volta de cada giro (cerca de 0,3 s antes e
0,5 s depois); o roteiro reproduz a execução inteira:

```powershell
.\build\dev\sandbox\agi_village.exe --script docs\releases\evidence\v0.6.7C-R2\roteiros\expira.txt --probe-log build\results\expira.csv --tick-log build\results\expira.ticks.csv --smoke-frames 2100 --resolution 1280 720 --no-vsync
```

(`--smoke-frames`: 2100 a 120 FPS; 1050 para `expira-60`, 4200 para
`expira-240`, 1340 para `expira-irregular`, 1300 para `borda`.)

## O que os logs mostram

| Cena, giro | Antes | Depois |
| --- | --- | --- |
| `expira`, o campo acaba (14,51 s) | fora de linha 0,41 s; 0,05 s de pé desalinhado; vista 536°/s, 63.810°/s² | 0,25 s; 0,00 s; vista 360°/s, ~2.450°/s² (o CSV tem 4 casas; exato no teste: 2400) |
| `expira-baixo`, o campo acaba | 0,41 s; 0,15 s de pé desalinhado (9,0° ao tocar) | 0,25 s; 0,06 s (5,8° ao tocar o rodapé da parede, a 38 cm) |
| Entrada no campo andando (2,08 s) | corpo até 46° atrás; no chão até 28,9° fora de linha | até 7 a 18° atrás; no chão até 8,0° |
| `borda`, sai pela borda (4,29 s) | (sem log da R1) | fora de linha 0,54 s seguindo a gravidade que muda (34 ticks); vista 335°/s |
| 60, 240 FPS, irregular, 3ª pessoa, girando a mira | | o mesmo giro do corpo (0,25 s, nenhum tick no chão desalinhado); vista 360°/s em todas |
| Quem manda na gravidade | troca 2 vezes por cena | troca 2 vezes por cena (nunca mais de 1 em 0,5 s) |
| Espada | 0 frames atravessando um triângulo | 0 frames |

No log por tick de uma taxa irregular a coluna da vista é a do último frame
desenhado (um tick pode ter vários frames ou nenhum): para a vista, use o
`frames.csv`.

## Roteiro de playtest

```powershell
.\build\dev\sandbox\agi_village.exe
```

`M` abre a magia (*Gravidade lateral* é o campo; *Reorientação gravitacional*
é a pessoal), `F` conjura, `R` encerra, `V` troca a pessoa, `F3` mostra os
colisores, `F10` o laboratório.

| # | Faça | O que observar |
| --- | --- | --- |
| 1 | A cena da gravação: diante da `house_sw`, *Gravidade lateral* na empena; suba 2 m e espere o campo acabar (14 s) ou encerre com `R` | Você **pousa de pé**. O horizonte **rola** para o lugar em menos de meio segundo, sem tranco no início nem no fim |
| 2 | O mesmo, baixo na parede (pés a menos de 1 m do chão) | Toca o chão ou o rodapé ainda inclinado e **se levanta dos pés**, sem subir e cair de novo |
| 3 | Na parede, ande ao longo dela até sair do campo pela borda | A queda começa quando a gravidade vira; o corpo acompanha; a vista não chicoteia |
| 4 | **Gire o mouse durante a troca** (olhe em volta enquanto cai) | O mouse responde **inteiro e na hora**; só o horizonte rola sozinho |
| 5 | Durante a troca, conjure (`F`) ou ataque mirando algo | Acerta **o que está sob a mira** |
| 6 | Teto: *Gravidade invertida* dentro do salão, ou a Reorientação no teto da bancada de gravidade (`F10`); encerre | Meia volta em 0,4 s, pousa de pé; o giro rola em torno de para onde você olha |
| 7 | `V` (3ª pessoa) e repita 1 e 3 | O corpo gira como corpo; a câmera o acompanha sem saltar (ela pode encurtar diante de uma parede, como sempre) |
| 8 | Caia de alturas diferentes da parede (2, 4, 6 m) | O **dano de queda** é o da altura: nada foi tirado |
| 9 | *Gravidade lateral* no chão aberto: pare na borda do campo, entre e saia devagar, ande ao longo dela | O corpo inclina e **para**; uma troca por fronteira, sem ida e volta. (Campos sobrepostos estão só no teste) |
| 10 | O que não podia mudar: andar e pular de pé; subir sob o beiral (para nele); atacar encostado a paredes e telhados | Igual à R1 |

O que só você pode dizer: se 360°/s e 2400°/s² da vista são a medida certa (mais
brando deixa a vista mais tempo atrás do corpo; mais firme aproxima do tranco
de antes); se o giro do corpo em 0,25 s lê como um corpo; se, em 3ª pessoa, a
câmera encurtando diante da parede durante a troca incomoda.
