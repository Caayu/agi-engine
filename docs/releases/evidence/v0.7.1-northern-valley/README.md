# Evidências — The Northern Valley

Capturas do executável real (`build/dev/sandbox/agi_village.exe`, preset `dev`), 1600×900,
`--smoke-frames 40 --pose X Y Z YAW PITCH --screenshot`, convertidas para JPEG. As poses ficam
no nome de cada arquivo da lista abaixo; nenhuma imagem foi editada.

| Arquivo | Pose | Onde |
| --- | --- | --- |
| `capturas/n01_floresta_inicio.jpg` | `-45.2 40.9 -243 12 2` | o começo, na trilha da floresta |
| `capturas/n02_trilha_pedra_apagada.jpg` | `6 17.95 -116 15 2` | a pedra de vigia apagada |
| `capturas/n03_mirante_revelacao.jpg` | `17 15.6 -80 25 -6` | o mirante: o vale se abre |
| `capturas/n04_portao_torvald.jpg` | `4 1.7 -30 5 0` | a entrada, Torvald e a pedra acesa |
| `capturas/n05_patio.jpg` | `10 1.9 4 -40 -2` | o pátio, o poço, a taverna |
| `capturas/n06_ferraria_eirik.jpg` | `-7 2.3 -7 -70 -6` | a ferraria e Eirik |
| `capturas/n07_taverna_fogo.jpg` | `-6.2 2.75 28.2 60 -6` | dentro da taverna, a lareira |
| `capturas/n08_taverna_balcao.jpg` | `1.0 2.75 30.0 40 -4` | o balcão e Ragnhild |
| `capturas/n09_lago_cais.jpg` | `46 0.6 14 70 0` | a casa de barcos e o lago |
| `capturas/n10_solveig_horta.jpg` | `10 1.8 10 30 -4` | a horta de Solveig |
| `capturas/n11_santuario.jpg` | `-24 24.2 134 0 4` | o anel de pedras na cumeeira |

`antes-depois/`: a captura da v0.7.1 reprovada (mesmo lugar narrativo, não a mesma pose: o
mapa é outro) ao lado da nova.

Repetir uma captura:

```powershell
.\build\dev\sandbox\agi_village.exe --smoke-frames 40 --pose 17 15.6 -80 25 -6 --screenshot build\mirante.bmp --resolution 1600 900
```

Gravação contínua: não produzida (não há gravador de tela neste ambiente). Roteiro sugerido
de 5 a 10 minutos: [o documento](../../../V0_7_1_NORTHERN_VALLEY.md#o-que-o-jogador-encontra-5-a-10-minutos-sem-sequência-obrigatória).
