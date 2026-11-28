# Módulo 01 — Arquitetura de Profilers de CPU e GPU de Baixo Overhead (`v0.2.0` $\rightarrow$ `v0.2.1`)

**Pré-requisitos:** C++20, concorrência básica (`std::mutex`, `std::atomic`), noções de pipeline gráfico moderno.  
**Código de referência neste repositório:**
- [../../engine/include/agi/core/Profiler.hpp](../../engine/include/agi/core/Profiler.hpp) e [../../engine/src/core/Profiler.cpp](../../engine/src/core/Profiler.cpp)
- [../../engine/include/agi/core/MemoryStats.hpp](../../engine/include/agi/core/MemoryStats.hpp), [../../engine/src/core/MemoryHooks.cpp](../../engine/src/core/MemoryHooks.cpp) e [../../engine/src/core/MemoryStats.cpp](../../engine/src/core/MemoryStats.cpp)
- [../../engine/include/agi/renderer/GraphicsDevice.hpp](../../engine/include/agi/renderer/GraphicsDevice.hpp), [../../engine/src/renderer/D3D12Internal.hpp](../../engine/src/renderer/D3D12Internal.hpp) e [../../engine/src/renderer/GraphicsDevice.cpp](../../engine/src/renderer/GraphicsDevice.cpp)
- [../../benchmarks/src/main.cpp](../../benchmarks/src/main.cpp)

---

> Revisão de 2026-11-27: atomicidade individual não garante snapshot coerente. Leia o [ADR 0002](../adr/0002-profiler-publication.md) e a [metodologia corrigida](../BENCHMARK_METHODOLOGY.md). Os tempos históricos são observações de workload; custos por instrução/escopo precisam de experimento controlado.

## 1. Por que Construir o Profiler Antes de Otimizar?

Em sistemas corporativos ou serviços web de I/O, um *profiler* externo ocasional costuma bastar. Em uma **engine de tempo real** operando com orçamento rígido de `16,67 ms` (`60 Hz`) ou `8,33 ms` (`120 Hz`), você enfrenta simultaneamente **dois processadores assíncronos acoplados por filas** (CPU multi-core + GPU massivamente paralela):

1. **O Efeito Observador (*Observer Effect*) destrói a medição:** Inserir um `std::mutex` ou uma alocação `std::string` em cada zona instrumentada adiciona dezenas a centenas de nanossegundos, poluindo o cache L1d e alterando o escalonamento de threads. Pior ainda na GPU: chamar `waitForGpuIdle()` ao fim de cada passagem para ler o tempo serializa CPU e GPU, destruindo o paralelismo de quadros em voo e inflando o tempo de quadro em até `2×`.
2. **Intuição falha sistematicamente em arquiteturas superescalares:** Execução fora de ordem (*Out-of-Order*), preditores de desvio (*branch predictors*), *hardware prefetchers* e memória *Write-Combined* fazem com que o gargalo real quase nunca esteja onde a leitura ingênua do código sugere.

---

## 2. Fundamentos Matemáticos e Estatísticos

### 2.1. Conversão de Ticks Discretos, Precisão IEEE-754 e Erro de Quantização

Tanto a CPU (`QueryPerformanceCounter`) quanto a GPU (`D3D12_QUERY_TYPE_TIMESTAMP`) expõem contadores inteiros monotônicos de 64 bits $C \in \mathbb{N}_0$ avançando a uma frequência fixa $f_{\text{Hz}}$ ticks por segundo. O intervalo decorrido em microssegundos entre $C_0$ e $C_1$ ($C_1 \ge C_0$) é:

$$\Delta t_{\mu\text{s}} = \frac{(C_1 - C_0) \cdot 10^6}{f_{\text{Hz}}}$$

**Segurança contra overflow e perda de precisão:**
- Em `uint64_t` (`u64`), mesmo a `100 MHz` ($10^8\text{ Hz}$, frequência do timestamp da Radeon RX 7700 XT), o contador leva $\frac{2^{64}}{10^8 \cdot 86400 \cdot 365,25} \approx 5.845\text{ anos}$ para sofrer *wrap-around*.
- Na conversão para `double` (`f64`, mantissa de 53 bits exatos = $9,007 \times 10^{15}$), sempre subtraímos **primeiro em inteiro de 64 bits** (`elapsedTicks = endTicks - startTicks` ou `totalTicks`) antes de converter para `double`. Converter $C_1$ e $C_0$ separadamente para `float` (`f32`, apenas 24 bits de mantissa $\approx 1,67 \times 10^7$) causaria perda catastrófica de cancelamento em menos de **2 segundos** de execução a `10 MHz`!

