# A/B — TRS direta (v0.3.0, D05)

Release, intercalado na mesma sessão, before = `f349e3c`. Mediana por processo (µs, 1.000 transformações).

| Variante | Rodada | `world_and_normal_1k_v2` | `world_only_1k_v1` |
| --- | --- | ---: | ---: |
| before (T·R·S genérico + inversa por cofatores) | 1/2/3 | 117,00 / 126,30 / 118,10 | 41,20 / 51,50 / 41,80 |
| **TRS direta usando `Quat::toMat4()`** (adotada) | 1/2/3 | 35,40 / 35,60 / 34,90 | 13,80 / 13,90 / 13,60 |
| TRS direta com rotação 3×3 inline (hipótese) | 1/2/3 | 37,90 / 38,10 / 39,90 | 16,90 / 17,00 / 17,30 |

- Hipótese testada: o `call toMat4` fora de linha, que escreve um 4×4 na pilha
  ([assembly](asm-transform-Release.txt), `dumpbin /disasm` de `Transform.obj`),
  seria o custo dominante. **Rejeitada**: a versão inline ficou 18–25% mais lenta
  nas três rodadas e foi descartada. Não se atribui causa (não foi feita análise
  de agendamento/registradores).
- SIMD explícito não foi introduzido: o MSVC já monta as linhas com `mulss` +
  `shufps` e grava 16 bytes por linha (`movups`); o restante do custo está na
  normalização do quaternion (1 `sqrtss` + 1 `divss`) e nos produtos dependentes.
  Sem medição que mostre ganho, intrinsics não se justificam (AGENTS.md).
- Exatidão: matriz world idêntica (`==`) à referência em 200.000 casos; normal
  dentro de 0,25× do limite de erro derivado em float; a referência v0.2 chega a
  32.000× o limite no bloco 3×3 (translação grande e escala pequena).
