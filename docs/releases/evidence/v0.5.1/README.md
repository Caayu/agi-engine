# Evidências — v0.5.1 Arcana Readiness

Referência ("antes"): `18cdc00` (v0.5.0, último commit de código `4c701bf`),
compilada numa worktree temporária e medida na mesma sessão. "Depois": a
ponta da entrega (ver [handoff](../../../handoffs/v0.5.1.md)). Ryzen 7 5800X,
RX 7700 XT, Windows 11, VS 2022 (MSVC 14.44), Release, sem builds ou testes
concorrentes durante as medições. São medições de uso de uma sessão (duas
execuções onde indicado), **não** uma campanha: sem P95/P99, sem controle A/A.

## 1. Confirmação dos achados contra a v0.5.0

O teste novo `tests/SleepAndSolverTests.cpp` foi compilado contra o motor de
`18cdc00` sem alterações e executado antes de qualquer correção:

| Achado | Resultado na v0.5.0 | Veredito |
| --- | --- | --- |
| P0-01 corpos adormecidos no solver | com todos os corpos adormecidos `activeManifolds()` não fica vazio; na cena da seção 4, 677 manifolds resolvidos por passo com 0 acordados | **confirmado**. Detalhe: o solver não alterava velocidades de corpos adormecidos (havia guarda); o custo era trabalho descartado |
| P1-05 suporte removido/movido | pilha fica no ar após `removeBody`, `teleportBody`, escrita de pose, troca de filtro; plataforma cinemática que anda a 5 cm/s deixa a caixa para trás; empurrador lento atravessa a caixa adormecida; gravidade do mundo e `gravityScale` não acordam; força num corpo da pilha não acorda os de cima; estático movido para dentro de um corpo adormecido fica sobreposto | **confirmado** em todos esses cenários |
| P1-01 restituição após warm start | cadeia empurrador (2,5 m/s) → 3 caixas → parede: 13,30 m/s | **confirmado**; a hipótese foi confirmada por intervenção (duas passadas: 3,45 m/s) |
| P2-02 prensa lenta | 0,2 cm/s: a caixa afunda 117,7 mm no chão, 0 passos de cedência; a 1 cm/s sobre 2 caixas: 38,9 mm e pico de 8,6 m/s | **confirmado**, com duas causas (seção 3) |
| P1-04 rolamento × iterações | bola a 4 m/s rola 4,34 m com 8 iterações, 2,42 m com 16, 1,75 m com 32 | **confirmado** |
| P2-01 `droppedScopes` | `ProfilerPublicationTests` novo contra a v0.5.0: 22 asserções falham (frame após escopo de inicialização fica `complete == false`; perda de um frame marca todos os seguintes) | **confirmado** |
| P2-03 `SlotMap::clear()` | o `clear()` descrito (`m_slots.clear()`, gerações de volta a 1) **não existe** em nenhum commit do arquivo (`git log -S"m_slots.clear()"` vazio); o real libera cada slot com `releaseSlot`, igual a `erase`. Os testes novos de reset passam com `SlotMap.hpp` idêntico ao da v0.5.0 | **refutado** |
| Não listado: pilhas instáveis | coluna de 8 caixas de 0,8 m tomba sozinha (5,8 m de deriva em 15 s); coluna de 4 desliza 16 cm sem sono; a pirâmide de 11 fileiras do teste golden desaba em 15 s (em 10 s: 43 de 66 adormecidas) | **encontrado nesta entrega** |

## 2. Golden hashes

`tests/GoldenPhysicsTests.cpp`. Iguais nos quatro perfis, antes e depois.

| Hash | v0.2.2 → v0.5.0 | v0.5.1 | Mudou? |
| --- | --- | --- | --- |
| narrowphase (60 mil pares) | `0xe86d3f2c1b7f3304` | `0xe86d3f2c1b7f3304` | não |
| CCD barrage (48 esferas, 2 s) | `0x95c476a0f3c0e34e` | `0x95c476a0f3c0e34e` | não |
| pirâmide, sono desligado (3 s) | `0xe65059eaee703efb` | `0x33297e858d4711d0` | sim |
| pirâmide, sono ligado (10 s) | `0x747c997c69977497` | `0x4deea4c7309e0fd0` | sim |
| arena mista (160 corpos, 2 s) | `0xa1850f010aa52c0c` | `0x1f02c3e50b5e3b59` | sim |

A tabela antiga fica no arquivo como `kGoldenV022` e ainda é comparada nas
duas linhas que não mudaram.

**Por que três mudaram.** As três cenas têm corpos com mais de um contato em
repouso, e duas correções alteram o que o solver calcula nesse caso:

