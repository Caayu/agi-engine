# Critérios de aprovação de releases

Estes gates valem para a próxima release. A [auditoria de 2026-11-27](audits/2026-11-27-engineering-audit.md)
registra o que foi executado agora; não retroativamente certifica a v0.2.1.
Cada entrega deve registrar commit/diff, comando, ambiente, resultado e caminho
da evidência. Falha ou teste pulado não equivale a aprovação. Exceção precisa
de decisão explícita do responsável, justificativa e prazo no relatório.

| Gate obrigatório | Critério verificável | Auditoria 2026-11-27 (v0.2.1) | v0.2.2 (`e7704a8`) |
| --- | --- | --- | --- |
| Compilação | Configure limpo e build completo Debug/Release/Profiling/Distribution, sem novos warnings, com SDK/compilador registrados | Passou (diretório reconfigurado; ver v0.2.2) | **Aprovado**: configure limpo corrigido (`30dd20c`), 4 perfis, 0 warnings |
| Testes | Todos os testes CTest passam nos quatro perfis; nenhuma condição ignorada silenciosamente | 4/4 em cada perfil | 6/6 em cada perfil; `agi_gpu_diagnostics` **pulado** (não é aprovação) |
| Regressões | Caso que falhava antes, passa após correção e verifica comportamento observável | Força/torque CCD e dt inválido reproduzidos; inversa geral coberta | **Aprovado**: antigos preservados; publish/ack concorrente e geração de backend (mutante detectado) |
| Memória CPU | ASan em build isolado otimizado com símbolos; zero diagnósticos nos testes e fluxos adversariais relevantes | Suíte 4/4 passou com hooks/profiler desligados; não cobre todas as cargas | **Aprovado no escopo testado**: Release ASan com profiling OFF e ON, 6/6 cada, 0 relatórios; teste do profiler 50× sob ASan. Não prova ausência de races/leaks |
| Concorrência | Sem races e com invariantes de publicação: contagem, duração, extremos, epoch e lifetime; schedule adversarial reproduzível | Pendente: publicação concorrente não coerente | **Aprovado no escopo testado** ([ADR 0002](adr/0002-profiler-publication.md)); 200× por perfil sem falhas; sem TSan |
| D3D12 | Debug Layer/InfoQueue confirmados ativos, zero mensagens ERROR/CORRUPTION; validação GPU separada de performance | Não certificado | **Aberto (bloqueado)**: `D3D12SDKLayers.dll` ausente; teste retorna 77 |
| Falhas GPU | Reset/Close/Signal/SetEvent/Wait/Present verificados; device removed não libera recursos como se fence tivesse concluído | Pendente | **Aprovado por injeção controlada** ([GPU_LIFETIME](GPU_LIFETIME.md)); sem device removal real/DRED |
| Benchmark | Trabalho equivalente/observável, registros completos, ≥5 repetições por variante e investigação de regressões | 15 execuções arquivadas; DCE e janela GPU pendentes | **Aprovado para medianas/integridade**: 30 processos, amostras brutas, `_v2`, regressão de submissão investigada e corrigida; **cauda inconclusiva** (interferência do ambiente) |
| Documentação | Links locais válidos, status implementado/proposto explícito, ADRs, hashes históricos e HTML preservados | Ver auditoria e manifestos | **Aprovado**; ver [encerramento v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md) |

## Build e memória (PowerShell)

