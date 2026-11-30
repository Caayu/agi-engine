# Critérios de aprovação de releases

## Gate humano de gameplay (obrigatório)

Os gates técnicos abaixo não aprovam gameplay
([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)).
Toda entrega de gameplay registra, em separado:

| Estado | Quem o declara | Evidência mínima |
| --- | --- | --- |
| Implementação existente | quem implementa | commit e onde está integrado |
| Validação técnica automatizada | quem executa | comandos, presets, resultado |
| Validação humana de gameplay | o responsável | o que jogou, data, executável identificado (caminho, commit, horário) |
| Aprovação final | só o responsável | declaração explícita |

Sem o último, o status máximo é "implementada, aguardando validação humana".
Antes de pedir um playtest, confira que o executável indicado contém o commit em
questão (um jogo aberto impede religar o binário: `LNK1104`).

## Gates técnicos

Estes gates valem para a próxima release (coluna v0.3.0 atualizada no seu encerramento). A [auditoria de 2026-11-27](audits/2026-11-27-engineering-audit.md)
registra o que foi executado agora; não retroativamente certifica a v0.2.1.
Cada entrega deve registrar commit/diff, comando, ambiente, resultado e caminho
da evidência. Falha ou teste pulado não equivale a aprovação. Exceção precisa
de decisão explícita do responsável, justificativa e prazo no relatório.

| Gate obrigatório | Critério verificável | Auditoria 2026-11-27 (v0.2.1) | v0.2.2 (`e7704a8`) | v0.3.0 (fechamento, `9277781`) |
| --- | --- | --- | --- | --- |
| Compilação | Configure limpo e build completo Debug/Release/Profiling/Distribution, sem novos warnings, com SDK/compilador registrados | Passou (diretório reconfigurado; ver v0.2.2) | **Aprovado**: configure limpo corrigido (`30dd20c`), 4 perfis, 0 warnings | **Aprovado**: configure limpo `build/v030-closure`, 4 perfis, 0 warnings |
| Testes | Todos os testes CTest passam nos quatro perfis; nenhuma condição ignorada silenciosamente | 4/4 em cada perfil | 6/6 em cada perfil; `agi_gpu_diagnostics` **pulado** (não é aprovação) | **Aprovado**: 10/10 por perfil, **nenhum pulado**; no fechamento: TRS bit a bit, bindings do renderer e pares da broadphase contra oráculos escalares |
| Regressões | Caso que falhava antes, passa após correção e verifica comportamento observável | Força/torque CCD e dt inválido reproduzidos; inversa geral coberta | **Aprovado**: antigos preservados; publish/ack concorrente e geração de backend (mutante detectado) | **Aprovado**: golden hashes bit-exatos vs v0.2.2 (narrowphase + 4 trajetórias) também após o fechamento; mutantes detectados por testes e Debug Layer |
| Memória CPU | ASan em build isolado otimizado com símbolos; zero diagnósticos nos testes e fluxos adversariais relevantes | Suíte 4/4 passou com hooks/profiler desligados; não cobre todas as cargas | **Aprovado no escopo testado**: Release ASan com profiling OFF e ON, 6/6 cada, 0 relatórios; teste do profiler 50× sob ASan. Não prova ausência de races/leaks | **Aprovado no escopo testado**: ASan Release profiling OFF e ON, 10/10 cada (inclui os gates GPU com Debug Layer + GBV), 0 relatórios; stress 20× sob ASan. Não prova ausência de races/leaks |
| Concorrência | Sem races e com invariantes de publicação: contagem, duração, extremos, epoch e lifetime; schedule adversarial reproduzível | Pendente: publicação concorrente não coerente | **Aprovado no escopo testado** ([ADR 0002](adr/0002-profiler-publication.md)); 200× por perfil sem falhas; sem TSan | Sem mudança de concorrência (tudo em thread única); profiler 50× Release/Profiling/Debug, 0 falhas |
| D3D12 | Debug Layer/InfoQueue confirmados ativos, zero mensagens ERROR/CORRUPTION; validação GPU separada de performance | Não certificado | **Aberto (bloqueado)**: `D3D12SDKLayers.dll` ausente; teste retorna 77 | **Aprovado no escopo testado**: Debug Layer + InfoQueue + GPU-based validation ativos nos 4 perfis; `agi_gpu_diagnostics` e `agi_gpu_validation` (8 cenários do renderer) com 0 ERROR/CORRUPTION e 0 mensagens descartadas; mutante sem barreira da shadow map detectado (321 erros) ([evidência](releases/evidence/v0.3.0/d3d12-validation/README.md)) |
| Falhas GPU | Reset/Close/Signal/SetEvent/Wait/Present verificados; device removed não libera recursos como se fence tivesse concluído | Pendente | **Aprovado por injeção controlada** ([GPU_LIFETIME](GPU_LIFETIME.md)); sem device removal real/DRED | **Aprovado por injeção controlada**: `agi_gpu_failure_tests` nos 4 perfis + ASan; sem device removal real |
| Benchmark | Trabalho equivalente/observável, registros completos, ≥5 repetições por variante e investigação de regressões | 15 execuções arquivadas; DCE e janela GPU pendentes | **Aprovado para medianas/integridade**: 30 processos, amostras brutas, `_v2`, regressão de submissão investigada e corrigida; **cauda inconclusiva** (interferência do ambiente) | **Medianas e integridade: aprovado com ressalva** — controle A/A, amostras brutas, regressões de mediana investigadas (broadphase corrigida; `lookup_missing` classificada como layout e aberta); 7 processos por variante em `0f20e6a`, **4 rodadas completas** no commit final (campanha interrompida). **Cauda: não aprovada — exceção explícita**: resolução adiada para uma milestone de performance por autorização do responsável em 2026-11-28 ([encerramento](releases/v0.3.0_CLOSURE_REPORT.md), 11.6) |
| Documentação | Links locais válidos, status implementado/proposto explícito, ADRs, hashes históricos e HTML preservados | Ver auditoria e manifestos | **Aprovado**; ver [encerramento v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md) | **Aprovado**: ADR 0003–0006, plano v0.4, handoff, módulo 02; HTML e baselines preservados |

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