**Limite quântico de resolução ($\epsilon_q$):**
A menor diferença não-nula observável é 1 tick:

$$\epsilon_q = \frac{10^6}{f_{\text{Hz}}}\;\mu\text{s}$$

Na estação da baseline:
- **CPU (`QPC`):** $f_{\text{CPU}} = 10.000.000\text{ Hz} \implies \epsilon_{q,\text{CPU}} = 0,10\;\mu\text{s} = 100\text{ ns}$.
- **GPU (`D3D12 DIRECT`):** $f_{\text{GPU}} = 100.000.000\text{ Hz} \implies \epsilon_{q,\text{GPU}} = 0,01\;\mu\text{s} = 10\text{ ns}$.

Em um modelo idealizado que ignora overhead do timer e escalonamento, se uma função custa $t_{\text{op}} \approx 8,4\text{ ns}$, medi-la individualmente com `QPC` retornará `0 ticks` em ~92% das vezes e `1 tick` (`100 ns`) em ~8% das vezes — um erro relativo instantâneo superior a `1.000%`! Para limitar o erro relativo de quantização a no máximo $\delta_{\max}$ (por exemplo, $1\% = 0,01$), uma amostra deve agrupar $K$ operações consecutivas tal que:

$$\frac{\epsilon_q}{K \cdot t_{\text{op}}} \le \delta_{\max} \implies K \ge \frac{\epsilon_q}{\delta_{\max} \cdot t_{\text{op}}}$$

Para $t_{\text{op}} = 8,4\text{ ns}$, $\epsilon_q = 100\text{ ns}$ e $\delta_{\max} = 0,01$:

$$K \ge \frac{100}{0,01 \cdot 8,4} \approx 1.190$$

O exemplo explica a utilidade de lotes. No entanto, a cobertura dos componentes consumidos ainda precisa de inspeção de assembly; `math.mat4_multiply_1k` no [../../benchmarks/src/main.cpp](../../benchmarks/src/main.cpp) mede lotes de $K = 1.000$ multiplicações (`~8,30 µs` = `83 ticks`, erro de quantização $\approx 1,2\%$).

---

### 2.2. Árvore de Escopos: Tempo Inclusivo, Exclusivo (`Self`) e Recursão

Considere o conjunto finito de zonas $Z = \{0, 1, \dots, |Z|-1\}$. Em uma thread, a execução aninhada de escopos RAII forma dinamicamente uma pilha $S = (z_0, z_1, \dots, z_k)$, onde $z_k$ é a zona ativa no topo e $z_{k-1}$ é sua zona pai imediata (`previousZone`).

Dois casos sutis precisam ser tratados matematicamente para não gerar métricas absurdas:

1. **Recursão direta ou mútua ($z_k$ já aparece em $S$):**
   Se uma zona $z$ chama a si mesma recursivamente ($z \to z$ com duração interna $30\;\mu\text{s}$ dentro de uma chamada externa de $100\;\mu\text{s}$), somar `elapsedTicks` em ambas as saídas reportaria $130\;\mu\text{s}$ gastos em um intervalo real de $100\;\mu\text{s}$!
   Por isso mantemos a profundidade local $d_z \in \mathbb{N}_0$:
   - Em `enterZone(z)`: incrementamos $d_z \leftarrow d_z + 1$.
   - Em `exitZone(z)`: decrementamos $d_z \leftarrow d_z - 1$; **somente quando $d_z = 0$** (saída da instância mais externa de $z$) somamos $\Delta C$ a `totalTicks[z]`.
2. **Desconto de filhos para o tempo exclusivo (`selfTicks`):**
   Quando $z_k$ termina após $\Delta C$ ticks e seu pai imediato satisfaz $p = z_{k-1} \neq z_k$, creditamos $\Delta C$ em `childTicks[p]`. Ao fim do frame:

$$T_{\text{self}}(z) = \max\bigl(0,\; T_{\text{total}}(z) - T_{\text{child}}(z)\bigr)$$

