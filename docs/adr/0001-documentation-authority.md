# ADR 0001 — Autoridade documental e preservação

**Data:** 2026-11-27. **Status:** aceita nesta consolidação documental.

## Contexto

O HTML revisado pelo usuário, os Markdown de visão e o encerramento anterior
descrevem objetivos e estados com granularidades diferentes. Duplicar ou mover
o HTML aumentaria o risco de perder interatividade e alterações locais.

## Decisão

Manter a árvore existente e usar [docs/README.md](../README.md) como índice.
Game Design governa experiência; Technical Vision governa responsabilidades;
Master Roadmap governa sequência/status; Research Backlog governa hipóteses;
Architecture descreve código. O roadmap de performance detalha apenas os
marcos iniciais. O HTML é a referência de design interativa preservada, sem
autoridade automática sobre conclusão de releases. Código/testes/artefatos
identificados por revisão sustentam afirmações de implementação e desempenho.

Baselines e encerramentos permanecem registros datados. Divergências recebem
erratas com evidência em documentos vivos e auditorias. AGENTS contém apenas
instruções operacionais e links, sem copiar a visão inteira.

## Alternativas e consequências

Não criar outro “master” nem converter o HTML em Markdown como substituição.
Isso preserva laboratórios e histórico, mas exige manter links e registrar
claramente quando a conclusão de um relatório antigo foi superada. A auditoria
nova é uma fotografia, não outro roadmap. Novas prioridades devem ser mantidas
no Master Roadmap e não em cópias paralelas.
