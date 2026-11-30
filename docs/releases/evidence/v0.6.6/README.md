# Evidência — v0.6.6 Physics Advanced

Capturas do executável real (`build/dev`, Release), abertas e olhadas.
Documento técnico: [v0.6.6](../../../V0_6_6_PHYSICS_ADVANCED.md); handoff:
[v0.6.6](../../../handoffs/v0.6.6.md).

| Arquivo | Comando | O que mostra |
| --- | --- | --- |
| `lab-overview.png` | `agi_village --smoke-frames 420 --pose -11 40.05 -167.4 50 14 --screenshot lab.bmp` | a bancada vista da estação das portas: as três folhas nos batentes, ao fundo a grade do mecanismo, a bola da zona, os colisores soltos e a laje no alto |
| `lab-doors-debug.png` | o mesmo com `--collision-debug` | a mesma vista com `F3`: estáticos em verde, folhas adormecidas em laranja, a folha na mira em branco com a normal, o sensor esférico da zona em verde-azulado |
| `lab-connected-debug.png` | `agi_village --smoke-frames 420 --collision-debug --pose 3.5 40.05 -162.5 55 8 --screenshot lab.bmp` | corpos conectados com `F3`: os quatro elos da corrente com as juntas em amarelo (âncoras e eixo), a bola na amarra, o martelo soldado no chão, a mesa (composto, perna a perna) e o tronco (cápsula) |

Depois que o responsável não encontrou a bancada (as linhas dela eram as
últimas de 60 no `F10`, que mostra 11), duas capturas do caminho corrigido:

| Arquivo | Comando | O que mostra |
| --- | --- | --- |
| `lab-f10-menu.png` | `agi_village --smoke-frames 60 --ui-page lab --screenshot f10.bmp` | o laboratório como abre: as cinco linhas da bancada no topo, com os rótulos inteiros |
| `lab-arrival-real-path.png` | `agi_village --ui-check --screenshot bench.bmp` | o fim do roteiro do laço real: chegou pela primeira linha do menu, `F3` ligado, os dois tiros dados, a porta 3 destrancada e a alavanca virada ("bancada: alavanca para cima (a grade sobe)"); portas à frente, grade erguida e o sensor da zona ao fundo |

Um roteiro com `--pose` começa pausado: as capturas mostram a bancada como foi
construída, sem tick simulado. O comportamento de cada estação está no relatório
de `agi_collision_lab_tests --report` (transcrito abaixo, Release, 2026-11-29):

| Estação | Medição |
| --- | --- |
| Repouso (8 s) | 51 corpos (22 dinâmicos, 22 dormindo), 11 juntas, 2 sensores; último passo: 0 acordados, 0 juntas resolvidas, 0 manifolds |
| Portas | livre abre até 100,3° (limite 100,3°); a que fecha sozinha abre até 100,3° e volta a 0,48°; a trancada abre 0,115° sob um empurrão e um caixote a 12 m/s; destrancada, 100,3° |
| Mecanismo | alavanca a +40,1°, grade a 1,600 m (curso 1,6); alavanca para baixo, 0,000 m; caixote na placa, 1,600 m com caixote e grade dormindo; caixote fora, 0,000 m |
| Zona | a bola atravessa: 1 entrada, 1 saída |
| Conectados | folga da corrente 0,004 mm em repouso; amarra a 1,5000 m (máximo 1,5) |
| Colisores | tronco, pedra, dois caixotes de casco, L e mesa arremessados: centro mais baixo a 0,128 m do chão, 6 de 6 dormem de novo |
| Estande | 250 m/s contra placa de 2 cm: a frente do varrido nunca passa da face (maior alcance ao fim de um tick: 7,5 cm antes dela; o toque e o ricochete acontecem dentro do tick; 120 pontos de trajetória); o de subpassos atravessa e para na parede do fundo, 8 m adiante |
| Corredor | correndo contra a parede de 5 cm o eixo do personagem para na face menos o raio (2,625); no canto, nos dois limites; sobe os três degraus (0,600 m) |
| Lâmina | boneco em campo aberto: 1 golpe; atrás da parede de 6 cm: 0 golpes, 10 poses do corte barradas |

Parada, a bancada custa 126 ns por `CollisionLab::tick` e 155 ns por
`stepFixed` (`--bench`, mundo só com a bancada; mesma máquina, sem A/A: ordem
de grandeza, não orçamento).

Comparação de performance contra a v0.6.5 nos cenários que já existiam, com
controle A/A, e as duas regressões achadas e corrigidas no fechamento:
[performance-ab.md](performance-ab.md).

Nenhuma pessoa jogou. O roteiro de playtest está no documento técnico.
