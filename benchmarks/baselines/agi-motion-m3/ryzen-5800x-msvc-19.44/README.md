# AGI Motion — primeira baseline escalar (M3)

Medição em 2026-11-30, worktree isolada `codex/agi-motion-m0`, código M0–M3
mais o harness `agi_motion_baseline`. É uma **baseline de custo**, não um gate de
release nem uma comparação de desempenho com Ozz.

## Ambiente e método

- AMD Ryzen 7 5800X (8 núcleos), Windows build 26300; MSVC 19.44.35228,
  C++20, Release `/O2 /Ob2 /DNDEBUG /MD /Gy /Gw /W4 /permissive-`, LTO/PGO
  desligados. Binário standalone, sem engine nem hooks do profiler.
- Um processo por vez, prioridade High e afinidade solicitada ao processador
  lógico 2; cinco processos, ordem dos casos invertida nos pares. Frequência,
  temperatura e outros processos da máquina não foram travados ou medidos.
- 77 ou 128 joints, hierarquia determinística binária ramificada
  (`parent=(i-1)/2`), quatro keyframes por canal em 2 s. Denso: TRS em todos
  os joints. Esparso: translação em cada quarto, rotação em cada oitavo e
  escala em cada décimo sexto joint; os demais canais usam bind. Quatro poses
  fonte e uma de saída por personagem. Rigs são sintéticos e de baixa
  profundidade; ainda não representam cadeias longas nem assets Forge reais.
- Contagens de 1, 100, 500 e 1000 personagens. Cada amostra executa pelo menos
  256 personagens equivalentes (repetições: 256, 3, 1, 1). `hierarchy` recebe
  locais preparados fora do cronômetro e mede `Pose::evaluate`; `pipeline`
  amostra quatro poses, faz blend de quatro e propaga o resultado. Tempo varia
  deterministicamente entre amostras. Checksum lê resultados após cada lote.
- Warmup de pelo menos 25 ms **por caso e processo**, depois 60 amostras por
  caso em cada um de cinco processos: 80 casos, 24.000 amostras. Os números
  abaixo são **mediana das cinco medianas** e **mediana dos cinco P95** em
  microssegundos por personagem. P95 com 60 amostras/processo é descritivo;
  não sustenta alegação de cauda ou regressão sem campanha A/A de 1000+
  amostras por processo. CSVs brutos e intervalos entre processos acompanham
  esta baseline.

## Custo medido

Todos os números em µs por personagem. A tabela compacta mostra o pipeline
completo em todas as contagens; [summary.csv](summary.csv) contém os 80 casos.

| Joints | Tracks | 1 | 100 | 500 | 1000 | P95 em 1000 |
| ---: | :--- | ---: | ---: | ---: | ---: | ---: |
| 77 | esparsas | 15,73 | 15,62 | 15,85 | 16,05 | 17,63 |
| 77 | densas | 25,98 | 25,92 | 26,30 | 26,53 | 32,58 |
| 128 | esparsas | 26,02 | 26,21 | 26,79 | 26,84 | 30,01 |
| 128 | densas | 44,56 | 44,58 | 44,10 | 43,69 | 50,31 |

Componentes isolados em 1000 personagens, mediana µs/personagem:

| Joints | Tracks | Sampling | Blend 2 | Blend 4 | Hierarquia | Pipeline |
| ---: | :--- | ---: | ---: | ---: | ---: | ---: |
| 77 | esparsas | 1,55 | 3,18 | 5,77 | 3,72 | 16,05 |
| 77 | densas | 4,08 | 3,08 | 5,78 | 3,74 | 26,53 |
| 128 | esparsas | 2,71 | 5,69 | 9,71 | 6,26 | 26,84 |
| 128 | densas | 7,28 | 5,20 | 9,44 | 6,08 | 43,69 |

Preparação fora do trecho cronometrado inclui construção do esqueleto e clip,
cinco poses por personagem e sua amostragem inicial. Memória abaixo soma
`sizeof` e capacidades dos vetores próprios; exclui metadados do alocador.
Dados completos de preparação/memória estão em [memory.csv](memory.csv).

