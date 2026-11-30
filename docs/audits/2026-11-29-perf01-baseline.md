# PERF-01 — baseline compacta do vilarejo

**2026-11-29 · diagnóstico, sem otimizações.** Base fixada na `main`
`c10e28b` (v0.6.4); coletor `ec00ed9`, complemento de gravidade `2d03ed3`.
A `main` avançou em outro trabalho durante a tarefa: os números abaixo
**não são uma medição da v0.6.5/v0.6.6**. As metas futuras de 4K/Ultra/RT a
60 FPS reais, 120 FPS adicional e modo estável de 30 FPS em hardware antigo
estão no [protocolo e direção de engenharia](../PERF_01_OBSERVATORY.md).

## Ambiente e validade

Ryzen 7 5800X (8C/16T), RX 7700 XT (12 GB; DXGI: 12.080 MiB), RAM total
reconhecida pelo Windows 32.692 MiB de 32 GB instalados; Windows 11 Pro 26300, driver
**32.0.32029.2010**, MSVC 19.44.35228, SDK 10.0.26100.0. Profiling otimizado,
LTO/PGO desligados, Debug Layer/GBV desligados. Janela, VSync **off**, FPS
**livre**, culling ligado, raster nativo na resolução indicada, sombra 2048²
e PCF 3×3; sem RT, reconstrução temporal ou FG. Desktop 3840×2160/120 Hz,
prioridade High, afinidade 0xFFFF, plano Alto desempenho. Nenhuma qualidade
foi reduzida para medir; não existe preset Ultra nesta fundação.

Cada processo dura 8 s, com 2 s iniciais guardados como warmup e 6 s analisados.
Exploração, elementos e menus: cinco A + cinco A/A por resolução principal;
4K tem um processo por cenário. A campanha foi interrompida por outro jogo:
`campaign/menus-1920-AA-2` foi **excluído por concorrência comprovada**, preservado
e repetido em `continuation/`. As 16 capturas válidas anteriores foram mantidas.
Duas sessões (17h17 e 22h25), mesmo SHA-256 do executável; driver e plano
confirmados. Clocks, temperaturas, potência, preempções e overrides do driver
não foram medidos. Não há atribuição térmica nem estimativa de desperdício total.

O complemento físico (22h37) usa três pares A/A nas primárias e um processo
4K. Seu segundo binário só acrescenta a seleção do roteiro existente; não é
usado como variante de otimização contra o primeiro. Ambos os hashes estão
nos manifestos e ambos os executáveis foram preservados.

FPS abaixo é a taxa de frames **produzidos** pelo loop, N/tempo de parede;
não é 1/tempo GPU nem FPS exibido pelo monitor. O intervalo completo inclui
Present, fences e bombeamento de eventos. Percentis interpolados: mediana
das estatísticas dos processos A; máximo: maior frame de A e A/A. Outliers
permanecem. As imagens 4K foram abertas e conferidas; não houve playtest humano.

## Baseline medida

**76 processos válidos, 1.299.702 frames após warmup**, zero falhas de integridade
CPU/GPU, resolução, pausa ou overflow. Nenhum frame nessa janela ultrapassou
16,667 ms; isso não certifica estabilidade de longa duração ou hardware antigo.
Tempos em **ms**; sem confundir a cena raster simples com a meta gráfica futura.

