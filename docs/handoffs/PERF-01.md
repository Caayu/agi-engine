# PERF-01 — handoff

- [Baseline, candidatos e gates](../audits/2026-11-29-perf01-baseline.md);
  [protocolo, metas aspiracionais e reprodução](../PERF_01_OBSERVATORY.md).
- Base medida: `c10e28b` (v0.6.4), instrumentação `ec00ed9` e `2d03ed3`.
  76 capturas válidas, 1.299.702 frames após warmup; uma captura concorrente
  preservada e substituída explicitamente. Gate P95/P99 permanece aberto.
- Worktree da medição conservado em `build/worktrees/perf-01` no checkout
  principal; brutos e binários em seu `build/perf01/`. Não remover esse
  worktree/build antes de arquivar as evidências; `combined/sha256.csv` as identifica.
- Integração validada contra a main v0.6.6: build Profiling, 4/4 testes,
  smoke do exportador com 10.175 frames válidos. Sem otimização ou push.
- Próxima ação: repetir a baseline na main então atual e capturar timeline
  dos stalls de fence/Present antes de escolher a primeira otimização PERF-02.