1. *Velocidade de impacto lida antes de qualquer warm start* (P1-01). No laço
   único da v0.5.0, o segundo contato de um corpo via a velocidade que o
   primeiro acabara de aplicar. Além da restituição espúria, contatos
   comprimidos eram classificados como "separando" e tinham o impulso em
   cache zerado a cada passo.
2. *Warm start integral* (era × 0,85). O fator fazia toda carga em repouso
   vazar 15% por passo.
3. A pirâmide com sono muda também pelo *sono por ilha* (P0-01/P1-05).

Estado intermediário, para atribuição: só o sono por ilha muda apenas a
pirâmide com sono; a mudança 1 muda as três; a mudança 2 muda as três de
novo; a correção do rolamento e a regra de separação sob gravidade não mudam
nenhuma. A CCD barrage (esferas quicando, sem contato em repouso) não é
tocada por nada.

**Por que o comportamento antigo estava errado** (mesma cena da pirâmide,
`agi_sleep_solver_tests`, `testStacksRest`):

| Cena | v0.5.0 | v0.5.1 |
| --- | --- | --- |
| Pirâmide de 11 fileiras, 15 s | desaba (deriva 15 m, 11,7 m/s) | parada: deriva 0,65 mm, 66/66 adormecidas em 83 passos |
| Pirâmide, 10 s com sono (cena do golden) | 43 de 66 adormecidas | 66 de 66 |
| Coluna de 4, sono desligado, 15 s | deriva 161,5 mm | 0,86 mm |
| Coluna de 8 | tomba (5,8 m) | deriva 5,7 mm, dorme em 83 passos |
| Coluna de 12 | tomba (15,5 m) | deriva 24,7 mm, dorme em 268 passos |

O teste golden passou a afirmar essas propriedades ao lado dos hashes
(pirâmide mantém a forma, fica em repouso, dorme inteira). O afundamento que
resta (≈ 30 mm ao final no topo de 11 fileiras, 19,7 mm no topo de 12 caixas)
é a folga de penetração de até 3 mm por contato, por projeto.

## 3. Solver: causas e resultados

| Cenário (`agi_sleep_solver_tests`, `agi_kinematic_contact_tests`) | v0.5.0 | v0.5.1 |
| --- | --- | --- |
| Cadeia empurrador → 3 caixas → parede | 13,30 m/s | 3,45 m/s |
| Varredura em entulho (3 plataformas, 120 corpos) | 17,6 m/s, CCD 2 | 6,0 m/s, CCD 1 |
| Prensa a 1 cm/s, 1 caixa | afunda 1,5 mm, cede | 1,8 mm, cede |
| Prensa a 0,2 cm/s, 1 caixa | **117,7 mm**, não cede | 1,8 mm, cede |
| Prensa a 1 cm/s, 2 caixas | **38,9 mm**, 8,6 m/s | 1,8 mm, 0,01 m/s |
| Prensa lateral a 1 cm/s contra parede | 2,2 mm | 0,4 mm |
| Elevador a 1 cm/s com pilha de 4 (viável) | — | 0 cedências, pilha no lugar |
| Prensa vertical a 2 m/s, horizontal a 3,2 m/s | 3,6 / 17,5 m/s | 3,6 / 17,5 m/s (sem mudança) |
| Bola a 4 m/s: distância com 8 / 16 / 32 iterações | 4,34 / 2,42 / 1,75 m | 2,425 / 2,424 / 2,423 m |

Prensa lenta, duas causas medidas, nenhuma delas "limite de velocidade":

- **Vazamento do warm start.** O impulso de um empurrão inviável cresce a cada
  iteração; com o decaimento de 15% por passo ele estabilizava em torno de
  107 × massa × velocidade, abaixo do orçamento (2,08 × massa) para qualquer
  velocidade menor que ≈ 2 cm/s. Sem saturar não havia cedência. Removido o
  decaimento só do contato cinemático, a prensa lateral e a vertical de uma
  caixa passaram a ceder, mas a de duas caixas não (o decaimento dos contatos
  caixa–caixa e caixa–chão reequilibrava o impulso em 279 de 693 N·s, visto no
  traço `--trace`). Com warm start integral em todos os contatos, cede após
  ≈ 1 mm de avanço em qualquer velocidade.
- **Gravidade contada como separação.** Num contato cuja normal a gravidade
  afasta (prensa por cima), a velocidade relativa depois de integrar a
  gravidade é +8 cm/s por passo; o limiar de "contato separando" é 5 cm/s,
  então o impulso em cache era zerado todo passo. O teste agora desconta a
  parcela da gravidade do passo que afasta o par.

