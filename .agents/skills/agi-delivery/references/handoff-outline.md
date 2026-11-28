# Estrutura de um handoff

Destilada de `docs/handoffs/v0.4.0.md` a `v0.5.3.md`. Um handoff tem cerca de
100 a 140 linhas; tabelas no lugar de parágrafos. Seções sem conteúdo são
omitidas, exceto **Limitações** e **Não validado**, que existem sempre.

```markdown
# Handoff — vX.Y.Z <nome curto da entrega>

Registro de continuidade. Última atualização: AAAA-MM-DD.
Documento técnico: [...](../<DOC>.md). Entrega anterior: [vX.Y.W](vX.Y.W.md).

## Estado
- Versão declarada, branch, se está integrada à `main` (só se estiver), push/tag.
- O que foi encontrado na working tree e não é desta entrega (arquivos locais
  do usuário, trabalho parcial de outro agente) e o que foi feito com isso.

## Causas reais (medidas, não supostas)        <- para entregas de correção
| Sintoma | Causa |
Como foi medido, antes de qualquer correção. Depois: "Investigado sem achado".

## Entregue / Correções
| Item | Onde (arquivo, símbolo) |

## Mudanças de comportamento que quem usa precisa saber
Lista numerada: contrato novo, o que deixou de valer, API nova.

## Validação
| O quê | Resultado |
Inclui o controle negativo (os testes novos contra o código anterior) e a
matriz perfil × build × CTest quando for fechamento.

## Commits
| Commit | Conteúdo |
Avise quais commits deixam a suíte quebrada até um commit seguinte.

## Como executar
Bloco PowerShell com configure, build, ctest e o executável.

## Limitações
O que continua aproximado, com número. Comece por "Não houve playtest humano
desta entrega" quando for o caso.

## Limites e decisões que ficam para o responsável
Valores de jogo não avaliados jogando, exceções a gates, escolhas de arte.

## Próxima ação
Uma ação, com o ponto de entrada no código.
```

## Regras de redação

- Números com unidade e contexto: "física ≈ 26 µs/tick, 173 corpos, Release".
- Antes → depois numa mesma linha: "118 mm → 1,8 mm".
- Rotule o estado epistêmico: **medido**, **derivado**, **análise (não
  medido)**, **hipótese**, **adiado**, **refutado**.
- Achado de terceiros recebe veredito: confirmado e corrigido, refutado (com o
  motivo), adiado, fora do escopo e não verificado.
- Diga de onde vem cada contagem; não reaproveite a de outra entrega.
- Português, como o resto de `docs/`; identificadores de código como no código.

## Onde cada coisa mora

| Conteúdo | Lugar |
| --- | --- |
| Continuidade de uma entrega | `docs/handoffs/vX.Y.Z.md` |
| Como usar e o que a entrega decidiu | documento da entrega em `docs/` (ex.: `V0_5_CHARACTER_AND_PLAYGROUND.md`) |
| Números, scripts de validação, capturas | `docs/releases/evidence/<versão>/` |
| Decisão de arquitetura com alternativas | `docs/adr/NNNN-*.md` (numeração sequencial) |
| Oportunidade ou regressão de performance | `docs/PERFORMANCE_BACKLOG.md` |
| Resultado oficial de campanha | `benchmarks/baselines/<versão>/<hardware>/` (imutável depois de arquivado) |
| Encerramento formal de release | `docs/releases/vX.Y.Z_CLOSURE_REPORT.md` (só existe até a v0.3.0) |
| Índice e status corrente | `docs/README.md` |
