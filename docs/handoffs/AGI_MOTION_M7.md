# Handoff — AGI Motion M7 (combate e equipamentos)

**Estado:** implementação técnica dos checkpoints A–E na branch `feat/agi-motion-m7` (a partir da M6 original
`a225de4`), publicada, **sem merge na `main`, sem tag**. **Aguarda a avaliação manual do responsável.** Nenhum playtest
humano; nenhuma aprovação artística ou de gameplay é declarada aqui. M8 não iniciada.

Documento: [AGI_MOTION_M7_COMBAT_EQUIPMENT.md](../AGI_MOTION_M7_COMBAT_EQUIPMENT.md). Evidências:
[agi-motion-m7](../releases/evidence/agi-motion-m7/README.md).

## Onde

- Worktree: `C:\Users\kaio-\workspace\agi-engine-motion-m7`, branch `feat/agi-motion-m7`.
- M6.1 preservada intacta em `feat/agi-motion-m6` (`6868f15`, worktree `C:\Users\kaio-\workspace\agi-engine-motion-m6`),
  com a falha registrada de `agi_motion_character_tests` §3 (IMP-M28). Nesta branch esse teste passa (é a M6 original).
- Builds: `build\dev`, `build\dev-debug`, `build\dev-profiling`, `build\dev-distribution`, `build\asan` da worktree.

## Decisões

1. A espada sólida é a autoridade: a mão vai até ela (IK de duas juntas, clavícula limitada, deslize no cabo);
   nada é esticado, encurtado ou movido. Alvo fora do alcance anatômico = estado `Short` com a falta medida.
2. Enquanto a espada está na mão o corpo encara a mira (o repouso da espada é relativo à mira).
3. Ações por significado (`light_attack`...), dirigidas pela fase e pelo relógio do `SwordFighter`/`ArcanaGame`;
   qualquer mudança congela e desvanece (dead blending), nunca prolonga.
4. Composição: locomoção → ação (braço livre e tronco aditivo) → corpo → pés → mão.
5. Manifesto `.actions` independente da ferramenta; recusado inteiro se não couber no asset.
6. Sem saque animado (o gameplay não tem o estado); desarmado: nada na mão, arma carregada nas costas.
7. Dedos fechados em volta do cabo (`wrapFingers`), depois da revisão do responsável.

## Bloqueios e decisões pendentes do responsável

- `Short` junto a paredes (20 % dos quadros nos cenários de parede, falta máx. 0,127 m): o pivô físico da espada e o
  recolhimento junto ao ombro (`minGrip`, `maxDrawBack`) estão fora do alcance de um braço humano. Opções (a)–(d) no
  documento, §4. Regra física: não alterada sem autorização.
- Corpo sempre virado para a mira com a espada na mão (§4).
- Estado de "espada guardada" no gameplay (§6), se o responsável quiser saque/guarda animados.
- Volume da lâmina no golpe desarmado (regra existente, §6).

## Gates

| Gate | Resultado (código final, `c12eed4`) |
|---|---|
| CTest `dev` (Release) | 72/72 |
| CTest `dev-debug` | 72/72 |
| CTest `dev-profiling` (contadores de alocação ligados) | 72/72; 0 alocações em 120 quadros do corpo e em 200 resoluções de empunhadura |
| CTest `dev-distribution` | 72/72 |
| CTest `asan` (`/fsanitize=address`, sem benchmarks) | 71/71 |
| `agi_blade_clearance_tests --gate` | passa (no CTest de todos os presets) |
| `agi_village --d3d12-validation` (Debug Layer + GPU-Based Validation), skinning GPU, `combate.txt`, 760 quadros | 0 erros, 0 avisos |
| idem, `--cpu-skinning`, `parede.txt`, 300 quadros | 0 erros, 0 avisos |
| `agi_motion_locomotion_tests --report` contra a evidência da M6 | números idênticos (fora as colunas de tempo) |
| Playtest humano | **não feito** (não é do agente) |

Testes novos: `agi_motion_equipment_tests` (solver, pega, soquetes, janelas, manifesto, alocações) e
`agi_motion_combat_tests` (vilarejo e bancada: mão, ossos, dedos, eixo, ações no mesmo quadro, gameplay com e sem
corpo, troca de clipe, manifesto recusado, conjuração em 4 ticks, esquiva que corta, equipamento, alocações).

## Como testar (playtest)

Executável: `C:\Users\kaio-\workspace\agi-engine-motion-m7\build\dev-profiling\sandbox\agi_village.exe`
(SHA-256 `B03109A52E0FC3117FD21CD2FC3F16BE2E20F300AFDAF563C7BCD8C911CF4BEA`; o de `build\dev`:
`6C7358FB0B6B33E93A4FB0370B6D66FF100DB2DCDC2EFB2323857523188CE556`), rodado na raiz da worktree com
`--third-person`. `villager.glb` SHA-256 `42A05E140C4D58BC8D7E3147B98A837C35145DBD606CF7B9DACFDAC96A255AFB`. Em 3ª pessoa (`V` alterna): andar com a espada;
mouse esquerdo (leve), meio (forte), direito segurado (guarda) andando; `Alt` esquiva no meio de um golpe; chegar a uma
parede ou porta e atacar/guardar (a espada pára no sólido; a mão vai até ela ou fica curta — `F1`, linha *AGI Motion
M7*: estado da mão, falta, cotovelo); `X` → `Enter` → `Esc` tira a espada (vai para as costas) e põe de volta; `M`
escolhe uma magia, `F` conjura (mão esquerda); telecinese segurada (mão esquerda estendida). `F10` → bancada da lâmina
leva às paredes e portas de teste.

## Próximas ações

1. Avaliação manual do responsável (combate, mão, equipamento, ritmo das ações).
2. Decisões de §Bloqueios.
3. Clipes definitivos pelo `.actions` (Kimodo, captura, Blender, biblioteca): nenhuma mudança de código.
4. Não fazer merge sem aprovação; M8 não autorizada.
