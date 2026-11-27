# AGI Engine `v0.2.1` — Baseline de Validação Pós-Revisão (`ryzen5800x-rx7700xt`)

Este diretório registra separadamente os resultados de benchmark executados na versão **`0.2.1` (`Foundation Validation & Project Vision`)** após a correção de concorrência lock-free em `CpuProfiler` (`AtomicZoneAccumulator` + separação de estado privado `thread_local`), sem alterar nem sobrescrever os artefatos históricos da [baseline `v0.2.0`](../../v0.2.0/ryzen5800x-rx7700xt/README.md).

---

## 1. Artefatos Registrados e Checksums (SHA-256)

| Arquivo | Perfil de Build | Timestamp UTC | SHA-256 |
| :--- | :--- | :--- | :--- |
| [profiling_v0_2_1.json](profiling_v0_2_1.json) | `Profiling` | `2026-11-27T22:14:30Z` | `451B3486009CE261B460E8F70A299747B890C179B23F1555C7E3AE341ACCE9BC` |
| [profiling_v0_2_1.csv](profiling_v0_2_1.csv) | `Profiling` | `2026-11-27T22:14:30Z` | `422A0C85E28F0BFA9997F26E208442858070D1005DF6BCC8DBAC2C49BAFAD879` |
| [release_v0_2_1.json](release_v0_2_1.json) | `Release` | `2026-11-27T22:14:31Z` | `B3803D05EE9307743C01E10728C314B112445B8D4542A5EDC8E21DA14F9B1E1C` |
| [release_v0_2_1.csv](release_v0_2_1.csv) | `Release` | `2026-11-27T22:14:31Z` | `B446F9D3DF1843BEB18EAF57A7815FCA4057CC8FD3FB4816945E5486496CFC3B` |
| [distribution_v0_2_1.json](distribution_v0_2_1.json) | `Distribution` | `2026-11-27T22:14:32Z` | `EF2E0C52AC5B93EE3C3FABE0052FCC1BBA5A992977EEAB3004D0C251271373AC` |
| [distribution_v0_2_1.csv](distribution_v0_2_1.csv) | `Distribution` | `2026-11-27T22:14:32Z` | `515169E43719E682F7FC583DCE4B8341298478BA4FEA670C6A4157718B4F47B3` |

---

## 2. Ambiente, Compilação e Metodologia

- **Hardware e SO:** Idêntico à baseline `v0.2.0` (`AMD Ryzen 7 5800X` 8C/16T, `32.692 MB` RAM, QPC `10 MHz`, `AMD Radeon RX 7700 XT`, `Windows 10.0.26300`).
- **Compilador e Flags:** `MSVC 19.44.35228`, CMake preset `msvc-x64` (`LTO = OFF`, `PGO = OFF`), perfis `Profiling` (`/Zi /O2 /Ob2 /Oy- /DNDEBUG`, `AGI_ENABLE_PROFILING=1`), `Release` (`/O2 /Ob2 /DNDEBUG`, `AGI_ENABLE_PROFILING=1`) e `Distribution` (`/O2 /Ob2 /DNDEBUG`, `AGI_ENABLE_PROFILING=0`).
- **Condições de Execução:** `Seed = 0xA61E0200` (`2786984448`), renderização D3D12 *offscreen* `1280x720`, `VSync = OFF`, aquecimento explícito e barreira anti-DCE (`doNotOptimize`).

---

## 3. Verificação de Não-Regressão do `CpuProfiler` (`v0.2.0` vs `v0.2.1` — `Profiling`)

Os workloads abaixo exercitam diretamente `AGI_PROFILE_SCOPE`, `CpuProfiler::beginFrame()` e `CpuProfiler::endFrame()` a cada amostra:

| Workload Instrumentado | Mediana `v0.2.0` (`µs`) | Mediana `v0.2.1` (`µs`) | Delta | Interpretação |
| :--- | ---: | ---: | ---: | :--- |
| `physics.world_pyramid_stack_66` | `179,25` | `179,75` | `+0,28%` (`+0,50 µs`) | Indistinguível do ruído normal de boost/SO; zero regressão mensurável. |
| `physics.world_mixed_arena_160` | `82,45` | `76,70` | `-6,97%` | Variação térmica/escalonamento normal (`CV ~22%` esperado em colisões mistas). |
| `physics.world_ccd_barrage_48` | `27,45` | `23,60` | `-14,03%` | Dentro da dispersão de substeps adaptativos de CCD. |
| `render.submission_cpu_2000_entities` | `867,00` | `849,05` | `-2,07%` | Zero degradação na gravação de listas de comandos com escopos ativos. |
| `render.offscreen_frame_1500_entities` | `665,80` | `655,90` | `-1,49%` | Frame CPU e GPU (`172,22 µs` vs `172,31 µs`) estáveis após publicação atômica. |

Consulte a análise científica detalhada em [docs/PERFORMANCE_BASELINE.md](../../../../docs/PERFORMANCE_BASELINE.md).