O clamp evita underflow, mas não corrige a decomposição. Em A(100) → B(60) → A(20), o exclusivo de A deveria ser 60; subtrair toda a duração de B do A externo produz 40. É preciso definir semântica por instância/união e acumular filhos na pilha privada. Escopos atravessando frames exigem também uma política explícita de epoch.

---

### 2.3. Por que Média Engana em Tempo Real: Quantis e Dispersão

Tempos de execução em sistemas operacionais multitarefa seguem distribuições **assimétricas de cauda pesada à direita**: existe um piso físico rígido (latência mínima de instruções em cache L1), mas não há teto rígido para atrasos (interrupções de kernel, preempção de thread, *TLB miss*, migração de núcleo).

- Se `99` quadros levam `8,0 ms` e `1` quadro sofre um *spike* de alocação de `48,0 ms`, a **média** é `8,4 ms` (aparentemente confortável para `60 FPS`), mas o jogador percebe um congelamento visível (*stutter*).
- Por isso a suíte `agi_benchmarks` ordena as $N$ amostras $x_{(1)} \le x_{(2)} \le \dots \le x_{(N)}$ e reporta:
  - **Mediana ($P_{50}$):** captura o custo algorítmico estacionário imune a *outliers* raros do SO;
  - **Amplitude Interquartil ($\text{IQR} = P_{75} - P_{25}$):** dispersão central robusta;
  - **Cauda ($P_{95}$, $P_{99}$):** previsibilidade de *frame pacing*;
  - **Coeficiente de Variação ($\text{CV} = 100 \cdot \frac{s}{\bar{x}}$):** diagnóstico de estabilidade experimental.

---

## 3. Funcionamento Real do Hardware

### 3.1. CPU: `QueryPerformanceCounter`, `thread_local` e Coerência de Cache MESI

1. **O que `QueryPerformanceCounter` realmente executa no Windows moderno x64?**
   Em CPUs modernas (como o `AMD Ryzen 7 5800X` Zen 3), o hardware possui um **Invariant TSC** (*Time Stamp Counter*): um registrador de 64 bits que incrementa a taxa constante independentemente de variações de clock (*Turbo Boost* ou economia de energia P-states) e sincronizado entre todos os núcleos físicos do pacote. O Windows escolhe uma fonte adequada: pode usar TSC com acesso em user-mode ou um contador de plataforma. Não inferir instruções nem custo fixo sem inspecionar/medir o ambiente. Frequência QPC deve ser consultada e não representa boost da CPU. [Fonte: Microsoft](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps).

2. **Como funciona `thread_local` no ABI Windows x64?**
   No executável PE64, cada thread possui um *Thread Environment Block* (`TEB`) apontado pelo registrador de segmento `GS`. `threadState()` resolve o endereço de `ThreadLocalProfilerState` lendo o ponteiro do array TLS em `GS:[0x58]` indexado por `_tls_index` — apenas algumas instruções de carga em L1d, sem qualquer chamada ao sistema operacional após a inicialização da thread.

3. **Protocolo MESI, *False Sharing* e Instruções Atômicas em x86-64:**
   O cache de dados L1d do Zen 3 (`32 KB` por núcleo) transfere memória em blocos indivisíveis de **`64 bytes`** (*cache lines*). Cada linha está em um dos estados **MESI** (*Modified*, *Exclusive*, *Shared*, *Invalid*):
   - Se duas threads diferentes escrevem em variáveis distintas que caem na **mesma linha de 64 bytes** (*false sharing*), os núcleos invalidam repetidamente a linha um do outro através do *Infinity Fabric* / L3, elevando o custo, cuja magnitude depende do hardware e da contenção.
   - Em `Profiler.cpp`, declaramos `struct alignas(64) AtomicZoneAccumulator` com `sizeof == 64` bytes exatos. Assim:
     - Cada acumulador de cada thread ocupa **exatamente uma linha de cache inteira e exclusiva**;
     - A thread dona publica; o coletor também escreve por `exchange` e reset. Portanto, há compartilhamento real durante coleta concorrente, apesar do padding entre zonas.
     - Em x86-64 (modelo de memória forte **TSO — Total Store Order**), leituras `acquire` e escritas `release` compilam para instruções `MOV` comuns (apenas barreira de compilador, `0` custo extra de silício), enquanto operações RMW como `fetch_add` e `exchange` ainda exigem atomicidade e coerência. A instrução emitida e seu custo precisam de assembly e medição; acquire/release não cria atomicidade entre campos.

