# Evidências — AGI Motion M6.1 (movimento humano)

Documento: [AGI_MOTION_M6_1_HUMAN_MOTION.md](../../../AGI_MOTION_M6_1_HUMAN_MOTION.md). Nada aqui é playtest: são o
executável real dirigido por roteiros (`--script`, teclas reais) e renderizações dos clipes do `villager.glb`.

**Como comparar:** nos vídeos `*_m6_x_m61.mp4`, a metade de cima é a M6 e a de baixo a M6.1. É o **mesmo
executável** (código da M6.1), com a **mesma entrada** e a mesma câmera, FOV e iluminação; muda só o personagem
(`--character` com o `villager.glb` da M6, `a225de4`). Os dois terminam no mesmo ponto e pagam as mesmas esquivas.
854×960, 30 quadros/s, velocidade normal.

## Gravações

| Arquivo | Roteiro | O que mostra |
|---|---|---|
| [gravacao/clipes_m6_x_m61.mp4](gravacao/clipes_m6_x_m61.mp4) | — (Blender, o GLB como exportado) | idle, caminhada, trote, corrida e sprint, cada um em loop na sua própria velocidade, de frente, três-quartos, perfil e costas lado a lado |
| [gravacao/jogo_corrida_vistas_m6_x_m61.mp4](gravacao/jogo_corrida_vistas_m6_x_m61.mp4) | [roteiros/corrida_vistas.txt](roteiros/corrida_vistas.txt) | parado; corrida de costas, de frente e de perfil; sprint de perfil; as duas diagonais (três-quartos) |
| [gravacao/jogo_transicoes_m6_x_m61.mp4](gravacao/jogo_transicoes_m6_x_m61.mp4) | `../agi-motion-m6/roteiros/transicoes.txt` | parar e voltar, giros de 90° e 180°, salto e esquiva na corrida, sprint, colisão com o poço |
| [gravacao/jogo_salto_lado_m6_x_m61.mp4](gravacao/jogo_salto_lado_m6_x_m61.mp4) | `../agi-motion-m6/roteiros/salto_lado.txt` | de perfil: salto parado, saltos na corrida e no sprint, esquivas |
| [gravacao/jogo_salto_esquiva_m6_x_m61.mp4](gravacao/jogo_salto_esquiva_m6_x_m61.mp4) | `../agi-motion-m6/roteiros/salto_esquiva.txt` | de costas: saltos, esquivas em quatro direções, encadeadas |
| [gravacao/jogo_guarda_m6_x_m61.mp4](gravacao/jogo_guarda_m6_x_m61.mp4) | `../agi-motion-m6/roteiros/guarda.txt` | guarda: lados, ré e diagonais |

## Capturas (em cima M6, embaixo M6.1, salvo indicação)

| Arquivo | O que mostra |
|---|---|
| [01](capturas/01_m6_corrida_argila_4vistas.jpg) | a corrida da M6 em argila, quatro vistas: cabeça para trás, braços colados, punhos no peito |
| [02](capturas/02_candidatas_corrida.jpg) | candidatas na mesma malha: CMU 09_10 (escolhida), 16_46 (a da M6), 127_07 (o sprint) |
| [03](capturas/03_argila_corrida_m6_x_m61.jpg) a [06](capturas/06_argila_idle_m6_x_m61.jpg) | corrida, caminhada, sprint e idle em argila, quatro vistas, sete quadros do ciclo |
| [07](capturas/07_jogo_costas_frente_m6_x_m61.jpg), [08](capturas/08_jogo_perfil_sprint_m6_x_m61.jpg) | no jogo: corrida de costas e de frente; perfil e sprint |
| [09](capturas/09_jogo_cru_x_final_m61.jpg) | M6.1 com `--motion-raw` (em cima) e com todas as camadas (embaixo): as camadas não mudam os braços |
| [10](capturas/10_jogo_transicoes_m6_x_m61.jpg), [11](capturas/11_jogo_saltos_esquiva_m6_x_m61.jpg) | parada e retomada, giros, saltos e esquiva |
| [12](capturas/12_close_ombros_corrida_m6_x_m61.jpg), [13](capturas/13_close_axila_m6_x_m61.jpg) | de perto, vestido: ombros e mãos; axila e manga (IMP-M21) |

## Medições

- [probe-m6-mesmo-exe.txt](probe-m6-mesmo-exe.txt) e [probe-m61.txt](probe-m61.txt):
  `agi_motion_locomotion_tests --report` com o mesmo executável, GLB da M6 e da M6.1.
- Folga dos braços e emendas por clipe: o log do `mh_skinned.py` (linhas `CLIP`), resumido no documento §2.
- Desempenho: documento §4.

Recriar as gravações: `agi_village --script ROTEIRO --smoke-frames N --screenshot OUT/v.bmp --capture-every 1
--resolution 854 480` (acrescente `--character CAMINHO\villager_m6.glb` para a M6); os quadros viraram MP4 por
WinRT (`MediaComposition`), sem ffmpeg.
