# M4A.4 — custo da animação aditiva

AMD Ryzen 7 5800X, Windows x64, MSVC 19.44.35228, Release `/O2 /Ob2 /DNDEBUG`. Cinco processos sequenciais de `build/dev/benchmarks/agi_motion_additive_bench.exe`; fonte do workload: `benchmarks/src/MotionAdditiveBench.cpp`. Rigs determinísticos de 77 e 128 joints, 100 personagens, 40 amostras após 8 blocos de warmup, 8 avaliações/amostra. Máscara densa ativa todos os joints; esparsa ativa um em cada quatro. Peso global 0,5. Resultados por processo e checksums em `additive.csv`.

| Joints | Etapa | Mediana das medianas | Faixa entre processos |
|---:|---|---:|---:|
| 77 | construir delta, µs/asset | 5,200 | 5,200–5,400 |
| 77 | aplicar densa, µs/personagem | 8,601 | 8,438–8,755 |
| 77 | aplicar esparsa, µs/personagem | 3,022 | 2,994–3,185 |
| 77 | avaliar hierarquia após densa, µs/personagem | 3,808 | 3,726–3,937 |
| 77 | avaliar hierarquia após esparsa, µs/personagem | 4,031 | 3,973–4,056 |
| 128 | construir delta, µs/asset | 9,000 | 8,900–9,200 |
| 128 | aplicar densa, µs/personagem | 14,431 | 14,201–14,835 |
| 128 | aplicar esparsa, µs/personagem | 4,925 | 4,810–5,089 |
| 128 | avaliar hierarquia após densa, µs/personagem | 6,302 | 6,090–6,368 |
| 128 | avaliar hierarquia após esparsa, µs/personagem | 6,570 | 6,547–6,708 |

Construção fez **uma alocação por delta** e produziu assets de **3.112 bytes** (77) e **5.152 bytes** (128), incluindo objeto e capacidade. Aplicação e avaliação tiveram **zero alocações medidas** em todos os processos. Construção, aplicação e avaliação são cronômetros separados; a preparação de esqueleto, poses e máscaras fica fora dos três. A aplicação esparsa custa menos neste workload porque evita interpolação nos joints de peso zero; a avaliação ainda percorre a hierarquia inteira. Não houve controle A/A, caudas ou outras plataformas; os números são baseline dirigida, não orçamento de desempenho.
