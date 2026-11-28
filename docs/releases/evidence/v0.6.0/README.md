# Evidência — v0.6.0 Arcana & Combat Foundation

Executado em 2026-11-28 sobre a árvore de código de `9ccd3f8` (Ryzen 5800X,
RX 7700 XT, Windows 11, VS 2022 BuildTools 14.44, build serial). Contexto:
[handoff v0.6.0](../../../handoffs/v0.6.0.md). **Nada aqui é playtest:** são
testes, roteiros sem pessoa e capturas.

## Matriz

| Perfil | Build | CTest |
| :--- | :--- | :--- |
| Release | 0 avisos | 23/23 |
| Debug | 0 avisos | 23/23 |
| Profiling | 0 avisos | 23/23 |
| Distribution | 0 avisos | 23/23 |
| ASan (Release, profiling OFF, sem benchmarks) | 0 avisos | 22/22, nenhum relatório do sanitizador |

Nenhum teste pulado. Não executados: ASan com profiling ON (o profiler não
mudou), campanha de benchmark, qualquer teste com controle físico.

## Relatórios dos testes novos

Saída de `--report` em Release, com os números em que as asserções se apoiam:

- [`arcana_tests_report.txt`](arcana_tests_report.txt)
- [`sword_combat_tests_report.txt`](sword_combat_tests_report.txt)
- [`arcana_village_tests_report.txt`](arcana_village_tests_report.txt)

| Medido | Valor |
| :--- | :--- |
| Telecinese, subir 2 m: 16,5 kg · 76,5 kg · 318 kg | assenta em 0,56 s · 0,62 s · 2,16 s; ultrapassagem 0,000 m nos três |
| Bloco de 1.229 kg | não sai do chão; a sustentação acusa o limite |
| Mesma subida a 60 · 120 · 240 Hz | 0,717 s · 0,700 s · 0,700 s |
| Mola de 30 Hz num tick de 60 Hz (ω·dt = 3,1) | estável, erro final 0 |
| Caixa segura contra uma parede | nunca passa da face; 0,000 m/s enquanto pressionada |
| Arremesso: 16,5 kg · 76,5 kg · 318 kg | 17,0 · 17,0 · 8,8 m/s |
| Salto: sem campo · meia gravidade · dobro | 1,150 m · 2,300 m · 0,575 m |
| Corte de energia a 30 · 60 · 120 · 240 Hz | termina em z = 28,000 m em todas; acerta a caixa em z = 9,165 m em todas |
| Corte a 60 m/s contra parede de 4 cm, tick de 30 Hz | para na parede |
| Corte no personagem: sem defesa · aparado | 4,41 m/s · 0,81 m/s (18%) |
| Ataque leve · forte: da ordem à janela ativa | 0,100 s · 0,300 s, de 30 a 240 Hz dentro de um tick |
| Poste de 6 cm no arco | atingido de 20 a 240 Hz; a lâmina olhada só no fim do tick não o toca a 20 e 30 Hz |
| Ataque leve encadeado | começa a 0,325 s (regra 0,320 s), não no fim da recuperação (0,460 s) |
| 2.000 rajadas de 4 conjurações, 12.000 ticks | 0 alocações |
| Reflexão entre duas lâminas | 3 vezes, intensidade 0,729, depois não refletível |
| Emissor e absorção | 4 cortes cabem (100/100), o quinto é recusado e aparado |
| Reinício da experimentação | objetos espalhados até 3,92 m voltam a 0,0000 m de onde a cena os pôs |

## Roteiros no executável (caminho real de input)

```powershell
.\build\v060\sandbox\Release\agi_village.exe --smoke-frames 9000 --arcana-demo NOME --screenshot arq.bmp
```

| Roteiro | Estado final registrado pelo executável |
| :--- | :--- |
| `telekinesis` | "arremesso: 17 kg a 17,0 m/s"; a parede de caixas desmontada |
| `gravity` | 1 campo de gravidade invertida, 9 corpos sob efeito |
| `combat` | `arcana_target_2`: 2 golpes, o último um ataque forte de 320 N·s |
| `slash` | 1 corte em voo, espada na recuperação do corte arcano |
| `enhance` | 6,21 m/s andando (4,60 sem), golpes ×1,80 |
| `nullify` | "anulação: telecinese encerrada", 0 telecineses ativas |
| `reflect` | "reflexão: corte redirecionado (1 de 3), intensidade 0,90"; idem em 3ª pessoa |
| `absorb` | carga 100/100 saturada, emissor disparou 5, "corte aparado (90 N·s passaram)" |

`agi_village --reload-check 6`: 6 recargas com campo e aprimoramento ativos,
cada uma de volta a 326 entidades, 193 corpos, 38 vínculos, 64 malhas e 44
texturas GPU, sem manifestação, override de gravidade ou modificador residual.

## Capturas

| Arquivo | O que mostra |
| :--- | :--- |
| `01_telekinesis_hold.png` | caixa segura (contorno ciano, vínculo até a mão), a do levitador ao fundo (violeta) |
| `02_telekinesis_throw.png` | a parede de caixas depois do arremesso |
| `03_gravity_inverted_field.png` | campo invertido: esfera, núcleo, setas, caixas subindo |
| `04_sword_heavy_attack.png` | ataque forte na pedra-alvo: impacto, marcador e contagem |
| `05_energy_slash.png` | corte de energia em voo rumo às caixas |
| `06_nullifier_on_levitated_crate.png` | anulação da telecinese do levitador |
| `07_reflector_guard.png` | defesa com a espada de reflexão, corte voltando ao emissor, raia no chão |
| `08_absorber_saturated.png` | espada de absorção com as cinco marcas de carga acesas |
| `09_enhancement.png` | aprimoramento ativo (o estado está no registro; os anéis ficam aos pés) |
| `10_gravity_third_person.png` | o mesmo campo em 3ª pessoa |
| `11_controls_panel_f1.png` | painel `F1` capturado do executável interativo |

## Medições de uso (Release, sem build concorrente)

Execuções alternadas dos dois executáveis; não é benchmark.

| Cena | v0.5.3 | v0.6.0 |
| :--- | :--- | :--- |
| `agi_playground --smoke-frames 600`, 436 corpos, 4 execuções | física 68,5 · 67,6 · 68,1 · 67,0 µs | física 68,1 · 69,3 · 66,1 · 66,7 µs |
| `agi_village --smoke-frames 600`, cena da v0.6 (197 corpos), 3 execuções | física 43,8 · 43,8 · 43,8 µs (executável antigo, sem Arcana) | física 44,3 · 44,8 · 44,7 µs; Arcana e combate 11,3 · 11,1 · 11,0 µs; personagem 6,4 µs |

O executável da v0.5.3 marcou 39 µs no Playground em sua própria entrega e 67 a
68 µs hoje: o estado da máquina mudou, por isso só a comparação lado a lado
vale. No vilarejo parado, o título da janela mostrou física de 25 a 27 µs com
um corpo acordado (a caixa do levitador) e 37 dormindo.
