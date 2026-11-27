# AGI Engine — Metodologia de Benchmarking e Profiling (v0.2.0)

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

---

## 2. Instrumentação e Fontes de Tempo

### 2.1. Cronometragem de CPU (`CpuProfiler` e Harness)
- **Fonte:** `QueryPerformanceCounter` / `QueryPerformanceFrequency` (Win32 TSC invariante em modo usuário, frequência `10 MHz` = resolução de `100 ns`).
- **Armazenamento:** Acumuladores `thread_local` por `ProfileZoneId` sem locks e sem alocação dinâmica no hot path. Registra contagem de chamadas, tempo inclusivo (`totalUs`), tempo exclusivo descontando escopos filhos (`selfUs`), mínimo e máximo.
- **Threads efêmeras:** Caso uma thread secundária termine antes de `CpuProfiler::endFrame()`, o destrutor `thread_local` transfere suas métricas para um acumulador de *carryover* protegido por mutex apenas no encerramento da thread.

### 2.2. Cronometragem de GPU (`ID3D12QueryHeap` Assíncrono)
- **Fonte:** `D3D12_QUERY_HEAP_TYPE_TIMESTAMP` na fila `DIRECT`, calibrado por `ID3D12CommandQueue::GetTimestampFrequency()` (`100 MHz` = resolução de `10 ns` na Radeon RX 7700 XT).
- **Fluxo sem stalls globais:**
  1. Durante a gravação da lista de comandos no slot $i \in \{0, 1\}$, cada passagem ativa (`TotalFrame`, `ClearAndSetup`, `ShadowPass`, `ForwardPass`) aloca densamente um par de queries (`EndQuery` no início e no fim).
  2. Antes de `commandList->Close()`, uma única instrução `ResolveQueryData` copia apenas as queries efetivamente gravadas para a fatia do slot $i$ em um buffer `D3D12_HEAP_TYPE_READBACK`.
  3. Dois frames depois, em `beginFrame()`, logo após o aguardo natural do fence daquele slot específico (exigido pelo D3D12 antes de `CommandAllocator::Reset`), os timestamps resolvidos são lidos da memória `READBACK` com **zero waits adicionais**.
- **Separação CPU vs GPU:** Cada `GpuPassTiming` pareia o tempo exato de execução no hardware gráfico (`gpuDurationUs`) com o tempo gasto pela CPU gravando os comandos daquela mesma passagem no mesmo frame (`cpuRecordUs`).

### 2.3. Telemetria de Memória (`MemoryTracker` e `GraphicsMemoryStats`)
- **CPU Heap:** Em builds com `AGI_ENABLE_PROFILING=1`, operadores globais substituíveis `new`/`delete` (escalares, vetoriais, `nothrow` e alinhados `std::align_val_t`) contabilizam alocações e bytes reais de bloco via `_msize` / `_aligned_msize` em contadores atômicos `memory_order_relaxed` alinhados em linha de cache (`64 B`).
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
| **`CV (%)`** | Coeficiente de Variação $100 \times \frac{s}{\bar{x}}$. Valores `< 5%` indicam alta estabilidade; valores `> 15%` sinalizam interferência de SO, alocador ou transientes térmicos. |
| **`IQR (us)`** | Amplitude interquartil $P_{75} - P_{25}$ (exportada em JSON/CSV), medida robusta de dispersão imune a extremos isolados. |
| **`Allocs` / `Heap Bytes`** | Média de alocações dinâmicas e bytes alocados no heap da CPU por amostra executada. |

---

## 4. Configurações Reproduzíveis de Build

| Configuração | Flags C++ (MSVC x64) | Símbolos PDB | `AGI_ENABLE_PROFILING` | Uso Recomendado |
| :--- | :--- | :---: | :---: | :--- |
| **`Debug`** | `/Od /Ob0 /Zi /RTC1` | Sim | `1` (Ativo + D3D12 Debug Layer) | Validação funcional, barreiras D3D12 e diagnóstico de falhas. |
| **`Release`** | `/O2 /Ob2 /DNDEBUG /Gy /Gw` | Não | `1` (Padrão) | Execução otimizada com telemetria leve ativa. |
| **`Profiling`** | `/Zi /O2 /Ob2 /Oy- /DNDEBUG /Gy /Gw` | Sim (`/DEBUG /OPT:REF /OPT:ICF`) | `1` (Ativo) | **Configuração oficial de análise:** otimização idêntica a Release + frame pointers e PDB para PIX, Superluminal, VTune e WPA. |
| **`Distribution`** | `/O2 /Ob2 /DNDEBUG /Gy /Gw` | Não | `0` (Removido em compilação) | Binário final de distribuição sem overhead de instrumentação. |

### Como Executar e Exportar Resultados

```powershell
# 1. Configurar e compilar os perfis Profiling e Distribution
cmake --preset msvc-x64
cmake --build build --config Profiling
cmake --build build --config Distribution

# 2. Executar a suíte completa em modo Profiling exportando JSON e CSV
.\build\benchmarks\Profiling\agi_benchmarks.exe `
    --json build/benchmark_results/profiling_v0_2_0.json `
    --csv  build/benchmark_results/profiling_v0_2_0.csv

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
3. **Alocações internas do driver de vídeo (UMD):** Os ganchos globais `operator new`/`delete` rastreiam `100%` das alocações C++ da engine e da aplicação, mas alocações internas feitas diretamente via `HeapAlloc`/`VirtualAlloc` dentro das DLLs proprietárias do driver D3D12 não passam pelo `operator new` do executável.
