# M4B.2 — quantização adaptativa, ensaio curto

AMD Ryzen 7 5800X, Windows x64, MSVC 19.44.35228, Release `/O2 /Ob2 /DNDEBUG`. `build/dev/benchmarks/agi_motion_quantized_bench.exe`, cinco processos sequenciais; cada caso usa 30 amostras após 6 blocos de warmup, 100 tempos por amostra. Rigs determinísticos de 77/128 joints: denso = três canais com 30 keys/joint, esparso = três canais com 30 keys em 1/4 dos joints, constante = três canais de uma key em 1/4. Timestamps float32, sem redução de keys. `quantized.csv` contém os cinco resultados por caso. Os valores abaixo são medianas das cinco medianas; µs/pose para sampling e µs/asset para construção.

| Joints | Tracks | Original B | Referência B | Quant B | Quant alocados B | Metadados quant B | Construir ref/quant µs | Sample original/ref/quant µs |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 77 | denso | 122.008 | 122.008 | 77.186 | 77.338 | 1.880 | 129,6 / 23.464,3 | 5,965 / 7,252 / 11,428 |
| 128 | denso | 202.792 | 202.792 | 128.288 | 128.440 | 3.104 | 203,8 / 40.318,4 | 10,354 / 10,240 / 15,945 |
| 77 | esparso | 33.088 | 33.088 | 21.440 | 21.592 | 1.880 | 42,9 / 16.087,7 | 2,677 / 2,696 / 3,754 |
| 128 | esparso | 53.032 | 53.032 | 34.400 | 34.552 | 3.104 | 63,7 / 26.015,9 | 4,108 / 4,044 / 5,622 |
| 77 | constante | 2.928 | 2.928 | 2.680 | 2.832 | 1.880 | 7,1 / 295,8 | 1,267 / 1,678 / 1,412 |
| 128 | constante | 4.776 | 4.776 | 4.384 | 4.536 | 3.104 | 7,8 / 482,8 | 2,097 / 2,873 / 2,354 |

O original acima é `AnimationClip::memoryBytes`, a referência é `encodedBytes`; nesta campanha deram o mesmo valor, mas não são grandezas universalmente equivalentes. `Quant B` inclui metadados, que não devem ser somados novamente; alocados inclui objeto e capacidade. Sampling usa zero bytes temporários além de `Pose` prealocada. Proporção de canais animados com fallback: **0/231 e 0/384** densos, **0/60 e 0/96** esparsos, sem canais animados nos casos constantes. Causa no teste de orçamento zero: `ErrorBudget`, fallback de 100% dos canais animados para o pacote sem perdas. Esse fallback é de **clip inteiro**, uma limitação explícita da primeira implementação.

Redução de dados codificados densos: **36,7%** para ambos os rigs, acima da meta inicial de 30%. Sampling quantizado medido: **1,58×/1,56×** a referência nos casos densos, acima da meta inicial de 1,25×. Construção inclui validação integral e oráculo em Clamp/Loop; o custo alto é offline. Erro máximo observado: **0,001107°** angular local e **0,000121 unidade** em modelo no pior caso denso, abaixo dos orçamentos propostos. Os números não estimam caudas nem outras arquiteturas; não houve controle A/A.
