# ADR 0002 — Publicação coerente do profiler por epoch

Data: 2026-11-27. Status: **aceito e implementado na v0.2.2**.
Substitui a proposta registrada na auditoria, preservada no histórico Git.

## Decisão e motivo

Os acumuladores atômicos por campo da v0.2.1 podiam produzir tuplas de
contagem, total e extremos pertencentes a conjuntos diferentes. O coordenador
não pode zerar nem ler o banco que um produtor modifica. A solução usa 64
slots de produtores, três bancos por slot e uma pilha privada de 64 instâncias.
Tudo tem capacidade fixa. Não há Job System, alocação de heap nem mutex por
scope após registro TLS. Registro e coleta usam o mutex do registro; portanto
não se promete wait-free para a API inteira.

Cada banco contém agregados comuns de todas as zonas e um epoch explícito.
O protocolo é `Free → Writing → Published → Free`. Só o produtor escreve os
agregados; publica `Published` com release. O consumidor adquire esse estado,
lê o banco imutável e reconhece seu consumo com `Free` release. O produtor
adquire esse acknowledgment antes de escrever novamente. O epoch e metadados
de participação são atômicos porque a coleta pode examiná-los enquanto há
escrita; os agregados não são lidos nesse estado. Não há seqlock sobre dados
comuns, nem exchange de campos independentes.

## Contrato de uso

- Um coordenador chama `beginFrame()`, obtém `currentEpoch()` e despacha trabalho.
  Cada worker chama `beginThreadEpoch(epoch)` antes do lote e `publishThread()`
  depois de fechar todos os scopes. Registrar os participantes e impedir novos
  lotes no epoch antes de `endFrame()` é responsabilidade do chamador. A API
  não fornece despacho nem inventa uma lista de jobs esperados.
- Scopes implícitos usam o epoch corrente na entrada da raiz. A árvore inteira
  mantém o epoch da raiz, mesmo atravessando frames. Troca de epoch publica o
  banco anterior apenas quando a pilha está vazia. O coordenador publica seu
  próprio banco em begin/end. Workers residentes precisam publicar no término
  do lote; quiescência sem publicação não equivale a entrega.
- `publishThread()` e troca explícita de epoch falham com pilha aberta. A saída
  normal de uma thread publica o lote final; o armazenamento pertence ao registro
  e sobrevive ao TLS. Slots só voltam ao pool após publicação consumida e saída
  confirmada. As threads devem ser encerradas/joined antes do término do processo.
- `endFrame()` fecha o epoch corrente. `collect()` recolhe bancos e atualiza o
  histórico original. `lastFrameProfile()` é snapshot cumulativo do último epoch
  fechado; **não é delta a somar repetidamente**. `recentHistory()` permite ler
  epochs anteriores atualizados. `lateData` sinaliza chegada após fechamento.
- `complete` depende de fechamento, ausência de bancos/produtores pendentes e
  ausência de perdas conhecidas. O contrato proíbe iniciar participantes novos
  após fechamento; ele não é uma garantia sobre trabalho que o chamador ainda
  não anunciou. Snapshots incompletos nunca migram implicitamente para outro frame.
- Histórico tem 128 epochs; lotes mais atrasados são descartados com incremento
  de `expiredBatchCount()`. IDs são monotônicos e `resetHistory()` não os reutiliza.
  Reset exige produtores quiescentes; apaga histórico e contadores diagnósticos.

## Recursão e conservação

Cada instância guarda seus próprios ticks de filhos. A saída adiciona tempo
inclusivo e exclusivo da instância e propaga sua duração ao pai imediato.
A→B→A com durações 100/60/20 produz A total=120, A exclusivo=60, B total=60,
B exclusivo=40: a soma exclusiva conserva 100 ticks. Inclusivo conta **todas**
as invocações, inclusive recursivas; não é a antiga deduplicação por zona.
Somar inclusivos aninhados não mede latência. Entre threads, os totais medem
trabalho agregado. Testes usam ticks sintéticos e verificam extremos/contagens.

## Limites e perdas

O pool e histórico são arrays fixos, mais uma pilha fixa por TLS. Não há
crescimento silencioso. Profundidade >64, falta dos três bancos, falta de slot
entre 64 produtores e overflow do acumulador incrementam `droppedScopeCount()`.
Descarta-se o scope novo; nunca se sobrescreve um banco publicado. O tempo de
subárvores descartadas pode aparecer no exclusivo do pai: o snapshot é marcado
incompleto. Uma thread sem slot permanece sem instrumentação até sair.
`droppedScopeCount()` é cumulativo desde o último reset. **Revisão v0.5.1:**
até a v0.5.0 esse total era copiado para `droppedScopes` de *todos* os frames
retidos, de modo que um único scope executado antes do primeiro `beginFrame()`
(qualquer `onInit()` instrumentado) deixava todo frame seguinte com
`complete == false`. Agora a perda é atribuída ao epoch a que o scope se
destinava (o do banco em escrita, ou o epoch alvo quando não havia banco):
uma célula atômica por posição do histórico, etiquetada com o epoch em
`beginFrame()` antes de publicá-lo e incrementada pelo produtor sem mutex.
Um frame fica incompleto se, e somente se, um scope *dele* foi perdido,
inclusive depois do fechamento. Perdas no epoch 0 ou em epoch já fora do
histórico ficam só no total cumulativo. Se a posição do histórico for
reatribuída entre a verificação e o incremento (produtor 128 frames
atrasado), a marca cai no frame novo: o erro é para o lado de "incompleto",
nunca de afirmar exatidão que se perdeu.
O registro serializa leitores de histórico e coleta. O caminho normal de scope
usa apenas o banco/pilha privados e leituras atômicas de metadados.

## Evidência e limites

`ProfilerPublicationTests.cpp` verifica pausa antes da publicação, coleta com
pilha aberta, recursão mútua, atraso entre epochs, saída de thread, consumidor
atrasado, acknowledgment, profundidade, capacidade de produtores, ausência de
alocações estacionárias e conservação com 1/2/4/8 workers. Um caso sem barreiras
entre produtores e coletor (2 e 8 workers publicando a cada 25 scopes enquanto o
coordenador coleta continuamente) exige, em toda observação intermediária, tupla
coerente (`total == calls·K`, `min == max == K`), contagem monotônica e, no fim,
`coletados + descartados == emitidos`. Esse caso exercita esgotamento dos três
bancos e reuso após acknowledgment sob concorrência real; não enumera todos os
interleavings. Scopes antes do primeiro `beginFrame()` (epoch 0) não têm banco e
são contados como descartados no total cumulativo, sem marcar frame algum
(v0.5.1; o primeiro bloco do teste cobre inicialização, perda dentro de um
frame e perda tardia de um worker em epoch antigo). A suíte existente
mantém stress com leitores, churn e coleta concorrente, adaptada ao contrato de
snapshots cumulativos. ASan não detecta races; não há TSan certificado no MSVC.

`profiler.scopes_1k_{1,2,4,8}w_{on,off}_v1` mantém workers residentes, mede o
máximo das durações dos workers por lote de 1.000 scopes e usa controle sem
instrumentação no mesmo binário. Barreiras, publicação e coleta ficam fora do
intervalo. Isso mede overhead estacionário do lote, não latência do pipeline
completo nem custo de registro. Resultados no relatório da v0.2.2.
