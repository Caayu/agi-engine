# Performance Backlog

Registro vivo de regressões relevantes e oportunidades medidas. Cada item diz
o que foi **medido**, o que é **hipótese** e o que seria necessário para
decidir. Não é plano aprovado: entra numa milestone quando um requisito
concreto (jogo, orçamento de frame) ou uma medição o justificar. Criado na
v0.4 (*Scalable Physics*), atualizado na v0.5; números da campanha em
[`benchmarks/baselines/v0.4.0/`](../benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/README.md)
salvo indicação.

## Abertos

| # | Área | Observação (medida) | Hipótese / oportunidade | Para decidir |
| ---: | --- | --- | --- | --- |
| P1 | Sono e ilhas | Demo, 800 dinâmicos dos quais 8 acordados sobre 11,7 mil estáticos: passo ≈ 2,0 ms, sendo broadphase ≈ 0,52 ms, narrowphase ≈ 0,34 ms e solver ≈ 0,99 ms (`agi_physics_demo --headless-steps 2400`, Release, `d61094c`). Corpos dormindo ainda geram pares e manifolds contra estáticos (contrato v0.3 preservado pelos golden hashes) | Ilhas (union-find sobre contatos) + pares persistentes apenas para proxies que se moveram (Box2D v3): custo ∝ corpos acordados | Definir o novo contrato de sono e regenerar os golden **de forma documentada**; medir com o workload de mundo aberto em repouso |
| P2 | Streaming de células | `physics.broadphase_stream_cells_8192_v1`: mediana 151 µs, mas P95 1,79 ms: reconstrução SAH da árvore estática (7,3 mil folhas ≈ 1,7 ms) a cada ~4 lotes de 256 | Reconstruir só a subárvore afetada, fatiar a reconstrução em vários frames, ou elevar o limiar para streaming; construção ~230 ns/folha também pode cair (ordenação por Morton, bins incrementais) | Orçamento de hitch do streaming do jogo; medir com o tamanho real de célula |
| P4 | Consultas | Raycast 1,0 µs, sobreposição de esfera (r = 5 m) 1,6 µs, cast de cápsula (10 m) 1,4 µs por consulta em 8.192 corpos (campanha) | Ordenar lotes de consultas por Morton, nós de 32 B ou layout em largura após reconstrução (menos misses de cache) | Contadores de hardware (L2/L3 misses) e um perfil real de consultas do jogo |
| P5 | Mundos pequenos | Abaixo de 256 corpos o laço empacotado O(N²) ainda vence (128 corpos: 8,3 × 12 µs); `BroadphaseMode::Auto` usa-o | Limiar fixo (256) medido em uma máquina; poderia ser calibrado | Medir em outra CPU |
| P6 | Caixa gorda após repouso | Corpo que para mantém a caixa estendida por 4 passos de velocidade: candidatos extras até a próxima reinserção | Encolher a caixa ao dormir (reinserção única) | Contar candidatos falsos no mundo aberto em repouso |
| P7 | Ordenação de pares | `std::sort` das chaves de pares a cada passo (K log K) | Radix sort, ou manter pares persistentes (P1) | Só relevante com K ≫ 10⁴ |
| P8 | Herdado da v0.3 | Gate de cauda P95/P99 adiado por exceção; `scene.lookup_missing_*` e layout de código | — (fora da v0.4 por instrução) | Milestone de performance |
| P9 | Churn de corpos | `physics.body_churn_*` (128 remoções + 128 criações por amostra): mediana +3,6% (128) a +31% (32.768) contra `9277781`; P99 do controle +8% a +49% em N ≥ 8.192. O registro de proxy por slot (48 B) e a fila são tocados em cada criação/remoção; em N grande é um acesso fora do cache por remoção | Separar os campos lidos na remoção (árvore, folha, geração) num array compacto de 8 B por slot | Só se o churn real (streaming de entidades) aparecer no perfil |
| P10 | Solver frio no modo árvore | Passo de 8.192 corpos (Profiling, execução única): solver 2,87 ms com árvores × 1,42 ms com força bruta (32.768: 20,8 × 16,5 ms), mesmo estado | Hipótese: o laço quadrático lê todos os corpos e aquece o cache; com árvores o solver paga os misses. Ordenar manifolds/corpos por localidade, ou ilhas (P1) | Contadores de hardware; medir com corpos ordenados espacialmente |
| P11 | Restituição em pilhas comprimidas | Cadeia empurrador cinemático (2,5 m/s) → 3 caixas → parede, já com o empurrão limitado da v0.5: caixas chegam a 13,3 m/s, 5× o empurrador (`agi_kinematic_contact_tests`, Release). No traço, a velocidade de aproximação usada para a restituição de um manifold já inclui o warm start dos manifolds anteriores do mesmo passo | Ler a velocidade de impacto de todos os manifolds antes de qualquer warm start (como já faz `limitKinematicPush`) | Muda trajetórias sem corpo cinemático: exige regenerar os golden hashes **de forma documentada** |
| P12 | Cinemático lento | Análise (não medido): abaixo de ≈ 2 cm/s o impulso acumulado estabiliza antes do orçamento, o contato não cede e a correção de posição pode espremer o corpo contra o estático aos poucos | Prioridade posicional para contatos com estáticos, ou cedência por violação da restrição e não só por saturação | Reproduzir em teste antes de mexer |
| P13 | Personagem | `agi_playground --smoke-frames 1500` (Release, VSync 120 Hz, 436 corpos, 2 execuções de ≈ 1.500 ticks): atualização do personagem 7,6 e 8,1 µs por tick; passo da física 229 µs nas duas (hipótese: sobretudo custo de corpos dormindo, P1; não decomposto). Cada varredura de cápsula consulta a árvore por AABB e testa os candidatos um a um; a contagem por tick aparece no painel | Reaproveitar os candidatos entre as varreduras do mesmo tick (uma consulta de AABB expandido); só se vários personagens (NPCs) aparecerem no perfil | Perfil com dezenas de personagens |

## Resolvidos

| # | Área | O que era | Resolução |
| ---: | --- | --- | --- |
| P3 | Esmagamento por cinemáticos | Corpo dinâmico prensado entre plataforma cinemática e estático chegava a ~1.500 m/s; CCD saturava em 16 subpassos (v0.4) | v0.5, `1052358`: orçamento de impulso por manifold cinemático–dinâmico e cedência posicional (`PhysicsConfig::kinematicPushAcceleration`). Prensa vertical 2.000 → 3,6 m/s; entulho 1.286 → 17,6 m/s, CCD ≤ 2. Detalhes e limites em [v0.5](V0_5_CHARACTER_AND_PLAYGROUND.md), seção A; resto em P11 e P12 |

## Decisões e descartes registrados

- **Consulta por corpo vs descida árvore × árvore** (v0.4): a primeira
  versão fazia uma descida da raiz por corpo de massa finita: 1.024 corpos
  em 210 µs. Com descida simultânea (cada par de nós uma vez): 148 µs.
- **Árvore incremental pura:** após carga em lote os filhos da raiz cobriam o
  mapa (30–50 nós por consulta; 8.192 corpos ≈ 590 µs por broadphase).
  Reconstrução SAH por limiar: ≈ 330 µs no mesmo cenário.
- **Teste de nó com seis desvios vs comparação empacotada:** 1.024 corpos
  370 → 312 µs com a comparação empacotada (mesmo truque da ADR 0006).
