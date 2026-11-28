# ADR 0007 — Broadphase e consultas espaciais com duas árvores AABB dinâmicas

**Status:** aceita e implementada na v0.4 (`DynamicAabbTree.hpp/.cpp`,
`SpatialQuery.hpp/.cpp`, `CollisionFilter.hpp`, `PhysicsWorld.hpp/.cpp`).
Substitui a decisão 4 da [ADR 0006](0006-store-forwarding-and-redundant-state.md)
("broadphase continua O(N²)"); o laço empacotado de lá continua no código
como oráculo e como caminho de mundos pequenos.

## Contexto

A v0.3 testava todos os pares (0,74 ns por par; 383,8 µs a 1.024 corpos;
extrapolação de ~25 ms a 8.192). O mundo de *The Northern Valley* é aberto:
maioria estática (terreno, rochas, construções) carregada e descarregada em
lote por células, tamanhos muito heterogêneos (laje de 32 m × pedra de 20 cm),
distribuição irregular (vilas densas, natureza esparsa), objetos dinâmicos
que dormem a maior parte do tempo, e consultas frequentes (raycast,
volumes de magia, varreduras do futuro character controller).

## Decisão

1. **Árvore AABB dinâmica (BVH incremental), duas instâncias.** Corpos
   estáticos ficam numa árvore com caixas exatas + 2 cm; cinemáticos e
   dinâmicos noutra com caixas "gordas" (+10 cm e extensão de 4 passos de
   velocidade, limitada a 4 m por eixo). Um corpo só é reinserido quando a
   caixa exata sai da gorda. Inserção por custo de área (SAH), remoção
   emendando o irmão, rotações por altura (limite AVL).
2. **Reconstrução SAH por limiar.** Inserções incrementais em lote deixam a
   árvore rasa mas espacialmente frouxa (os filhos da raiz cobriam o mapa
   inteiro; 30–50 nós por consulta). Cada árvore é reconstruída top-down
   (SAH em 12 bins no eixo mais largo, mediana como fallback) quando ¼ dela
   mudou desde a última reconstrução: estática conta inserções, movimentos e
   remoções; móvel conta só inserções e remoções. Ids de proxy são mantidos.
3. **Pares por descida árvore × árvore.** Móvel × móvel (cada par de folhas
   uma vez) e móvel × estática; estática × estática nunca é visitado. O teste
   de folha usa as caixas gordas; o teste final é o do oráculo
   (`AABB::overlaps` das caixas exatas, regra de massa, filtros). Os pares são
   ordenados por `(indexA, indexB)` densos: **mesma lista, mesma ordem** do
   laço quadrático, logo trajetórias e hashes golden da v0.2.2 inalterados
   bit a bit, sem regeneração.
4. **`BroadphaseMode::Auto`.** Abaixo de 256 corpos o laço empacotado é mais
   rápido (128 corpos: 8 µs × 12 µs) e é usado; nesse caso as árvores ficam
   preguiçosas (consultas testam os corpos da fila diretamente), o que evita
   custo nos mundos pequenos existentes. `DynamicTree`/`BruteForce` forçam um
   caminho (validação e A/B; `BruteForce` mantém as árvores atualizadas).
5. **Atualização por fila.** Um registro por slot (`ProxyRecord`: caixa exata,
   filtro, folha, geração; o índice denso vem da tabela de slots) e uma fila
   sem duplicatas alimentada
   por criação, `getBodyMut`, `teleportBody`, `setCollisionFilter` e pela
   integração (corpos acordados). A fila é aplicada no início da broadphase e
   no fim de `stepFixed()`. Remoção destrói a folha na hora (sem alocar).
6. **Consultas sobre as mesmas árvores.** Raycast, sobreposição de AABB,
   esfera, cápsula e caixa orientada, e varreduras de esfera/cápsula. Folhas
   de slots na fila são ignoradas e esses corpos são testados diretamente
   com o estado atual, então uma consulta logo após teletransporte, criação
   ou remoção vê o mundo correto sem `updateBroadphase()`.
7. **Filtragem por categoria/máscara** (`CollisionFilter` no `RigidBody`;
   padrão aceita tudo) em pares e consultas, mais `QueryFilter` (tipos de
   corpo, corpo ignorado).
8. **Casts por avanço conservativo** sobre a distância exata segmento–caixa
   (quadrática por partes, minimizada sem iteração) e segmento–esfera. A
   distância é convexa no deslocamento, então cada passo de Newton fica antes
   do contato; o resultado não depende de `maxDistance` além do corte.

## Alternativas consideradas

| Alternativa | Por que não agora |
| --- | --- |
| Sweep-and-Prune (1 eixo) | Bom com coerência temporal, mas degrada com aglomeração no eixo (vilas, pilhas) e não serve a raycasts/volumes; exigiria segunda estrutura para consultas |
| Grade uniforme / hash espacial | Ótima para tamanhos parecidos; lajes de terreno e casas ao lado de pedras forçam multi-célula ou hierarquia; consultas longas percorrem muitas células vazias |
| Uma árvore só | Estáticos seriam perturbados pelas reinserções dos móveis; com duas, estática × estática nunca é examinado e a estática fica estável |
| Pares persistentes só para proxies que se moveram (Box2D v3) | Menos trabalho com muitos corpos dormindo, mas exige cache de pares com índices densos que mudam na remoção; adiado (backlog) junto com ilhas de sono |
| Consulta por corpo (raiz → folha por corpo finito) | Implementada primeiro: 2× o trabalho móvel × móvel e uma descida da raiz por corpo; a descida dupla reduziu 1.024 corpos de 210 para 148 µs |

## Consequências

- Trabalho proporcional a pares de nós sobrepostos e corpos que se moveram,
  não a N². Em sobreposição total (aglomerado denso) o custo segue K, sem
  promessa subquadrática (ver benchmark `dense_cluster`).
- Memória: 48 B por nó (≈ 2 nós por corpo) + 48 B de `ProxyRecord` por slot +
  fila/listas de 4 B; `RigidBody` cresceu 8 B (filtro).
- `computeBroadphasePairs()` continua público e determinístico; a referência
  quadrática fica disponível em `computeBroadphasePairsReference()`.
- Reconstruções custam ~1,7 ms para 7,3 mil folhas: picos durante streaming
  de células (registrado no backlog).
- Corpos dormindo continuam gerando pares (e manifolds contra estáticos): é
  o contrato v0.3 que os golden hashes exigem. Removê-los é tarefa de ilhas.