```powershell
cmake -S . -B build/audit -G "Visual Studio 17 2022" -A x64
foreach ($config in @('Debug', 'Release', 'Profiling', 'Distribution')) {
    cmake --build build/audit --config $config --parallel 1 -- /nr:false
    if ($LASTEXITCODE -ne 0) { throw "Build falhou: $config" }
    ctest --test-dir build/audit -C $config --output-on-failure --timeout 90
    if ($LASTEXITCODE -ne 0) { throw "Testes falharam: $config" }
}

# Em Developer PowerShell x64, para disponibilizar a DLL runtime do ASan:
# v0.2.2: /EHsc explícito (CMAKE_CXX_FLAGS substituído); repetir com
# -DAGI_ENABLE_PROFILING=ON para cobrir profiler e hooks de alocação.
cmake -S . -B build/audit-asan -G "Visual Studio 17 2022" -A x64 `
  -DAGI_ENABLE_PROFILING=OFF '-DCMAKE_CXX_FLAGS=/fsanitize=address /Zi /EHsc' `
  '-DCMAKE_EXE_LINKER_FLAGS=/INCREMENTAL:NO /DEBUG'
cmake --build build/audit-asan --config Release --parallel 1 -- /nr:false
ctest --test-dir build/audit-asan -C Release --output-on-failure --timeout 90
```

ASan aqui usa Release para evitar `/RTC1`; hooks globais ficam desativados para
não disputar interceptação de alocação. Isso deixa o caminho instrumentado do
profiler fora da cobertura ASan e não prova ausência de data races, leaks ou
UB numérico. Testes de concorrência e inspeção de ownership continuam necessários.
Não alegar TSan/UBSan no MSVC sem uma execução efetivamente suportada. LTO/PGO,
quando candidatos de release, exigem nova matriz de validação própria.

## Casos adversariais exigidos por área

- **Memória e identidade:** criar/remover/recriar entidades e corpos; invalidar
  referências; IDs antigos; capacidades zero, limite e overflow; alinhamento;
  falha de alocação; lifetime de resources após device/renderer; operações sobre
  entradas vazias. Testes não devem desreferenciar ponteiro já invalidado para
  “ver se funciona”; devem verificar que o contrato/API impede esse uso.
- **Física:** NaN/inf/dt inválido; força e torque constantes com 1/2/16 substeps;
  objetos muito rápidos/finos e rotativos; SAT quase paralelo, tangência e escala
  extrema; empilhamento prolongado, troca de dt e de normal com warm start;
  retirada de suporte e gravidade alterada em corpos adormecidos. Broadphase
  futura deve produzir superset do oracle quadrático em seeds registradas,
  sem perder pares em teleportes, remoções ou mudanças de tamanho.
- **Profiler:** coordenar pausas entre cada escrita e coleta; exercitar o loop
  begin/end real, recursão A→B→A, escopos atravessando epochs, threads efêmeras,
  consumidor atrasado, buffers cheios e desligamento. Validar tuplas, totais e
  política de perdas, não só ausência de NaN. Antes de jobs, aprovar ADR 0002
  e implementar uma suíte que hoje exponha as limitações.
- **GPU:** arena forçando várias páginas/limite/overflow; dois slots em voo;
  destruir mesh/texture/shadow/renderer durante gravação e após submissão;
  heap cheio; resize com frame aberto; shutdown/reinit; falha de Signal/Wait e
  device removal por injeção controlada. Nunca comparar performance com GPU
  validation ligada. DRED/InfoQueue ajudam a explicar a falha, não a ignorá-la.

## Performance e decisão de aprovação

Seguir a [metodologia](BENCHMARK_METHODOLOGY.md). Investigar diferenças >5% de
mediana ou >10% de P95/P99, sem supor causalidade térmica. Exigir equivalência
de imagem, contagens e trabalho, incerteza entre execuções e ≥1.000 frames por
repetição para gates de cauda. Estes limiares são triagem; o orçamento de cada
cena define aceitação. Não somar isoladamente metas CPU/GPU que se sobrepõem.

Zero-alloc precisa indicar capacidade, fase estacionária, caminhos cobertos e
política de overflow. Memória deve estabilizar após warmup em ciclos repetidos
de criação/destruição, com limites de RAM/VRAM definidos para a cena. Leak check
e orçamento completo ainda precisam de um protocolo específico por release.
Release pode conter pesquisa desativada; não pode vender proposta como entrega.
