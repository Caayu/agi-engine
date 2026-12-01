# AGI Motion M6.1 — movimento humano (handoff)

Branch `feat/agi-motion-m6`, worktree `C:\Users\kaio-\workspace\agi-engine-motion-m6`, sobre o checkpoint da M6
`a225de4` (preservado: os commits da M6.1 vêm depois dele). **Não integrada à `main`, nenhum playtest humano:
aguarda a aprovação visual e manual do responsável. Não avançar para a M7.** Documento:
[AGI_MOTION_M6_1_HUMAN_MOTION.md](../AGI_MOTION_M6_1_HUMAN_MOTION.md); evidências:
[releases/evidence/agi-motion-m6.1](../releases/evidence/agi-motion-m6.1/README.md).

## Estado

- Diagnóstico A–F feito (captura, retarget, GLB, jogo cru, jogo final, malha). Causas comprovadas: postura do
  tronco, pescoço, cabeça e clavículas importada das convenções de cada esqueleto (cabeça para trás, ombros
  levantados); corrida compacta e recortada fora do ciclo; braços dentro do tronco do aldeão mais largo; punho
  fechado em todo clipe. As camadas do runtime não eram a causa.
- Correções só offline (`mh_skinned.py`, `motion_clips.json`, `villager.glb`): postura neutra por pessoa, mão
  relaxada, folga dos braços medida na malha, corrida CMU 09_10 e sprint CMU 127_07.
- Runtime de animação, controlador, física, velocidades, esquiva, gravidade e `BladeResolver` intactos. Novo só
  `agi_village --motion-raw` (diagnóstico).
- CTest `dev` 69/70: falha `agi_motion_character_tests` §3 na entrada do `Roll` da UAL como clipe de esquiva
  (caminho que o jogo não usa); números no documento §5. Debug Layer + GBV no jogo: 0 erros, 0 avisos.

## Decisões pendentes do responsável

1. **Visual:** jogar e julgar corrida, sprint, idle, partida/parada, giros, saltos, esquiva e guarda.
2. **Teste §3 do personagem** (limite calibrado na M6 com 0,001 m de folga): (a) aceitar a nova referência e
   reajustar o limite com justificativa registrada; (b) blend de entrada do clipe de esquiva mais longo e
   inercial (runtime, caminho não usado no jogo); (c) tirar o `Roll` da UAL do teste e testar a entrada num clipe
   de esquiva real quando existir (IMP-M25). Nada disso foi feito.
3. **Salto em corrida:** a captura 127_21 freia e abre os braços; trocar por um "Run Jump Over" (127_25–28)?
4. **IK dos pés na corrida** (p95 0,053 → 0,127 m): aceitar se não aparecer jogando, ou buscar outro ciclo/captura.
5. Pendências herdadas da M6 continuam: esquiva procedural, guarda lateral a 4,6 m/s (IMP-M23), escadas (IMP-M24).

## Como testar

Executável: `build\dev\sandbox\agi_village.exe` (preset `dev`, Release), ver o SHA no relato final da entrega.

```powershell
cd C:\Users\kaio-\workspace\agi-engine-motion-m6; .\build\dev\sandbox\agi_village.exe --third-person
```

`W`/`A`/`S`/`D` corrida (de costas, de frente, de lado), `Shift` sprint, soltar e apertar (partida e parada),
`Espaço` salto parado e correndo, `Alt` esquiva, botão direito guarda. Mesmo executável com o personagem da M6, para
comparar na hora: acrescente `--character $env:TEMP\villager_m6.glb` depois de extrair o GLB da M6 com
`cmd /c "git show a225de4:assets/characters/villager.glb > %TEMP%\villager_m6.glb"` (o `>` do PowerShell 5.1
corrompe binários). `--motion-raw` mostra os clipes sem camadas.

Recriar o `villager.glb`: [tools/art/README_motion.md](../../tools/art/README_motion.md) (~140 s).
