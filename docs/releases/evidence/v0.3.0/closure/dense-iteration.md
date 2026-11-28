# Iteração densa de 32.768 entidades — investigação da regressão de +38,5% em Distribution

**Conclusão:** não há regressão de código. A diferença relatada vem de uma
janela de medição de ~1 ms que cai dentro de um transiente de início de laço.
Em regime estacionário a v0.3.0 é igual ou mais rápida que a implementação
v0.2.2 (números da campanha na seção 11 do
[encerramento](../../../v0.3.0_CLOSURE_REPORT.md)). O stride de `Entity`
**diminuiu** de 152 B para 144 B na v0.3; os "156 B" citados em relatórios são
bytes de contêiner por elemento (144 + 4 de `denseToSlot` + 8 de slot), não o
passo do laço. O mecanismo de hardware do transiente não foi identificado.

Ferramentas: binários arquivados `build/v030-before-bin` (`f349e3c`) e
`build/v030-final-bin` (`e7fbff1`), a sonda [`dense-probe/`](dense-probe/dense_probe.cpp)
(fora da suíte) e listagens `/FAs`. ETW/WPR e AMD uProf não estavam
disponíveis (sessão sem administrador); nenhum contador de cache é alegado.

## 1. O dado original já mostrava um degrau dentro de cada processo

Amostras brutas arquivadas de `scene.iterate_dense_32768_v1` (µs, 20 por
processo, na ordem em que foram coletadas):

```
before Distribution r2  44 46 47 46 49 70 32 37 31 31 31 30 31 31 31 35 31 31 31 31   mediana 31,05
before Distribution r4  48 48 47 46 47 49 52 57 50 50 52 51 51 50 51 50 50 50 51 51   mediana 50,25
after  Distribution r1  57 58 56 58 47 49 54 49 50 43 42 43 43 43 43 43 43 43 37 28   mediana 43,15
after  Release      r2  40 40 39 40 39 39 63 40 32 26 27 26 27 27 28 27 27 26 27 27   mediana 27,20
after  Release      r1  40 40 40 40 40 41 40 39 40 41 41 40 41 41 41 44 49 41 40 40   mediana 40,35
```

Dois patamares (≈ 40–47 µs e ≈ 27–31 µs) e uma queda brusca em posição
variável. A mediana de 20 amostras é ≈ 27–31 µs quando o degrau cai antes da
amostra 10 e ≈ 40–47 µs quando cai depois: a estatística publicada media a
posição do degrau.

## 2. Com 300 amostras, as duas versões estabilizam no mesmo valor

`--filter scene.iterate_dense_32768 --samples 300`, Distribution, mediana por
trecho de amostras (µs):

| Binário | Processo | 0–20 | 20–60 | 60–150 | 150–300 |
| --- | ---: | ---: | ---: | ---: | ---: |
| v0.2.2 (`f349e3c`) | 1 | 32,2 | 32,2 | 32,2 | 39,9 |
| v0.2.2 | 2 | 46,1 | 31,2 | 29,5 | 31,1 |
| v0.2.2 | 3 | 37,4 | 30,7 | 31,1 | 30,7 |
| v0.3.0 (`e7fbff1`) | 1 | 71,4 | 29,9 | 30,0 | 34,3 |
| v0.3.0 | 2 | 55,1 | 44,5 | 44,6 | 44,4 |
| v0.3.0 | 3 | 40,0 | 26,8 | 30,1 | 31,5 |

Um processo (v0.3.0 nº 2) ficou no patamar lento do início ao fim; o ambiente
era interativo. A comparação com 7 processos por variante, prioridade alta e
ordem intercalada está na campanha de fechamento.

## 3. O que causa o patamar lento — hipóteses testadas

Sonda: vetor de registros com `x, y` no offset 32, mesmo laço do benchmark
(`sum += e.x + e.y`), 400 amostras, N = 32.768. "Início" = mediana das 20
primeiras amostras; "regime" = mediana das amostras 100–400.

