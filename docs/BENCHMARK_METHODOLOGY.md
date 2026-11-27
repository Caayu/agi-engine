# AGI Engine — Metodologia de Benchmarking e Profiling (`v0.2.1`)

Este documento especifica a metodologia experimental utilizada pela **AGI Engine** para medir latência de CPU, tempo de execução assíncrono de GPU e consumo de memória de forma reproduzível, auditável e livre de distorções sistemáticas.

---

## 1. Princípios Experimentais

1. **Determinismo de Carga de Trabalho:**
   - Todos os geradores pseudoaleatórios do `agi_benchmarks` utilizam `std::mt19937_64` com semente padrão fixa (`0xA61E0200`, sobrescritível via `--seed`), garantindo posições, rotações, velocidades e ordens de busca idênticas entre execuções e entre configurações de compilação.
2. **Prevenção de Eliminação de Código Morto (DCE):**
   - Microbenchmarks puros de matemática, busca de cena e colisão acumulam resultados em variáveis observadas por `doNotOptimize(val)` (escrita `volatile` combinada com barreira de compilador `_ReadWriteBarrier()`), impedindo que `/O2` ou LTO (`/GL` + `/LTCG`) elidam loops sem efeitos colaterais externos.
3. **Aquecimento Explícito (*Warm-up*):**
   - Cada benchmark executa $W$ iterações não cronometradas antes da coleta das $S$ amostras para aquecer caches de instruções/dados (L1/L2/L3), preditores de desvio, tabelas de páginas (TLB), alocadores do driver D3D12 e estados internos de PSOs na GPU.
   - Em benchmarks de física completa (`physics_full`), o warm-up avança a simulação até o regime estacionário de contatos ativos (com `enableSleeping = false` para evitar que corpos durmam no meio da janela amostral e subestimem o custo real do solver).
4. **Isolamento Gráfico de VSync e Compositor (DWM):**
   - Benchmarks gráficos executam por padrão em dispositivo Direct3D 12 *offscreen* (`nativeWindowHandle = nullptr`, resolução controlada `1280x720`, `VSync = OFF`), eliminando bloqueios de sincronização vertical do monitor e interferências de agendamento do *Desktop Window Manager* (DWM).
   - Em modo janela (`agi_sandbox`), a engine consulta `DXGI_FEATURE_PRESENT_ALLOW_TEARING` (DXGI 1.5) e utiliza `DXGI_PRESENT_ALLOW_TEARING` quando VSync é desativado (`F3` ou `ApplicationConfig::vsync = false`).
5. **Preservação Histórica de Baselines:**
   - Resultados oficiais são arquivados de modo imutável em `benchmarks/baselines/<versao>/<hardware>/` com hashes SHA-256, ambiente, flags de compilação e CSV/JSON brutos, nunca sobrescrevendo medições anteriores.

---

## 2. Instrumentação, Contratos de Concorrência e Fontes de Tempo

### 2.1. Cronometragem de CPU (`CpuProfiler` e Harness)
- **Fonte:** `QueryPerformanceCounter` / `QueryPerformanceFrequency` (Win32 TSC invariante em modo usuário, frequência `10 MHz` = resolução de `100 ns`).
- **Arquitetura Lock-Free no Hot Path (`v0.2.1`):**
  - Estado de aninhamento (`localActiveZone`) e profundidade recursiva (`localRecursionDepth`) permanecem estritamente privados à thread proprietária (`thread_local` não-atômico, zero compartilhamento entre threads).
  - Na saída de cada escopo (`exitZone`), as métricas (`totalTicks`, `childTicks`, `minTicks`, `maxTicks`, `callCount`) são publicadas sem locks em acumuladores atômicos alinhados em linha de cache (`alignas(64) AtomicZoneAccumulator`), pareando `fetch_add(..., release)` em `callCount` com `exchange(0, acquire)` em `endFrame()`.
- **Threads Efêmeras e Concorrência:**
  - Quando uma thread secundária termina antes de `endFrame()`, o destrutor `~ThreadLocalProfilerState()` colhe atomicamente suas métricas remanescentes para um acumulador de *carryover* protegido pelo mutex do registro.
  - Threads sincronizadas por barreira dentro de `[beginFrame(), endFrame()]` produzem atribuição 100% exata por frame; threads assíncronas livres permanecem isentas de *data races* (zero UB), sujeitas apenas a efeitos naturais de fronteira de janela (ver contrato em [../engine/include/agi/core/Profiler.hpp](../engine/include/agi/core/Profiler.hpp)).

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

1. **Frequência dinâmica de clock (Boost CPU/GPU):** O Windows gerencia dinamicamente estados P-state/boost do processador e da GPU. O aquecimento inicial mitiga estados ociosos frios, mas variações térmicas residuais de `1%–5%` são normais em estações de desenvolvimento sem *clock locking* administrativo.
2. **Resolução do QPC em escopos sub-microssegundo:** No Windows (`QPC = 10 MHz`), o passo mínimo do contador é `0,10 µs` (`100 ns`). Por isso, operações unitárias rápidas (como `Mat4 * Mat4` de `~8,4 ns`) são sempre medidas em lotes de `500` a `2.000` operações por amostra, jamais individualmente.
3. **Escopo dos hooks de alocação (`operator new` vs C/Win32/DLLs):** Os ganchos globais `operator new`/`delete` rastreiam alocações C++ originadas no executável estaticamente vinculado, mas não interceptam chamadas diretas a `malloc`/`HeapAlloc`/`VirtualAlloc` nem alocações internas dentro de DLLs externas do sistema ou do driver D3D12 (UMD).
4. **Ausência de calibração temporal unificada CPU–GPU:** Os timestamps de GPU medem durações precisas dentro da lista de comandos, mas não substituem capturas de timeline de hardware (PIX / RGP / GPUView) para quantificar ociosidade global das unidades de execução da GPU.