| Joints | Tracks | Preparação 1000 (ms) | Compartilhado (B) | Por personagem (B) | Total 1000 (MiB) |
| ---: | :--- | ---: | ---: | ---: | ---: |
| 77 | esparsas | 15,66 | 12.308 | 34.200 | 32,63 |
| 77 | densas | 28,93 | 25.948 | 34.200 | 32,64 |
| 128 | esparsas | 32,90 | 20.444 | 56.640 | 54,04 |
| 128 | densas | 52,90 | 52.608 | 56.640 | 54,07 |

O override de `operator new/new[]` contou **0 alocações** nas 24.000 amostras
do trecho medido. O contador não cobre alocadores externos ou metadados do
heap. Cada amostra teve checksum e a campanha produziu valores variados.

## Achados e limites

- O pipeline denso de 128 joints custa mais que o esparso no mesmo workload;
  quatro chamadas de sampling por personagem tornam a densidade de tracks
  relevante. Os custos isolados e do pipeline são próximos em ordem de
  grandeza, mas não permitem atribuição causal fina sem perfil por fase.
- Houve variação entre processos. Em `128/sparse/1000/blend4`, as medianas
  ficaram de 9,46 a 16,68 µs/personagem; o valor central foi 9,71. Não
  atribuímos a oscilação a frequência, temperatura ou concorrência sem logs
  desses fatores. P95 é apresentado somente como descrição desta execução.
- Um teste dirigido de continuidade com rotações X de +170° e −170° e 10% de
  identidade mostrou **delta 0,440735** na posição de um vetor unitário quando
  os pesos das duas primeiras poses trocaram de `0,4501/0,4499` para
  `0,4499/0,4501`. A âncora mudou e o blend ponderado saltou. O teste relata
  esse valor sem estabelecer a descontinuidade como comportamento desejado.
  Corrigir/definir a média de rotações é pré-requisito para transições suaves.
- Não houve medição ARM64, GPU, consumo de energia, cache miss, frequência ou
  temperatura. O teste não cobre rig humano, criatura específica, cadeias
  profundas, animação comprimida nem interação com outros sistemas da engine.

## Ozz e próximos passos

Não há número Ozz nesta baseline. A [versão oficial 0.17.0](https://github.com/guillaumeblanc/ozz-animation/releases/tag/0.17.0)
é candidata fixada para comparação futura. O [runtime documentado](https://guillaumeblanc.github.io/ozz-animation/documentation/animation_runtime/)
usa keyframes comprimidos, cache de sampling e transforms SoA; exige chaves
de ponta em todos os tracks otimizados. O AGI Motion atual usa chaves float
sem compressão, busca por canal e `slerp`; a semântica de interpolação e a
precisão do Ozz precisam ser verificadas no código fixado antes de comparar.
Construir assets equivalentes no pipeline oficial, separar preparação de
execução e executar no mesmo hardware não coube nesta campanha curta. O
harness, CSVs e checksums foram preservados para isso, sem dependência Ozz na
engine.

**M4A:** transições interrompíveis, máscaras por joint e aditivos, começando
pela continuidade da média de rotações; manter testes escalares e medir custo
incremental. **M4B:** compressão e layout de chaves, com oráculo de precisão,
memória e custo de descompressão; só então uma comparação alinhada com Ozz.
Oportunidades a investigar, não implementadas: cursor de sampling por
instância, layout SoA/contíguo por tempo, custo de normalizações no blend,
validação por joint e layouts de pose. Priorizar após medir perfis reais.

Reprodução: `tools/agi.ps1 -Target agi_motion_baseline`; depois
`benchmarks/run_motion_baseline.ps1 -Samples 60 -WarmupMs 25 -Runs 5` e
`benchmarks/summarize_motion_baseline.ps1 -OutputDirectory build/results/agi-motion-recheck`.
O script recusa sobrescrever uma baseline existente. Os arquivos `raw-1.csv` a
`raw-5.csv` e `meta-1.csv` a `meta-5.csv` contêm as amostras e preparação.
