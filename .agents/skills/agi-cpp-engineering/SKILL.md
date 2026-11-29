---
name: agi-cpp-engineering
description: "Convenções e armadilhas de C++20 da AGI Engine: handles geracionais (SlotMap, EntityHandle, BodyHandle), ponteiros que expiram, noexcept com alocação, tipos de core/Types.hpp, layout de módulos em engine/include/agi e engine/src, CMake e novos alvos. Use ao criar ou alterar código C++ transversal (core, math, scene, platform, input), ao adicionar arquivo, módulo, dependência ou alvo de build, ou ao revisar ownership, identidade e lifetime. Para física, renderer, personagem e câmera, assets, medição ou testes existem skills agi-* específicas."
---

# AGI — engenharia C++

Caminhos relativos à raiz do repositório. As regras gerais do projeto estão em
`AGENTS.md` e não são repetidas aqui; esta skill traz o que só se aprende lendo
o código e os handoffs.

## Escopo

Código C++ que não pertence a um domínio com skill própria, e as convenções que
todos os domínios compartilham. Fora daqui: `agi-physics`, `agi-rendering`,
`agi-responsive-gameplay`, `agi-assets`, `agi-arcana`, `agi-rpg-core`,
`agi-elements`, `agi-performance`, `agi-testing`.

## Antes de escrever

1. Leia o cabeçalho público do que vai tocar: os contratos de API estão nos
   comentários dos `.hpp`, e para saber o que o código faz hoje o cabeçalho
   vence um guia ou handoff. O código descreve a implementação atual; ele não
   revoga um contrato aprovado (`AGENTS.md`, ADR aceita, pilar de design).
   Onde os dois divergem, o código é o defeito ou a dívida a registrar, e mudar
   o contrato é decisão do responsável.
2. Procure uma função que já faça o que você precisa (`rg` em `engine/include/agi`).
   Uma segunda implementação da mesma coisa é o defeito mais comum de código
   gerado; a v0.5.3 removeu uma cópia do cenário embutida no executável que já
   divergia do arquivo.
3. Se a mudança cria um conceito novo (tipo, módulo, dependência), confirme que
   há um requisito concreto pedindo isso agora. Roadmap não é requisito.

## Decisões específicas da AGI

- **Módulos existentes:** `core`, `math`, `scene`, `physics`, `motion`, `input`,
  `platform`, `renderer`, `assets` e, desde a v0.6, `arcana` e `combat`
  (gameplay: dependem de física e `motion`, nunca de `platform` ou
  `renderer`), mais `rpg` na v0.6.1 (só `core` e o tipo `BodyHandle`: não
  conhece `arcana` nem `combat`, e eles não o conhecem). Cabeçalho público em
  `engine/include/agi/<módulo>/`, implementação em `engine/src/<módulo>/`,
  detalhes privados do D3D12 em `engine/src/renderer/D3D12Internal.hpp`.
  `agi/Engine.hpp` agrega tudo e declara `kEngineVersion`.
- **Identidade:** `Handle<Tag>` (índice + geração, 64 bits) sobre `SlotMap`
  (`engine/include/agi/core/SlotMap.hpp`, ADR 0003). `get(handle)` devolve
  `nullptr` para handle nulo, obsoleto ou de antes de um `clear()`. Guarde
  handles; ponteiros, referências e `span` expiram em qualquer criação ou
  remoção. Handles não sobrevivem a save/load.
- **Edição de corpo físico:** escreva por `PhysicsWorld::getBodyMut(handle)`
  adquirido no tick corrente. A aquisição é o que avisa a sincronização com a
  cena e o sono; um ponteiro guardado não avisa (ver `agi-physics`).
- **Autoridade de pose:** entidade ligada a um corpo é movida pela física
  (`teleportBody`), nunca escrevendo no `Transform` da entidade (ADR 0004).
- **Thread única:** `Scene`, `PhysicsWorld`, `Renderer` e `GraphicsDevice` são
  da thread coordenadora. Não há job system; o profiler tem contrato próprio
  (ADR 0002) que precisa ser lido antes de qualquer worker.
- **`noexcept` que insere em vetor** só é aceito com capacidade garantida antes:
  o padrão do código é reservar na criação (ex.: `PhysicsWorld::queueProxy`, cuja
  fila tem capacidade igual ao número de slots).
- **Dependências:** só `engine/third_party/cgltf.h` e `stb_image.h`. Uma nova
  exige justificativa técnica e registro em `assets/LICENSES.md`.
- **Instrumentação:** `AGI_PROFILE_SCOPE(ProfileZoneId::X)` com zonas de um enum
  fixo (`engine/include/agi/core/Profiler.hpp`). `Distribution` remove a macro;
  `agi_tests_dist_strip` é o contrato de compilação disso.
