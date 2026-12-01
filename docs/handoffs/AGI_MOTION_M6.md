# AGI Motion M6 — locomoção profissional (handoff)

Branch `feat/agi-motion-m6`, worktree `C:\Users\kaio-\workspace\agi-engine-motion-m6`, a partir do checkpoint da M5
`a7efffb`. **Não integrada à `main`, sem tag, nenhum playtest humano: aguarda revisão e aprovação manual do
responsável.** Não avançar para a M7 sem autorização. Documento:
[AGI_MOTION_M6_PROFESSIONAL_LOCOMOTION.md](../AGI_MOTION_M6_PROFESSIONAL_LOCOMOTION.md); evidências:
[releases/evidence/agi-motion-m6](../releases/evidence/agi-motion-m6/README.md).

## Estado

- **A** (locomoção natural, `782c013`, `9db5dcb`): clipes de captura (idle 100STYLE; caminhada, trote, corrida CMU;
  sprint = adaptação autoral documentada da corrida), pés apoiados travados com IK de duas juntas, inclinação pela
  aceleração, partida no impulso, passada congelada na parada.
- **B** (direcional, `b446d04`, `b724894`): 9 clipes 100STYLE de ré e lados; em guarda o corpo olha para a mira.
- **C** (salto, queda, aterrissagem, `7a90e02`, `47d6953`): CMU 16_01 e 127_21 (+ espelho) dirigidos pelos eventos e
  pela velocidade vertical do `CharacterController`; aterrissagem nunca antes do contato; andadura volta no quadro do
  toque, no pé que pousa; compressão pela velocidade de impacto.
- **D** (esquiva, `47d6953`): procedural (nenhuma captura de 0,32 s); passo na cadência do clipe, corpo baixo e
  inclinado, direção mantida, corte e encadeamento sem salto de pose. Funcional; pés deslizam no burst.
- **E** (continuidade): dead blending no crossfade interrompido (pulo de 0,26 m no giro de 180° eliminado);
  roteiros gravados.
- **F** (terreno): `GroundSampler` no quadro atual, dedo e calcanhar, piso rígido, inclinação do pé, pelve pelo
  alcance. Degraus 0,145 → 0,000 m de penetração. Limite: passo de chão em escada (2 degraus por passo).

## Decisões pendentes do responsável

1. Esquiva procedural aceita, ou autoria/captura de três clipes curtos (frente, lado, ré).
2. Lateral/ré em guarda a 4,6 m/s: cinco alternativas no documento, §6 (nenhuma velocidade foi mudada).
3. Passadas de escada (outra etapa), se o deslocamento em escadas importar.

## Como testar

Executável entregue: `build\dev\sandbox\agi_village.exe` (preset `dev`, Release), código de `1723e23` (os commits
seguintes são só documentação e evidências), SHA-256
`649F28FD80DB686B7E0F61AE8D2C82DD82D1043AFD19CB46BB26C12FDF0569BF`. As gravações da M6 são dele.

```powershell
cd C:\Users\kaio-\workspace\agi-engine-motion-m6; .\build\dev\sandbox\agi_village.exe --third-person
```
`W`/`A`/`S`/`D` corrida, `Shift` sprint, `Espaço` salto (parado, correndo, saindo de plataformas), `Alt` esquiva (com
e sem direção, encadeada), botão direito guarda + `A`/`D`/`S`, o estrado de dois degraus do altar arcano (planalto
leste, `F10` não é preciso: anda-se até lá) e as rampas. Roteiros que reproduzem tudo sem pessoa:
`docs/releases/evidence/agi-motion-m6/roteiros/` (`--script ARQ --smoke-frames N`).

Recriar o `villager.glb`: [tools/art/README_motion.md](../../tools/art/README_motion.md) (Blender 5.3,
`AGI_ART_SOURCES=C:\Users\kaio-\workspace\agi-art-sources`, `AGI_MH_ROOT=...\mh`; ~85 s). A variável
`AGI_ART_SOURCES` não está definida no ambiente do usuário (2026-12-01); as fontes existem nessa pasta.
