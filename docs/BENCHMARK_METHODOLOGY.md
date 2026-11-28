# AGI Engine — Metodologia de Benchmarking e Profiling (`v0.2.1`)

Este documento separa o comportamento do harness atual do protocolo exigido
para futuras comparações. A [auditoria de 2026-11-27](audits/2026-11-27-engineering-audit.md)
identificou limitações de observabilidade, DCE e amostragem GPU; resultados
históricos permanecem úteis, mas não são livres de distorções sistemáticas.

---

## 1. Princípios Experimentais

1. **Determinismo de Carga de Trabalho:**
   - O harness usa `std::mt19937_64` com semente padrão fixa (`0xA61E0200`, sobrescritível via `--seed`). Isso permite repetição na mesma implementação de STL e workload; distribuições reais da biblioteca não garantem identidade entre toolchains. Registre seed, compilador e versão do workload.
2. **Prevenção de Eliminação de Código Morto (DCE):**
   - Até a v0.2.1, `doNotOptimize` observava no máximo oito bytes e os callers consumiam apenas componentes do resultado; aqueles números não provam a operação completa.
   - Desde a v0.2.2 os kernels matemáticos ficam em `benchmarks/src/MathWorkloads.cpp` (TU opaca, `/GL-`, listagem `/FAs`), escrevem todas as saídas em memória e um hash FNV de todos os bytes é calculado fora do intervalo cronometrado. Por isso os IDs mudaram para `*_v2`; os IDs sem sufixo permanecem apenas como histórico e **não** são comparáveis com `_v2`. A listagem de assembly deve ser reinspecionada a cada mudança de toolchain/flags; LTO exige validação separada.
3. **Aquecimento Explícito (*Warm-up*):**
   - Cada benchmark executa $W$ iterações não cronometradas antes da coleta das $S$ amostras para aquecer caches de instruções/dados (L1/L2/L3), preditores de desvio, tabelas de páginas (TLB), alocadores do driver D3D12 e estados internos de PSOs na GPU.
   - Na física completa, warmup avança o mundo e sleeping é desativado. Isso **não demonstra regime estacionário**: contatos e posições continuam mudando. Registre contatos, pares e substeps por amostra; distinga carga evolutiva de estado fixo restaurado entre amostras.
4. **Isolamento Gráfico de VSync e Compositor (DWM):**
   - O modo offscreen (`nativeWindowHandle = nullptr`, `1280x720`) remove Present/VSync do caminho medido. DWM, outros processos e o driver ainda compartilham GPU e podem interferir no agendamento. Não equivale a uma GPU isolada.
   - Em modo janela (`agi_sandbox`), a engine consulta `DXGI_FEATURE_PRESENT_ALLOW_TEARING` (DXGI 1.5) e utiliza `DXGI_PRESENT_ALLOW_TEARING` quando VSync é desativado (`F3` ou `ApplicationConfig::vsync = false`).
5. **Preservação Histórica de Baselines:**
   - Resultados oficiais são arquivados de modo imutável em `benchmarks/baselines/<versao>/<hardware>/` com hashes SHA-256, ambiente, flags de compilação e CSV/JSON brutos, nunca sobrescrevendo medições anteriores.

---

## 2. Instrumentação, Contratos de Concorrência e Fontes de Tempo