| Cenário | Resolução | FPS produzidos | P50 | P95 | P99 | P99.9 | Máximo |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Exploração | 1080p | 3.428 | 0,290 | 0,347 | 0,408 | 0,597 | 7,382 |
| Exploração | 1440p | 2.607 | 0,388 | 0,452 | 0,507 | 1,335 | 5,524 |
| Exploração | 4K¹ | 1.587 | 0,644 | 0,733 | 0,797 | 1,428 | 1,870 |
| Magia: elementos | 1080p | 3.520 | 0,262 | 0,410 | 0,451 | 1,507 | 6,098 |
| Magia: elementos | 1440p | 2.837 | 0,346 | 0,404 | 0,463 | 0,860 | 7,628 |
| Magia: elementos | 4K¹ | 1.593 | 0,622 | 0,686 | 0,763 | 1,440 | 1,911 |
| Magia/física: gravidade | 1080p | 3.678 | 0,266 | 0,325 | 0,387 | 0,551 | 1,601 |
| Magia/física: gravidade | 1440p | 2.758 | 0,357 | 0,411 | 0,472 | 0,645 | 1,588 |
| Magia/física: gravidade | 4K¹ | 1.592 | 0,622 | 0,688 | 0,770 | 1,181 | 1,722 |
| Menus | 1080p | 2.950 | 0,332 | 0,389 | 0,452 | 0,608 | 5,684 |
| Menus | 1440p | 2.169 | 0,455 | 0,517 | 0,583 | 1,340 | 6,541 |
| Menus | 4K¹ | 1.239 | 0,800 | 0,863 | 0,942 | 1,773 | 1,953 |

¹ Amostra adicional, sem certificação de cauda. O cenário de magia/física
tem duas partes: `elements-e` combina cinco elementos (até quatro manifestações
simultâneas), mas ficou com apenas um corpo acordado e zero contatos na janela;
por isso `gravity` foi acrescentado: **10 corpos acordados, 9 sob campo, até
16 contatos**, 250 corpos no mundo. Cobre a bancada atual, não centenas de
corpos ativos nem muitos conjuradores.

**Subsistemas em 1440p**, mediana das médias por processo A, em **µs/frame**:

| Cenário | CPU update | CPU prep | CPU sombra / forward | CPU UI montar / gravar | Física / personagem / jogo | Fence² | Submissão² | GPU total / sombra / forward / UI |
| --- | ---: | ---: | --- | --- | --- | ---: | ---: | --- |
| Exploração | 40,7 | 48,6 | 28,4 / 13,9 | 15,2 / 3,4 | 1,53 / 0,62 / 0,93 | 197,9 | 49,2 | 284,6 / 46,2 / 208,2 / 3,3 |
| Elementos | 51,3 | 56,9 | 20,2 / 16,1 | 16,8 / 2,8 | 1,35 / 0,35 / 0,72 | 152,3 | 49,0 | 254,2 / 29,2 / 194,5 / 3,3 |
| Gravidade | 52,2 | 59,2 | 26,6 / 18,3 | 15,0 / 2,6 | 2,54 / 0,32 / 0,71 | 150,3 | 49,1 | 267,0 / 41,2 / 195,6 / 2,8 |
| Menus | 40,1 | 49,2 | 22,9 / 27,1 | 19,0 / 6,1 | 0 / 0 / 0 | 261,3 | 49,4 | 354,5 / 32,5 / 228,1 / 66,3 |

² Fence inclui recolha de recursos; submissão inclui Present, sem timer
separado. Update inclui UI e os ticks: colunas se sobrepõem e **não são somáveis**.
Em exploração, broadphase/narrowphase/solver medem 1,370/0,015/0,035 µs/frame;
em elementos, 1,241/0,004/0,006; gravidade, 1,567/0,140/0,661. Poucos frames
têm tick, pois a simulação roda
a 120 Hz. `PhysicsSync` não recebe chamadas nesse caminho de interpolação;
zero não significa sincronização gratuita. RPG/Elements/progressão internos
não têm decomposição separada exportável nesta campanha.

Em 1440p: exploração ≈150 draws forward +310 shadow, 209 mil triângulos forward,
513 descartes e 142 KiB de upload/frame; elementos ≈277+188, 96 mil, 592 e
142 KiB; gravidade ≈323+288, 86 mil e 172 KiB; menus **324+226**, 352 mil,
320 e **214 KiB**, com zero ticks. UI:
um draw; 35–113 KiB/frame. Triângulos shadow e descarte shadow não estão
contados separadamente pelo instrumento existente. Zero draws perdidos e
zero overflows. Estatísticas de todos os subsistemas/resoluções estão nos CSVs.