---

### 3.2. GPU: Pipeline Assíncrono Direct3D 12, `QueryHeap` e Anel `READBACK`

Diferente da CPU, você **não pode** perguntar à GPU "que horas são agora?" de forma síncrona durante a gravação de comandos:

```mermaid
sequenceDiagram
    participant CPU as CPU (Thread de Render)
    participant Queue as Fila DIRECT (WDDM / CP)
    participant GPU as GPU Shaders / ROPs
    participant RB as Buffer READBACK (RAM PCIe)

    Note over CPU: Frame N (Slot 0)
    CPU->>CPU: commandList->Reset(alloc[0])
    CPU->>CPU: EndQuery(Timestamp #0) [Início Pass]
    CPU->>CPU: DrawIndexedInstanced(...)
    CPU->>CPU: EndQuery(Timestamp #1) [Fim Pass]
    CPU->>CPU: ResolveQueryData(#0..#1 -> RB[Slot 0])
    CPU->>Queue: ExecuteCommandLists() + Signal(Fence = F_N)
    Note over CPU: Avança imediatamente para Frame N+1 (Slot 1)!
    Queue->>GPU: Executa comandos assincronamente
    GPU->>GPU: Grava ticks de 100 MHz no QueryHeap
    GPU->>RB: DMA via PCIe copia uint64 resolvidos
    GPU->>Queue: Completa Fence = F_N
    Note over CPU: Frame N+2 (Slot 0 reutilizado)
    CPU->>Queue: Fence->GetCompletedValue() >= F_N (Já concluído!)
    CPU->>RB: Map(Slot 0) -> lê t0, t1 sem stall!
```

Quatro detalhes de hardware explicam cada linha do código em `D3D12Internal.hpp`:
1. **`EndQuery` é gravado na abertura/fechamento na CPU, mas executado no *Bottom-of-Pipe* da GPU:** Quando a GPU processa `EndQuery(TIMESTAMP)`, ela aguarda os trabalhos anteriores na lista atingirem o estágio final e grava o contador de `100 MHz` no `ID3D12QueryHeap` (memória opaca na VRAM dedicada).
2. **Por que `ResolveQueryData` existe?** O formato binário interno de um `ID3D12QueryHeap` varia por arquitetura de GPU. `ResolveQueryData` instrui a própria GPU a converter os ticks brutos para inteiros canônicos `uint64_t` e transferi-los por DMA para um `ID3D12Resource` em `D3D12_HEAP_TYPE_READBACK` (memória RAM do sistema cacheável pela CPU).
3. **Alocação densa de queries (`slot.allocatedQueries`):** Em `D3D12`, resolver uma query que nunca recebeu `EndQuery` no frame atual produz comportamento indefinido (camada de debug D3D12 emite erro severo!). Quando as sombras são desligadas (`castsShadows = false`), o `ShadowPass` não executa; por isso `beginGpuPass` aloca offsets densamente (`0, 2, 4...`) e `resolveActiveFrameGpuQueries` resolve **exatamente** `slot.allocatedQueries` entradas!
4. **Leitura com `D3D12_RANGE` explícito no `Map`:** Em heaps `READBACK`, passar `readRange{byteOffset, byteOffset + byteLength}` em `Map(0, &readRange, &ptr)` e `emptyWriteRange{0, 0}` em `Unmap(0, &emptyWriteRange)` informa ao driver que a CPU invalidará apenas aquela fatia de cache para leitura e que nenhum byte foi modificado pela CPU (evitando *writeback* inútil pelo PCIe).

---

## 4. Estudo do Código Real (`v0.2.0` vs Correção Concorrente na `v0.2.1`)

### 4.1. O Estudo de Caso Real da Revisão Arquitetural (`v0.2.0` $\rightarrow$ `v0.2.1`)

Na versão `v0.2.0`, `Profiler.cpp` possuía um `std::mutex` em `ProfilerRegistry` que protegia a lista `std::vector<ThreadLocalProfilerState*> activeThreads`. Durante `endFrame()`, a thread principal adquiria `reg->mutex` e iterava sobre todas as `ThreadLocalProfilerState*` lendo e zerando `tls->zones[i]` (que eram structs comuns não-atômicas):