| Hipótese | Experimento | Resultado | Veredito |
| --- | --- | --- | --- |
| Liberações de memória do crescimento do vetor (páginas devolvidas ao sistema) | `grow` (crescimento ×2, com liberações) × `reserve` (uma alocação) | Início 40–48 µs nos dois; regime 28 µs nos dois | Rejeitada |
| Atividade do sistema logo após o setup | `grow-spin`: espera ocupada de 8 ms antes de medir | Início 42–55 µs | Rejeitada: o transiente não depende do tempo desde o setup |
| Liberação grande não relacionada | `reserve-bigfree`: aloca, toca e libera 16 MiB antes de medir | Igual a `reserve` | Rejeitada |
| Migração de núcleo pelo escalonador | Núcleo lógico por amostra (`GetCurrentProcessorNumber`); depois afinidade `0x100` + prioridade alta | Sem afinidade o degrau ocorre com e sem migração; com um único núcleo fixo o degrau continua (40 → 28 µs após 12–18 amostras) | Rejeitada |
| Frequência do núcleo | Relógio de referência por amostra: cadeia inteira `x = x·C + i` de 8.192 iterações, limitada por latência | 4,4 µs antes e depois do degrau do laço de memória (variação < 3%) | Rejeitada. (Num dos traços, após uma migração, o relógio ficou 25% mais lento por 9 amostras e o laço de memória **não** mudou.) |
| Estado dos dados do próprio buffer (linhas recém-escritas) | `reserve-otherwarm`: 80 passes sobre **outro** buffer do mesmo formato antes de medir o alvo | Início 27–33 µs: o transiente desaparece | Rejeitada: o que aquece é o núcleo, não os dados do alvo |
| Stride/alinhamento do registro | Strides 64, 112, 128, 144, 152, 160 B | Patamar lento aparece em todos (inclusive 64 B: 30 → 21,5 µs) | Rejeitada como causa do transiente |
| Código gerado diferente entre versões | Listagem `/FAs` do harness com flags de Distribution | Laços idênticos (abaixo) | Rejeitada |

Traço de um processo com afinidade `0x100` e prioridade alta (núcleo : µs do
laço de memória / µs do relógio de referência):

```
8:50/4.7 8:44/4.5 8:43/4.5 8:44/4.4 8:43/4.5 8:42/4.4 8:42/4.4 8:43/4.4 8:44/4.5 8:43/4.4 8:42/4.5 8:54/4.5
8:30/4.5 8:26/4.4 8:27/4.5 8:27/4.5 8:27/4.5 8:27/4.5 8:27/4.5 8:27/4.4 8:27/4.4 ...
```

**O que fica estabelecido:** os primeiros ~0,6–1 ms de leitura em stream de um
conjunto maior que o L2 (512 KiB) rodam ~1,5× mais lentos neste processador;
o efeito é do núcleo (some com aquecimento em outros dados), não é frequência,
não é migração e não depende do código, do stride nem do histórico de
alocação. **O que não foi estabelecido:** o mecanismo (candidatos: adaptação de
prefetch ou do caminho L3→L2). Sem contadores de hardware isso é hipótese.

Por que Distribution "antes" parecia mais rápido: o setup da implementação
v0.2.2 (`std::vector` com crescimento ×1,5, mais realocações e cópias) faz mais
tráfego de memória antes da medição do que o do `SlotMap` (×2), e o experimento
`otherwarm` mostra que esse tráfego adianta o degrau. Isso é compatível com 4 de
5 processos "antes" no patamar rápido contra 0 de 5 "depois" no A/B original,
mas a relação causal com o setup **não foi isolada**; é a explicação mais
simples consistente com os experimentos.

## 4. Código gerado: mesmo laço

Flags de Distribution (`/O2 /Ob2 /DNDEBUG`, sem profiling), `benchmarks/src/main.cpp`:

```
; v0.2.2 (f349e3c), stride 152          ; v0.3.0 final, stride 144
movss  xmm0, DWORD PTR [rcx+44]         movss  xmm0, DWORD PTR [r8+36]
addss  xmm0, DWORD PTR [rcx+40]         addss  xmm0, DWORD PTR [r8+32]
addss  xmm1, xmm0                       addss  xmm1, xmm0
add    rcx, 152                         add    r8, 144
cmp    rcx, rdx                         cmp    r8, rax
jne    SHORT $LL809                     jne    SHORT $LL827
```