VRAM local estável: **111,6 / 131,4 / 182,6 MiB**, respectivamente 1080p/1440p/4K;
budget 11.312 MiB, memória não local ≈7,3 MiB. Arena: 1 MiB para dois slots.
Buffers: 4,43 MiB lógicos, 17,38 MiB alinhados — diferença de **12,95 MiB**,
não tempo de frame. RAM máxima: **171,0 MiB de working set** e **256,0 MiB
de private bytes**. O coletor reserva **36,03 MiB**, toca seus buffers progressivamente
e está incluído na RAM; não há teste de vazamento de longa duração.

Alocações recorrentes: ≈**1 por frame, 153 B**, inclusive em menus; o vetor
retornado por `takeCompletedGpuProfiles()` explica a recorrência por inspeção,
sem atribuição medida do tempo do alocador. Outros poucos eventos continuam
nos brutos. Coleta: **0,37–0,54 µs/frame** em média; consulta de memória ≈5–6 µs
a cada 0,5 s, incluída no frametime, sem subtração.

**Profiler isolado:** cinco processos de cada variante, 1.000 amostras de
1.000 escopos/worker: mediana off **0,9 µs**, on **50,1 µs**, controle off
**1,0 µs** → incremento medido **49,2 ns/escopo**. Medianas on: 47,9–50,5 µs.
O controle difere em um tick QPC (100 ns por lote). Isso não mede overhead
total no jogo, hooks, publicação/coleta, nem queries GPU; estes seguem indisponíveis
isoladamente. Não foi feita comparação enganosa Profiling × Distribution.

## Dez candidatos priorizados para investigação

Custos abaixo são envelopes observados, **não ganhos recuperáveis medidos**.
Sem alteração A/B não existe número demonstrado de tempo recuperado; não somar
linhas nem chamar toda espera de desperdício.

| Ordem | Evidência medida / hipótese a testar | Caminho crítico, impacto visual e risco |
| ---: | --- | --- |
| 1 | Maior frame: **7,628 ms**, dos quais **7,180 ms em FenceWait**; GPU desse frame e dois anteriores ≈0,457 ms | Capturar timeline de fila/Present/WDDM antes de alterar fences. Potencial de cauda, ganho desconhecido; risco **alto** para lifetime; sem concessão visual |
| 2 | Menu pausado redesenha 550 draws de mundo; em 4K, GPU sombra+forward ≈**0,491 ms** | Testar reaproveitamento do mundo parado. Potencial no caminho GPU; invalidar corretamente efeitos/resize/câmera, risco médio; preservar transparência/arte |
| 3 | Forward 4K: **0,423–0,456 ms**, maior passe GPU | Isolar pixel shading/PCF/overdraw com qualidade idêntica. Nenhum custo evitável já isolado; risco visual alto se simplesmente reduzir qualidade |
| 4 | RenderPrep: **49–60 µs CPU/frame**, limites e constantes refeitos por entidade | Identificar parte estática e suja; ganho limitado pelo overlap CPU/GPU. Risco médio de culling/transform obsoleto; imagem idêntica exigida |
| 5 | 324 forward +226 shadow nos menus; gravação dos dois passes ≈**50 µs CPU** | Quantificar repetição por mesh/material antes de instancing/ordenação. Retorno crítico incerto enquanto a CPU espera GPU; risco médio |
| 6 | UI 4K: **158 µs GPU** nos menus contra 7–8 µs no HUD | Medir cobertura e composição, sem retirar véu/texto legível. Risco visual médio; separar do reaproveitamento do mundo para não contar ganho duas vezes |
| 7 | Sombra 4K: **32–49 µs GPU**, mesmo mapa 2048² | Investigar trabalho estático repetido se a timeline justificar. Retorno pequeno nesta cena, risco alto de sombra stale/cintilação |
| 8 | ≈1 `new` de 152 B/frame na drenagem do profiler GPU | Candidato simples para zero-alloc, impacto visual nulo; custo crítico do alocador **não isolado**, risco baixo com contrato de capacidade preservado |
| 9 | Consultas de mira estão no tick do jogo; jogo ≈**18–20 µs/tick** nesta janela | Decompor P20/P25/P29 antes de reutilizar consultas; retorno atual pequeno, risco de resposta/seleção. Não culpar RPG nem extrapolar para muitos NPCs |
| 10 | Buffers ocupam **12,95 MiB** além dos bytes lógicos; uploads de criação esperam GPU no código | Investigar P19 em carregamento/streaming, fora da janela atual. Economia de memória potencial, ganho de frametime **indisponível**; risco alto de lifetime/sincronização |