```cpp
// [CÓDIGO ANTIGO v0.2.0 — DEFEITUOSO SOB CONCORRÊNCIA!]
// Na thread trabalhadora (SEM lock — rápido, mas não sincronizado!):
--acc.recursionDepth;
if (acc.recursionDepth == 0u) {
    acc.totalTicks += elapsedTicks;
}
++acc.callCount;

// Na thread principal em beginFrame() / endFrame() (SEGURANDO reg->mutex):
const u32 preservedRecursion = tls->zones[i].recursionDepth;
tls->zones[i].reset(); // <-- Zera recursionDepth, totalTicks, callCount não-atomicamente!
tls->zones[i].recursionDepth = preservedRecursion;
```

**Por que isso era um defeito grave?**
Um mutex só protege dados se **ambos os lados** (leitores e escritores) adquirirem o **mesmo mutex**! Como a thread trabalhadora escrevia em `tls->zones[i]` sem adquirir `reg->mutex` (justamente para não pagar um lock por escopo!), qualquer thread de background que executasse `AGI_PROFILE_SCOPE` simultaneamente a `beginFrame()` ou `endFrame()` causava:
1. **Comportamento Indefinido (UB) formal em C++20 (`[intro.races]`):** Escrita e leitura concorrentes não-atômicas no mesmo endereço.
2. **Corrupção permanente de `recursionDepth`:** Se a thread trabalhadora decrementasse `recursionDepth` (`1 -> 0`) entre `preservedRecursion = 1` e `tls->zones[i].recursionDepth = preservedRecursion`, `recursionDepth` voltava permanentemente para `1` — fazendo com que `acc.recursionDepth == 0u` **nunca mais fosse verdadeiro** pelo resto da vida daquela thread (`totalTicks` congelado em `0` para sempre!).
3. **Perda silenciosa de chamadas e ticks:** Sobrescrita de `totalTicks` e `callCount` por `reset()`.

### 4.2. A Solução Lock-Free Implementada na `v0.2.1`

Abra [../../engine/src/core/Profiler.cpp](../../engine/src/core/Profiler.cpp) e observe os três pilares da solução:

1. **Particionamento entre Estado Privado da Thread e Estado Publicado (`ThreadLocalProfilerState`):**
   `localActiveZone` e `localRecursionDepth` só interessam à própria thread que está empilhando/desempilhando funções. `beginFrame()` e `endFrame()` **jamais precisam tocá-los**! Ao movê-los para arrays locais privados nunca lidos por outras threads:
   - `CpuProfiler::enterZone()` permanece privado à thread no estado hierárquico (o primeiro acesso também registra/aloca estado);
   - `localRecursionDepth` jamais pode ser corrompido por `beginFrame()` ou `endFrame()`.

2. **Acumulador Atômico Isolado em Linha de Cache (`AtomicZoneAccumulator`):**
   Em `exitZone()`, a thread publica nos campos `std::atomic` da sua própria linha de `64 B`, usando um **fast-path de leitura simples** antes de tentar `compare_exchange_weak` em `minTicks` e `maxTicks`:
   ```cpp
   u64 curMin = acc.minTicks.load(std::memory_order_relaxed);
   while (elapsedTicks < curMin &&
          !acc.minTicks.compare_exchange_weak(
              curMin, elapsedTicks, std::memory_order_relaxed, std::memory_order_relaxed)) {
   }
   ```
   Repare na simpatia mecânica: após as primeiras chamadas do frame estabelecerem o mínimo e o máximo típicos, `elapsedTicks < curMin` e `elapsedTicks > curMax` avaliam como `false` na imensa maioria das iterações, executando apenas um `MOV` simples sem instrução `LOCK CMPXCHG`!

3. **Colheita Atômica Conservativa via `exchange` (`exchangeAndReset`):**
   Em `endFrame()`, cada contador é extraído e zerado indivisivelmente por `exchange(0)`. Mesmo que 6 threads martelem `exitZone()` exatamente durante `endFrame()` (como verificado pelo teste `testCpuProfilerConcurrentPublicationAndBoundaries` em [../../tests/EngineTests.cpp](../../tests/EngineTests.cpp)), a soma de cada contador é conservada apenas entre exchanges sem resets destrutivos. O teste de contagem usa um único begin seguido de vários ends; não prova o loop real begin/end nem coerência da tupla. A guarda do sentinela evita um valor absurdo, mas não recupera o mínimo perdido ou a associação correta. Um release em callCount não impede que o produtor escreva a próxima amostra enquanto outros campos são colhidos.

