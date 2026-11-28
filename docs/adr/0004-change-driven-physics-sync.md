# ADR 0004 — Sincronização física→cena orientada a mudanças

**Status:** aceita e implementada na v0.3.0 (`PhysicsWorld::syncToScene`).
**Depende de:** [ADR 0003](0003-generational-slot-storage.md).

## Contexto

`syncToScene` (v0.2) copiava a pose de **todo** corpo vinculado a cada frame,
com uma busca linear por entidade: O(N_corpos × N_entidades). Mesmo com lookup
O(1), copiar todos os corpos desperdiça trabalho em mundo aberto, onde a maior
parte dos corpos está parada (estática ou dormindo) na maioria dos frames.

## Opções avaliadas

| Estratégia | Custo de sync | Problema |
| --- | --- | --- |
| Cópia total (v0.2) | O(N) | Trabalho proporcional ao mundo, não às mudanças |
| Dirty flag por corpo + varredura | O(N) leituras | Ainda percorre todos os corpos |
| Version counter por corpo vs versão sincronizada | O(N) comparações | Idem; útil para múltiplos consumidores, não necessário hoje |
| **Lista de mudanças + flag por slot** | O(alterados) | Exige marcar todo ponto que escreve pose — escolhida |
| Buffer denso de poses alteradas (copiar pose na marcação) | O(alterados) | Copia poses intermediárias de substeps; a lista de handles copia só a final |

## Decisão

- `m_slotDirty[slot]` (1 byte) deduplica; `m_dirtyList` guarda `BodyHandle`.
- **Marcação** (`markPoseDirty`, noexcept, sem alocação):
  criação de corpo; integração de posição (todo corpo não estático e acordado,
  em todos os substeps de CCD); correção de posição NGS; `teleportBody`;
  `setLinkedEntity`; **qualquer** `getBodyMut()` (conservador: acesso mutável
  pode escrever pose); `markAllPosesDirty()`.
- **Sync:** percorre a lista; entrada cujo handle não resolve (corpo removido ou
  slot reutilizado) é ignorada; caso contrário limpa a flag e copia
  posição/rotação para a entidade. Entidade destruída → o vínculo do corpo é
  limpo e contado em `staleLinks` (não há escrita por vínculo obsoleto, nem numa
  entidade nova que reutilize o slot). Ao final a lista é esvaziada.
- **Remoção de corpo:** zera a flag do slot (a entrada antiga fica obsoleta e é
  ignorada); um futuro ocupante do slot é rastreado normalmente.
- **Limite de memória:** a lista reserva ao menos `2 × slots + 16` na criação de corpos (crescimento geométrico, capacidade < `4 × slots + 32`).
  Se encher sem sync (ex.: churn sem sync), `compactDirtyList` remove entradas
  obsoletas; depois disso cada entrada é um slot vivo distinto (≤ slots), logo
  o `push_back` nunca realoca. Memória: 1 B/slot + 16–32 B/slot de lista.
- `syncToSceneFull` copia todos os vinculados e limpa a lista (carga, recuperação,
  validação). `scene.physics_sync_1024` usa essa forma para manter a semântica
  histórica "copiar 1.024 poses".

## Autoridade sobre transformações

| Caso | Dono da pose | Como mudar | Sincronizado quando |
| --- | --- | --- | --- |
| Entidade vinculada a corpo **dinâmico** | Física | `teleportBody`, forças/impulsos | Integração/NGS/teleporte |
| Vinculada a **cinemático** | Física | velocidade (`getBodyMut`) ou `teleportBody` | Integração (todo step, mesmo com v = 0) |
| Vinculada a **estático** | Física | `teleportBody` | Criação/teleporte |
| **Adormecido** | Física | `teleportBody` acorda e marca | Teleporte/`getBodyMut`; dormir não é "inalterado": um corpo que se move e adormece no mesmo step já foi marcado na integração, que precede a avaliação de sono |
| Entidade **não vinculada** | Scene | escrita direta | — |
| **Escala** de qualquer entidade | Scene | escrita direta | nunca sobrescrita pela física |

Escritas da cena na posição/rotação de uma entidade vinculada **não são
detectadas**: na v0.2 seriam sobrescritas no frame seguinte; agora persistem até
o corpo mudar. Isso é uma mudança de contrato documentada: mova o corpo, não a
entidade. Um `RigidBody*` obtido por `getBodyMut` marca a pose **uma vez**:
escritas de pose feitas por esse ponteiro depois de um `syncToScene` exigem nova
aquisição.

## Exemplo de custo

1.024 corpos, 1% alterados (10): v0.2 fazia 1.024 buscas lineares
(~512 comparações médias cada, ~524k comparações e ~1.024 cópias). Agora: 10
entradas × (1 lookup de corpo + 1 lookup de entidade + 1 cópia de 28 bytes).
Com 0% alterados o custo é a verificação de uma lista vazia. Com 100% o custo é
1.024 × (2 lookups + 1 cópia), comparável a uma cópia total O(N) — mas sem o
fator N das buscas lineares. Valores medidos no relatório de encerramento.

## Consequências

- Integração marca até N corpos por substep (1 leitura de byte + desvio por
  corpo acordado; medido no `physics.world_*`).
- Equivalência com `syncToSceneFull` verificada por operações aleatórias
  (step, spawn, remoção, teleporte, edição por `getBodyMut`, destruição de
  entidade, desvinculação) em `agi_data_foundation_tests`.
- Thread única (coordenador), como todo o resto de Scene/PhysicsWorld.
