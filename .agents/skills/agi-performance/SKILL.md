---
name: agi-performance
description: "Medição e otimização na AGI Engine: agi_benchmarks, CpuProfiler e zonas AGI_PROFILE_SCOPE, timestamps de GPU, contadores de alocação, comparação A/B com controle A/A, estacionariedade, baselines imutáveis e o Performance Backlog. Use antes de otimizar qualquer coisa, ao afirmar ganho ou regressão, ao escolher estrutura de dados ou algoritmo pelo custo, ao adicionar workload de benchmark, ao interpretar mediana, P95 ou P99, ou ao registrar uma oportunidade que não cabe na entrega."
---

# AGI — performance

Caminhos relativos à raiz do repositório. O protocolo completo de medição está
em `docs/BENCHMARK_METHODOLOGY.md` e os limiares de aprovação em
`docs/QUALITY_GATES.md`; aqui fica como decidir e o que já deu errado.

## Escopo

Decidir se uma mudança de performance se justifica, medi-la e registrá-la.
*Performance by Design* neste projeto significa escolher a complexidade e o
layout certos na hora de implementar, e medir cenários representativos; não
significa otimizar o que não foi medido nem rodar campanha a cada alteração.

## Decida antes de medir

| Situação | O que fazer |
| --- | --- |
| Implementando algo novo | Escolha o algoritmo com a complexidade certa para o tamanho real do jogo e siga em frente. Medição rápida de uso, não campanha |
| "Isso parece lento" | É hipótese. Meça com o que já existe (painel do executável, `PhysicsStepStats`, `RenderStats`, zonas do profiler) antes de mudar código |
| Otimização que complica o código | Só entra com baseline, ganho medido e o código simples anterior mantido como oráculo de teste |
| Oportunidade vista de passagem | Vai para `docs/PERFORMANCE_BACKLOG.md` com o que foi **medido**, a **hipótese** e o que falta **para decidir**. Não implemente |
| Fechamento de milestone com mudança de performance | Uma comparação consolidada antes × depois × controle A/A |

## Instrumentos que existem

- **`agi_benchmarks`** (`benchmarks/src/main.cpp`): `--filter`, `--seed`,
  `--warmup`, `--samples`, `--json`, `--csv`, `--prefer-warp`, `--resolution`.
  Famílias de workload: `math.*`, `scene.*`, `physics.*`, `render.*`. Use o
  perfil `Profiling` para análise; nunca grave em `benchmarks/baselines/`.
- **Medição de uso sem campanha:** `agi_playground --smoke-frames N` e
  `agi_village --smoke-frames N` registram o tempo médio do passo da física e do
  personagem; `agi_physics_demo --headless-steps N`; `agi_sleep_solver_tests --bench`.
  Isso é "medição de uso", e deve ser chamada assim no relato.
- **Contadores:** `PhysicsWorld::lastStepStats()` e `lastBroadphaseStats()`,
  `Renderer::lastFrameStats()`, `GraphicsDevice` (arena, VRAM, descriptors),
  `CpuProfiler` por zona, timestamps de GPU por passe.
- **Inicialização:** `StartupTrace` (`agi/core/StartupTrace.hpp`), sempre ligado,
  soma fases (leitura, decodificação, uploads, espera de fence, corpos...) e marca
  a linha do tempo desde a criação do processo; o `agi_village` imprime linhas
  `STARTUP` depois do primeiro quadro jogável. Fases se aninham e, nas threads
  de decodificação, somam tempo de CPU: o caminho crítico são as marcas.
- **Alocações:** contadas só com `AGI_ENABLE_PROFILING=1`. Zero em
  `Distribution` significa contador desligado.

Não existem: contadores de hardware (sem administrador, uProf não instalado),
TSan/UBSan no MSVC, captura PIX/RGP. Não cite resultados deles.

## Invariantes

- **Mesmo trabalho dos dois lados.** Mesma seed (`0xA61E0200` é o padrão),
  workload, qualidade, warmup e amostras; contagens (pares, contatos, draws,
  triângulos) e imagem equivalentes. Reduzir carga para ganhar número é fraude.
- **Baselines são históricas e imutáveis** (`benchmarks/baselines/<versão>/`).
  Resultado novo vai para `build/` ou para um diretório de versão novo.
- **Número histórico leva o contexto junto.** Toda medição citada em skill,
  handoff ou baseline vale para o commit, a cena, o perfil e a máquina em que
  foi feita. Serve para dimensionar e para notar regressão em cena parecida;
  não é orçamento, meta, nem previsão para outro hardware. Para comparar, meça
  os dois lados de novo.
