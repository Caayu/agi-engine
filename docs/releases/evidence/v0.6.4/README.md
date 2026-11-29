# Evidência — v0.6.4 Inventory & Equipment

Capturas do `agi_village` (Release, RX 7700 XT, 2026-11-29), tiradas pelo
próprio executável e **abertas e olhadas** nesta sessão. Números e comandos da
validação estão no [handoff](../../../handoffs/v0.6.4.md); regras, em
[v0.6.4](../../../V0_6_4_INVENTORY_AND_EQUIPMENT.md).

| Arquivo | O que mostra | Comando (depois de `agi_village --smoke-frames 20 --pose 36 2.45 0 90 2`) |
| --- | --- | --- |
| `01_inventory.png` | inventário completo com o kit de bancada; peso, defesa total e redução de dano físico à direita | `--ui-page inventory` |
| `02_inventory_armour.png` | categoria Armaduras, três peças vestidas | `--ui-page armor` |
| `03_legacy_after_five_discoveries.png` | a espada antiga depois de cinco descobertas: nome verdadeiro, crença corrigida, "há mais do que se vê" | `--ui-page legacy` |
| `04_weapons_page.png` | página de armas (`X`) do personagem de bancada | `--ui-page equipment` |
| `07_legacy_3840x2160.png` | a mesma tela de Legado em 3840×2160 | `--ui-page legacy --resolution 3840 2160` |
| `08_inventory_1024x768_scale125.png` | janela estreita com escala 125%: os rótulos cedem lugar às abas | `--ui-page inventory --resolution 1024 768 --ui-scale 1.25` |

HUD com o jogo rodando (`--smoke-frames 90 --ui-page pickup`):

| Arquivo | Pose |
| --- | --- |
| `05_hud_item_under_crosshair.png` | `--pose -2.2 0.05 -22.8 0 40`: a poção logo depois do spawn, `E Pegar` / `F Segurar` |
| `06_hud_items_at_the_forge.png` | `--pose -7.2 0.05 -8.2 -90 24`: os itens diante da forja |

Uso medido nessas execuções (não é orçamento): montar a geometria do
inventário custou 32 a 41 µs de CPU por frame, com 1 draw e 3,8 a 5,1 mil
vértices; o passe na GPU, 36 µs em 1280×720 e 328 µs em 3840×2160 (o véu de
tela cheia, P28 do backlog); no HUD, 3 µs.

A qualidade visual das telas e dos modelos de caixas **não foi avaliada por
uma pessoa**.
