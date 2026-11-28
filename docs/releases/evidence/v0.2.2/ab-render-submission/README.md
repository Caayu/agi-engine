# A/B intercalado — render.submission (Release, 2026-11-27)

`agi_benchmarks --filter render.submission --csv <arquivo>`, parâmetros padrão
(seed 2786984448, warmup 15, amostras 80/60), ordem AB/BA alternada por rodada,
sem builds/testes simultâneos. Coluna 11 = `median_us`.

| Variante | Código | Arquivos | 256 ent. (medianas µs) | 2000 ent. (medianas µs) |
| --- | --- | --- | --- | --- |
| A | `b36e2a9` (pré-Codex), worktree `../ag-engine-ab-base` | `A_r*.csv`, `A2_r*.csv` | 119,5–126,6 | 892,5–924,5 |
| B | `5fca9ea` (`weak_ptr::lock()` por draw) | `B_r*.csv` | 210,1–213,5 | 1612,8–1619,7 |
| C | `5fca9ea` + `44b532a` (geração) | `C2_r*.csv` | 115,0–119,9 | 879,5–901,9 |

Sessão 1: A vs B. Sessão 2: A vs C. Conclusão limitada a esta máquina e a este
workload: a regressão B é reproduzível e desaparece ao trocar apenas o guarda
de ownership por comparação de geração. A diferença residual C < A (~3%) não
foi investigada e não é atribuída a nenhuma causa.
