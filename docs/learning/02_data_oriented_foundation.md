# Módulo 02 — Fundação orientada a dados: identidade, mudança, memória e matemática

Este módulo explica **por que** cada mudança da v0.3.0 melhora a arquitetura,
com contas feitas sobre o código e o hardware de referência (Ryzen 7 5800X:
32 KiB L1d e 512 KiB L2 por núcleo, 32 MiB L3; linha de cache de 64 B).
Números medidos vêm do [encerramento da v0.3.0](../releases/v0.3.0_CLOSURE_REPORT.md);
o restante é cálculo e está marcado como tal.

---

## 1. O custo real de "procurar por ID"

### O problema

Na v0.2, `findEntity(id)` percorria `std::vector<Entity>` comparando
`entity.id`. `sizeof(Entity)` era 152 B, então cada comparação toca uma linha de
cache diferente: o processador lê 64 B para usar 4 B (6% de aproveitamento).

**Cálculo:** consulta aleatória em N entidades percorre N/2 elementos em média.
Para N = 2.048: 1.024 linhas por consulta. A baseline mede 1.802 µs para 4.096
consultas → **440 ns por consulta ≈ 0,43 ns por elemento visitado**, típico de
leitura sequencial com prefetch vindo de L2. Para N = 131.072 (≈ 19 MiB, em
L3): 287.516 µs / 4.096 ≈ **70 µs por consulta**. Uma consulta a ID inexistente
percorre o vetor inteiro: o dobro (577 ms / 4.096 ≈ 141 µs).

O custo cresce linearmente com N, e todo sistema que faz "uma consulta por
item" vira quadrático: `syncToScene` fazia uma busca por corpo →
O(corpos × entidades) → 26,8 ms para 8.192 corpos (baseline).

### A solução: indireção de tamanho fixo

`SlotMap` guarda os elementos densos e uma tabela de slots de 8 B:

```
handle {index=5, gen=3}
   │
   ▼
slots[5] = {dense=2, generation=3}   ← 1 leitura (8 B), comparação de geração
   │
   ▼
dense[2]                              ← 1 leitura (o próprio dado)
```

São **duas leituras dependentes**, independentes de N. Para N pequeno as duas
estão em L1; para N grande cada uma pode ser um miss, mas o custo é limitado
por ~2 latências de memória, não por N. Medido (Release): 4.096 consultas
aleatórias custam 3,7 µs com N = 2.048 (≈ 0,9 ns/consulta) e 9,1 µs com
N = 131.072 (≈ 2,2 ns/consulta, dados em L3). Para N = 524.288 o working set
(75 MiB de entidades + 4 MiB de slots) excede o L3 e o custo passa a refletir
latência de DRAM.

**Por que não `unordered_map`?** Uma tabela hash de nós (MSVC) faz: hash →
bucket → nó alocado no heap → comparação → índice → dado. São ≥ 3 leituras
dependentes, uma alocação por inserção e nenhuma detecção de reuso. O sparse set
chega ao dado com 2 leituras e zero alocações por consulta.

**Por que não indexar pelo ID monotônico?** Funcionaria em O(1), mas o array
cresceria com o **total de IDs já emitidos**: um mundo que cria e destrói 1.000
projéteis por minuto emitiria 1,4 milhão de IDs por dia — 11 MiB de sparse
para poucos milhares de vivos. Com free list, o índice é reutilizado e a tabela
fica limitada pelo **pico de vivos**.

---

## 2. Gerações: segurança contra ABA sem custo

Reusar índices cria o problema ABA: uma referência antiga para o índice 5
passaria a enxergar a entidade nova. A geração resolve com uma comparação:

| Evento | `slots[5].generation` | Handle antigo `{5,1}` | Handle novo |
| --- | ---: | --- | --- |
| criar A | 1 (ímpar = vivo) | válido | — |
| destruir A | 2 (par = livre) | **inválido** | — |
| criar B no slot 5 | 3 | **inválido** | `{5,3}` válido |

