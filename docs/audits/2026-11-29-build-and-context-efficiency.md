# Build e eficiência de contexto — 2026-11-29

Tarefa de *developer experience*: compilar, validar e gastar contexto com menos
desperdício, sem mudar a engine. Nenhum código de runtime, algoritmo, gameplay
ou teste foi alterado; a mudança é de CMake, presets, um script e documentação.
Fluxo resultante: [DEVELOPMENT_WORKFLOW.md](../DEVELOPMENT_WORKFLOW.md).

**Ambiente:** Ryzen 7 5800X (8 núcleos, 16 threads), 32 GB (≈ 20 GB já em uso
por outros processos durante todas as medições), Windows 11, VS 2022 BuildTools
14.44 (MSVC 19.44), CMake 4.3.4, Ninja 1.13.2. Base `3ecf5a3` (v0.6.4), worktree
isolado, nenhum outro build ou teste rodando. Uma execução por linha: os
números dizem a ordem de grandeza, não um intervalo de confiança.

## Diagnóstico

| Causa | Evidência | Efeito |
| --- | --- | --- |
| MSBuild serial sem `/MP` | `--parallel 1` vinha da auditoria de 2026-11-27 (MSBuild com 8 nós "ficou sem progresso"). Com o gerador do VS isso é um projeto por vez e **um `cl.exe` por vez** | CPU média de 19% num build completo |
| Fontes do sandbox compiladas por alvo | `ArcanaGame.cpp`, `ProgressionContent.cpp` e `InventoryContent.cpp` eram compilados 7 vezes; `VillageAssetBuilder.cpp` 11; `PlaygroundLevel.cpp` 8; `DemoOverlay.cpp` 3; `PlayerUi.cpp` 2 | ≈ 45 TUs a mais por build completo, e a mesma recompilação em cada incremental que os toca |
| CTest serial | ASan v0.6.4: 532 s, com os 5 testes de vilarejo entre 31 e 75 s cada, em série | Metade dos ≈ 20 min do ASan |
| Diretório novo por milestone | `build/` tem ≈ 60 diretórios de versão (`v022` … `v064-asan`) | Cada fechamento começava frio |
| Cópia de shaders por `POST_BUILD` | 4 executáveis copiavam `shaders/` para o mesmo diretório | Correto só em série: sob Ninja um build falhou com `Error copying directory` |
| Ordem de `MemoryHooks.obj` | Só ia pela interface de link | `LNK1181` ao compilar um alvo isolado em diretório novo |

O ASan "de 20 minutos" foi reconstruído das evidências da v0.6.4 sem
recompilar: os `.obj` de `build/v064-asan` foram escritos ao longo de 671 s
(≈ 11 min, com uma retomada), mais 532 s de CTest.

## O que mudou

1. **Presets Ninja** persistentes (`dev`, `dev-debug`, `dev-profiling`,
   `dev-distribution`, `asan`, `asan-profiling`, `bench`) em `build/<preset>`;
   os presets antigos ficaram intactos. Build com 12 jobs, CTest com 8.
2. **Bibliotecas estáticas do sandbox** (`agi_village_assets`,
   `agi_playground_level`, `agi_arcana_game`, `agi_player_ui`,
   `agi_demo_overlay`) ligadas pelos executáveis e pelos testes: mesma fonte,
   compilada uma vez.
3. **`agi_sandbox_shaders`**: um alvo copia os shaders antes de qualquer
   executável do sandbox ligar (corrige a corrida).
4. **`add_dependencies(agi_engine agi_memory_hooks)`**: alvo isolado compila em
   diretório novo (verificado: `dev-debug`, só `agi_rpg_core_tests`, 8 s, 41 passos).
5. **`/MP` no gerador do Visual Studio** (só nele): a receita multi-config
   antiga continua válida e fica 2,2× mais rápida.
6. **CTest paralelo seguro:** os 9 testes que abrem janela ou device D3D12
   compartilham `RESOURCE_LOCK desktop`; labels `fast`, `physics`, `village`,
   `gpu`, `ui`.
