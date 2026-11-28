# `scene.find_entity_by_name_512` — regressão de +5,7% em Distribution

**Conclusão:** a diferença existe e se reproduz sob controle, só em
Distribution, com magnitude de ~27 µs por 512 buscas (~53 ns por busca, ~0,2 ns
por comparação de string). O laço gerado é o mesmo nas duas versões. O binário
Distribution da implementação v0.2.2 era o caso favorável: a mesma fonte medida
em Release custa o mesmo que a v0.3.0 em qualquer perfil. Classificação:
**efeito de layout**, sem causa algorítmica nem do compilador. Nenhuma mudança
estrutural foi feita.

## 1. Medição controlada (exploratória)

Binários arquivados `build/v030-before-bin` (`f349e3c`) e `build/v030-final-bin`
(`e7fbff1`), prioridade alta, afinidade `0x100`, 8 rodadas intercaladas,
mediana por processo (µs):

| Perfil | v0.2.2 (`f349e3c`) | v0.3.0 (`e7fbff1`) | Δ |
| --- | --- | --- | ---: |
| Distribution | 507,4 / 516,1 / 513,0 / 515,9 / 515,0 / 520,7 / 516,3 / 519,3 → **516,0** | 538,6 / 538,8 / 541,4 / 542,0 / 544,5 / 544,5 / 544,1 / 544,0 → **543,0** | +5,2% |
| Release | 542,5 / 545,4 / 545,1 / 545,3 / 545,2 / 541,9 / 546,1 / 545,2 → **545,2** | 543,2 / 542,3 / 545,0 / 545,1 / 544,4 / 545,1 / 544,6 / 545,5 → **544,8** | −0,1% |
| Distribution, 1.000 amostras por processo (4 rodadas) | 514,7 (P95 519,5; P99 522,1) | 538,9 (P95 545,8; P99 547,9) | +4,7% |

As faixas por processo não se sobrepõem em Distribution: é uma diferença real
de mediana, não ruído. As amostras brutas equivalentes, com as quatro variantes
da sessão de fechamento, estão arquivadas na
[campanha](../../../../../benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/README.md)
(protocolo `tailcpu-scene-find_entity`) e resumidas na seção 11 do encerramento.

Leitura das quatro células: três delas valem ~544 µs. Só "v0.2.2 em
Distribution" vale 516 µs. A fonte de `Scene::findEntityByName` e as flags de
otimização são as mesmas em Release e Distribution; o que muda entre os dois
perfis é o restante do executável (profiler e hooks de alocação removidos), isto
é, a posição do código e dos blocos do heap.

## 2. Código gerado: mesmo laço

`/O2 /Ob2 /DNDEBUG`, `engine/src/scene/Scene.cpp`:

```
; v0.2.2 (f349e3c)                           ; v0.3.0
$LL4:                                         $LL4:
cmp   QWORD PTR [rbx+32], 15                  cmp   QWORD PTR [rbx+24], 15     ; capacidade > SSO?
lea   rdx, QWORD PTR [rbx+8]                  mov   rdx, rbx
jbe   SHORT $LN12                             jbe   SHORT $LN27
mov   rdx, QWORD PTR [rdx]                    mov   rdx, QWORD PTR [rbx]       ; ponteiro do heap
$LN12:                                        $LN27:
cmp   rdi, QWORD PTR [rbx+24]                 cmp   rdi, QWORD PTR [rbx+16]    ; tamanhos iguais?
jne   SHORT $LN41                             jne   SHORT $LN56
test  rdi, rdi / je ...                       test  rdi, rdi / je ...
mov   r8, rdi / mov rcx, rbp                  mov   r8, rdi / mov rcx, rbp
call  memcmp                                  call  memcmp
test  eax, eax / je ...                       test  eax, eax / je ...
$LN41:                                        $LN56:
add   rbx, 152                                add   rbx, 144
cmp   rbx, rsi                                cmp   rbx, rsi
jne   SHORT $LL4                              jne   SHORT $LL4
```

Diferenças: o deslocamento de `name` (8 → 0, porque o `id` da v0.2 saiu da
struct) e o stride (152 → 144 B). Fora do laço, a v0.3 calcula o fim do `span`
com ~15 instruções por chamada (512 chamadas por amostra; ordem de 1 µs no
total). Todos os nomes do workload têm 21 caracteres: passam do limite de SSO
(15), ficam no heap e chegam ao `memcmp` em toda comparação; o custo por
iteração é dominado pela chamada e pela leitura do buffer do heap.

## 3. O que não foi determinado

Qual aspecto do layout produz o ciclo a menos por comparação no binário
Distribution antigo (alinhamento do laço, distância até `memcmp`, posição dos
buffers de string no heap sem os hooks). Sem contadores de hardware nem
desmontagem com símbolos do executável Distribution, isso fica como hipótese.

## 4. Decisão

- Impacto absoluto: +27 µs por 512 buscas em Distribution; nulo em Release e
  Profiling.
- Uso: `findEntityByName` é documentado como caminho de ferramentas/depuração
  ("not per-frame paths"); busca linear sobre um campo frio.
- Um índice por nome (hash ou árvore) custaria memória e manutenção em toda
  criação, renomeação e destruição para acelerar um caminho sem consumidor em
  tempo real. **Não adotado.** Se um sistema de jogo vier a precisar de busca
  por nome por frame, o requisito justifica o índice; a regressão de layout
  não.
