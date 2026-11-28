# Performance — o que foi medido, decidido e descartado

Resumo dos casos que definem como este projeto mede. Fontes: fechamento da
v0.3.0 (`docs/releases/v0.3.0_CLOSURE_REPORT.md`, seção 11), campanha da v0.4
(`benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md`), evidência da
v0.5.1 (`docs/releases/evidence/v0.5.1/README.md`) e
`docs/PERFORMANCE_BACKLOG.md`. Máquina de todas as medições: Ryzen 7 5800X +
Radeon RX 7700 XT. Outra CPU pode mudar limiares, e cada número vale para o
commit e a cena da sua linha: é histórico com contexto, não orçamento.

## Ganhos que se sustentaram (Release, medianas)

| Mudança | Antes → depois | Por que funcionou |
| --- | --- | --- |
| Broadphase por árvores AABB (v0.4) | mundo aberto 8.192 corpos: 23,3 ms → 359 µs; 32.768: 370 ms → 1,61 ms | Complexidade: de O(N²) para descida árvore × árvore |
| 1.000 raycasts em 8.192 corpos (v0.4) | 255 ms → 1,0 ms | Mesma estrutura serve às consultas |
| Sono por ilha (v0.5.1) | cena de 900 dinâmicos adormecidos: 1.365 → 3,4 µs; Playground 228 → 39 µs | Trabalho que não precisava existir deixou de existir |
| TRS direta em linhas SSE2 (v0.3) | world + normal: 34,8 → 16,3 µs | Mesma aritmética, bit a bit igual ao escalar |
| Estado já ligado não é reenviado (v0.3) | submissão de 2.000 entidades: 392 → 284 µs | Menos chamadas ao driver |

O padrão: os ganhos grandes vieram de remover trabalho ou trocar a
complexidade, não de micro-otimizar aritmética.

## Medido e rejeitado

| Tentativa | Resultado | Decisão |
| --- | --- | --- |
| `Mat3::fromQuat` direto | −0,7% no OBB, +5% a +12% na broadphase | Rejeitado |
| Separar hot/cold em `Entity` | 28,2 µs (112 B) × 28,8 µs (144 B) por 32.768 registros; piso do laço 21,9 µs | Não feito (≈ 2%) |
| `weak_ptr::lock()` por draw como guarda de lifetime | +78% na submissão de 2.000 entidades | Trocado por ID de geração |
| Consulta por corpo a partir da raiz | 210 µs × 148 µs com descida simultânea (1.024 corpos) | Descida simultânea |
| Teste de nó com seis desvios | 370 → 312 µs com comparação empacotada | Comparação empacotada |
| Warm start com decaimento só nos contatos cinemáticos | Prensa ainda não cedia (279 de 693 N·s) | Integral em todos |

## Regressões aceitas e registradas

- `physics.body_churn_*`: +3,6% (128) a +31% (32.768) depois das árvores.
  Backlog P9; só importa se churn real aparecer no perfil.
- Reconstrução SAH da árvore estática: P95 de 1,79 ms em streaming de células
  (P2). Depende do orçamento de hitch do jogo, ainda não definido.
- Ilha grande acorda inteira (P16): no auge da chuva do demo o passo ficou
  ≈ 4% mais caro.

## Lições de método

1. **Estacionariedade.** Em `scene.iterate_dense_32768_v1` as amostras começam
   num patamar ≈ 1,5× mais lento e caem de uma vez, num ponto que varia de
   processo para processo. O mecanismo de hardware não foi identificado. Daí os
   IDs `_v2` com warmup em tempo.
2. **Controle A/A.** Se "controle contra base" passa de 10% em P95/P99, o
   ambiente não resolve esse limiar para aquele workload.
3. **Ambiente.** Sem administrador: prioridade *High*, afinidade fixa, plano
   "Alto desempenho", nada em paralelo. Um núcleo lógico fixo reduz a variação
   entre processos a ≈ 0,5% em kernels de uma thread. Mesmo assim um processo
   inteiro já saiu 1,8× mais lento por atividade do desktop.
4. **Layout de código.** `scene.lookup_missing_*` regrediu (2,3 → 6,7 µs por
   4.096 consultas) com o código da engine idêntico: era o layout do laço do
   harness. Nem toda regressão de número é regressão de código.
5. **Hipótese que virou medição.** "O passo de ≈ 200 µs do Playground é custo
   de corpos dormindo" ficou como hipótese na v0.5.0 e foi confirmada na
   v0.5.1. Ela foi escrita como hipótese até ser medida.

## O que nenhuma medição daqui autoriza dizer

- FPS de *The Northern Valley*: nenhum microbenchmark equivale a isso.
- Custo do profiler isolado, ociosidade da GPU, causa térmica.
- Qualquer coisa sobre cauda (P95/P99) como aprovada.
