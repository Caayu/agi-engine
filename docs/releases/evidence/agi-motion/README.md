# Evidências — AGI Motion M5 (personagem animado)

Branch `claude/agi-motion-rigged-import-61bd9b`. Documento da milestone: [AGI_MOTION_M5_ANIMATED_CHARACTER](../../../AGI_MOTION_M5_ANIMATED_CHARACTER.md). Máquina: Ryzen 7 5800X, Radeon RX 7700 XT, Windows 11, MSVC 19.44.

## Capturas e gravação (executável real, `agi_village`, preset `dev`)

Todas do roteiro [roteiros/locomocao.txt](roteiros/locomocao.txt), tocado pelo caminho real de input, sem pessoa:

| Arquivo | Quadro | O que mostra |
| :-- | --: | :-- |
| [capturas/01_parado_vitrine.jpg](capturas/01_parado_vitrine.jpg) | 60 | o jogador parado (idle) e a vitrine: um parado, três andando, trotando e correndo em círculos no mesmo asset |
| [capturas/02_corrida_vitrine.jpg](capturas/02_corrida_vitrine.jpg) | 110 | correndo (4,6 m/s, trote a 0,67×) para a praça, sombra no chão |
| [capturas/03_lado_sombra.jpg](capturas/03_lado_sombra.jpg) | 230 | de lado (tecla D): corpo virado para onde anda, sombra coerente |
| [capturas/04_frente.jpg](capturas/04_frente.jpg) | 345 | de frente (tecla S, vindo para a câmera): rosto, cabelo com recorte, túnica, calça, botas |
| [gravacao/locomocao_854x480.mp4](gravacao/locomocao_854x480.mp4) | 1–480 | 16 s a 30 quadros/s: parado, corrida, sprint, parada, lado, de frente, esquiva |

Gerar de novo (da raiz do repositório; `--capture-every 1` grava cada quadro):

```powershell
.\build\dev\sandbox\agi_village.exe --script docs/releases/evidence/agi-motion/roteiros/locomocao.txt --smoke-frames 480 --screenshot build/shots/loc.bmp --capture-every 1 --resolution 854 480
```

## Gates

| Gate | Resultado |
| :-- | :-- |
| CTest `dev` (Release), suíte inteira | 69/69 |
| CTest `asan` (preset padrão: `/fsanitize=address /Zi /EHsc`) | 68/68 (suíte inteira; o C1902 não se reproduziu, causa não identificada) |
| `agi_motion_gpu_skinning_tests` (Debug Layer + GPU-Based Validation, headless) | 0 erros; 30 avisos #820 de clear value do swapchain headless, preexistentes |
| `agi_village --d3d12-validation`, 480 quadros do roteiro, skinning GPU | 0 erros, 0 avisos |
| `agi_village --d3d12-validation --cpu-skinning`, 240 quadros | 0 erros, 0 avisos |
| Paridade na imagem (quadro 230, GPU × `--cpu-skinning`) | 4 de 921 600 pixels diferem, máx. 10/255 |

## Desempenho

[bench-run1.txt](bench-run1.txt) e [bench-run2.txt](bench-run2.txt): `agi_motion_skinning_bench --frames 300` (preset `dev`), duas execuções seguidas. GPU estável entre elas (±1 %); a CPU variou mais (outros processos pesados ativos na máquina). Tabela e leitura no documento da milestone, §7.

## Playtest (pendente: nada aqui é aprovação)

Abrir em terceira pessoa (`V` alterna 1ª/3ª pessoa; `F1` mostra a linha *AGI Motion* do painel):

```powershell
.\build\dev\sandbox\agi_village.exe --third-person
```

1. Parado: respiração do idle, sem deslizar; girar a câmera não gira o corpo sozinho.
2. `W` (4,6 m/s): o trote; pés presos ao chão? cadência lenta demais? (o clipe UAL é estilizado, ver §4 do documento).
3. `Shift` + `W` (7,6 m/s): mesmo trote mais rápido; a corrida só aparece acima de ~8,9 m/s.
4. Soltar: parada sem salto de pose; idle de volta.
5. `A`/`D`/`S`: o corpo vira para onde anda (giro visual ~0,1 s), visto de lado e de frente; input sem atraso.
6. `Alt` (esquiva): o traço de 0,32 s aparece como a própria locomoção; nenhum clipe de rolamento.
7. Ataque (`Botão esquerdo`): o corpo vira para onde a espada mira. A lâmina continua no ponto de mira, **não** na mão (limitação conhecida).
8. A vitrine à frente da chegada: caminhada, trote e corrida nas velocidades dos próprios clipes, um parado; contar pés deslizando.
9. Comparar `--cpu-skinning` (deve ser visualmente idêntico, mais lento) e `--no-character` (a cápsula de antes).
