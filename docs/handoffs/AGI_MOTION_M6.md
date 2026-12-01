# AGI Motion — M6 locomoção natural (handoff parcial)

Branch `feat/agi-motion-m6`, worktree `C:\Users\kaio-\workspace\agi-engine-motion-m6`, a partir do checkpoint da M5 `a7efffb`. Não integrada à `main`; sem tag. **Interrompida por limite de uso: etapas A e B feitas, C–F parciais ou pendentes.** Nenhum playtest humano.

## Feito (commits `782c013`, `9db5dcb`, `b446d04`, `b724894`)

- **Clipes reais** (mocap) no `villager.glb`, gerados por `tools/art/mh_skinned.py` + `tools/art/motion_clips.json` (fontes com SHA-256; fontes duráveis em `C:\Users\kaio-\workspace\agi-art-sources`, `AGI_ART_SOURCES`). Idle 100STYLE; caminhada/trote/corrida CMU (1,27 / 3,38 / 4,52 m/s); sprint = adaptação autoral documentada da corrida (amplitude ×1,3, tronco 11°, 5,86 m/s). A 4,6 m/s a corrida toca a 1,02× (M5: trote UAL a 0,67×); a 7,6 m/s o sprint a 1,30×. Licenças: `assets/LICENSES.md` (100STYLE CC BY 4.0 com crédito; CMU: uso comercial permitido, revenda dos dados proibida).
- **Runtime** (`CharacterAnimator`, mesmo blending/transição/avaliação): clipes por setor de direção e velocidade, warping da pelve com contra-rotação da coluna, peso do idle suavizado, partida na fase de impulso, passada congelada na parada, inclinação do corpo pela aceleração, **travamento dos pés apoiados com IK de duas articulações**, chão sob cada pé por raio, pelve rebaixada. `update()` sem alocação (testado).
- **Direcional (B)**: 9 clipes 100STYLE (ré e lados em três velocidades). Em guarda/ataque o corpo olha para a mira (a câmera em 3ª pessoa segue o movimento; corrigido no `VillageMotion`).
- **Medição**: `agi_motion_locomotion_tests --report` (controller real, rampa, degraus, guarda). Linha de base M5 em `docs/releases/evidence/agi-motion-m6/probe-m5-baseline.txt`. Ex.: salto de pose em parar/voltar 0,58→0,07 m; giro 180° 0,66→0,27 m; deslize do pé apoiado ≈0 (trava).
- CTest `dev`: 70/70.

## Limites e bloqueios registrados

- Lateral/ré a 4,6 m/s em guarda excede qualquer captura humana (máx. ~2,1 m/s): clipe na taxa máxima, pés soltam no limite de estiramento. Decisão de gameplay é do responsável.
- Sem sprint real a 7–8 m/s em fonte livre verificada (sprint é adaptação autoral).
- Degraus: penetração máx. 14,5 cm na borda (etapa F a refinar).

## Pendente

C (salto/queda/aterrissagem: hoje UAL e pernas congeladas no ar), D (esquiva curta: nenhum clipe licenciado de 0,32 s encontrado — CMU 127_13/14, 141_05 a avaliar; se não servir, registrar bloqueio), E (roteiro `roteiros/transicoes.txt` escrito, não gravado), F (degraus, inclinações), ASan/GBV/matriz, desempenho comparado com a M5, gravação contínua, documento da milestone, Knowlogy.

## Testar

```powershell
cd C:\Users\kaio-\workspace\agi-engine-motion-m6; .\build\dev\sandbox\agi_village.exe --third-person
```
`W` corrida, `Shift` sprint, soltar e voltar, giros, botão direito (guarda) + `A`/`D`/`S`.