7. **`tools/agi.ps1`:** entra no ambiente MSVC, configura se preciso, compila
   alvos escolhidos, roda testes escolhidos, guarda logs em
   `build/<preset>/logs/` e imprime um resumo.
8. **Política e regras:** validação proporcional ao risco em `agi-testing`
   (fonte única), regras de contexto em `AGENTS.md`, nota de política em
   `QUALITY_GATES.md`.

## Medições (Release salvo indicação)

| Operação | Antes (VS, serial) | Depois (Ninja, `dev`) | Meta |
| --- | ---: | ---: | --- |
| Configure | 4,3 s | 2,2 s | — |
| Build completo frio | 320 s (CPU ≈ 19%) | 42,7 s com 16 jobs (CPU ≈ 91%) | < 2 min ✔ |
| Build sem alterações | 4,3 s | 0,13 s (`tools/agi.ps1`, shell já no ambiente MSVC) | < 1 s ✔ |
| Um `.cpp` da engine (`RpgWorld.cpp`), tudo | 10,8 s | ≈ 2 s (1,1 s só o teste do RPG; +0,9 s para religar os outros 34 alvos) | 2–5 s ✔ |
| Header compartilhado (`RpgWorld.hpp`) | 257 s | 31,6 s | — |
| `.cpp` do jogo (`ArcanaGame.cpp`), só `agi_village` | — | 6,4 s | 5–20 s ✔ |
| CTest da suíte | 64 s (serial, 34) | 32 s (`-j 8`, 34/34) | — |
| Receita VS antiga com `/MP` | 320 s | 146 s | — |

ASan (`asan`: Release, `/fsanitize=address /Zi`, profiling OFF, sem benchmarks):

| Operação | Antes (v0.6.4, VS serial) | Depois (Ninja) |
| --- | ---: | ---: |
| Build completo frio | ≈ 671 s | 4 jobs 56,9 s · 8 jobs 40,9 s · 12 jobs 36,7 s · 16 jobs 35,7 s |
| Um `.cpp` da engine, tudo | — | 4,3 s |
| Header compartilhado | — | 27,6 s |
| `.cpp` do jogo, só `agi_village` | — | 6,4 s |
| CTest | 532 s (33/33) | 111 s (`-j 8`, 33/33, 0 relatórios do ASan) |
| **Ciclo completo** | **≈ 20 min** | **≈ 2,5 min** |

RAM: o pico acima do uso ocioso ficou em +2,6 GB (Release, 16 jobs) e +2,4 GB
(ASan, 16 jobs); a CPU satura a partir de 12 jobs (36,7 contra 35,7 s com 16).
Os presets usam **12**: o mesmo tempo, com folga para o editor e outros
processos. O CTest ASan com 8 processos é limitado pelo teste mais longo
(`agi_progression_village_tests`, 84 s); mais processos não encurtariam.

## Matriz de validação desta entrega

Executada nos presets novos, depois da última mudança de CMake:

| Preset | Build | CTest | Resultado |
| --- | ---: | ---: | --- |
| `dev` (Release) | 42,7 s frio | 31,8 s | 34/34 |
| `dev-debug` | 21,6 s (após um alvo isolado já compilado) | 53,2 s (v0.6.4 serial: 308 s) | 34/34 |
| `dev-profiling` | 44,1 s frio | 33,7 s | 34/34 |
| `dev-distribution` | 49,2 s frio | 38,0 s | 34/34 |
| `asan` | 35,7 s frio (16 jobs) | 111,1 s | 33/33, 0 relatórios |
| `asan-profiling` | 44,5 s frio | 138,9 s | 33/33, 0 relatórios |
| VS multi-config com `/MP` | 145,9 s frio | — | compilou (receita antiga preservada) |

