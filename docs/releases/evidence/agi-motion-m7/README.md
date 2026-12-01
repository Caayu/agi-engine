# Evidências — AGI Motion M7 (combate e equipamentos)

Documento: [AGI_MOTION_M7_COMBAT_EQUIPMENT.md](../../../AGI_MOTION_M7_COMBAT_EQUIPMENT.md). Nada aqui é playtest:
são capturas do executável real dirigido por roteiros (`--script`, teclas e mouse reais), medições headless e gates.
**Clipes provisórios** (UAL, CC0): julgar a tecnologia (mão na espada sólida, ações no relógio do gameplay,
equipamento coerente), não a arte.

## Gravação contínua (854×480, 30 quadros/s, `agi_village` em 3ª pessoa)

| Arquivo | Roteiro | O que mostra |
|---|---|---|
| [gravacao/m7_combate.mp4](gravacao/m7_combate.mp4) | [roteiros/combate.txt](roteiros/combate.txt) | estrada de chegada, sem cortes: andar com a espada, ataques leves andando (encadeados), ataque forte, guarda andando de lado, ataque saindo da guarda, esquiva, ataque cortado por esquiva, menu de armas: tirar a espada (vai para as costas, "Mãos vazias"), andar, soco, menu: pôr de volta (volta à mão), campo gravitacional conjurado duas vezes (mão esquerda) |
| [gravacao/m7_mao_close.mp4](gravacao/m7_mao_close.mp4) | [roteiros/combate.txt](roteiros/combate.txt) + `--hand-camera 75 0.9` | o mesmo roteiro de combate visto por uma câmera de diagnóstico (só de desenho) presa à mão direita: a mão fechada no cabo em repouso, nos golpes, na guarda, na esquiva; a espada nas costas com a mão vazia; a conjuração |
| [gravacao/m7_parede.mp4](gravacao/m7_parede.mp4) | [roteiros/parede.txt](roteiros/parede.txt) | bancada da lâmina, sem cortes: chegar à parede, corte, corte forte e guarda contra ela; corredor estreito, corte e corte forte; porta trancada, corte e guarda. A espada pára no sólido; a mão vai até ela (ou fica curta e diz, `F1`) |

Como refazer (na raiz da worktree, `build\dev`):

```powershell
.\build\dev\sandbox\agi_village.exe --script docs\releases\evidence\agi-motion-m7\roteiros\combate.txt --smoke-frames 760 --screenshot OUT\c.bmp --capture-every 1 --resolution 854 480
```

```powershell
.\build\dev\sandbox\agi_village.exe --script docs\releases\evidence\agi-motion-m7\roteiros\parede.txt --smoke-frames 600 --screenshot OUT\w.bmp --capture-every 1 --resolution 854 480
```

## Capturas (folhas de quadros do executável real)

- [capturas/combate_folha.jpg](capturas/combate_folha.jpg): quadros 60–650 do roteiro de combate (o número no canto é o quadro).
- [capturas/parede_folha.jpg](capturas/parede_folha.jpg): parede, corredor, porta trancada.
- [capturas/mao_close_folha.jpg](capturas/mao_close_folha.jpg): a mão de perto (`--hand-camera`): repouso, golpe leve, golpe forte, guarda, espada nas costas (mão vazia, quadro 470), conjuração (625).

## Medições

- [combat-report.txt](combat-report.txt): `agi_motion_combat_tests --report` (empunhadura por lugar: Held/Short, maior
  falta, erro da mão no cabo, erro de comprimento dos ossos, erro do eixo, cotovelo, passo da mão contra o passo do
  cabo; gameplay com e sem corpo; troca de clipe; manifesto recusado; conjuração em quadros de 4 ticks; esquiva que corta).
- [bench-layers.txt](bench-layers.txt): `agi_motion_combat_tests --bench` (camadas M7 ligadas e desligadas,
  alternadas quadro a quadro, 1 e 8 personagens).
- [probe-m7.txt](probe-m7.txt): `agi_motion_locomotion_tests --report` com o GLB da M7: mesmos números da
  [M6](../agi-motion-m6/probe-m6.txt) (fora as colunas de tempo).
- [traces.txt](traces.txt): `agi_motion_combat_tests --trace` dos clipes de ação (de onde saíram as janelas).
