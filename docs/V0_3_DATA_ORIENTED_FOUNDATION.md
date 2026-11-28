# v0.3 — Data-Oriented Foundation: plano executável

**Status: implementado na v0.3.0, encerrada em 2026-11-28 com exceção explícita para o gate de cauda** — ver [encerramento](releases/v0.3.0_CLOSURE_REPORT.md) (seção 11). Texto abaixo é a especificação original, preservada.
A referência experimental é o harness corrigido da v0.2.2, com dados brutos,
workloads matemáticos `_v2` e janela GPU completa. O objetivo permanece uma
fundação eficiente para The Northern Valley: mundo sistêmico offline e simulação
persistente. Esta fase não acrescenta gameplay, ECS genérico, jobs, broadphase
espacial, GPU-driven rendering ou novos recursos gráficos.

## Entrada e método

Resolver ou obter decisão explícita sobre gates abertos no
[encerramento v0.2.2](releases/v0.2.2_CLOSURE_REPORT.md) (Debug Layer e cauda).
Referência de medianas: [baselines/v0.2.2](../benchmarks/baselines/v0.2.2/ryzen5800x-rx7700xt/README.md);
a cauda deve ser remedida em sessão controlada antes de servir de referência.
Lição da v0.2.2: um guarda de corretude por draw custou +78% na submissão sem
que nenhum teste falhasse; todo incremento abaixo roda `render.*` e `physics.*`
antes do commit, não só o workload alvo. Congelar commit, flags,
seed, resolução, qualidade, workload ID, warmup e cinco repetições de pelo menos
1.000 amostras. Comparar A/B e B/A no mesmo ambiente, sem build/teste simultâneo.
Separar latência CPU, trabalho CPU, duração GPU e memória. Investigar mediana
>5% ou P95/P99 >10%; não prometer um percentual antes da medição. Uma hipótese
rejeitada deve resultar em descarte da mudança, não redução da carga.

## 1. Sparse Set e handles geracionais

Entregar primeiro um contêiner específico para Scene e PhysicsWorld, com dados
densos, mapa sparse de slot→índice e handle `{slot,generation}`. Mantém namespace
`agi`, não introduz registro genérico de componentes. Reservar handle inválido;
definir incremento de geração e política sem wrap silencioso (retirar slot ao
esgotar geração). `clear` também invalida handles antigos. Swap-remove atualiza
o mapa do elemento movido. Nenhuma referência/pointer promete sobreviver a
crescimento/remoção; chamadores guardam handles e readquirem.

Passos: especificar layout/limites → implementar contêiner e oracle simples →
migrar Scene → migrar PhysicsWorld → migrar associação corpo/entidade → remover
buscas lineares redundantes. Cada migração deve compilar separadamente.
Testes: create/remove/recreate, handle stale, índice fora do limite, clear,
swap-remove, capacidade zero, limite de geração e sequência pseudoaleatória
contra mapa oracle. Não dereferenciar memória invalidada como teste.
Medir lookup 256/2048 e sync 1024 existentes; adicionar workload identificado
para churn. Registrar custo por lookup, distribuição, memória densa/sparse e
alocações. Aceitação: lookup limitado por acesso direto, nenhuma associação
obsoleta e benefício medido sem regressão de cauda não explicada.

## 2. Sincronização física orientada a alterações

Após handles, manter revisão/dirty flag de pose e uma lista contígua de corpos
alterados. A versão inicial é de thread única. Documentar quem marca dirty:
integração, correção de posição, teleport, wake/sleep e edição externa. Deduplicar
por frame/epoch; remoção invalida entradas da lista. Sync limpa o estado apenas
após aplicar a transformação à entidade válida. Não omitir alterações em corpos
adormecidos feitas pelo chamador.

Testar equivalência com sync completo após cada passo e operações aleatórias.
Workloads novos para 0/1/10/50/100% de corpos modificados, mantendo total 1024 e
posteriormente cenas maiores. Registrar corpos inspecionados/aplicados, custo e
memória. Aceitação: trabalho proporcional aos dirty válidos e equivalência do
estado final; cenário 100% dirty não deve degradar além do gate sem justificativa.

## 3. Eliminação de alocações temporárias

Inventariar alocações confirmadas por workload e substituir uma família por
commit. Priorizar world bounds, clipping/anchors OBB e armazenamento recorrente
de contatos. Scratch pertence ao PhysicsWorld/coordenador e tem capacidade
explícita. Provar o máximo de vértices antes de adotar array fixo no clipping;
quando não houver prova, usar buffer reaproveitável e fallback contabilizado.
Não esconder excesso truncando contatos. Não alterar o algoritmo broadphase.

Testes de capacidade/overflow, degeneração, contatos tangentes/quase paralelos,
CCD com forças/torques, dt inválido e repetição de create/remove. Medir
`physics.narrowphase_obb_obb_500`, full step e broadphase sem mudar seed/carga.
Aceitação: zero alocações nos caminhos estacionários declarados após warmup,
limite de memória verificável e comportamento equivalente. Registrar qualquer
fallback; zero em Distribution continua significando contador desativado.

## 4. Matemática TRS eficiente

Derivar matriz world diretamente de quaternion/escala/translação, preservando
row-major, vetores-coluna e `mul(M,v)`. Definir contrato de quaternion não unitário,
escala negativa, zero/quase zero e singularidade antes de substituir a inversa
normal. Manter caminho geral quando exigido pelo contrato. Não mudar shaders
externos e embutidos de formas diferentes.

Testes contra implementação escalar de referência, não contra a mesma fórmula:
transformação de pontos/direções/normais, escalas não uniformes/negativas,
composição, inversa e ortogonalidade. Tolerâncias por magnitude documentadas.
Medir `math.transform_world_and_normal_1k_v2` e kernels `_v2`, observando todos os
coeficientes e inspecionando assembly. Aceitação: equivalência e redução medida
do trabalho; nenhum ganho atribuído à observação parcial antiga.

## 5. Reutilização de transformações entre passes

Só após revisão de pose/handles e TRS, criar preparação contígua por frame com
world/normal calculadas uma vez por entidade elegível. Shadow e forward usam a
mesma entrada. Separar lifetime do cache CPU de lifetime das constantes GPU:
arena só é reutilizada após fence. Materiais/visibilidade precisam de invalidação
explícita; nenhuma referência de vetor Scene pode ficar armazenada entre mutações.

Testar objetos com/sem sombra, invisibilidade, destruição durante gravação,
escala/câmera/luz alteradas e reinit. Comparar imagens com tolerância definida e
mesmos draw/triangle counts. Medir submission 256/2000 e offscreen 256/1500 com
janela GPU completa. Registrar número de matrizes calculadas e bytes de upload;
não somar ganhos CPU e GPU sobrepostos como FPS de jogo.

## Fechamento por incremento

Cada incremento entrega código, regressão/oracle, matriz Debug/Release/Profiling/
Distribution + ASan aplicável, cinco repetições, raw samples e revisão de gates.
Fixar baseline nova somente após equivalência e análise entre execuções. Se um
passo depender de mudança semântica, criar workload ID novo e manter o anterior
como histórico. Concluir v0.3 sem avançar automaticamente para fases posteriores.