### 2.1. Cronometragem de CPU (`CpuProfiler` e Harness)
- **Fonte:** `QueryPerformanceCounter` / `QueryPerformanceFrequency`. `10 MHz` e tick de `100 ns` foram observados nesta máquina; não são constantes universais nem o clock de execução da CPU. A implementação pode usar TSC ou contador de plataforma. Consulte a [documentação QPC da Microsoft](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps).
- **Publicação por epoch (`v0.2.2`, [ADR 0002](adr/0002-profiler-publication.md)):**
  - Cada thread produtora escreve somente em um banco privado (3 por slot, 64 slots) e numa pilha fixa de 64 instâncias que guarda o tempo dos filhos por instância (recursão A→B→A conserva tempo exclusivo).
  - O banco completo é publicado pelo produtor (`release`), lido pelo coletor (`acquire`) e devolvido com acknowledgment antes de ser reutilizado. Não há leitura de agregados em escrita nem exchange de campos independentes.
  - Scopes fora de qualquer epoch (antes do primeiro `beginFrame()`) e scopes sem banco livre são descartados e contados em `droppedScopeCount()`; o contador é cumulativo até `resetHistory()`, portanto um snapshot com `complete=false` pode refletir perdas anteriores (por exemplo, warmup da física executado fora de frame). Os tempos cronometrados pelo harness não dependem desse campo.
  - `lastFrameProfile()` é cumulativo para o epoch fechado; lotes atrasados atualizam o epoch original (`lateData`). Soma entre threads é trabalho agregado, não latência.
  - A v0.2.1 usava atomics por campo; aqueles snapshots podiam misturar tuplas de coletas diferentes e subcontavam exclusivo em recursão mútua.

### 2.2. Cronometragem de GPU (`ID3D12QueryHeap` Assíncrono)
- **Fonte:** `D3D12_QUERY_HEAP_TYPE_TIMESTAMP` na fila `DIRECT`, calibrado por `ID3D12CommandQueue::GetTimestampFrequency()` (`100 MHz` = resolução de `10 ns` na Radeon RX 7700 XT).
- **Fluxo sem stalls globais:**
  1. Durante a gravação da lista de comandos no slot $i \in \{0, 1\}$, cada passagem ativa (`TotalFrame`, `ClearAndSetup`, `ShadowPass`, `ForwardPass`) aloca densamente um par de queries (`EndQuery` no início e no fim).
  2. Antes de `commandList->Close()`, uma única instrução `ResolveQueryData` copia apenas as queries efetivamente gravadas para a fatia do slot $i$ em um buffer `D3D12_HEAP_TYPE_READBACK`.
  3. Dois frames depois, em `beginFrame()`, logo após o aguardo natural do fence daquele slot específico (exigido pelo D3D12 antes de `CommandAllocator::Reset`), os timestamps resolvidos são lidos da memória `READBACK` com **zero waits adicionais**.
- **Separação CPU vs GPU:** Cada `GpuPassTiming` pareia a duração intra-command-list medida no hardware gráfico (`gpuDurationUs`) com o tempo gasto pela CPU gravando os comandos daquela mesma passagem (`cpuRecordUs`). Note que comparar os dois valores sem `GetClockCalibration` ou captura de timeline mede razão de durações, não ocupação absoluta na linha do tempo.

### 2.3. Telemetria de Memória (`MemoryTracker` e `GraphicsMemoryStats`)
- **CPU Heap (`operator new`/`delete`):** Em builds com `AGI_ENABLE_PROFILING=1`, as 20 sobrecargas globais substituíveis de `operator new`/`delete` no módulo executável contabilizam alocações e bytes reportados pelo CRT (`_msize` / `_aligned_msize`) em contadores atômicos alinhados em `64 B`. Consulte a seção de cobertura e limitações em [PERFORMANCE_BASELINE.md](PERFORMANCE_BASELINE.md) para detalhes sobre fronteiras de DLLs e chamadas `malloc`/`HeapAlloc`.
- **GPU & VRAM:** Consulta `IDXGIAdapter3::QueryVideoMemoryInfo` (segmentos `LOCAL` e `NON_LOCAL`), ocupação de heaps `RTV`/`DSV`/`SRV` e bytes lógicos vs bytes físicos alinhados pelo driver (`ID3D12Device::GetResourceAllocationInfo`).

---

## 3. Métricas Estatísticas Reportadas

Para cada workload com $N$ amostras $\{x_1, \dots, x_N\}$ ordenadas em $\{x_{(1)} \le \dots \le x_{(N)}\}$:

| Métrica | Definição / Interpretação |
| :--- | :--- |
| **`Mean (us)`** | Média amostral $\bar{x} = \frac{1}{N}\sum_{i=1}^N x_i$. Sensível a *outliers* de escalonamento do SO. |
| **`Med / P50 (us)`** | Mediana interpolada. Métrica central primária para comparar custo algorítmico estável. |
| **`P95 (us)` / `P99 (us)`** | Percentis 95 e 99. Essenciais em engines de tempo real para detectar *frame spikes* (*stutter* em `16,67 ms` / `8,33 ms`). |
| **`StdDev (us)`** | Desvio-padrão amostral corrigido de Bessel $s = \sqrt{\frac{1}{N-1}\sum (x_i - \bar{x})^2}$. |
| **`CV (%)`** | Coeficiente de Variação $100 \times \frac{s}{\bar{x}}$. Valores `< 5%` indicam alta estabilidade; valores `> 15%` sinalizam interferência de SO, alocador ou transientes dinâmicos da simulação. |
| **`IQR (us)`** | Amplitude interquartil $P_{75} - P_{25}$ (exportada em JSON/CSV), medida robusta de dispersão imune a extremos isolados. |
| **`Allocs` / `Heap Bytes`** | Média de alocações via `operator new` e bytes CRT correspondentes por amostra executada no módulo principal. |

---

## 4. Configurações Reproduzíveis de Build

| Configuração | Flags C++ (MSVC x64) | Símbolos PDB | `AGI_ENABLE_PROFILING` | Uso Recomendado |
| :--- | :--- | :---: | :---: | :--- |
| **`Debug`** | `/Od /Ob0 /Zi /RTC1` | Sim | `1` (Ativo + D3D12 Debug Layer) | Validação funcional, barreiras D3D12 e diagnóstico de falhas. |
| **`Release`** | `/O2 /Ob2 /DNDEBUG /Gy /Gw` | Não | `1` (Padrão) | Execução otimizada com telemetria leve ativa. |
| **`Profiling`** | `/Zi /O2 /Ob2 /Oy- /DNDEBUG /Gy /Gw` | Sim (`/DEBUG /OPT:REF /OPT:ICF`) | `1` (Ativo) | **Configuração oficial de análise:** otimização idêntica a Release + frame pointers e PDB para PIX, Superluminal, VTune e WPA. |
| **`Distribution`** | `/O2 /Ob2 /DNDEBUG /Gy /Gw` | Não | `0` (Removido em compilação) | Binário final de distribuição sem overhead de instrumentação. |

### Como Executar e Exportar Resultados (Sem Sobrescrever Baselines Históricas)

```powershell
# 1. Configurar e compilar os perfis Profiling, Release e Distribution
cmake --preset msvc-x64
cmake --build build --config Profiling
cmake --build build --config Release
cmake --build build --config Distribution

# 2. Executar a suíte completa gravando em diretório separado (nunca sobrescreva benchmarks/baselines/v0.2.0/)
.\build\benchmarks\Profiling\agi_benchmarks.exe `
    --json build/benchmark_results/run_local_profiling.json `
    --csv  build/benchmark_results/run_local_profiling.csv

# 3. Executar subconjunto filtrado ou comparar adaptador de software WARP12
.\build\benchmarks\Profiling\agi_benchmarks.exe --filter physics.narrowphase
.\build\benchmarks\Profiling\agi_benchmarks.exe --filter render --prefer-warp
```

### Fluxo Opcional de LTO e PGO

```powershell
# Link-Time Optimization (IPO / LTCG)
cmake --preset msvc-x64-lto
cmake --build build-lto --config Profiling

# Profile-Guided Optimization (Fase 1: Instrumentar e Treinar -> Fase 2: Otimizar)
cmake --preset msvc-x64-pgo-instrument
cmake --build build-pgo --config Release
.\build-pgo\benchmarks\Release\agi_benchmarks.exe
cmake --preset msvc-x64-pgo-optimize
cmake --build build-pgo --config Release
```

