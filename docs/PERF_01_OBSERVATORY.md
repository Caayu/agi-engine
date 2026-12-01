# PERF-01 — Performance Observatory

Campanha compacta de diagnóstico do cenário jogável, partindo da `main`
`c10e28b` (v0.6.4), em worktree isolado. Nenhuma otimização de engine, redução
de qualidade, implementação de ray tracing ou reconstrução temporal faz parte
desta tarefa. [Metodologia](BENCHMARK_METHODOLOGY.md) e
[gates](QUALITY_GATES.md) continuam vigentes.

## Direção de engenharia — metas aspiracionais

Referência máxima de qualidade artística/gráfica: Ryzen 7 5800X, Radeon RX
7700 XT **12 GB**, **32 GB de RAM**. Objetivo principal: **4K de saída, Ultra,
ray tracing habilitado, 60 FPS reais estáveis** (16,667 ms), permitindo
reconstrução temporal sem depender de Frame Generation. **120 FPS reais**
(8,333 ms) é objetivo adicional. Hardware antigo deve ter um modo de **30 FPS**
(33,333 ms) com máxima estabilidade de frametime, baixa latência e preservação
da direção artística; modelos mínimos de CPU/GPU ainda precisam ser escolhidos.

São objetivos futuros, **não resultados alcançados**. O renderer atual é
raster, com sombra direcional 2048², PCF 3×3, iluminação forward, neblina,
tone mapping e UI. Não possui preset Ultra, RT, reconstrução temporal ou FG.
Utilização baixa ou alta não quantifica desperdício: priorizar tempo
recuperável no caminho crítico e qualidade perceptível por milissegundo.

## Protocolo e limites dos instrumentos

- `agi_village --perf-csv PREFIX --perf-scenario walk|magic|menus
  --perf-seconds 8 --no-vsync --resolution W H`: opt-in, tempo real, janela,
  sem limite de FPS. Mantém o tick de 120 Hz e o clamp normal de dt em 100 ms.
  O relógio da coleta não é limitado pelo clamp. Entrada física fica desativada.
- Exploração: caminho do smoke existente (andar, correr, olhar), com fases
  normalizadas por tempo e giro proporcional ao dt, em vez de frames.