Escolher gerações vivas **ímpares** faz a paridade carregar o estado
vivo/livre: o lookup não precisa de um bit extra, e um handle com geração par
(forjado ou corrompido, inclusive 0) nunca acessa o campo `dense` de um slot
livre, que guarda o elo da free list.

**Overflow:** com 32 bits, cada slot tem 2³¹ vidas. A 1.000 reusos por
segundo **do mesmo slot**, isso dura ~25 dias; ao atingir o limite, o slot é
aposentado (custo: 8 B para sempre) em vez de dar a volta para 1 e reabrir o
ABA. A aposentadoria é testada com `kMaxGeneration = 5`.

---

## 3. Swap-and-pop: remoção O(1) e o preço da instabilidade

`erase_if` (v0.2) movia toda a cauda: remover um corpo entre 131.072 de
240 B copia em média 15 MiB. A baseline mede 116 ms para 128 remoções +
128 criações. Swap-and-pop move **um** elemento (o último para o buraco) e
corrige um slot: 42,6 µs para a mesma carga.

O preço é explícito no contrato: ponteiros e a ordem de iteração mudam a cada
remoção. Por isso a API devolve handles e documenta que `T*`/`T&`/spans expiram.
A ordem afeta o solver Gauss-Seidel após remoções (é determinística para a
mesma sequência de operações). Sem remoções, a física é **bit-idêntica** à
v0.2.2 — provado pelos golden hashes.

---

## 4. Trabalho proporcional às mudanças

Um mundo aberto tem a maior parte dos corpos parada. Copiar todas as poses a
cada frame é pagar pelo tamanho do mundo, não pelo que aconteceu.

A lista de mudanças inverte isso: quem escreve a pose marca o corpo (1 byte de
flag por slot impede duplicatas), e o sync visita só a lista.

**Contas para 8.192 corpos (medidas no encerramento):**

| Alterados | v0.2 (cópia total + busca linear) | v0.3 |
| ---: | ---: | ---: |
| 0% | 26,8 ms | 0,1 µs (lista vazia) |
| 1% (82) | 26,4 ms | 1,2 µs (82 × 2 lookups + 28 B copiados) |
| 100% | 26,2 ms | 111,5 µs (8.192 × 2 lookups + 28 B) |

O ponto sutil é **correção**: um corpo adormecido não é "inalterado" — um
teleporte ou uma edição externa precisa chegar à cena. Por isso a marcação está
nos pontos que escrevem pose (integração, NGS, teleporte, link, criação) e no
acesso mutável `getBodyMut()` (conservador: pode marcar sem mudar). Um teste
aleatório compara, a cada sync, a cena incremental com uma cena sincronizada
por cópia total.

Quando 100% muda, a lista é ~2× mais lenta que a cópia total direta
(6,9 µs vs 3,7 µs em 1.024 corpos): ela visita corpos na ordem em
que foram marcados e faz dois lookups por entrada, enquanto a cópia total
percorre o array denso em ordem. O design aceita esse custo no pior caso porque
o caso comum é o parcial; `syncToSceneFull` continua disponível.

---

## 5. Memória temporária com limite provado

O clipping Sutherland-Hodgman da caixa criava 6 `std::vector` por contato
face-face: ~5 alocações por par no `physics.narrowphase_obb_obb_500` (2.532
por amostra). Cada alocação custa dezenas a centenas de ns, contende o heap e
fragmenta.

Para trocar por memória fixa é preciso **provar** o tamanho máximo. Para cada
plano, uma passada emite, por aresta (a→b), o vértice b se ele está dentro, mais
uma interseção quando o lado muda. Logo saída = I + C (I vértices dentro, C
trocas de lado). Cada trecho de fora é delimitado por duas trocas e há no
máximo min(I, O) trechos: C ≤ 2·min(I, O). Com I + O = n, o máximo é
n + ⌊n/2⌋. Partindo da face incidente (4 vértices) e 4 planos:
4 → 6 → 9 → 13 → **19**. A prova não supõe convexidade nem aritmética exata, então
vale para qualquer entrada, inclusive NaN. Dois polígonos de 19 × 12 B = 456 B
na pilha substituem o heap; a guarda de capacidade continua lá, contando e
recusando em vez de truncar.