Desde 2026-11-29 a mesma receita existe como presets Ninja persistentes: `asan`
(profiling OFF) e `asan-profiling` (ON), com as mesmas flags de compilação e
link e sem benchmarks; `.\tools\agi.ps1 -Preset asan -Test '*'`. A matriz dos
quatro perfis também roda nos presets `dev`, `dev-debug`, `dev-profiling` e
`dev-distribution` ([fluxo](DEVELOPMENT_WORKFLOW.md)). **Mudança de política
explícita:** o CTest desses presets roda 8 testes em paralelo; os que abrem
janela ou device D3D12 compartilham o lock `desktop` e nunca rodam juntos. Os
critérios dos gates não mudaram: mesma suíte, mesmos testes, mesmo `N/N`.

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

- **Identidade e armazenamento (v0.3):** handle nulo, obsoleto, forjado (geração
  par/0), índice fora do limite; remoção do primeiro/último/meio com verificação
  de `validateInvariants()`; crescimento; ciclos longos sem crescimento do sparse;
  operações aleatórias contra oráculo; aposentadoria de geração com limite de teste;
  slot reutilizado não herda estado (warm start, vínculos).
- **Sincronização (v0.3):** equivalência com sync total após operações aleatórias;
  estáticos, cinemáticos, adormecidos, teleporte, múltiplas mudanças no mesmo
  tick, desvinculação, entidade destruída (com slot reutilizado), CCD/substeps e
  memória da lista limitada sem sync.
- **Scratch e alocação (v0.3):** capacidade provada documentada; contador de
  overflow testado como zero; zero alocação em regime estacionário somente em
  perfis com contador ativo (Distribution reporta "contador desligado").
- **Matemática (v0.3):** equivalência com a formulação genérica (igualdade para
  world; limite de erro derivado para normal), escalas negativas/não uniformes/
  singulares, quaternion não unitário, layout HLSL; imagens comparadas com
  tolerância definida e mesmas contagens de draw/triângulos.
