# Evidências — v0.6.7A Blade Collision

Geradas em 2026-11-30 na branch `feat/v0.6.7a-blade-collision`, Windows 11,
MSVC 14.44, preset `dev` (Release) salvo indicação. O que cada número
significa e como foi medido: [a lâmina e o que é sólido](../../../V0_6_7_BLADE_COLLISION.md).

## Capturas (executável real)

Feitas por `agi_village --ui-page blade[-N[-light|-heavy]] --smoke-frames F
--screenshot arq.bmp`, que vai à bancada pelos comandos do próprio laboratório
e ataca pelo botão real do mouse; `--collision-debug` liga o `F3` e
`--third-person` muda a câmera. Nenhuma é montagem.

| Arquivo | O que mostra |
| --- | --- |
| `01-laboratorio.png` | O `F10`: as quatro primeiras linhas são da bancada da lâmina |
| `02-chegada.png` | A chegada à bancada, primeira pessoa |
| `03-parede-repouso.png` | Terceira pessoa, `F3`: a 1 m da parede a espada em repouso cedeu (gaiola amarela), sem entrar na parede |
| `04-parede-ataque-leve.png` | O corte leve a caminho da parede, com o rastro da ponta |
| `05-parede-ataque-forte.png` | O corte forte contra a parede |
| `06-corredor-ataque-forte.png` | O corte forte dentro do corredor de 1 m |
| `07-porta-trancada-leve.png` | O corte leve na porta trancada |
| `08-porta-movel-forte.png` | Primeira pessoa, `F3`: depois do corte forte a folha da porta móvel está aberta e o alvo atrás dela, intacto |
| `09-objetos-leve.png` | Depois do corte leve na mesa dos objetos soltos |
| `10-barreira-forte.png` | O corte forte na laje com o alvo atrás |
| `11-aberto-leve.png` | O corte leve no alvo da área aberta |
| `12-primeira-pessoa-aberto.png` | O enquadramento em primeira pessoa, em repouso, sem `F3` |
| `13-primeira-pessoa-parede.png` | O mesmo a 1 m da parede: a espada erguida diante dela |

O que o executável registrou nessas execuções (linha `VILLAGE BLADE BENCH` do
log), 170 quadros cada:

| Estação e golpe | Primeira pessoa | Terceira pessoa |
| --- | --- | --- |
| Porta móvel, forte | 1 corte terminou em algo, 1 corpo golpeado, porta a −100° | idem, porta a 0° (o corte acabou no batente: a mira da terceira pessoa converge no ponto sob a cruz) |
| Porta móvel, leve | 1 / 1, porta a 0° (o corte acabou no batente) | idem |
| Parede, forte | 1 / 1 | 1 / 1 |
| Área aberta, leve | 1 / 1 (no alvo) | 1 / 1 |
| Objetos soltos, leve | 1 / 1 | 1 / 1 |

`agi_village --ui-check` (CTest `agi_village_ui_check`): vai à bancada pelo
menu real, para diante da parede, ataca pelo botão real e exige que a espada
ceda em repouso, que a parede responda ao golpe e que em nenhum quadro a
lâmina desenhada esteja dentro da parede. Passou.

## Roteiro curto de playtest (não executado por uma pessoa)

Cerca de dez minutos. `build\dev\sandbox\agi_village.exe`, da raiz.

1. `F10`, primeira linha: *Bancada da lâmina*. `F3` liga a visualização
   (laranja: pose pedida; gaiolas: volume sólido, verde livre, amarela cedeu,
   vermelha parou; bola e seta: primeiro contato e normal; rastros: a ponta).
2. `F10`, segunda linha, repetida: percorre as sete estações. Em cada uma:
   ataque leve (botão esquerdo), forte (botão do meio), defesa (direito),
   depois ande até o obstáculo, ao longo dele, e gire.
3. **Área aberta:** o golpe parece tão pronto quanto antes? Para comparar,
   `F10`, quarta linha desliga a espada sólida (a mensagem avisa); religue.
4. **Parede:** a lâmina alguma vez entra na parede, em repouso, golpeando,
   andando, girando rápido? A parada do corte e a volta parecem naturais ou
   secas demais?
5. **Corredor:** o corte leve não tem espaço; o forte tem. É o esperado para
   quem joga?
6. **Porta trancada / porta móvel:** a trancada segura; a móvel abre com o
   corte forte (em primeira pessoa) ou empurrando com o corpo. A espada
   acompanha a folha em movimento sem atravessá-la?
7. **Objetos:** o corte termina no primeiro objeto e ele voa. Faz falta o
   golpe que acerta vários de uma vez?
8. **Barreira:** de frente o alvo não é atingido; dando a volta, é.
9. **No vilarejo:** lute com os alvos da arena perto de paredes. O corte que
   termina na parede ao lado do alvo incomoda?
10. **Enquadramento:** a espada em primeira pessoa (mais presente que o modelo
    de visão antigo) atrapalha a mira? Em terceira pessoa ela está na mão?
11. `V` troca a câmera; `F10`, terceira linha repõe a bancada.

Decisões que este roteiro deve informar: [em aberto](../../../V0_6_7_BLADE_COLLISION.md#em-aberto-decisões-de-quem-joga).

## Performance

Custo da espada sólida: tabela em
[a lâmina e o que é sólido](../../../V0_6_7_BLADE_COLLISION.md#performance)
(`agi_blade_clearance_tests --bench`).

Consultas espaciais, base (`aa59354`) contra esta branch, com controle A/A
(preset `bench`, `agi_benchmarks --filter physics.query_`, 7 rodadas por
variante intercaladas, um processo por rodada em prioridade alta num núcleo;
estatística: mediana, entre os processos, da mediana do workload). O filtro
de consulta ganhou dois campos; o passo da física não foi tocado.

| Workload | Base | Base de novo (A/A) | Esta branch | Branch / base | A/A |
| --- | ---: | ---: | ---: | ---: | ---: |
| `physics.query_raycast_8192_x1000_v1` | 1016,8 µs | 1024,5 µs | 1019,3 µs | +0,2% | +0,8% |
| `physics.query_overlap_sphere_8192_x1000_v1` | 1669,4 µs | 1669,2 µs | 1682,1 µs | +0,8% | −0,0% |
| `physics.query_capsule_cast_8192_x1000_v1` | 1421,0 µs | 1421,2 µs | 1415,8 µs | −0,4% | +0,0% |

Leitura: nenhuma diferença distinguível do ruído do A/A (≤ 0,8%). Uma única
campanha curta; não é base para afirmar ganho nem perda.

## Testes

Ver a matriz de fechamento no [handoff](../../../handoffs/v0.6.7A.md).