Resultado medido: 330,6 → 209,8 µs e 2.532 → 0 alocações por amostra; contatos
bit-idênticos.

**Lição do aliasing:** a primeira versão do scratch da broadphase ficou 10%
mais lenta. O scratch virou membro, e `outPairs.push_back` (que o compilador não
consegue provar que não altera `*this`) forçava recarregar o ponteiro do vetor no
laço O(N²). Um ponteiro local resolveu. Zero alocação não é automaticamente
mais rápido; medir cada passo é o que revela isso.

---

## 6. Matemática: não multiplique por zero

`T * R * S` com produtos genéricos faz 2 × 64 multiplicações, mas quase todas
envolvem 0 ou 1. A forma expandida é

```
world[r][c] = R[r][c] · s[c],   world[r][3] = t[r]
```

— 9 multiplicações. Como cada termo eliminado é um zero exato, o resultado é
**igual** ao antigo (exceto o sinal de zero), não apenas próximo.

A normal é `inverse(world)^T`. Para A = R·S (R ortonormal): A⁻¹ = S⁻¹Rᵀ, logo
A⁻ᵀ = R·S⁻¹ — 3 recíprocos e 9 multiplicações em vez de uma inversa 4×4 por
cofatores. **Exemplo:** escala (2, 0,5, 1) sem rotação → normal diag(0,5, 2, 1):
uma face achatada no eixo y tem a normal ampliada nesse eixo antes da
renormalização, exatamente o efeito correto de escala não uniforme.

Além de 3,3× mais rápida (118,7 → 35,8 µs por 1.000), a forma direta é **mais
precisa**: a inversa por cofatores cancela termos grandes quando a translação é
grande e a escala pequena (erro até 32.000× o limite de float no bloco 3×3); a
fórmula direta fica abaixo de 0,25× do limite.

**Sobre SIMD (primeira leitura, corrigida na seção 8):** o assembly mostrou que
o compilador já agrupa as linhas em registradores de 128 bits. A hipótese de
que a chamada `toMat4` dominava foi testada (versão inline) e **rejeitada** —
ficou mais lenta. A conclusão "intrinsics só trariam complexidade" estava
errada pelo motivo errado: o custo não era a chamada nem a conta, era o caminho
dos dados entre elas.

---

## 7. Não calcule duas vezes, não envie duas vezes

O renderer calculava world+normal e enviava 256 B **por passe**. Um caster de
sombra custava 2 cálculos e 2 uploads. Como ambos os shaders leem o mesmo
`PerObjectCB`, uma construção e um upload por objeto bastam; os passes só
ligam o endereço GPU.

**Conta para 1.500 entidades com sombra:** uploads 3.000 → 1.500, bytes
768 KiB → 384 KiB por frame, cálculos 3.000 → 1.500. Medido: CPU do frame
offscreen 669,6 → 317,0 µs. Segurança: o endereço vive na arena do frame, que só é
reciclada após o fence daquele slot; o vetor de endereços é scratch de CPU
reconstruído a cada frame.

---

## 8. O caminho dos dados custa mais que a conta (fechamento da v0.3.0)

A TRS direta fazia ~60 operações de ponto flutuante e levava ~13,6 ns por
matriz world, cerca de 60 ciclos. Operações quase todas independentes entre si
caberiam em uma fração disso. Onde estava o resto?

A listagem `/FAs` do kernel mostrou o padrão: a rotação voltava da função em
memória, gravada **float a float** (`movss`, 4 B), e era relida logo depois em
**blocos de 16 B** (`movups`). O processador encaminha um store recente para
uma leitura seguinte (*store-to-load forwarding*) quando a leitura cabe dentro
de **um** store; uma leitura de 16 B sobre quatro stores de 4 B precisa esperar
os quatro chegarem ao cache. O mesmo padrão existia em `collide()`
(`ContactManifold{}` de 350 B montado na pilha e copiado) e em `addPoint`.