Seis instruções, um `addss` encadeado por entidade, sem vetorização nem
unrolling nas duas versões (redução em ponto flutuante sob `/fp:precise`).
A cadeia de `addss` (latência 3 ciclos) impõe ~21–22 µs para 32.768
entidades; é o piso do próprio benchmark, medido com stride de 64 B.

## 5. Efeito real do stride em regime

Sonda, modo `reserve-otherwarm`, afinidade `0x100`, prioridade alta, 7 processos
por stride ([dados](dense-probe/strides_pinned.txt)); mediana das medianas de
regime e faixa observada:

| Stride | Corresponde a | Regime (µs / 32.768) | Faixa | ns por entidade |
| ---: | --- | ---: | ---: | ---: |
| 64 B | SoA mínimo (piso da redução escalar) | 21,9 | 21,6–26,2 | 0,67 |
| 112 B | `Entity` sem `name` (hot/cold) | 28,2 | 27,9–28,3 | 0,86 |
| 128 B | — | 28,5 | 28,2–29,1 | 0,87 |
| **144 B** | **`Entity` v0.3.0** | **28,8** | 28,5–30,5 | 0,88 |
| 152 B | `Entity` v0.2.2 | 31,0 | 30,5–40,9 | 0,95 |
| 160 B | — | 29,4 | 29,1–32,8 | 0,90 |

- De 152 B para 144 B (o que a v0.3 fez) o laço ficou ~7% mais rápido em regime.
- Separar `name` (144 → 112 B) renderia ~2% (0,6 µs em 32.768 entidades).
- SoA puro de posições chegaria ao piso (−24%), mas o laço é um microbenchmark:
  o consumidor real do array denso é o renderer, que lê transform, mesh,
  material e flags (tudo menos `name`) e gasta ~140 ns por entidade em
  submissão. Não há workload real que itere só posições.

**Decisão:** nenhuma mudança de layout. Hot/cold, SoA e AoSoA ficam
registrados como não justificados pelos dados atuais (reavaliar quando existir
um sistema que percorra só um subconjunto pequeno de campos).

## 6. Correção adotada

A correção sustentada pela evidência é de medição, não de armazenamento:
`scene.iterate_dense_*_v2` usa o mesmo cenário, laço e observação com warmup de
alguns milissegundos (512/128/32/8 passes conforme a escala) e até 200
amostras. Os IDs `_v1` continuam na suíte, inalterados, como histórico; não
devem ser usados como gate ([metodologia, seção 7](../../../../BENCHMARK_METHODOLOGY.md)).

## 7. Itens da lista de investigação

| Item | Constatação |
| --- | --- |
| Stride, tamanho, alinhamento, padding | `sizeof(Entity)` = 144 (v0.3) contra 152 (v0.2), alinhamento 8. `x, y` ficam nos offsets 32–39 e nunca cruzam linha de cache com stride múltiplo de 16 a partir de uma base alinhada a 16 |
| Utilização de linha de cache, working set | 32.768 × 144 B = 4,7 MiB (9,2× o L2, 15% do L3); o laço toca 1 de cada 2,25 linhas |
| Cache misses | Não medidos (sem contadores). O custo acima do piso (28,8 − 21,9 µs ≈ 0,2 ns por entidade) é a parcela atribuível à hierarquia de memória em regime |
| Hot/cold, SoA, AoSoA | Seção 5: 2% para hot/cold; não adotado |
| Alias analysis | Irrelevante: o laço só lê memória e acumula em registrador |
| Vetorização, unrolling | Nenhum nas duas versões: redução em ponto flutuante não é reassociável sob `/fp:precise` |
| Prefetching | Passo constante; nenhum prefetch de software nas duas versões. O transiente de início é compatível com adaptação do prefetch de hardware, mas isso não foi medido |
| Branch prediction | Um desvio de laço previsível |
| Inlining | Laço inline no harness nas duas versões |
| LTO, PGO | Não avaliados: o código gerado já é o mesmo; não há chamada a remover nem perfil a explorar em seis instruções |
| Layout de código | Laços de 6 instruções precedidos de `npad`; mesma forma. Não explica patamares que mudam dentro de um mesmo processo |
