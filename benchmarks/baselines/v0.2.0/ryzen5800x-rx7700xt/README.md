# AGI Engine `v0.2.0` — Baseline Histórica Imutável (`ryzen5800x-rx7700xt`)

> [!IMPORTANT]
> **Registro Histórico Imutável:** Os arquivos JSON e CSV neste diretório preservam a baseline empírica original da entrega **`v0.2.0` (`Performance Foundation`)**, capturada antes de qualquer alteração da `v0.2.1` ou otimização da `v0.3.0+`. **Nunca sobrescreva ou edite estes artefatos.** Novas medições devem ser gravadas em diretórios separados por versão e perfil de hardware (`benchmarks/baselines/<versao>/<hardware>/`).

---

## 1. Artefatos Preservados e Checksums (SHA-256)

| Arquivo | Perfil de Build | Timestamp UTC | SHA-256 |
| :--- | :--- | :--- | :--- |
| [profiling_v0_2_0.json](profiling_v0_2_0.json) | `Profiling` | `2026-11-27T20:50:25Z` | `6B989212E6A1C89916FC098E2571BF55F88A48468558DFD8A5D979AE691B6B91` |
| [profiling_v0_2_0.csv](profiling_v0_2_0.csv) | `Profiling` | `2026-11-27T20:50:25Z` | `A08F090D1D3CCB82FFFAB33D6198064FDDA697189D81209EB202550DB2CFF691` |
| [distribution_v0_2_0.json](distribution_v0_2_0.json) | `Distribution` | `2026-11-27T20:51:33Z` | `ADF163082BE8EC9474C044138B1AC4242010339CBD8A549E373F4E3AB1DE459F` |
| [distribution_v0_2_0.csv](distribution_v0_2_0.csv) | `Distribution` | `2026-11-27T20:51:33Z` | `6E542A9AE8E989EBA64156CA0E8B2D14EB26F375D77CC26D1E52C70FE0BFA666` |
| [release_v0_2_0.json](release_v0_2_0.json) | `Release` | `2026-11-27T20:51:51Z` | `6D252B2BDF7E5F68506CB59EB81D3C617B777A7258C1D2CC1C4AA81B2E1555F1` |
| [release_v0_2_0.csv](release_v0_2_0.csv) | `Release` | `2026-11-27T20:51:51Z` | `A5211A5748A80AA55526D4617B67CA128FF79BD9AC0BEFF88F3DA65A45740BF4` |

---

## 2. Ambiente de Hardware e Sistema Operacional

| Componente | Especificação Capturada |
| :--- | :--- |
| **Sistema Operacional** | `Windows 10.0.26300` (x64) |
| **Processador (CPU)** | `AMD Ryzen 7 5800X 8-Core Processor` (`8` núcleos físicos / `16` threads lógicas, Zen 3) |
| **Hierarquia de Cache** | L1d `32 KB` (por núcleo) \| L2 `512 KB` (por núcleo) \| L3 `32.768 KB` (`32 MB` unificado) |
| **Memória Física (RAM)** | `32.692 MB` |
| **Timer de Alta Resolução CPU** | Win32 `QueryPerformanceCounter` (`10.000.000 Hz` — `100 ns` por tick) |
| **Adaptador Gráfico (D3D12)** | `AMD Radeon RX 7700 XT` (Hardware, `gpuIsWarp = false`) |
| **Memória Gráfica (DXGI)** | VRAM Dedicada: `12.080 MB` \| Orçamento DXGI Local: `11.312 MB` \| Compartilhada: `16.346 MB` |
| **Frequência GPU Timestamp** | `100.000.000 Hz` (`10 ns` por tick na fila `DIRECT`; `0` em `Distribution` onde queries estão desativadas) |

---

## 3. Configuração de Compilação

- ** Árvore de código de origem:** Entrega `v0.2.0` (`engineVersion = "0.2.0"`, commit de código `709ab62` / documentação `5a4438a`).
- **Toolchain:** `MSVC 19.44.35228` (Visual Studio 2022, padrão `C++20`, `/permissive- /Zc:__cplusplus /Zc:inline /EHsc /utf-8 /W4`).
- **Preset CMake:** `msvc-x64` (`LTO = OFF`, `PGO = OFF`).

| Perfil | Flags do Compilador C++ | Flags do Linker | `AGI_ENABLE_PROFILING` |
| :--- | :--- | :--- | :---: |
| **`Profiling`** | `/Zi /O2 /Ob2 /Oy- /DNDEBUG /Gy /Gw` | `/DEBUG /INCREMENTAL:NO /OPT:REF /OPT:ICF` | `1` |
| **`Release`** | `/O2 /Ob2 /DNDEBUG /Gy /Gw` | `/INCREMENTAL:NO /OPT:REF /OPT:ICF` | `1` |
| **`Distribution`** | `/O2 /Ob2 /DNDEBUG /Gy /Gw` | `/INCREMENTAL:NO /OPT:REF /OPT:ICF` | `0` |

---

## 4. Metodologia Experimental Aplicada

1. **Semente determinística fixa:** `0xA61E0200` (`2786984448`) em todos os geradores `std::mt19937_64`.
2. **Prevenção de DCE:** Acúmulo forçado em barreira volátil (`doNotOptimize` + `_ReadWriteBarrier()`).
3. **Aquecimento (*Warm-up*):** Iterações prévias não cronometradas por workload (`15` a `30` iterações) antes da janela amostral (`60` a `120` amostras). Nos testes de mundo físico completo (`physics.world_*`), `enableSleeping = false` evita adormecimento prematuro durante a janela de medição.
4. **Isolamento de Compositor e VSync:** Renderização Direct3D 12 executada em render targets *offscreen* (`nativeWindowHandle = nullptr`, `1280x720`, `VSync = OFF`), eliminando bloqueios de monitor e interferência do DWM.
5. **Coleta Assíncrona de Timestamps de GPU:** Queries `D3D12_QUERY_HEAP_TYPE_TIMESTAMP` resolvidas via `ResolveQueryData` em anel `READBACK` e colhidas somente após conclusão natural do `ID3D12Fence` de cada slot (`kFrameCount = 2`), sem `waitForGpuIdle()` por frame.

Para detalhes metodológicos completos e análise crítica das medições, consulte:
- [docs/BENCHMARK_METHODOLOGY.md](../../../../docs/BENCHMARK_METHODOLOGY.md)
- [docs/PERFORMANCE_BASELINE.md](../../../../docs/PERFORMANCE_BASELINE.md)
