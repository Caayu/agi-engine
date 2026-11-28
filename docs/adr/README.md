# Architecture Decision Records

Registre contexto, status, decisão, alternativas e consequências. Uma proposta
não autoriza implementação nem define uma funcionalidade entregue. Numere novos
ADRs sequencialmente; decisões substituídas devem apontar para sua sucessora.

| ADR | Status | Tema |
| --- | --- | --- |
| [0001](0001-documentation-authority.md) | Aceita nesta consolidação | Autoridade documental e preservação histórica |
| [0002](0002-profiler-publication.md) | Aceita e implementada na v0.2.2 | Publicação coerente do profiler por epoch |
| [0003](0003-generational-slot-storage.md) | Aceita e implementada na v0.3.0 | Armazenamento denso com handles geracionais |
| [0004](0004-change-driven-physics-sync.md) | Aceita e implementada na v0.3.0 | Sincronização física→cena orientada a mudanças e autoridade de pose |
| [0005](0005-direct-trs-and-per-frame-object-constants.md) | Aceita e implementada na v0.3.0 | TRS direta e constantes por objeto compartilhadas entre passes |
| [0006](0006-store-forwarding-and-redundant-state.md) | Aceita e implementada no fechamento da v0.3.0 | Caminho dos dados nos hot paths: TRS em linhas SSE2, defaults constantes, estado redundante, AABB da broadphase sem cadeia de desvios |
| [0007](0007-dynamic-aabb-tree-broadphase.md) | Aceita e implementada na v0.4 | Broadphase e consultas espaciais com duas árvores AABB dinâmicas (substitui a decisão 4 da 0006) |
