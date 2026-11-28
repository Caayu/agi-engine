# ADR 0003 — Armazenamento denso com handles geracionais

**Status:** aceita e implementada na v0.3.0 (`engine/include/agi/core/SlotMap.hpp`).
**Substitui:** `EntityId`/`BodyId` monotônicos `u32` com busca linear (v0.2).

## Contexto

Até a v0.2.2, `Scene::findEntity` e `PhysicsWorld::findBody` percorriam
`std::vector` comparando um `u32` crescente. Consequências medidas na baseline
v0.3 "before" (Release, mediana de 5 rodadas, 4.096 consultas aleatórias):
o custo por consulta cresce linearmente com N, de ~21 ns (N = 128) a ~70 µs
(N = 131.072), e uma consulta a um ID inexistente sempre percorre todo o vetor.
`syncToScene` fazia uma dessas buscas por corpo: O(N²) — 196 µs para 1.024
corpos e ~27 ms para 8.192. Além disso:

- `removeBody` usava `erase_if` (O(N), move toda a cauda);
- `Scene` não tinha destruição; o sandbox "escondia" entidades para sempre
  (crescimento ilimitado);
- um ID guardado não detectava reutilização porque não havia reutilização —
  ao custo de identificadores e vetores que só crescem.

The Northern Valley precisa de dezenas de milhares de entidades persistentes,
churn contínuo (projéteis, efeitos de magia, NPCs que entram/saem de células) e
referências cruzadas (corpo→entidade, IA→alvo) que sobrevivam à remoção sem
apontar para outra entidade.

## Decisão

`SlotMap<T, Tag, kMaxGeneration>`: um *sparse set* com tabela de slots
geracional.

```
dense        : [ T0 | T1 | T2 | ... ]        contíguo, iterado pelos sistemas
denseToSlot  : [ s0 | s1 | s2 | ... ]        u32, usado no swap-and-pop
slots        : [ {dense, generation} ... ]   8 bytes por slot
handle       : {u32 index, u32 generation}   64 bits, tipado por Tag
```

- **Lookup:** `index < slots.size() && (gen & 1) && slots[index].generation == gen`
  → `&dense[slots[index].dense]`. Duas leituras dependentes, sem hash.
- **Representação:** `Handle<Tag>` = `{index, generation}`; `bits()` =
  `generation << 32 | index`. `EntityHandle` e `BodyHandle` são tipos distintos
  (não é possível passar um pelo outro).
- **Índice inválido:** `0xFFFFFFFF` (`kInvalidIndex`); nunca alocado.
- **Geração inválida:** 0. Gerações vivas são **ímpares**, livres/aposentadas
  **pares**. Isso dá três garantias com uma única comparação: handle nulo nunca
  resolve, handle de slot liberado nunca resolve (a liberação incrementa para par),
  handle antigo de slot reutilizado nunca resolve (a reutilização incrementa
  outra vez). A verificação de paridade rejeita handles forjados com geração par
  (inclusive 0 casando com um slot aposentado), então nenhum handle lê o campo
  `dense` de um slot livre, que guarda o elo da free list.
- **Reutilização / free list:** LIFO intrusiva no campo `dense` do slot livre.
  LIFO reaproveita o slot mais recentemente tocado (quente em cache) e mantém o
  sparse compacto. FIFO espalharia gerações, mas o limite de 2³¹ vidas por slot
  torna isso desnecessário (ver overflow).
- **Overflow/wraparound:** um slot cuja geração viva chega a `kMaxGeneration`
  é **aposentado** na remoção (não volta à free list). Sem wrap silencioso,
  sem ABA. Com o limite padrão `0xFFFFFFFF`, cada slot serve 2³¹ vidas;
  churn de 1.000 criações/s no mesmo slot levaria ~25 dias para aposentá-lo, e
  o custo de um slot aposentado é 8 bytes. Testes usam `kMaxGeneration = 5`.
