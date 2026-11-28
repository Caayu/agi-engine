# Efeito de alinhamento de código: broadphase e `lookup_missing`

A primeira campanha de fechamento (binário de `0f20e6a`, resumos em
[`superseded-0f20e6a/`](../../../../../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/superseded-0f20e6a/))
marcou duas famílias com mediana pior que o início da sessão, acima do controle
A/A e com medianas por processo separadas, **sem** que o código medido tivesse
mudado. A investigação mostrou a mesma coisa nas duas: instruções idênticas em
endereços com outra fase em relação às linhas de 64 B. Uma foi eliminada com
mudança de código; a outra é do laço do harness e foi classificada.

Ferramentas: `dumpbin /disasm` dos executáveis **Profiling** (têm PDB) do início
da sessão (`035e0f7`) e de `0f20e6a`; campanha com controle A/A. Sem contadores
de hardware: o mecanismo de predição de desvios citado abaixo é hipótese.

## 1. `physics.broadphase_*`

Mediana das medianas, µs (7 processos; `v022` 5):

| Workload | Perfil | v0.2.2 | Início (`s0`) | Controle A/A | `0f20e6a` | Δ vs início |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `broadphase_128` | Release | 12,3 | 11,2 | 11,2 | 12,8 | +14,3% |
| | Profiling | — | 11,1 | — | 12,8 | +15,3% |
| | Distribution | 14,5 | 10,9 | — | 12,7 | +16,5% |
| `broadphase_512` | Release | 413,2 | 340,9 | 339,6 | 363,3 | +6,6% |
| | Profiling | — | 338,4 | — | 363,9 | +7,6% |
| | Distribution | 413,3 | 338,8 | — | 363,6 | +7,3% |
| `broadphase_1024` | Release | 1.674,5 | 1.428,0 | 1.428,6 | 1.509,4 | +5,7% |
| | Profiling | — | 1.430,3 | — | 1.508,7 | +5,5% |
| | Distribution | 1.716,8 | 1.413,5 | — | 1.510,0 | +6,8% |

Medianas por processo de `broadphase_512` em Release: `s0` 336,9–359,9 (seis
entre 336,9 e 344,0), controle 337,3–360,4, `0f20e6a` 360,9–365,0. O controle
reproduz `s0`; a diferença do candidato é do binário, não do ambiente. O
acréscimo é ≈ 0,15–0,2 ns por par testado nas três escalas, isto é, está no
laço O(N²), não no cálculo de AABB por corpo.

**O código é o mesmo.** `PhysicsWorld.cpp` não mudou entre `035e0f7` e
`0f20e6a`. A desmontagem de `agi::PhysicsWorld::computeBroadphasePairs` nos
dois executáveis, com os endereços normalizados, é idêntica nas 300 linhas
(`diff` vazio). O que muda é a posição:

| Executável Profiling | Início da função | Início do laço interno | Fase em linha de 64 B |
| --- | --- | --- | ---: |
| `035e0f7` | `0x1400568D0` | `0x140056C90` | +16 |
| `0f20e6a` | `0x140057B30` | `0x140057EF0` | +48 |

O laço interno tinha 146 bytes e uma cadeia de até seis desvios condicionais
(o curto-circuito de `AABB::overlaps`) mais o filtro de massa. Nas etapas
intermediárias da sessão (binários `o1`–`o3`) a broadphase media igual ao
início; o binário `o4` (com o `Mat3::fromQuat` rejeitado) e o de `0f20e6a`
mediram +5% a +15%. A regressão atribuída ao `Mat3::fromQuat` na ADR 0006 tem,
portanto, a mesma assinatura — pode ter sido layout e não inlining; a rejeição
continua correta porque aquela mudança não trazia ganho próprio.

**Correção (`f3aa9d7`).** O predicado passou a duas comparações empacotadas
(`cmpleps` + `movmskps`) e um desvio raramente tomado por par; o filtro de
massa só roda para pares sobrepostos. Mesmo predicado, mesmos pares, mesma
ordem (teste `testBroadphaseMatchesScalarOracle`; trajetórias golden
inalteradas). A/B intercalado, Release, núcleo fixado, 5 processos:

| Workload | Início | `0f20e6a` | `f3aa9d7` |
| --- | ---: | ---: | ---: |
| `physics.broadphase_128` | 11,2 | 12,9 | **8,3** µs |
| `physics.broadphase_512` | 340,2 | 361,6 | **99,6** µs |
| `physics.broadphase_1024` | 1.419,1 | 1.501,9 | **388,2** µs |
| `physics.world_mixed_arena_160` | 72,6 | 74,0 | **63,5** µs |
| `physics.world_ccd_barrage_48` | 23,8 | 24,7 | **21,1** µs |
| `physics.world_pyramid_stack_66` | 164,4 | 158,4 | **156,3** µs |

