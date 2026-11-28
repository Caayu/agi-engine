# Evidência — input que começa e termina entre dois frames

Medido em 2026-11-28 com `agi_input_tap_tests --report` (Release, MSVC 14.44,
Ryzen 7 5800X). O teste alimenta `InputSystem` como a janela faz, e leva
`InputMap` e um `CharacterController` pelo laço dos executáveis jogáveis
(tick fixo de 120 Hz, até 8 ticks por frame, salto consumido no tick). Não há
janela nem pessoa: é o caminho de código, não a sensação.

## Causa

`Application::run` chama `InputSystem::beginFrame()`, depois
`Window::pollEvents()`, depois a atualização. As bordas ("foi apertada") eram
`nível agora && !nível no frame anterior`. Uma tecla que desce e sobe dentro
do mesmo `pollEvents()` termina o frame solta, como começou: nenhuma borda,
nenhum comando. O mesmo para uma tecla segurada, solta e apertada de novo.

## Antes × depois: um toque, um salto

256 toques por execução: 4 durações (4, 12, 30 e 80 ms) × 8 posições dentro do
frame × 8 taxas de quadros. "Perdido" = o personagem não pulou.

| FPS | Enviados | Perdidos antes (`ba3eddd`) | Perdidos depois | Repetidos |
| ---: | ---: | ---: | ---: | ---: |
| 15 | 32 | 19 | 0 | 0 |
| 20 | 32 | 16 | 0 | 0 |
| 30 | 32 | 13 | 0 | 0 |
| 60 | 32 | 8 | 0 | 0 |
| 90 | 32 | 5 | 0 | 0 |
| 120 | 32 | 4 | 0 | 0 |
| 144 | 32 | 3 | 0 | 0 |
| 240 | 32 | 0 | 0 | 0 |
| **Total** | **256** | **68** | **0** | **0** |

Controle negativo: os casos do teste que compilam contra o código anterior
(todos menos os três que usam a fila de eventos nova) falham nele em 30
verificações: toque no dispositivo, toque como ação, soltar e apertar no mesmo
frame, três saltos seguidos, oito toques seguidos, toque após recuperar o foco. Os perdidos a 120 e 144 FPS são os toques de 4 ms; a 240 FPS um
toque de 4 ms sempre atravessa uma fronteira de frame.

## Depois: os cenários conferidos

| Cenário | Resultado |
| --- | --- |
| Apertar e soltar dentro do mesmo frame (tecla e botão do mouse) | um press e um release, `isDown` falso, um comando |
| Segurada, solta e apertada de novo dentro de um frame | um release e um press, continua apertada |
| Frames sem tick (240 FPS, um tick a cada dois frames) | o press espera o próximo tick e é usado uma vez |
| Frames com vários ticks (20 FPS, seis por frame) | só o primeiro tick recebe o press |
| Três saltos seguidos; oito toques de 25 ms a cada 150 ms; um toque em cada um de seis frames seguidos | 3, 8 e 6 comandos, de 15 a 240 FPS |
| Tecla segurada 2,6 s com auto-repetição do teclado | um press, um salto |
| Duas fontes da mesma ação trocando dentro de um frame | a ordem decide, igual a quando caem em frames diferentes |
| 1.500 eventos aleatórios em três fontes, de 10 a 1.000 FPS, contra a definição | 0 divergências quadro a quadro (até 517 frames com 2 ou mais eventos) |
| Perda de foco com tecla segurada; tecla apertada no frame em que o foco sai; retorno | um release; nenhum comando; nada dispara sozinho e um toque volta a valer na hora |
| Mais mudanças num frame do que a fila guarda (64) | níveis corretos, ação termina o frame no estado certo |

## Apertar pouco antes de pousar

Buffer de salto configurado: 120 ms (`CharacterConfig::jumpBufferTime`). Maior
antecedência que ainda pula, com o pouso caindo em oito posições do frame:

| FPS | Garantida (todas as posições) | Melhor caso |
| ---: | ---: | ---: |
| 20 | 74 ms | 116 ms |
| 30 | 90 ms | 116 ms |
| 60 | 108 ms | 116 ms |
| 120 | 116 ms | 116 ms |
| 240 | 116 ms | 116 ms |

Isto não é perda de input e não foi alterado: o toque é entregue ao primeiro
tick do frame que o vê, que simula um instante que o relógio já passou, então
a antecedência tolerada encolhe até um frame. Igualar entre taxas exigiria
carimbo de tempo nos eventos e muda um valor de jogo; fica para o responsável.

## O que não foi coberto

- Nenhum playtest humano; nenhuma medição de latência do toque até o movimento.
- Gamepad: é lido por polling uma vez por frame. Um botão apertado e solto
  entre dois frames continua não sendo visto, e nunca houve teste com controle físico.
- Um press por ação por frame: dois toques completos dentro de um frame (só
  abaixo de ≈ 10 FPS) contam como um.

## Reproduzir

```powershell
cmake -S . -B build/input -G "Visual Studio 17 2022" -A x64
cmake --build build/input --config Release --parallel 1 -- /nr:false
.\build\input\tests\Release\agi_input_tap_tests.exe --report
```

Para o "antes": os mesmos comandos num worktree em `ba3eddd` com
`tests/InputTapTests.cpp` e a sua entrada em `tests/CMakeLists.txt` copiados,
sem `testOneSourceTakesOverFromAnother`, `testRandomEventsAgainstTheDefinition`
e `testMoreEventsThanAreKept` (o último usa `frameEvents()`, que não existia).