- **Caminho dos dados e estado redundante (fechamento da v0.3):** quando uma
  reescrita promete o mesmo resultado, exigir igualdade **bit a bit** contra um
  oráculo escalar preservado no teste, em entradas finitas e degeneradas (±0,
  denormais, valores que estouram, ±inf, NaN; NaN compara por posição, não por
  payload); destino só de escrita totalmente sobrescrito; golden hashes da
  física inalterados. Para estado de command list espelhado em CPU: contagens
  de bindings, imagem independente da ordem de desenho, reenvio após `Reset`,
  recurso recriado entre frames, e pelo menos um mutante registrado que os
  testes e o Debug Layer detectem.
- **Lâmina e obstáculos (gate obrigatório da `v0.6.7`, cumprido desde a
  `v0.6.7A` e parte do CTest em todo preset):** a espada **desenhada** não
  fica mais de 1,5 cm dentro ou além de nada sólido (geometria estática e
  corpos que se movem), nos ticks **e nas poses desenhadas entre eles**, em
  repouso e em toda pose do golpe: parede de 6 cm e de 1 cm, porta trancada,
  destrancada e cinemática, corpo dinâmico, canto, corredor, teto baixo, golpe
  rápido (30 Hz e 54 rad/s), ataque começado a 55 e a 30 cm do obstáculo,
  personagem andando, correndo e girando, 30 a 240 Hz e três referenciais de
  gravidade; o aço mantém o comprimento (± 0,1 mm); o corte termina numa pose
  de contato e nenhuma posterior chega mais perto; nada atrás é atingido; em
  campo aberto os golpes são os mesmos, nos mesmos ticks; o resolvedor só diz
  "sem espaço" no caso que pede isso. `agi_blade_clearance_tests --gate`.
  Uma mudança em `engine/src/combat`, nas consultas de
  `RodMotionCast.cpp` ou em `ArcanaGame::swordFrame` roda também
  `agi_rod_motion_tests`, `agi_blade_lab_tests` e `agi_village --ui-check`.
  Método, provas, tolerâncias e limites: [a lâmina e o que é sólido](V0_6_7_BLADE_COLLISION.md).

## Performance e decisão de aprovação

Seguir a [metodologia](BENCHMARK_METHODOLOGY.md). Investigar diferenças >5% de
mediana ou >10% de P95/P99, sem supor causalidade térmica. Exigir equivalência
de imagem, contagens e trabalho, incerteza entre execuções e ≥1.000 frames por
repetição para gates de cauda. Estes limiares são triagem; o orçamento de cada
cena define aceitação. Não somar isoladamente metas CPU/GPU que se sobrepõem.

**Estacionariedade e cauda (acrescentado no fechamento da v0.3.0; torna o
critério mais estrito, não substitui a investigação):**

- Inspecionar a série de amostras dentro do processo antes de comparar
  medianas. Workload cujo conjunto de trabalho excede o L2 precisa de warmup em
  tempo (milissegundos); usar os IDs `_v2` de iteração densa. Mediana tirada
  dentro de um transiente não é evidência de regressão nem de ganho.
- Toda comparação de P95/P99 exige um **controle A/A** na mesma campanha: o
  binário base executado como variante adicional, intercalado, com ≥ 1.000
  amostras por processo e ≥ 5 processos por variante. Uma diferença acima de
  10% é atribuída ao código somente se exceder também a diferença
  controle × base do mesmo workload; nos dois casos a linha marcada é
  investigada e classificada no relatório.
- Registrar o controle de ambiente usado (prioridade, afinidade, plano de
  energia) e o que não pôde ser medido (frequência, temperatura, interrupções).

Zero-alloc precisa indicar capacidade, fase estacionária, caminhos cobertos e
política de overflow. Memória deve estabilizar após warmup em ciclos repetidos
de criação/destruição, com limites de RAM/VRAM definidos para a cena. Leak check
e orçamento completo ainda precisam de um protocolo específico por release.
Release pode conter pesquisa desativada; não pode vender proposta como entrega.
