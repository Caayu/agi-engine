# Evidência — v0.6.5 Identity & Karma

Capturas do executável real (`build/dev`, Release), abertas e olhadas.
Documento técnico: [v0.6.5](../../../V0_6_5_IDENTITY_AND_KARMA.md); handoff:
[v0.6.5](../../../handoffs/v0.6.5.md).

| Arquivo | Comando | O que mostra |
| --- | --- | --- |
| `social.png` | `agi_village --smoke-frames 150 --pose 52 2.45 -45.4 180 15 --ui-page social --screenshot social.bmp` | a página *Estado social* depois de um golpe em Leif pelo botão real, Ulf atacando Hilda, uma rodada de conversas e a mentira de Ulf: Ingrid hostil (viu), a guarda sabe de 1 crime, a agressão de Ulf vista sem reconhecer, o último acontecimento e quem o percebeu, o karma experimental marcado como desconhecido por todos |
| `social_1024.png` | o mesmo com `--resolution 1024 768 --ui-scale 1.25` | a mesma página numa tela pequena com escala 125%: nada cortado nem sobreposto |
| `person_hud.png` | `agi_village --smoke-frames 90 --pose 52 2.45 -45.4 180 15 --ui-page pickup --screenshot person_hud.bmp` | o HUD com Leif na mira: nome, papel, vida e `E Conversar`; a representação de bancada de uma pessoa (caixas, olhos e nariz escuros dizem para onde olha) |

As pessoas são representações para experimentar testemunhas e reputação, não
a aparência de personagens. Os números de cada cenário estão no relatório de
`agi_social_village_tests --report` (transcrito no documento técnico).