P18 foi corrigido documentalmente: o vilarejo **já usa culling de câmera e luz**.
Nenhum desses candidatos foi otimizado nesta entrega.

## Gates e PERF-02

**P95/P99: não aprovados; P8 permanece aberto.** Nos seis pares de cenário/resolução
principais, A/A agregado (P95/P99) foi: exploração 1080p **+0,6/−0,3%**, 1440p
**−0,4/+0,4%**; elementos 1080p **−19,7/−11,2%**, 1440p **−0,8/−0,3%**;
menus 1080p **+0,1/+1,6%**, 1440p **−0,2/−0,6%**. Elementos 1080p excede
o limiar de investigação apesar do mesmo código. As primeiras sessões tiveram
mais cauda; os bins temporais mostram também mudança legítima de carga na rota.
Não há causa térmica demonstrada, nem isolamento causal dos stalls. 4K não tem
cinco processos/controle, e a campanha não reexecuta os workloads históricos
de P8. P99.9 descritivo não certifica um SLA. Gravidade teve A/A P95/P99
de −0,1/+0,4% (1080p) e +0,9/+2,1% (1440p), mas só **três** processos por
variante: requisito de cinco não cumprido.

Para a PERF-02, primeiro repetir a baseline no commit então atual: a `main`
avançou durante esta tarefa e os custos da v0.6.4 não certificam a v0.6.6.
Depois: (1) timeline calibrada de CPU/GPU/Present nos piores frames,
incluindo seus predecessores, e janelas mais longas por fase; (2) A/B de **um**
candidato de baixo risco com A/A e imagens equivalentes, começando pelo mundo
parado nos menus se o caminho crítico confirmar; (3) validar pacing real a
30/60/120 FPS e latência, com hardware antigo explicitamente escolhido.
O restante depende de evidência, não de ocupação ou promessa de ganho.

## Evidência e validação

Brutos, logs, hashes, séries por segundo, resumo por processo, ambiente e
capturas estão em `build/worktrees/perf-01/build/perf01/` no checkout principal:
`campaign/`, `continuation/`, `physics/`, `combined/`. A exclusão por concorrência
está no manifesto; o arquivo original continua no disco. Dentro do worktree,
o caminho é `build/perf01/`. `combined/summary.csv`, `per-process.csv`,
`analysis.json` e `profiler-summary.json` permitem conferir os números sem
carregar todos os brutos. [Reprodução e contratos dos instrumentos](../PERF_01_OBSERVATORY.md).

Build Profiling do coletor sem novos avisos; **4/4 testes direcionados** passaram:
publicação do profiler, UI, toques de input e `agi_village_ui_check`. Validação
dos CSVs confere IDs, GPU completa, resolução, ausência de overflow, pausa sem
ticks e execução dos roteiros. Suíte histórica de benchmarks e matriz de release
não foram executadas; esta é uma entrega de diagnóstico, não aprovação de release.

Integração sobre a `main` v0.6.6 (`3b87b12`, merge `fb66ea9`): novo build
Profiling sem avisos, os mesmos **4/4** passaram, nenhum pulado. O conflito
de CLI preservou os **640 frames** do `--ui-check` atual. Smoke funcional
separado de gravidade: 10.175 frames CPU, 10.176 perfis GPU, correspondência
completa e zero perdas/overflows. Logs ficam no worktree de integração em
`build/dev-profiling/logs/` e `build/perf01-smoke/`; seus números não entram
na baseline. Não houve push.
