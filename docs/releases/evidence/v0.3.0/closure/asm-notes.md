# Listagens `/FAs` que sustentam a ADR 0006

MSVC 19.44.35228, x64, `/O2 /Ob2 /DNDEBUG`, `/fp:precise`, sem `/arch`.
As listagens completas são regeneradas pelo build
(`build/<dir>/benchmarks/agi_benchmarks.dir/<perfil>/MathWorkloads.asm`, por
causa do `/FAs` da unidade opaca) ou compilando o arquivo com `/FAs`; aqui
ficam só os trechos que decidiram algo. Não há contadores de hardware: as
listagens mostram o padrão de acesso, as medições mostram o efeito.

## 1. TRS escalar: stores de 4 B, releitura de 16 B

Kernel `agi::bench::transformWorld` com a TRS escalar movida para o cabeçalho
(variante A). A rotação continua voltando em memória (`trsRotation` não foi
inlinada e devolve 36 B por ponteiro oculto); o chamador relê o resultado em
blocos:

```
call    ?trsRotation@detail@agi@@...          ; grava 9 floats com movss em $T1
movss   xmm6, DWORD PTR [rdi]                 ; escala
...
movups  xmm4, XMMWORD PTR [rax]               ; 16 B sobre quatro stores de 4 B
movups  xmm10, XMMWORD PTR [rax+16]           ; idem
mulss   xmm0, xmm4
movss   DWORD PTR [rbx-72], xmm0              ; saída float a float (16 stores por matriz)
```

O código original (fora de linha, `Rotation3` e `Mat4` por valor) tinha a mesma
forma com uma cópia a mais. Medido: 34,8 → 32,8 µs (world + normal) e
13,6 → 14,6 µs (world) — tirar a chamada sem mudar o tamanho dos stores não
resolve.

## 2. TRS em linhas SSE2: nenhuma releitura, quatro stores por matriz

Mesmo kernel com a implementação final. Toda a aritmética fica em registradores
e o destino só recebe escritas:

```
movups  xmm4, XMMWORD PTR [rax+8]             ; quaternion (uma leitura de 16 B dos dados de entrada)
mulps   xmm2, xmm4  ...  addss ... sqrtss xmm3, xmm3
comiss  xmm11, xmm3 / jb                      ; |q| <= 1e-6 -> identidade
divss   xmm1, xmm3 / shufps xmm1, xmm1, 0 / mulps xmm4, xmm1
...                                           ; produtos, diagonal, somas, montagem das linhas
mulps   xmm7, xmm5                            ; linha · (sx, sy, sz, 1)
movups  XMMWORD PTR [rdx-32], xmm7            ; linha 0
movups  XMMWORD PTR [rdx-16], xmm4            ; linha 1
movups  XMMWORD PTR [rdx], xmm3               ; linha 2
mov     QWORD PTR [rdx+16], rcx               ; linha 3 = (0, 0, 0, 1)
mov     DWORD PTR [rdx+24], ecx
mov     DWORD PTR [rdx+28], 1065353216
```

Cerca de 75 instruções por matriz, sem temporário na pilha. Medido:
16,3 µs (world + normal, duas chamadas) e 6,6 µs (world).

## 3. `collide()`: manifold temporário e `memset` por chamada

Início de `agi::Narrowphase::collide` no começo da sessão (`035e0f7`): o
`ContactManifold{}` é construído em `$T9` na pilha e depois copiado para a
saída.

```
movdqa  xmm0, XMMWORD PTR __xmm@00000000000000003f80000000000000
mov     DWORD PTR $T9[rbp-252], r15d          ; campos de 4 B
mov     QWORD PTR $T9[rbp-244], r15           ; campos de 8 B
movaps  XMMWORD PTR $T9[rbp-224], xmm0
mov     r8d, 272
lea     rcx, QWORD PTR $T9[rbp-196]
mov     DWORD PTR $T9[rbp-256], -1
mov     DWORD PTR $T9[rbp-248], -1
call    memset                                ; 272 B (os quatro ContactPoint)
movaps  XMMWORD PTR $T9[rbp-192], xmm0  ...   ; mais 16 stores de 16 B
...                                           ; cópia de $T9 para *outManifold
```

Na versão final a função começa copiando dados constantes, sem temporário e
sem chamada:

```
lea     rdx, OFFSET FLAT:?kDefaultContactManifold@detail@agi@@3UContactManifold@2@B
$LL128@collide:
movups  xmm0, XMMWORD PTR [rdx]
movups  XMMWORD PTR [rcx-128], xmm0
...                                           ; 8 blocos por iteração, 2 iterações + resto
```

`collide`: 396 → 355 linhas de listagem. Medido no workload que quase só paga
esse custo fixo (`physics.narrowphase_sphere_sphere_500`): 33,0 → 24,1 µs.

## 4. Laços comparados e achados iguais

- Iteração densa: seis instruções idênticas nas duas versões
  ([dense-iteration.md](dense-iteration.md), seção 4).
- `Scene::findEntityByName`: mesmo laço instrução a instrução
  ([find-by-name.md](find-by-name.md)).
