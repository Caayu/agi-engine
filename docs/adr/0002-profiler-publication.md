# ADR 0002 — Publicação coerente antes do Job System

**Data:** 2026-11-27. **Status:** proposta; não implementada nesta auditoria.

## Problema e contrato atual

`exitZone()` publica total/filhos/mínimo/máximo/contagem em atomics separados.
`endFrame()` troca cada um separadamente, e `beginFrame()` os zera. O mutex do
registro protege lifetime TLS e histórico, não torna essa publicação uma
transação. Exemplo: produtor adiciona 100 ticks; coletor recolhe contagem 0 e
total 100; produtor incrementa contagem; próximo `beginFrame()` apaga a chamada.
Mesmo sem reset, campos e extremos podem pertencer a conjuntos diferentes.
`acquire` não congela escritas posteriores do produtor.

Até a substituição, usar workers sincronizados: nenhuma publicação durante
begin/end, escopos totalmente contidos no frame. Chamadas exatas e tempos
inclusivos são úteis; `selfUs` em recursão mútua e escopos que cruzam frames
não é uma decomposição exata. Soma entre threads mede trabalho, não latência.

## Proposta: bancos privados publicados pelo produtor

1. Atribuir `frameId/epoch` ao trabalho no despacho. A identidade de um job
   acompanha-o; não inferir frame apenas do momento em que foi coletado.
2. Cada worker escreve somente em seu banco privado pré-alocado. A pilha real
   mantém tempo de filhos por instância, resolvendo recursão A→B→A. Não usar
   RMW global por escopo. Fixar limite de profundidade e contar overflow.
3. Num ponto seguro, após fechar a pilha ou concluir o lote/epoch, o **produtor**
   publica o banco completo via índice/ponteiro `release`. O coletor lê com
   `acquire`; o banco publicado fica imutável até acknowledgment do leitor.
   O coordenador nunca troca à força um banco que o produtor está escrevendo.
4. Usar pool limitado (por exemplo três bancos) com posse explícita:
   `free → writing → published → reading → free`. Se esgotar, contar perda ou
   atrasar publicação no ponto seguro conforme contrato; nunca sobrescrever
   banco não consumido, bloquear cada escopo ou alocar silenciosamente.
5. Fechar epoch após acknowledgments dos workers participantes. Dados atrasados
   permanecem identificados pelo epoch; exibir estado incompleto, sem somá-los
   silenciosamente ao próximo frame. Background sem frame deve usar trilha
   separada ou atribuição explícita ao fechamento; definir essa escolha na API.
6. Registro mantém ownership dos bancos além da saída da thread. No desligamento,
   publicar o último lote, drenar e só então liberar. Threads inativas não podem
   bloquear indefinidamente o fechamento de epochs das quais não participam.

## Alternativas

SPSC por thread com eventos completos (zona, início/fim, epoch) facilita timeline
e atribuição temporal, mas custa memória/banda; medir frente a agregados privados.
Um mutex por escopo é simples, porém cria contenção no caminho medido. Trocar
todos os atomics para `seq_cst` não resolve atomicidade do conjunto. Um seqlock
sobre campos comuns lidos enquanto são escritos ainda contém data races C++;
retries não tornam tais acessos legais.

## Gate de adoção

Teste determinístico de interleavings com contagem/ticks/extremos conhecidos;
escopos aninhados, recursão mútua, cruzamento de epoch, worker pausado, saída de
thread, pool cheio, overflow e leitores concorrentes. Verificar conservação,
identidade de frame e limites de memória. Medir custo com 1/2/4/8 workers,
instrumentação desligada como controle e percentis; não impor orçamento em ns
sem medir. Adotar antes da Fase 5. Não prometer hot path wait-free apenas por
usar atomics lock-free.