Nenhum teste pulado: `agi_gpu_diagnostics` e `agi_gpu_validation` passaram
(Debug Layer e GBV presentes nesta máquina). Nenhum aviso de compilador novo
nos logs. A matriz inteira (quatro perfis e os dois ASan, frios) levou
≈ 11 min de relógio, contra ≈ 20 min só do ASan antes. Não é um fechamento de
release: nenhuma versão foi declarada, e os gates de benchmark e de cauda não
se aplicam a uma mudança de build.

## Contexto e tokens

A plataforma não dá contagem de tokens confiável por operação, então nada é
estimado aqui. O que se mede é o volume que um build e uma suíte devolvem ao
contexto: o log de build (`/v:m`) tem ≈ 12 KB e o do CTest ≈ 4 KB; o resumo de
`tools/agi.ps1` para build + suíte tem ≈ 0,3 a 0,5 KB (redução de ≈ 97% sobre
os logs inteiros). Agentes que já faziam `tail`/`grep` nos logs economizam
menos; o ganho maior é não precisar decidir o que filtrar a cada vez. As outras
regras (não repetir validação aprovada, não reler arquivo, uma skill por área)
cortam operações, não bytes, e não têm métrica aqui.

## Avaliado e não adotado

| Opção | Por quê |
| --- | --- |
| Precompiled headers | `.ninja_log`: uma TU de 16 linhas (`Transform.cpp`) leva 1,2 s, então o custo de headers é ≈ 1 a 2 s por TU em ≈ 90 TUs; as TUs mais caras (11 a 14 s: testes de vilarejo, `VillageApp.cpp`, `GltfAsset.cpp`) são dominadas pelo próprio código e formam o caminho crítico. Ganho estimado de 20 a 30% só no build frio, que já está em 43 s; custo de manutenção (inclusões que somem dos arquivos). Oportunidade, não medida |
| sccache | Não instalado (dependência nova); com MSVC exige `/Z7` no lugar de `/Zi`, o que muda o formato de símbolos do ASan e do Profiling. O build incremental persistente já cobre o caso diário |
| Unity build | 27 dos `.cpp` da engine têm `namespace {}` próprio; juntá-los numa TU arrisca colisão de nomes internos e esconde inclusões faltando. Os testes são um executável por arquivo, nada a juntar. Ganho incerto sobre 43 s; não testado |
| C++20 Modules | Fora de escopo (mudança invasiva) |
| Mais de 12 jobs | 16 jobs: −1 s no ASan frio, CPU já saturada |

## Limitações

- **Primeira chamada de cada shell:** entrar no ambiente MSVC custa ≈ 2 s; as
  seguintes no mesmo processo reaproveitam o ambiente. Um shell novo por
  comando (como o de alguns agentes) paga esses 2 s toda vez.
- O no-op ainda executa 1 passo: `agi_sandbox_shaders` roda sempre
  (`copy_directory_if_different`, nada é copiado se os shaders não mudaram).
- Header compartilhado ainda custa ≈ 30 s porque `RpgWorld.hpp` chega a quase
  todas as TUs por `agi/Engine.hpp`. Reduzir inclusões transitivas exige mexer
  nos headers públicos: fica como oportunidade.
- Uma execução por medição; o ambiente tinha ≈ 20 GB de RAM ocupados por outros
  programas.
- Os testes de GPU, sob o lock `desktop`, continuam em série entre si; um
  teste de janela que roubar foco de outro não foi observado, mas também não
  foi provocado.

## Oportunidades futuras

- PCH só para os testes de vilarejo e `agi_village` (as TUs mais caras), se o
  build frio voltar a pesar.
- Cortar `agi/Engine.hpp` nos testes e no jogo em favor dos headers de cada
  módulo, para que tocar um header de sistema recompile só quem o usa.
- Testes ASan de vilarejo (31 a 84 s cada): perfilar por que são 10 a 15 vezes
  mais lentos que em Release antes de pensar em encurtá-los (nunca enfraquecer).
- `build/` antigo (≈ 60 diretórios de versão) pode ser apagado pelo responsável;
  esta entrega não apagou nada.
