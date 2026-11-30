# M4A.3 — máscaras densas e esparsas

AMD Ryzen 7 5800X, Windows x64, MSVC 19.44.35228, Release `/O2 /Ob2 /DNDEBUG`. Workload e fonte: `benchmarks/src/MotionMaskBench.cpp`; execução de cinco processos sequenciais de `build/dev/benchmarks/agi_motion_mask_bench.exe`. Cada processo: 100 personagens, rigs determinísticos de 77 e 128 joints, 40 amostras após 8 blocos de warmup, 8 frames/amostra. Tempo inclui blend local e propagação de modelo, exclui construção de esqueleto, poses, máscaras e buffers. `mask.csv` guarda a mediana de cada processo em µs/personagem/avaliação, alocações no trecho medido e checksum. A máscara densa tem peso 0,5 em todos os joints para duas poses e peso 1 nas quatro camadas; a esparsa usa os mesmos pesos em um joint de cada quatro e zero nos demais.

Medianas das cinco medianas (faixa das cinco entre parênteses):

| Joints | Operação | µs/personagem |
|---:|---|---:|
| 77 | SLERP duas poses | 15,575 (10,136–16,723) |
| 77 | máscara densa, duas | 15,813 (15,247–19,420) |
| 77 | máscara esparsa, duas | 11,987 (11,043–14,396) |
| 77 | Markley quatro poses | 35,941 (29,341–86,533) |
| 77 | máscara densa, quatro | 38,199 (23,294–81,496) |
| 77 | máscara esparsa, quatro | 23,005 (12,469–27,987) |
| 128 | SLERP duas poses | 28,445 (24,297–43,414) |
| 128 | máscara densa, duas | 28,672 (22,754–85,805) |
| 128 | máscara esparsa, duas | 20,500 (12,643–84,796) |
| 128 | Markley quatro poses | 72,286 (51,447–135,726) |
| 128 | máscara densa, quatro | 69,767 (52,835–127,950) |
| 128 | máscara esparsa, quatro | 34,331 (29,967–81,127) |

Alocações medidas: zero nos 60 resultados. Checksum denso igual ao caminho sem máscara correspondente, em todos os processos. Há variação e sobreposição grandes, provavelmente por carga concorrente não controlada; o ensaio **não resolve** o custo incremental de máscara densa nem permite estimar P95. Os caminhos esparsos fazem menos interpolações por joint, mas estes números não estabelecem ganho estável. Nenhuma campanha global foi feita.