- **Aviso é falha de entrega:** `/W4 /permissive-` em `agi_project_warnings`;
  toda entrega registrou 0 warnings nos quatro perfis.

## Prática geral que se aplica aqui

RAII, `[[nodiscard]]` em consultas, validar entrada não finita na borda da API
(`stepFixed` e `update` ignoram `dt` não finito ou não positivo), checar
overflow antes de converter para inteiro, comentar o porquê e não o quê.

## Como adicionar

- **Arquivo de engine:** `.hpp` em `engine/include/agi/<módulo>/`, `.cpp` em
  `engine/src/<módulo>/`, e a linha em `engine/CMakeLists.txt`. Projetos gerados
  em `build/` nunca são editados.
- **Alvo de teste:** bloco em `tests/CMakeLists.txt` ligando `agi_engine` e
  `agi_project_warnings`, mais `agi_apply_optimization_policy` e `add_test`
  (ver `agi-testing`).
- **Código de nível compartilhado com teste:** fica numa biblioteca estática de
  `sandbox/CMakeLists.txt` (`agi_sandbox_library`: `agi_village_assets`,
  `agi_playground_level`, `agi_arcana_game`, `agi_player_ui`,
  `agi_demo_overlay`) que o executável e o teste ligam: o teste percorre o mesmo
  nível e a fonte compila uma vez. Arquivo novo do jogo do vilarejo entra em
  `agi_arcana_game`, não na lista de cada teste.
- **Build paralelo:** nada de passo de build que escreva no mesmo caminho a
  partir de vários alvos (a cópia de `shaders/` por `POST_BUILD` corria sob
  Ninja; hoje é o alvo único `agi_sandbox_shaders`). Dependência de ordem que só
  existe pela interface de link precisa de `add_dependencies`.
- **Utilitário de sandbox reutilizável:** `sandbox/src/common/`.

## Invariantes

- Nenhum ponteiro de `Scene` ou `PhysicsWorld` atravessa uma criação/remoção.
- API pública que recebe handle obsoleto devolve `false`/`nullptr` e não altera nada.
- Um caminho só para cada coisa: `SceneManifest::instantiate()` e
  `instantiatePhysicsOnly()` criam exatamente os mesmos corpos, na mesma ordem.
- Nada novo assume `+Y` como "para cima" sem registrar (inventário em
  `docs/ARCANA_READINESS.md`, seção G).

## Erros conhecidos

- **Achado de avaliação aceito sem conferir.** Na v0.5.1, três achados de uma
  avaliação externa descreviam código que não existia (`SlotMap::clear()`
  reiniciando gerações, falta de `gravityScale`, solver movendo adormecidos).
  Abra o código e reproduza antes de corrigir.
- **Comportamento atual tratado como contrato.** Amostrar o teclado uma vez
  por frame era "como o código faz" e contrariava o pilar de resposta: toques
  curtos se perdiam até alguém conferir contra o pilar, não contra o código.
- **Arquivo com BOM ou fim de linha trocado.** A cópia de trabalho é CRLF
  (`core.autocrlf=true`, sem `.gitattributes`). No PowerShell 5.1,
  `Set-Content -Encoding utf8` grava BOM; substituição de texto multilinha por
  script precisa normalizar `\r\n` antes.
- **Documento desatualizado tratado como contrato.** `docs/ARCHITECTURE.md`
  descreve a v0.2.1 com notas de atualização; para o estado atual vale o
  cabeçalho e o handoff mais recente em `docs/handoffs/`.

## Performance

Estrutura de dados com a complexidade certa desde o início (busca O(1) por
handle, estrutura espacial em vez de laço quadrático) e zero alocação em regime
estacionário nos laços por tick e por frame. Otimização além disso só com
medição: `agi-performance`.

## Validação

Proporcional ao risco (tabela em `agi-testing`): build sem warnings e os testes
da área em Release para mudança local; a suíte em Release e Debug quando muda
contrato; ASan quando toca memória, identidade ou lifetime; os quatro perfis
em fechamento.

## Pronto quando

- compila sem warnings e os testes direcionados passam;
- o contrato novo ou alterado está no comentário do cabeçalho;
- não existe segunda cópia de lógica nem abstração sem segundo uso;
- o que ficou de fora está dito no relato (`agi-delivery`).

## Referências

- `engine/include/agi/core/SlotMap.hpp`, `core/Types.hpp`, `Engine.hpp`
- `docs/adr/0003-generational-slot-storage.md`, `docs/adr/0004-change-driven-physics-sync.md`
- `docs/ENGINE_PRINCIPLES.md`, `CMakeLists.txt`, `engine/CMakeLists.txt`