Rolamento: a resistência era aplicada inteira em cada iteração; agora cada
iteração aplica sua fração do total do passo. Em 16 iterações a fração é
exatamente o 0,035 anterior (mesmos bits; nenhum hash muda por isso). O total
por passo, 0,56 × atrito dinâmico × raio × impulso normal, é o que a v0.5.0
já aplicava no padrão e não foi reajustado.

## 4. Performance com corpos adormecidos

Tempo de `stepFixed`, Release. "Resoluções" = manifolds × iterações de
velocidade por passo.

**Cena em repouso** (`agi_sleep_solver_tests --bench`): 1.503 corpos (600
estáticos, 900 dinâmicos em pilhas de 3 e barris, 3 plataformas), média de
1.200 passos depois de 15 s; duas execuções de cada binário.

| | Tempo por passo | Dinâmicos acordados | Pares | Contatos ativos (manifolds / pontos) | Iterações do solver | Resoluções |
| --- | --- | --- | --- | --- | --- | --- |
| Tudo adormecido — antes | 1.365 / 1.374 µs | 0 | 1.208 | 677 / 1.612 | 16 | 10.832 |
| Tudo adormecido — depois | 3,44 / 3,45 µs | 0 | 0 | 0 / 0 | 0 | 0 |
| 5 caixas ativas + 3 plataformas — antes | 1.396 / 1.375 µs | 5 | 1.215 | 684 / 1.639 | 16 | 10.944 |
| 5 caixas ativas + 3 plataformas — depois | 27,27 / 27,22 µs | 5 | 7 | 7 / 27 | 16 | 112 |

**Demo de física** (`agi_physics_demo --headless-steps 2400`: 800 dinâmicos,
≈ 11,7 mil estáticos, plataformas varrendo), passo 2.400, uma execução:

| | Passo | Broadphase | Narrowphase | Solver | Pares | Manifolds | Acordados |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Antes | 2.081,8 µs | 555,3 | 352,1 | 1.011,2 | 2.153 | 908 | 8 |
| Depois | 71,6 µs | 3,4 | 2,5 | 12,8 | 10 | 8 | 7 |

Média dos 2.400 passos (inclui a chuva inicial, com tudo acordado): 2.445,9 →
933,0 µs. No auge da chuva (passo 600) o passo fica igual ou um pouco mais
caro (3.867 → 4.021 µs, 611 → 697 acordados): uma ilha só dorme inteira.
Dos 71,6 µs restantes, ≈ 53 µs ficam fora das três zonas medidas; hipótese:
as varreduras lineares sobre os 12,5 mil corpos (backlog P14).

**Playground** (`agi_playground --smoke-frames 1500`, 436 corpos, VSync
120 Hz, uma execução): passo da física 228,2 → 39,2 µs; personagem 7,7 →
7,4 µs por tick; mesmo estado final (jogador em (9,56, 0, −0,84), 7,60 m/s
de pico).

## 5. Validação

| Configuração | Build | CTest |
| --- | --- | --- |
| Release | 0 warnings | 16/16 |
| Debug | 0 warnings | 16/16 |
| Profiling | 0 warnings | 16/16 |
| Distribution | 0 warnings | 16/16 |
| Release + ASan, profiling OFF, sem benchmarks (`build/v051-asan`) | ok | 15/15, 0 relatórios |
| Release + ASan, profiling ON, sem benchmarks (`build/v051-asan-prof`) | ok | 15/15, 0 relatórios |

Nenhum teste pulado. O 16º alvo é `agi_sleep_solver_tests` (novo). ASan não
prova ausência de races nem de UB numérico; a mudança do profiler é coberta
por `agi_profiler_publication_tests` (incluindo o caso concorrente sem
barreiras), sem TSan. `agi_playground --smoke-frames 1500` sai com código 0;
a captura foi conferida. **Não executado:** campanha de benchmarks, comparação
A/A, playtest humano.

## 6. Como reproduzir

```powershell
cmake -S . -B build/v051 -G "Visual Studio 17 2022" -A x64
cmake --build build/v051 --config Release --parallel 1 -- /nr:false
ctest --test-dir build/v051 -C Release --output-on-failure --timeout 300
.\build\v051\tests\Release\agi_sleep_solver_tests.exe --bench
.\build\v051\tests\Release\agi_sleep_solver_tests.exe --trace   # prensa lenta, 2 caixas
.\build\v051\sandbox\Release\agi_physics_demo.exe --headless-steps 2400
# Referência: git worktree add --detach <dir> 18cdc00, copiar
# tests/SleepAndSolverTests.cpp e a entrada do CMake, compilar o mesmo alvo.
```