---

## 5. Alternativas Arquiteturais e Matriz de Trade-offs

Como engines comerciais (Unreal Insights, Tracy, RAD Telemetry, Frostbite) resolvem esse mesmo problema quando precisam de mais detalhes além de agregados por frame?

| Arquitetura | Como Funciona | Overhead por Escopo | Memória por Thread | Preserva Timeline Exata? | Quando Escolher |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **1. Acumuladores Atômicos por Zona (`AGI v0.2.1`)** | Array fixo `thread_local` de `AtomicZoneAccumulator` (`64 B` por ID de zona) colhido 1x/frame via `exchange`. | A medir; primeira utilização registra/aloca | Fixa e mínima (`11 × 64 B = 704 B`) | **Não** (apenas soma, contagem, min, max por frame) | Telemetria contínua sempre ativa em runtime, HUD in-game e regressão automática em benchmarks. |
| **2. Fila Circular SPSC de Eventos (*Tracy / Insights*)** | Cada thread grava structs compactas `(zoneId, timestamp, type)` (`16 B`) em um ring buffer *Single-Producer Single-Consumer*; uma thread dedicada drena e comprime em background. | A medir; exige política explícita para buffer cheio | Alta (`1 MB – 16 MB` por thread) | **Sim**, se eventos não forem perdidos e relógios forem adequados | Diagnóstico visual profundo de *frame spikes*, contendas de locks e escalonamento de jobs. |
| **3. TLS Duplo-Bufferizado por Época (*Bank Ping-Pong*)** | Bancos privados com ownership explícito e confirmação de consumo; produtor publica banco completo. | A medir; não reutilizar banco ainda lido nem ler payload em escrita | Pequena (`~1,5 KB`) | **Não** | Candidato para snapshots coerentes; ver ADR 0002. Seqlock não torna acessos comuns concorrentes válidos em C++. |
| **4. Amostragem Estatística por Hardware (*ETW / VTune / Superluminal*)** | Interrupção periódica do PMU/kernel captura o `RIP` e a call stack sem modificar o código-fonte. | Depende de frequência, coleta de stacks e ferramenta | Externa ao processo | **Parcial** (resolução típica `0,1 ms – 1 ms`) | Descobrir gargalos em funções não instrumentadas, *cache misses* (PMC) e código de terceiros/drivers. |

> [!TIP]
> Instrumentação interna (`AGI v0.2.1`) e profilers externos de timeline (`PIX`, `Superluminal`, `WPA`) **não são concorrentes — são complementares**. É por isso que o perfil CMake `Profiling` da AGI Engine compila simultaneamente `AGI_ENABLE_PROFILING=1` **e** `/Zi /Oy-` (símbolos PDB completos + *frame pointers* preservados para caminhada rápida de pilha por amostradores externos).

---

## 6. Experimentos Guiados no Repositório

Execute os experimentos abaixo no terminal PowerShell na raiz do repositório para observar na prática os conceitos deste módulo:

### Experimento 1 — Medindo o Efeito Observador dos Hooks de Alocação
Compare um benchmark de zero alocações (`math.transform_world_and_normal_1k`) com um benchmark que faz `2.532` alocações + `2.532` desalocações por amostra (`physics.narrowphase_obb_obb_500`) entre `Profiling` e `Distribution`:

```powershell
.\build\benchmarks\Profiling\agi_benchmarks.exe --filter transform_world
.\build\benchmarks\Distribution\agi_benchmarks.exe --filter transform_world

.\build\benchmarks\Profiling\agi_benchmarks.exe --filter narrowphase_obb_obb
.\build\benchmarks\Distribution\agi_benchmarks.exe --filter narrowphase_obb_obb
```

**O que observar:** diferenças entre perfis misturam flags, layout, hooks e instrumentação CPU/GPU. Dividir o delta por new/delete fornece apenas uma hipótese de custo amortizado, não o custo exato de `_msize`/atomics. Para isolá-lo, mantenha build e workload iguais, varie apenas os hooks e repita em ordem alternada, incluindo contenção multi-thread.

