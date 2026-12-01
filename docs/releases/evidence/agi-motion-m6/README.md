# Evidências — AGI Motion M6 (locomoção profissional)

Documento: [AGI_MOTION_M6_PROFESSIONAL_LOCOMOTION.md](../../../AGI_MOTION_M6_PROFESSIONAL_LOCOMOTION.md). Nada aqui é
playtest: são capturas do executável real dirigido por roteiros (`--script`, teclas reais), medições headless e gates.

## Gravações (854×480, 30 quadros/s, `agi_village` em 3ª pessoa)

| Arquivo | Roteiro | O que mostra |
|---|---|---|
| [gravacao/m6_transicoes.mp4](gravacao/m6_transicoes.mp4) | `roteiros/transicoes.txt` | sequência contínua: parar e voltar, frente/ré/lados, salto na corrida, esquiva, colisão com o poço, sprint, giro de 180° |
| [gravacao/m6_salto_lado.mp4](gravacao/m6_salto_lado.mp4) | `roteiros/salto_lado.txt` | de perfil: salto parado, salto na corrida e no sprint, esquiva para frente, para trás e parado |
| [gravacao/m6_salto_esquiva.mp4](gravacao/m6_salto_esquiva.mp4) | `roteiros/salto_esquiva.txt` | de costas: saltos, esquivas em quatro direções, esquivas encadeadas |
| [gravacao/m6_degraus.mp4](gravacao/m6_degraus.mp4) | `roteiros/degraus.txt` | subir e descer os dois degraus (0,22 m) do estrado do altar arcano |
| [gravacao/m6_guarda.mp4](gravacao/m6_guarda.mp4) | `roteiros/guarda.txt` | guarda: lados, ré e diagonais |
| [gravacao/m5_salto_lado.mp4](gravacao/m5_salto_lado.mp4) | `roteiros/salto_lado.txt` | **a M5 (`a7efffb`) no mesmo roteiro**, para comparar |

## Capturas

- [capturas/m5_vs_m6_salto_esquiva.jpg](capturas/m5_vs_m6_salto_esquiva.jpg): mesmo roteiro e mesma entrada nas duas
  versões, de perfil. Salto em corrida: a M5 fica de pé no ar com as pernas congeladas; a M6 salta (impulso, perna de
  trás estendida, joelho da frente, aterrissagem já correndo). Esquiva para trás: a M5 vira e corre; a M6 mantém a
  direção e recua agachada.

## Medições

- [probe-m5-baseline.txt](probe-m5-baseline.txt) e [probe-m6.txt](probe-m6.txt): `agi_motion_locomotion_tests --report`
  (controlador real; pés contra o chão, saltos, quedas, esquivas, degraus).
- Desempenho: ver o documento, §8.