---

## 5. Limitações Conhecidas da Metodologia Atual

1. **Frequência dinâmica de clock (Boost CPU/GPU):** Warmup não controla temperatura nem boost. Sem logs de clocks/temperatura/potência, causas térmicas são hipóteses, não explicação comprovada para diferenças de qualquer magnitude.
2. **Resolução sub-microssegundo:** Use a frequência QPC consultada no runtime. Lotes amortizam timer e quantização; dividir o tempo pelo número de operações fornece custo médio do loop observado, não latência isolada nem prova de matriz completa.
3. **Escopo dos hooks de alocação (`operator new` vs C/Win32/DLLs):** Os ganchos globais `operator new`/`delete` rastreiam alocações C++ originadas no executável estaticamente vinculado, mas não interceptam chamadas diretas a `malloc`/`HeapAlloc`/`VirtualAlloc` nem alocações internas dentro de DLLs externas do sistema ou do driver D3D12 (UMD).
4. **Ausência de calibração temporal unificada CPU–GPU:** Os timestamps de GPU medem durações precisas dentro da lista de comandos, mas não substituem capturas de timeline de hardware (PIX / RGP / GPUView) para quantificar ociosidade global das unidades de execução da GPU.

5. **Janela GPU:** Até a v0.2.1 o backend expunha somente o último frame concluído (intermediários perdidos, warmup podia entrar, cauda não drenada). Desde a v0.2.2 existe fila limitada de 256 perfis identificados pelo ID da submissão; `render.offscreen_*` seleciona `[firstFrameId, firstFrameId+samples)`, drena após `waitIdle()` fora do intervalo cronometrado e exporta amostras, esperadas/coletadas/ausentes, P99, IQR e desvio. Ausência ou descarte marca o caso como `failed`. Médias GPU v0.2.1 não são comparáveis com as v0.2.2 como mesma estatística. `TotalFrame` continua excluindo resolve/present e não mede latência de entrada.
6. **Escopo CPU gráfico:** `render.submission_cpu_*` cronometra `renderScene`, isto é, preparação/gravação. Não mede toda a submissão, `beginFrame`, `endFrame` ou espera. Dois passes justificam dois draws por objeto; draw count não mede entidades visíveis de um jogo.
7. **Cobertura de alocações:** Zero em Distribution significa instrumentação desativada. Contadores globais sofrem compartilhamento real entre threads; padding não o remove. Snapshots de frame exigem coordenador único e produtores sincronizados.

## 6. Protocolo para uma comparação publicável

1. Registrar commit e diff, hash dos binários, compilador/SDK, flags, perfil,
   hardware/adaptador/WARP, driver, resolução, qualidade, seed, warmup e amostras.
   Preservar resultados originais e distinguir JSON agregado de amostras brutas.
2. Validar equivalência do trabalho: contagens, contatos, operações observadas,
   imagens/qualidade e assembly dos kernels puros. Não reduzir carga para ganhar números.
3. Executar sem build/teste concorrente e registrar atividades do ambiente.
   Comparar A/B em ordem alternada (AB/BA), pelo menos cinco processos por variante.
   Medir clocks, potência e temperatura quando houver infraestrutura; registrar
   explicitamente quando indisponíveis. QPC e timestamp GPU não substituem esses logs.
4. Exportar, em evolução futura do harness, amostras CPU/GPU com IDs e metadados
   por execução. Calcular mediana, P95, P99, IQR e intervalos de confiança entre
   execuções. Com 60–120 amostras, P99 depende de pouquíssimos extremos e não
   sustenta SLA de stutter. Para gate de cauda, usar ao menos 1.000 frames válidos
   por repetição em cena representativa, sem descartar outliers silenciosamente.
