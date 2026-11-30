# Gravidade lateral — status

**REPROVADO NA VALIDAÇÃO HUMANA — INVESTIGAÇÃO ADIADA** (2026-11-30, decisão do
responsável pelo projeto, após validação manual no executável real).
Desenvolvimento **congelado por tempo indeterminado**.

Esta decisão é posterior e prevalece sobre toda aprovação anterior da
funcionalidade, inclusive a aprovação parcial registrada no
[handoff v0.6.7B](handoffs/v0.6.7B.md#playtest-humano-parcial). Os documentos
históricos não foram apagados.

| Estado | Situação |
| --- | --- |
| Implementação existente | Sim: `v0.6.7B` e `v0.6.7C` na `main`; correções `v0.6.7C-R1` e `R2` na `main` desde 2026-11-30 (fast-forward com a `v0.6.7D`, a pedido do responsável; integrar não as aprova nem reabre a funcionalidade) |
| Validação técnica automatizada | Passou conforme os handoffs; não cobre a coerência do que se desenha |
| Validação humana de gameplay | **Reprovada** |
| Aprovação final do responsável | **Não concedida** |

Não é entrega concluída, aprovada, estável nem pronta para produção.

## O problema observado

Em terceira pessoa, no *Nordic Living Village* (HUD v0.6.6), durante a gravidade
lateral há uma inconsistência visual aparente entre a representação branca do
personagem, a geometria verde de diagnóstico e a orientação gravitacional.
**A causa raiz não está comprovada.**

Dois fatos que uma investigação precisa saber antes de começar:

- O HUD não identifica o build (a versão ficou em 0.6.6 até a R2), e há indício,
  não prova, de que a gravação mostra o executável do preset `dev` das 15:11,
  sem a R2.
- Hipótese não comprovada, com fato de código: o aramado `F3` do personagem
  (`CollisionDebugView::capsule`) é desenhado ao longo de `+Y` do mundo.

## O que não fazer

Não corrigir, não remover, não reverter e não avançar a funcionalidade sem que o
responsável a reabra. Uma correção exige antes a causa raiz comprovada; a
reaprovação exige a validação manual dele
([princípio](ENGINE_PRINCIPLES.md#aprovação-de-gameplay--princípio-obrigatório)).

## Registro completo

Evidências, rastreabilidade, reprodução, histórico, arquivos, hipóteses, limites
dos testes, riscos, plano de investigação e critérios de reaprovação (DEC-0010),
no repositório privado `agi-knowlogy`:
`knowledge/history/2026-11-30-GRAVIDADE_LATERAL_REPROVADA.md`.