### Experimento 2 — Hardware GPU vs Rasterizador de Software (`WARP12`)
Compare a relação CPU vs GPU trocando o adaptador físico pela implementação D3D12 em CPU da Microsoft (`--prefer-warp`):

```powershell
.\build\benchmarks\Profiling\agi_benchmarks.exe --filter offscreen_frame_256
.\build\benchmarks\Profiling\agi_benchmarks.exe --filter offscreen_frame_256 --prefer-warp
```

**O que observar:** Na GPU dedicada (`RX 7700 XT`), `GpuFrame` leva `~53 µs` contra `~134 µs` da CPU (a CPU limita a vazão). No `WARP12`, observe como `GpuFrame` salta drasticamente e o gargalo se inverte, provando que o profiler assíncrono de GPU reflete fielmente o tempo de execução do backend sem alterar o código do `Renderer`.

### Experimento 3 — Inspeção Ao Vivo no `agi_sandbox` (`F2` e `F3`)
Execute `.\build\sandbox\Profiling\agi_sandbox.exe`:
1. Com **VSync ligado** (padrão), pressione **`F2`** e observe no console o tempo da zona `FenceWait` / `CommandSubmission`.
2. Pressione **`F3`** para desligar o VSync (`DXGI_PRESENT_ALLOW_TEARING`) e pressione **`F2`** novamente.
3. Dispare dezenas de cubos (`C`) sobre a pirâmide e observe `PhysicsNarrowphase` e `PhysicsSolver` subirem enquanto `GpuFrame` permanece praticamente constante.

---

## 7. Exercícios Práticos de Engenharia

Estes exercícios foram desenhados para consolidar o domínio sobre o código atual (faça-os em uma *branch* pessoal de estudo ou no caderno, mantendo a `main` limpa):

1. **Exercício 1 — Matemática de Quantização:**
   Escreva um pequeno teste isolado medindo 1 única chamada a `Mat4::operator*` com `CpuProfiler::readTicks()` durante `10.000` repetições individuais (gravando cada amostra separada em um vetor). Construa o histograma dos valores brutos de `elapsedTicks` (`0`, `1`, `2`, ...) e compare a média das `10.000` leituras individuais (contaminada pelo próprio custo de `QueryPerformanceCounter`!) com o tempo por operação obtido pelo lote de `1.000` em `math.mat4_multiply_1k`.
2. **Exercício 2 — Calibração de Linha do Tempo CPU–GPU (`GetClockCalibration`):**
   Leia na documentação oficial do Direct3D 12 o método `ID3D12CommandQueue::GetClockCalibration(UINT64* pGpuTimestamp, UINT64* pCpuTimestamp)`. Projete a equação afim que converte qualquer timestamp bruto $T_{\text{GPU}}$ de `harvestCompletedGpuSlot` para a mesma origem temporal `QPC` da CPU, permitindo calcular a **latência de fila** ($\Delta t_{\text{queue}} = t_{\text{GPU, start}} - t_{\text{CPU, ExecuteCommandLists}}$). Quais erros aparecem se a frequência da GPU ou o relógio sofrer deriva ao longo de vários minutos?
3. **Exercício 3 — Escalabilidade Multi-Core do `MemoryTracker`:**
   Inspecione `g_counters` em [../../engine/src/core/MemoryStats.cpp](../../engine/src/core/MemoryStats.cpp). Hoje todas as threads fazem `fetch_add` na mesma linha de cache global `g_counters`. Calcule o que acontecerá no futuro `Job System` (Fase 5) se 16 threads alocarem simultaneamente (dica: *cache-line bouncing* MESI!). Projete uma arquitetura híbrida com contadores `thread_local` para `bytesAllocated`/`bytesFreed` e explique como resolver o problema de um bloco ser alocado na Thread A e liberado (`delete`) na Thread B sem gerar *underflow* em `uint64_t`.
4. **Exercício 4 — Exportador Chrome Tracing / Perfetto (`SPSC Ring Buffer`):**
   Projete o layout exato de `16 bytes` de uma struct `TraceEvent` alinhada que caiba 4 eventos por linha de cache de `64 B` para gerar arquivos `.json` abertos em `ui.perfetto.dev`. Calcule a largura de banda em MB/s necessária se um jogo a `60 FPS` registrar `25.000` escopos por frame.