- **Sem build, teste ou outro benchmark em paralelo** enquanto mede.
- **Estado epistêmico separado:** medição direta, extrapolação, hipótese e
  proposta são rotuladas como tal em qualquer texto.
- **Uma execução não prova causa.** ≥ 5 processos por variante, ordem alternada,
  mediana das medianas.
- **Cauda (P95/P99) só com controle A/A** na mesma campanha e ≥ 1.000 amostras
  por processo. Diferença menor que a do controle contra a base é ambiente.
- IDs `_v1` de `scene.iterate_dense_*` e os math sem sufixo são histórico; use `_v2`.

## Procedimento de uma comparação

1. Diga qual cena ou workload representa o caso e por quê.
2. Guarde o binário "antes" (worktree em `build/<nome>` no commit base; `build/`
   é ignorado pelo Git) e compile o "depois" em outro diretório. Benchmarks
   saem do preset `bench` (`build/bench`), que o build diário não toca.
3. Confira a série de amostras dentro do processo: precisa ser plana. Workload
   que excede o L2 precisa de warmup em milissegundos, não em poucas iterações.
4. Rode antes, depois e controle (o mesmo binário de novo) intercalados, com
   prioridade alta e afinidade fixa. Molde:
   `benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/run_campaign.ps1`.
5. Triagem: investigue mediana > 5% ou P95/P99 > 10%. São limiares de
   investigação, não de aprovação; o orçamento da cena decide.
6. Registre hardware, compilador, perfil, commit e diff, e o que **não** pôde
   ser controlado (frequência, temperatura, interrupções).

## Erros conhecidos

Casos reais com números em [references/decisions.md](references/decisions.md).

- Mediana tirada dentro de um transiente (degrau de ≈ 1,5× em
  `scene.iterate_dense_32768_v1`) lida como regressão.
- Tempo atribuído à aritmética quando era store-forwarding: confira a listagem
  `/FAs` antes de culpar divisões ou raízes (ADR 0006).
- Otimização "óbvia" que piorou: `Mat3::fromQuat` direto (−0,7% num workload,
  +5% a +12% em outro) foi medida e rejeitada.
- Separação hot/cold de `Entity` renderia ≈ 2%: medida e **não feita**.
- **Código novo num caminho raro deixou lento o caminho comum do mesmo
  arquivo** (v0.6.6, as duas causas achadas comparando `dumpbin /disasm` do
  objeto com o da versão anterior, não lendo o diff): um segundo uso de
  `Mat3::fromQuat` em `RigidBody.cpp` fez o MSVC parar de embutir essa função e
  os produtos de matriz em `RigidBody::updateWorldInertia` (+23% em
  `physics.world_ccd_barrage_48`); um vetor local de 16 manifolds num ramo de
  `Narrowphase::collide` deu à função ~6 KB de pilha e uma sonda de pilha em
  toda chamada (+16% em esfera × esfera). Caso raro vai para fora da função,
  e se preciso para outro arquivo. Regressão sem mudança no trecho executado
  não é automaticamente "layout": bisseção por commit com o benchmark,
  contadores de ciclo por fase num worktree descartável, depois o assembly.
- Medir com outro processo ocupando a máquina: o controle A/A da própria
  campanha foi de ≤ 2% a 13% conforme a carga. Sem A/A limpo a rodada não
  vale; fixar o benchmark num núcleo com prioridade alta ajudou, não resolveu.
- Diferença entre `Profiling` e `Distribution` lida como custo do profiler: ela
  mistura hooks, flags, layout e consultas de GPU.
- Explicação térmica sem log de temperatura: é hipótese, não causa.
- Declarar o gate de cauda aprovado: ele está **adiado por exceção explícita**
  desde a v0.3 (backlog P8).

## Pronto quando

- a afirmação de ganho ou regressão cita workload, perfil, número de processos
  e o controle;
- o trabalho medido é comprovadamente o mesmo nos dois lados;
- o oráculo simples continua existindo e o teste de equivalência passa;
- o que não coube virou linha no backlog, e o que foi tentado e descartado
  ficou registrado com o motivo;
- nenhum arquivo de baseline histórica foi alterado.

## Referências

- `docs/BENCHMARK_METHODOLOGY.md` (seções 6 e 7), `docs/QUALITY_GATES.md` ("Performance e decisão de aprovação")
- `docs/PERFORMANCE_BACKLOG.md`, `docs/PERFORMANCE_BASELINE.md`
- `docs/adr/0006-store-forwarding-and-redundant-state.md`, `docs/adr/0002-profiler-publication.md`
- `benchmarks/src/main.cpp`, `benchmarks/src/MathWorkloads.cpp`
- `engine/include/agi/core/Profiler.hpp`, `engine/include/agi/core/MemoryStats.hpp`
