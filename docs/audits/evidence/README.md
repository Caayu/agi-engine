# Evidência da auditoria de 2026-11-27

Logs de build/teste copiados das execuções locais, sem substituir baselines.
O build original Release passou 3/3; `regressions-before.txt` mostra as nove
assertions que falharam com os novos testes antes das correções.

- `build-release.txt`, `build-Debug.txt`, `build-Profiling.txt`,
  `build-Distribution.txt`: builds completos após correção.
- `test-release.txt`, `test-Debug.txt`, `test-Profiling.txt`,
  `test-Distribution.txt`: quatro testes aprovados por perfil.
- `build-asan-final.txt`, `test-asan.txt`: relink ASan com `/DEBUG` e quatro
  testes aprovados. Configuração Release, `/fsanitize=address /Zi`, hooks e
  profiling OFF, `/INCREMENTAL:NO /DEBUG`. Runtime do MSVC no PATH.
- `integrity.json`: checagens estáticas de documentação, HTML, shaders e
  preservação dos arquivos históricos. Não é teste de interação em navegador.

Os logs contêm caminhos locais da máquina auditada. Não houve coleta de senhas,
credenciais, variáveis de ambiente completas ou arquivos pessoais. Fonte e
resultados dos benchmarks estão no [manifesto](../../../benchmarks/audits/2026-11-27/README.md).
