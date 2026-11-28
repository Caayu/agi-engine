# AGI Engine — Trilha de Formação em Engenharia de Engines (`docs/learning/`)

Esta trilha educacional acompanha passo a passo a construção da **AGI Engine**, escrita especificamente para um **desenvolvedor de software experiente** em transição/aprofundamento para **engenharia de engines 3D de alto desempenho e simulação sistêmica**.

> [!NOTE]
> **Filosofia Pedagógica:** Nenhum texto aqui repete sintaxe elementar de C++. Cada módulo conecta diretamente **equações matemáticas**, **comportamento físico do silício (CPU/caches/barramento/GPU)**, **código real do repositório**, **alternativas do estado da arte**, **trade-offs quantificados**, **experimentos reproduzíveis** e **exercícios de projeto**.

---

## 1. Como Estudar com Este Repositório

1. **Leia o capítulo ao lado do código-fonte real:** Todos os links apontam para os arquivos exatos implementados na versão corrente da engine.
2. **Trate cada afirmação como falseável:** Utilize o `agi_benchmarks` (em `Profiling` e `Distribution`) para reproduzir os fenômenos discutidos no seu próprio hardware.
3. **Respeite a fronteira de fase:** Os capítulos avançam em sincronia com as entregas validadas do [../MASTER_ROADMAP.md](../MASTER_ROADMAP.md) — estude profundamente o subsistema real antes de implementar a próxima etapa.

---

## 2. Currículo Técnico Alinhado ao Roadmap

| Módulo | Título e Escopo Técnico | Fase Alinhada | Status |
| :---: | :--- | :--- | :---: |
| **01** | [Arquitetura de Profilers de CPU e GPU de Baixo Overhead (`01_cpu_gpu_profilers.md`)](01_cpu_gpu_profilers.md)<br>*QPC/TSC, protocolo MESI, publicação atômica lock-free `thread_local`, queries assíncronas D3D12, anéis `READBACK` e rigor estatístico.* | Fase 1 (`v0.2.0` / `v0.2.1`) | **Disponível** |
| **02** | [Fundação Orientada a Dados: Identidade, Mudança, Memória e TRS (`02_data_oriented_foundation.md`)](02_data_oriented_foundation.md)<br>*Sparse set geracional, swap-and-pop, sync por mudanças, scratch com limite provado, TRS direta e reutilização entre passes — com contas e medições.* | Fase 2 (`v0.3.0`) | **Disponível** |
| **03** | *Detecção de Colisão 3D (SAT, Sutherland-Hodgman), Broadphase Espacial e Solvers Iterativos 6-DOF* *(planejado)* | Fase 3 (*Scalable Physics*) | Planejado |
| **04** | *Controladores de Personagem Varredores, Câmeras 1P/3P e Sistemas Físicos Composáveis* *(planejado)* | Fase 4 (*Motion & Arcana*) | Planejado |
| **05** | *Job Systems Work-Stealing, Modelos de Memória e Grafos de Frame Paralelos* *(planejado)* | Fase 5 (*Parallel Runtime*) | Planejado |
| **06** | *Arquitetura Direct3D 12 Moderna: Heaps, Filas Assíncronas, Bindless SM 6.6 e ExecuteIndirect* *(planejado)* | Fase 6 (*Modern Renderer*) | Planejado |
| **07** | *Sistemas Esqueléticos Orientados a Dados, Blending Inercial e Inverse Kinematics* *(planejado)* | Fase 7 (*Animation*) | Planejado |
| **08** | *Terrenos Contínuos, Streaming Preditivo sem Stutter e Persistência Delta* *(planejado)* | Fase 8 (*Terrain & World*) | Planejado |
| **09** | *Radiometria, Iluminação Híbrida, Atmosfera de Alta Latitude e Simulação Climática* *(planejado)* | Fase 9 (*Radiance & Weather*) | Planejado |
| **10** | *Termodinâmica Esparsa em Grades, Criosfera, Hidrologia Rasa e Acústica Geométrica* *(planejado)* | Fase 10 (*Elements & Resonance*) | Planejado |
| **11** | *Utility AI, Memória Episódica, LOD Sistêmico Socioeconômico e Contenção de LLMs Locais* *(planejado)* | Fases 12–14 (*Living Village*) | Planejado |

---

## 3. Referências Fundamentais Complementares

- [Princípios de Engenharia da AGI Engine (`../ENGINE_PRINCIPLES.md`)](../ENGINE_PRINCIPLES.md)
- [Metodologia de Benchmarking (`../BENCHMARK_METHODOLOGY.md`)](../BENCHMARK_METHODOLOGY.md)
- [Baseline Empírica Revisada (`../PERFORMANCE_BASELINE.md`)](../PERFORMANCE_BASELINE.md)
- [Auditoria de Arquitetura (`../ARCHITECTURE.md`)](../ARCHITECTURE.md)