- **Remoção:** swap-and-pop — move o último elemento para o buraco e corrige
  `slots[denseToSlot[hole]].dense`. `T` precisa de move noexcept (static_assert),
  então a remoção nunca deixa o contêiner inconsistente.
- **Inserção:** reserva todas as capacidades antes de alterar invariantes;
  crescimento geométrico (×2, mínimo 16). Exceção ao construir `T` não altera o
  estado. Esgotar o espaço de índices lança `std::length_error`.
- **`clear()`:** libera todos os slots (incrementa gerações), mantém capacidade.

### Invariantes (verificadas por `validateInvariants()` nos testes)

1. `dense.size() == denseToSlot.size()` = número de vivos.
2. Para todo `i` denso: `slots[denseToSlot[i]].dense == i` e a geração é ímpar.
3. A free list contém cada slot livre exatamente uma vez, todos com geração
   par, e nenhum aposentado.
4. `slots.size() == vivos + livres + aposentados`.

### Lifetime e estabilidade

Handles são estáveis até a destruição do elemento. **Ponteiros, referências e
spans não são estáveis**: expiram em qualquer inserção (realocação) ou remoção
(movimento do último elemento). Ordem de iteração densa não é especificada e muda
em remoções. Regra: guardar handle, readquirir após mudança estrutural.

### Relação com identificadores persistentes

Handles são identidades de **runtime**: dependem da ordem de criação/remoção da
sessão e não devem ser gravados em save games nem trafegar entre processos.
Persistência (v0.5+) deve usar um ID estável próprio (ex.: `u64` atribuído pelo
conteúdo/autoria) mapeado para handle na carga. Nenhuma estrutura especulativa
foi criada para isso nesta versão.

## Alternativas avaliadas

| Alternativa | Por que não |
| --- | --- |
| `std::unordered_map<u32, index>` | Hash + nós alocados por inserção; lookup com cadeia de ponteiros; não detecta reuso; o problema pedia O(1) sem hashing por padrão |
| Sparse array indexado pelo ID monotônico | O(1), mas o sparse cresce com o total de IDs já emitidos (ilimitado) — viola o requisito de memória previsível |
| Sparse **paginado** (páginas de 4.096 slots) | Resolve buracos em espaços de ID esparsos, mas aqui os índices são reciclados densamente (free list), então não há buracos a economizar. Custaria uma indireção extra por lookup. O único ganho real seria evitar a cópia do sparse ao crescer: 8 B × 131.072 = 1 MiB copiado uma vez por dobra, amortizado ≈ 8 B/criação. Medido em `scene.create_*`; não justificou a complexidade |
| ECS genérico (archetypes/registry) | Fora do escopo da v0.3 por decisão explícita; os dois consumidores reais (Scene, PhysicsWorld) precisam só de um contêiner |
| Handle 32 bits (24 índice + 8 geração) | 256 vidas por slot aposentariam slots em segundos de churn; economia de 4 bytes por referência não compensa |

## Consequências

- `Scene::get`/`PhysicsWorld::getBody` são O(1); cenários quadráticos
  (sync, consultas em laço) passam a ser lineares.
- `Entity` e `RigidBody` perderam o campo `id`; `Narrowphase` não preenche mais
  identidade (o mundo preenche `ContactManifold::bodyA/bodyB` e `RaycastHit::body`).
- O cache de warm start passou a chavear por índices de slot **e** verificar
  gerações: um corpo criado num slot reutilizado não herda impulsos do anterior.
- Remoção muda a ordem densa → a ordem de resolução do solver Gauss-Seidel muda
  após remoções (antes, `erase_if` preservava a ordem). Ambas são determinísticas
  para a mesma sequência de operações; sem remoções, os resultados são
  bit-idênticos à v0.2.2 (golden test).
- Memória: `dense.capacity × (sizeof(T) + 4) + slots.capacity × 8`. Para
  `Entity` (144 B no MSVC x64) a sobrecarga do índice é 12 B/entidade (~8%).