5. Separar distribuição dentro de um processo de variação entre processos.
   CV alto dispara investigação, não autoriza apagar execução. Diferença entre
   Profiling e Distribution mistura hooks, profiler, flags/layout e consultas GPU;
   não isola custo de `_msize`, atomics ou RAII. Para overhead, variar um fator
   por vez, com microbenchmark vazio e workloads com/sem contenção.
6. Investigar regressão de mediana >5% ou P95/P99 >10% (limiares de triagem,
   não leis estatísticas). Aprovação requer explicação reproduzível, incerteza
   reportada e orçamento da cena; dados inconclusivos ficam pendentes.

LTO/PGO são opções disponíveis, ainda não validadas nesta auditoria. Treino PGO
precisa representar o jogo e separar corpus de treino/avaliação. Nenhuma taxa
de microbenchmark equivale ao FPS de Northern Valley.

## 7. Estacionariedade, controle A/A e ambiente (fechamento da v0.3.0)

Três lições do fechamento da v0.3.0, com a evidência em
[`dense-iteration.md`](releases/evidence/v0.3.0/closure/dense-iteration.md) e na
[campanha de fechamento](../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/README.md).

1. **Verifique estacionariedade antes de comparar medianas.** Uma série de
   amostras dentro do processo deve ser plana. Em `scene.iterate_dense_32768_v1`
   (3 passes de warmup + 20 amostras, ~1 ms no total) as amostras começam num
   patamar ~1,5× mais lento e caem de uma vez para o patamar estável num ponto
   que varia de processo para processo; a mediana de 20 amostras mede onde o
   degrau caiu, não o custo do laço. O patamar lento aparece com qualquer
   versão do código, qualquer stride de 64 a 160 B, com ou sem crescimento do
   vetor, com espera de 8 ms antes de medir e com o processo fixado num núcleo;
   some quando o mesmo núcleo percorre antes outro buffer do mesmo tamanho.
   Um relógio de referência (laço inteiro limitado por latência, medido a cada
   amostra) não muda no degrau: não é frequência. O mecanismo de hardware não
   foi identificado (sem contadores). Workloads cujo conjunto de trabalho
   excede o L2 precisam de warmup em **tempo** (alguns milissegundos), não em
   número fixo pequeno de iterações: use os IDs `_v2`. Os IDs `_v1` ficam como
   histórico e não servem de gate.
2. **Toda afirmação sobre cauda precisa de um controle A/A.** Execute o mesmo
   binário como uma variante a mais, intercalada com as outras. Se "controle
   contra base" excede o limiar de triagem (10% em P95/P99), o ambiente não
   resolve esse limiar para aquele workload, e a diferença "candidato contra
   base" só é atribuível ao código se exceder também o controle.
   `control_noise.csv` registra essa diferença por workload. O controle não
   substitui a investigação das linhas marcadas; ele diz quais marcas
   distinguem código de ambiente.
3. **Controle o que for possível e registre o resto.** Sem privilégio de
   administrador: classe de prioridade *High* e máscara de afinidade fixa
   (`start /high /affinity`), plano "Alto desempenho", nenhum build/teste em
   paralelo. Para kernels de uma thread, fixar um único núcleo lógico reduz a
   variação entre processos a ~0,5%; para workloads com threads do driver ou
   workers use uma máscara de vários núcleos. Frequência, temperatura,
   interrupções e preempções continuam não medidas sem ETW/uProf; declare isso.
   Rajadas de atividade do desktop ainda ocorrem (um processo inteiro 1,8×
   mais lento): por isso ≥ 5 processos por variante, ordem contrabalanceada e
   mediana das medianas.

Regra de leitura de código gerado (ADR 0006): em laços quentes, um agregado
construído com muitos stores pequenos e copiado logo depois em blocos de 16 B
custa mais que a aritmética que o preencheu. Confirme na listagem `/FAs` antes
de atribuir o tempo a divisões, raízes ou chamadas.
