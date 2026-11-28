# A/B — broadphase com scratch membro (v0.3.0, D04)

Release, mesma sessão, intercalado (before = `f349e3c`, after = árvore de trabalho
após `877baac` + D04), suíte padrão do harness, `--filter physics.broadphase`.

1. Primeira versão do D04 (bounds em `std::vector` membro acessado por
   referência): `physics.broadphase_512` 437,7 µs e `_1024` 1.827,8 µs numa
   execução isolada, contra 398,2 / 1.647,4 µs na baseline "before"
   (mediana de 5 rodadas): **+10%**.
2. Hipótese: `outPairs.push_back` pode aliasar `*this`, então o compilador recarrega
   o ponteiro de dados do vetor membro em cada iteração do laço interno O(N²).
3. Correção: ponteiro local `AABB* const worldBounds = m_boundsScratch.data()`.
4. A/B intercalado após a correção (mediana por processo, µs):

| Rodada | before 512 | after 512 | before 1024 | after 1024 |
| --- | ---: | ---: | ---: | ---: |
| 1 | 393,45 | 375,60 | 1.621,90 | 1.546,00 |
| 2 | 456,95 | 381,85 | 1.662,40 | 1.630,15 |
| 3 | 402,10 | 379,05 | 1.643,50 | 1.558,35 |

Alocações por amostra: 1,0 → 0,0. Conclusão: a regressão era do acesso via
membro, não da remoção da alocação; a hipótese de aliasing é compatível com o
resultado, mas o assembly do laço não foi comparado (não alegado como prova).