- Magia/física: roteiro existente `elements-e`, fogo, gelo, raio, água e
  vento sobre a poça e os alvos, sete conjurações, com reposição de mana da
  bancada. É carga evolutiva de um conjurador; não representa dezenas de NPCs.
  Complemento `--perf-scenario gravity` (v0.6.7B): o salão da bancada de
  gravidade com a gravidade do jogador mudando sozinha a cada 2,5 s,
  correndo, olhando em volta e atacando ([medições](releases/evidence/v0.6.7B/README.md#frame-times)).
  Complemento `--perf-scenario physics`: roteiro existente `gravity`, campo
  invertido sobre as caixas. Elementos não exigia contatos na janela medida;
  o complemento tem até 10 corpos acordados, 9 sob campo e 16 pontos de contato.
- Menus: eventos reais de teclado em passos de 200 ms, ciclo de 2 s por
  magia/seta/armas/inventário/laboratório. O mundo permanece desenhado e
  a simulação pausa conforme as regras normais da UI.
- Primeiros 2 s são warmup **retido nos arquivos**, separado da janela de
  análise. Séries por segundo expõem transientes/fases; não se assume que
  uma rota dinâmica seja um microbenchmark estacionário.
- Primárias: 1920×1080 e 2560×1440, cinco processos A e cinco A/A do mesmo
  binário por cenário, ordem alternada. 3840×2160: uma amostra adicional por
  cenário; não tem força estatística para certificar cauda. O complemento físico
  é compacto: três pares A/A nas primárias e um processo 4K, binário identificado
  separadamente (apenas a seleção do roteiro foi acrescentada).
- Frametime: intervalo `onUpdate` → próximo `onUpdate`, incluindo o render,
  Present, fences, publicação dos profilers e próximo bombeamento de eventos.
  FPS real **produzido** = N/tempo desses intervalos, sem frames gerados. Não
  mede frames efetivamente exibidos, fila de apresentação ou input-to-photon.
- CPU: snapshots do epoch anterior, zonas inclusivas/exclusivas existentes;
  timers de física, personagem, Arcana e UI existentes. São durações de parede
  no thread da CPU, incluindo preempção; não contadores de ciclos ocupados.
  Zonas aninhadas não são somadas entre si, nem CPU e GPU são somadas.
- GPU: fila assíncrona existente drenada por frame e após o `waitIdle` de
  encerramento, com IDs de submissão. `GpuFrame` exclui resolve/Present.
  `CommandSubmission` inclui Present; `FenceWait` inclui recolha de recursos.
  Sem timeline calibrada, não se atribui toda espera a desperdício.
- Draws de mundo: forward e shadow separados; triângulos existentes contam
  **apenas forward**. UI e seus uploads separados. Culled é forward descartado.
  Contagens de física são do último tick, com número de ticks explicitado;
  em frames sem tick permanecem o último estado, não trabalho daquele frame.
- RAM: working set e private bytes de `GetProcessMemoryInfo`; VRAM/budget e
  inventário lógico/alinhado via `GraphicsDevice::queryMemoryStats`, a cada
  0,5 s. Inclui buffers do observatório, cuja reserva é registrada no log;
  crescimento ao preencher esses buffers não demonstra vazamento do jogo.
- Hooks C++ contam `new/delete`, não malloc/Win32/driver/DLLs. Coletor reserva
  capacidade antes da medição (32.768 frames); overflow falha. CSV só é escrito
  ao encerrar. Janelas longas a FPS livre podem exceder essa capacidade.
  `collector_next_us` pertence ao intervalo **seguinte**; inclui consulta de
  memória quando ocorre. Esse custo permanece no frametime, sem subtração.
  O último frame CPU é omitido para excluir logs/captura/IO de encerramento;
  toda a cauda GPU é conservada, filtrada por ID na análise.
- Percentis: interpolação linear em `(N-1)*p`; resumo entre processos usa
  mediana de cada estatística, máximo é o maior observado. P99.9 em janelas
  curtas depende de poucos extremos, não é um SLA.
- Custo do profiler: somente microbenchmark já existente
  `profiler.scopes_1k_1w_{off,on}_v1`, cinco processos cada e controle off
  intercalado; não se usa Profiling × Distribution para isolar overhead.

## Reprodução

Compilar com `tools/agi.ps1 -Preset dev-profiling -Target
agi_village,agi_benchmarks,agi_profiler_publication_tests,agi_ui_tests,agi_input_tap_tests`.
Em uma janela sem builds/testes/jogo concorrentes:

```powershell
.\tools\perf01-campaign.ps1 -Output build/perf01/campaign
node tools/perf01-analyze.mjs build/perf01/campaign
.\tools\perf01-campaign.ps1 -Output build/perf01/physics -PhysicsOnly -Pairs 3
node tools/perf01-analyze.mjs build/perf01/physics
```

O runner recusa diretório já existente, registra commit/diff, SHA-256,
prioridade High, afinidade `0xFFFF` (16 CPUs lógicas, incluindo threads do
driver), plano de energia, comandos e processos antes/depois. Não altera
plano, driver nem configuração de outro trabalho. Falha antes de uma execução
se encontrar build/teste/jogo concorrente. O analisador verifica continuidade
dos IDs, CPU completo, GPU correspondente, resolução, ausência de overflow,
pausa sem ticks, deslocamento da rota e conjurações. Não remove outliers.

Resultados, dez candidatos e recomendações:
[baseline PERF-01](audits/2026-11-29-perf01-baseline.md). P8 permanece aberto;
a entrega de diagnóstico não aprova release nem certifica a meta gráfica futura.
`-SkipCaptures N` permite continuar em **novo diretório**, preservando a tentativa
anterior; a composição deve verificar hashes, integridade e registrar toda
exclusão. Nunca sobrescrever uma captura.
