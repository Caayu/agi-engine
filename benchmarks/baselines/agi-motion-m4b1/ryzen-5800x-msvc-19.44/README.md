# M4B.1 — pacote de referência

AMD Ryzen 7 5800X, Windows x64, MSVC 19.44.35228, Release `/O2 /Ob2 /DNDEBUG`. Cinco processos sequenciais de `build/dev/benchmarks/agi_motion_compression_bench.exe`. Workload determinístico de 77/128 joints, translação em metade e rotação em um terço dos joints, dois keyframes não uniformes por canal presente; escala ausente. Cada processo faz 20 construções (mediana), depois 40 amostras após 8 blocos de warmup, com 100 tempos por bloco. A mediana de sampling é µs/pose; a de construção é µs/asset. Dados por processo: `reference.csv`.

| Joints | Construção | Sampling original | Reconstrução de referência | Original `memoryBytes` | Pacote codificado | Metadados do pacote | Objeto + capacidade |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 77 | 3,000 µs | 1,894 µs | 2,022 µs | 4.724 B | 4.176 B | 1.888 B | 4.240 B |
| 128 | 4,500 µs | 3,217 µs | 3,519 µs | 7.320 B | 6.880 B | 3.112 B | 6.944 B |

Números são medianas das cinco medianas. `encodedBytes` inclui header, intervalos e chaves; `metadataBytes` é header + intervalos (subconjunto, não somar novamente); `allocatedBytes` inclui objeto e capacidade. `samplingTemporaryBytes` é zero, além dos buffers de `Pose` prealocados pelo chamador. `read` e `encode` alocam durante construção/validação. O ganho de memória neste workload vem da capacidade exata do pacote, sem quantização; não extrapolar para clips densos ou outras distribuições de canais. A reconstrução ficou cerca de 7%/9% mais lenta que `AnimationClip::sample` nestes rigs, por leituras via `memcpy` não alinhado; não há gate de cauda ou controle A/A nesta campanha curta.