O custo por par caiu de ≈ 2,7 ns para ≈ 0,74 ns: a maior parte do tempo antigo
era a cadeia de desvios dependentes de dado (corpos distribuídos ao acaso), não
as comparações. Os valores finais nos três perfis — três layouts diferentes —
estão na campanha de fechamento.

## 2. `scene.lookup_missing_*` (laço do harness)

| Workload (Release) | Início | Controle | `0f20e6a` |
| --- | ---: | ---: | ---: |
| `lookup_missing_128_v1` | 1,8 | 1,8 | 2,9 µs |
| `lookup_missing_512_v1` | 2,0 | 2,0 | 3,8 µs |
| `lookup_missing_2048_v1` | 2,3 | 2,3 | 6,6 µs |
| `lookup_missing_8192_v1` | 2,3 | 2,4 | 6,8 µs |
| `lookup_missing_32768_v1` | 2,3 | 2,3 | 3,6 µs |
| `lookup_missing_131072_v1` | 3,8 | 3,8 | 3,8 µs |

Profiling repete Release; **Distribution não muda** (2,3 → 2,3 µs em 2.048).
`scene.lookup_random_*` e `lookup_sequential_*`, que executam **o mesmo laço**
(o lambda cronometrado é um só; só os dados mudam), não mudam em nenhum perfil.

O laço (4.096 consultas por amostra; `SlotMap::get` inline) é o mesmo nos dois
executáveis:

```
mov  r8, [rdx]            ; handle
mov  rcx, r8 / shr rcx, 32 / mov eax, r8d
cmp  rax, r11             ; índice < slots?
jae  skip                 ; (1)
test cl, 1                ; geração ímpar?
je   skip                 ; (2)
cmp  [r9+rax*8+4], ecx    ; geração do slot
jne  skip                 ; (3)
mov  eax, [r9+rax*8] / lea rcx, [rax+rax*8] / shl rcx, 4 / add rcx, [rbx]
je   skip                 ; (4) ponteiro nulo
addss xmm0, [rcx+20h] / inc r10d
skip: add rdx, 8 / cmp rdx, rdi / jne loop   ; (5)
```

| Executável Profiling | Início do laço | Fase | Desvios (1)–(4) na mesma linha de 64 B |
| --- | --- | ---: | --- |
| `035e0f7` | `0x1400125D0` | +16 | (1) (2) (3) numa linha; (4) e (5) na seguinte |
| `0f20e6a` | `0x140013D00` | +0 | (1) (2) (3) (4) na mesma linha |

Nas consultas a entidades inexistentes os desvios (1) e (3) são **tomados**
alternadamente (índice fora do limite, geração obsoleta); nas consultas que
acertam, (1)–(4) não são tomados. A piora aparece só no padrão em que vários
desvios tomados dividem uma linha — compatível com o limite de desvios por
linha das tabelas de predição do Zen 3. **Isso é hipótese**: sem contadores de
erro de predição não foi medido.

Classificação: **efeito de layout de código no laço do harness**. O código da
engine envolvido (`SlotMap::contains`/`get`) é o mesmo e, noutra fase, o mesmo
binário de fontes mede 2,3 µs. Impacto absoluto: até +1,1 ns por consulta a
entidade inexistente (0,56 → 1,65 ns), num caminho que continua O(1) e ~570×
mais rápido que a v0.2.2 (3.769 µs). Nenhuma mudança de código foi feita por
causa dele; dobrar o teste de paridade na comparação de geração tiraria um
desvio de `contains()` e fica registrado como oportunidade.

## 3. Consequências para medição

- Laços curtos com vários desvios dependentes de dado mudam de velocidade
  quando qualquer coisa no executável muda de tamanho. Uma diferença de mediana
  estável, acima do controle A/A, **não** prova mudança algorítmica: é preciso
  comparar a desmontagem e os endereços.
- O controle A/A não detecta isso (o controle é o mesmo binário). A defesa é
  medir mais de um layout — os três perfis ajudam, mas aqui Release e Profiling
  caíram na mesma fase — e, no código, preferir predicados sem cadeias de
  desvios nos laços O(N²).
- Sem alinhamento explícito de laço no MSVC, a correção robusta é a do item 1:
  tirar os desvios, não tentar posicioná-los.