Como testar a hipótese e não só acreditar nela:

| Variante | O que muda | world + normal ×1.000 |
| --- | --- | ---: |
| v0.3.0 | — | 34,8 µs |
| A: mesmo código escalar, inline | remove a chamada, mantém stores de 4 B | 32,8 µs |
| B: linhas SSE2 | mesma aritmética, stores de 16 B | **16,3 µs** |

A elimina a explicação "é a chamada"; B confirma que o tamanho dos stores era o
problema. E B é **bit a bit idêntica**: cada lane faz a mesma operação IEEE na
mesma ordem (`x + x` é `2·x` exato, multiplicação comuta), então SIMD aqui
não troca precisão por velocidade — troca só o trajeto dos valores.

Na física, copiar o manifold default de dados constantes em vez de montá-lo na
pilha tirou 27% de **esfera–esfera** (33,0 → 24,1 µs por 500 pares): o teste em
si era barato; caro era o reset.

**Regra prática:** em laço quente, não monte um agregado com muitos campos
pequenos para copiá-lo em seguida. Escreva no destino, ou copie de dados
constantes. E confirme na listagem antes de culpar `sqrt` e divisões.

**O contraexemplo que mantém a humildade:** reescrever `Mat3::fromQuat` "do
jeito certo" (sem a `Mat4` temporária) deu 0,7% no OBB e **piorou** a
broadphase em 5–12% — mudou decisões de inlining num cabeçalho usado por toda a
física. Foi revertido. Raciocínio microarquitetural gera hipóteses; só a
medição intercalada decide.

## 9. Medir o que está parado: estacionariedade e controle A/A

A "regressão de 38%" na iteração densa de 32.768 entidades não existia. As
amostras de cada processo começam ~1,5× mais lentas e caem de uma vez para o
valor estável depois de ~1 ms; o benchmark tirava 20 amostras (~1 ms) e a
mediana dependia de onde o degrau caía. Três perguntas resolveram o caso:

1. *A série dentro do processo é plana?* Não: dois patamares.
2. *O patamar lento depende do que mudou?* Não: aparece com o código antigo e o
   novo, com stride de 64 a 160 B, com ou sem realocações, com o processo
   fixado num núcleo, e some quando o núcleo percorre antes outro buffer.
3. *Em regime, qual é o custo?* 28,8 µs com 144 B (v0.3) contra 31,0 µs com
   152 B (v0.2): a v0.3 é mais rápida.

Para caudas (P95/P99), a ferramenta é o **controle A/A**: rodar o mesmo binário
duas vezes, intercalado, como se fossem variantes. Se as duas amostras do mesmo
código diferem mais que o limiar de triagem, o ambiente não resolve aquele
limiar, e só diferenças maiores que as do controle dizem algo sobre o código.

## 10. Exercícios

1. Calcule o tamanho do sparse e do denso de `Scene` para 1 milhão de entidades
   vivas e explique por que paginar o sparse não reduziria memória aqui.
2. Construa uma sequência de operações em que a ordem densa após remoções muda o
   resultado do solver e explique por que isso não viola determinismo.
3. Mostre um polígono não convexo de 4 vértices e um plano que produzam 6
   vértices de saída, atingindo o limite n + ⌊n/2⌋.
4. Rode `agi_benchmarks --filter scene.physics_sync_8192` e trace a curva de
   custo por razão de mudança. Onde a cópia total passaria a vencer?
5. Rode `agi_benchmarks --filter scene.iterate_dense_32768 --samples 300` e
   plote as amostras em ordem. Em que amostra o degrau cai? Repita cinco vezes.
6. Na listagem `MathWorkloads.asm`, conte os `movups` de saída por matriz no
   kernel `transformWorld` e explique por que não há nenhuma leitura do destino.
