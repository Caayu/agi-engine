# AGI Motion — M5 personagem animado (handoff)

Branch isolada `claude/agi-motion-rigged-import-61bd9b`. Base: `codex/agi-motion-m0` `ded7fe8` (M0–M4B.3) + `main` `76d22e1` fundida em `cb5ae6e`. **Não integrada à `main`**; aguarda revisão independente e aprovação manual. Nada publicado (sem push).

## Estado

Personagem humano MakeHuman vestido e texturizado, com esqueleto, pele e clipes reais (UAL, CC0), anima dentro do `agi_village` em 3ª pessoa no lugar da cápsula, com GPU skinning (compute) e sombra coerente, mais uma vitrine de quatro personagens no mesmo asset. Detalhes, medições, contratos e limites: [AGI_MOTION_M5_ANIMATED_CHARACTER](../AGI_MOTION_M5_ANIMATED_CHARACTER.md); evidências e roteiro de playtest: [evidence/agi-motion](../releases/evidence/agi-motion/README.md).

## Commits

| Commit | Assunto |
| :-- | :-- |
| `cb5ae6e` | merge da `main` (v0.6.7D, R1, R2) |
| `9b9858f` | importação glTF skinned + referência de skinning |
| `bc51f8b` | renderer: skinning CPU de referência e kernel de compute |
| `b73fc7b` | cherry-pick de `0013a81` (recorte alfa, First Playable) + recorte no caminho skinned |
| `1008d4e` | `CharacterAnimator` |
| `b180335` | `villager.glb` + `tools/art/mh_skinned.py` + licenças |
| `914cb92` | o jogador animado e a vitrine no vilarejo |
| `98dc314` | correção de compilação do benchmark |
| (seguintes) | validação D3D12 no executável, documentação, evidências, skills |

## Decisões

- Importador skinned separado do estático (mesmas regras de material/imagem, função compartilhada); espelho X na importação; o estático não foi mudado (espelha glTF, ver backlog).
- Skinning: lista `SkinnedDraw` própria no `Renderer` (caminho estático intocado), um VB deformado por personagem lido pelos dois passes, descritores de raiz, paleta na arena.
- Runtime: uma andadura por vez com troca por crossfade (mistura sustentada deslizava 32 %); frente do modelo e velocidade de solo medidas do clipe.
- Esquiva sem clipe no jogo (duração incompatível); espada continua no ponto de mira.
- `0013a81` trazido por cherry-pick (sem tocar a branch do First Playable).

## Pendências e próximos passos (não iniciar sem autorização)

1. Playtest humano (roteiro no README de evidências): trote estilizado a 0,67×, giro visual, vitrine.
2. Clipe de corrida mais lento (UAL 2 ou autoria) se o trote for reprovado; clipe de esquiva de 0,32 s.
3. Espada presa à mão (contrato 4 do documento), com o dono decidindo a autoridade da lâmina.
4. Cinco habitantes skinned pelo mesmo `mh_skinned.py`.
5. Camadas de ação (combate, guarda, conjuração) por máscara, dirigidas pelo relógio da regra.
6. Backlog de desempenho: amostragem escalar dominante, imagens decodificadas mantidas na RAM, dispatch por instância.
7. O C1902 do ASan: não reproduziu aqui (ver documento §8); causa não identificada.
