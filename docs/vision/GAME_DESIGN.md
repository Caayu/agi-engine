# The Northern Valley — Documento de Visão e Game Design

**Status:** Visão de Longo Prazo (`v0.2.1 — Foundation Validation & Project Vision`)  
**Título Provisório:** *The Northern Valley*  
**Engine Alvo:** AGI Engine (C++20, experiência 100% *offline*)

> [!NOTE]
> *The Northern Valley* é o RPG sistêmico de mundo aberto que guia a arquitetura de longo prazo da **AGI Engine**. Nenhum sistema de gameplay descrito neste documento é implementado na `v0.2.1`; sua função arquitetural é fornecer restrições concretas de design, arte, física, IA e escala para evitar abstrações genéricas desconectadas de um jogo real.

---

## 1. Premissa Central e Posicionamento

*The Northern Valley* é um **RPG sistêmico de mundo aberto em fantasia medieval nórdica**, projetado desde a fundação para operar **integralmente offline**, com simulação persistente do mundo e máxima eficiência computacional em hardware doméstico.

Em vez de tratar o cenário como um pano de fundo estático que só existe ao redor da câmera, o jogo modela um vale setentrional isolado — cercado por fiordes frios, florestas boreais, rios de degelo e encostas alpinas — onde clima, termodinâmica, acústica, fauna, economia rural, famílias e facções coexistem sob regras físicas e sociais contínuas. O mundo não gira em torno do jogador: **ele continua funcionando independentemente da presença ou intervenção do protagonista**.

---

## 2. Direção Artística e Identidade Visual

### 2.1. Fantasia Medieval Nórdica Realista e Melancólica
- **Referências Geográficas e Atmosféricas:** A morfologia costeira e alpina da **Noruega** (vales em U esculpidos por geleiras, encostas de granito úmido, musgo, pinheiros retorcidos pelo vento, neblina baixa sobre rios frios) combinada ao sentimento de vastidão solitária, descoberta silenciosa e melancolia nórdica consagrado por **Skyrim**.
- **Fidelidade Moderna com Sobriedade:** Iluminação atmosférica fisicamente coerente para altas latitudes (sol baixo no horizonte, sombras longas e suaves, transições crepusculares extensas, espalhamento atmosférico em nevoeiro e nevasca), materiais naturais críveis (madeira envelhecida, ferro batido, lã pesada, couro curtido, pedra molhada, gelo translúcido e neve deformável).
- **Personagens Naturais:** Anatomia, rostos, posturas e animações humanas verossímeis, marcados pelo clima rigoroso e pelo trabalho físico do cotidiano medieval.
- **Ausência Estrita de Exageros Visuais:**
  - Proibição de armas ou armaduras superdimensionadas e implausíveis;
  - Magia (`AGI Arcana`) manifestada por distorções físicas, térmicas, luminosas e acústicas integradas ao ambiente — jamais por explosões saturadas de néon que ocultem a cena;
  - Interface de usuário minimalista e diegética sempre que possível, preservando a leitura direta do mundo físico.
- **Consistência entre Configurações Gráficas:** A direção artística e a legibilidade de gameplay (escuridão em cavernas, visibilidade sob nevasca, silhuetas na neblina) devem permanecer equivalentes em diferentes orçamentos de GPU; *ray tracing* será um refinamento opcional, nunca um requisito para preservar a atmosfera.

---

## 3. Pilares de Gameplay

### Pilar 1 — Liberdade de *Skyrim*, Responsividade de *Avowed* e Paridade 1ª/3ª Pessoa
- **Liberdade de Construção e Abordagem (*Skyrim*):** Ausência de classes rígidas que bloqueiem a experimentação; o personagem evolui organicamente pelas ferramentas, armas, magias e escolhas sociais que pratica, podendo explorar qualquer ponto visível do vale e abordar conflitos na ordem que desejar.
- **Responsividade Tátil em Primeira Pessoa (*Avowed*):** Combate corpo a corpo, arquearia e conjuração com *input latency* mínima, sensação clara de massa, inércia, *hitstop* sutil fisicamente justificado, bloqueio direcional/aparar (*parry*), esquiva curta, quebra de postura e reações físicas localizadas nos inimigos (`AGI Combat` + `AGI Physics` + `AGI Animation`).
- **Tratamento Equivalente em Terceira Pessoa:** A terceira pessoa **não** será uma câmera secundária improvisada. O controlador de movimento (`AGI Motion`), a malha de animações (`AGI Animation` com *blending*, *root motion* controlado e IK de pés/mãos/olhar) e o enquadramento dinâmico de câmera serão projetados em paridade com a primeira pessoa, garantindo precisão idêntica de alcance, *timing* e leitura espacial nos dois modos.

### Pilar 2 — Criatividade Sistêmica Incentivada, Nunca Obrigatória
O jogo jamais deve transformar encontros em "quebra-cabeças de solução única" nem penalizar quem prefere arquétipos clássicos. Todo encontro relevante (`AGI Encounter`) deve admitir múltiplas abordagens viáveis de primeira classe:

| Abordagem | Exemplos de Execução Viável no Mundo |
| :--- | :--- |
| **Combate Convencional** | Espada, machado, lança, escudo e arco com posicionamento tático, gerenciamento de vigor, leitura de postura e vantagem de terreno. |
| **Magia Composável (`AGI Arcana`)** | Manipulação de gravidade local, telecinese de objetos pesados, condução elétrica em superfícies molhadas, congelamento de passagens ou ignição controlada. |
| **Ferramentas & Armadilhas** | Cordas, óleo, estrepes, escoras estruturais soltas, iscas sonoras e uso deliberado de declives, gelo escorregadio ou queda de carga suspensa. |
| **Furtividade Física e Acústica** | Ocultação governada por luminância real (`AGI Radiance`), linha de visão em neblina/vegetação (`AGI Weather`) e propagação acústica dependente do material do piso e do vento (`AGI Resonance`). |
| **Diplomacia & Pressão Social** | Negociação, suborno, intimidação fundamentada em reputação real (`AGI Identity`), alianças com facções locais (`AGI Society`) ou resolução pacífica mediada por memória de atos anteriores (`AGI Cognitive`). |

### Pilar 3 — Interação Material, Climática e Elemental Profunda
O ambiente nórdico participa diretamente das decisões táticas e de sobrevivência leve/imersiva:
- **Clima com Impacto Real (`AGI Weather` + `AGI Cryosphere` + `AGI Hydrology`):** Tempestades reduzem o alcance auditivo de guardas mas drenam calor corporal; chuvas encharcam madeira (dificultando combustão e ampliando condução elétrica) e elevam o nível de córregos; nevascas acumulam neve que deforma sob pegadas (revelando rastros) e congela superfícies em placas de gelo de baixo atrito.
- **Física e Elementos Unificados (`AGI Physics` + `AGI Elements`):** Uma tocha aquece o entorno imediato, derrete gelo fino, incendeia palha seca e pode apagar sob vento forte ou imersão na água — sem regras roteirizadas caso a caso (*hardcoded scripts*).

### Pilar 4 — Mundo Vivo Independente do Jogador
- **Economia e Rotinas Reais (`AGI Society`):** Aldeões cultivam, caçam, cortam lenha, fundem ferro, transportam suprimentos entre fazendas e vilas, consomem estoque no inverno, abrigam-se durante nevascas e reagem à escassez. Se uma ponte for destruída ou uma rota comercial for bloqueada por bandidos ou avalanches, os preços, estoques e patrulhas da região se ajustam organicamente.
- **Continuidade Fora da Tela:** Eventos simulados em baixa frequência (*macro-LOD*) continuam progredindo em vales distantes mesmo sem a presença do jogador.

### Pilar 5 — Identidade Comportamental, Memória e Narrativa Híbrida
- **Sem "Medidor Global de Bom/Mau" Artificial (`AGI Identity`):** As ações constroem vetores multidimensionais de reputação e perfil comportamental (confiabilidade, brutalidade, piedade, respeito às tradições locais, discrição), registrados apenas quando há testemunhas, vestígios físicos ou consequências observáveis.
- **NPCs Cognitivos (`AGI Cognitive`):** Decisões governadas de forma determinística e auditável por *Utility AI*, traços de personalidade, estado emocional e memória episódica. Diálogos generativos locais (quando ativados em fases avançadas) servem exclusivamente para dar fluidez natural às conversas cotidianas e reativas dentro dos limites estritos do estado real do mundo — o modelo de linguagem **nunca** inventa missões quebradas nem altera variáveis do jogo por conta própria.
- **Histórias Artesanais + Emergentes (`AGI Narrative`):** Arcos narrativos principais escritos artesanalmente coexistem com tensões emergentes (disputas familiares, invernos severos, vinganças, caravanas perdidas) sem que a simulação inviabilize a coesão dramática.

---

## 4. Primeiro Marco Integrado: *Living Village* (Fase 14)

Antes da construção completa de *The Northern Valley* (Fase 15), toda a tese sistêmica será provada em escala controlada na demonstração integrada **Living Village**:

1. **Escopo Espacial:** Uma pequena vila costeira/fluvial cercada por floresta boreal, ponte sobre rio e encosta sujeita a neve.
2. **População Autônoma:** ~20–40 NPCs persistentes com laços familiares, profissões interdependentes (ferreiro, lenhador, pescador, comerciante, guarda, estalajadeiro), rotinas diárias/sazonais e memória individual.
3. **Ciclo Sistêmico Completo:** Clima variável (sol frio, chuva, neblina, nevasca), propagação física/elemental/acústica, pelo menos um conflito local resolvível por combate direto, magia/ambiente, furtividade ou diplomacia, e persistência integral das consequências após múltiplos dias simulados.

---

## 5. Contratos de experiência e perguntas de design (consolidação do HTML)

O [Design Bible interativo](AGI_Master_Roadmap.html) amplia esta visão com
referências a Lofoten, Jotunheimen, Telemark, Tromsø e Bergen. A intenção é
traduzir geografia, luz e materiais em uma linguagem própria: silhuetas legíveis
sob neblina, madeira úmida, contraste contido e silêncio entre eventos. Arte em
SVG e laboratórios em JavaScript são estudos de intenção, não capturas da engine.

### Magia compreensível e composável

A gramática proposta combina **princípio, forma de entrega, intensidade,
duração e custo**. As doze escolas exploradas no HTML organizam o repertório;
não exigem doze implementações independentes. Um jogador pode usar uma magia
simples e eficaz, enquanto outro combina gelo, impulso e terreno. A mesma regra
deve explicar efeitos sobre personagem, objeto e ambiente, com limites visíveis
de massa, alcance, energia e concentração. Interações precisam de sinais claros
antes de causar dano e de limites para evitar ciclos de energia ilimitada.

Gravimancia modifica campos locais; telecinese manipula objetos relevantes com
limites físicos e reação previsível; calor, frio, eletricidade, água e vento
compartilham propriedades materiais. **Antimagia** é uma proposta de interrupção,
dissipação ou supressão dessas influências. Ainda é necessário decidir se remove
apenas a fonte ativa ou também efeitos sustentados. Consequências físicas já
produzidas, como uma ponte quebrada, não devem ser restauradas implicitamente.
Custos, resistência, prioridade de campos sobrepostos e contrajogo exigem um
laboratório próprio antes de entrar no mundo persistente. Manipulação temporal
e espacial continua pesquisa de fronteira da Fase 16.

Física detalhada será aplicada a objetos relevantes para interação, combate,
som ou consequências. Vegetação distante e decoração não precisam ser corpos
rígidos ativos. A transição entre representações deve preservar identidade e
consequências sem simular cada pedra a 120 Hz.

### Sociedade, memória e identidade

Personalidade influencia preferências; percepção determina o que o NPC pode
saber; memória retém eventos relevantes; rotinas e necessidades orientam ações.
Um roubo pode afetar estoque, preço, trabalho, testemunhas e relações sem exigir
uma cadeia de scripts exclusiva. Rumores devem ter origem, alcance e incerteza.

Quatro conceitos permanecem distintos: **karma** descreve escolhas em eixos
morais/culturais; **identidade comportamental** resume padrões praticados;
**reputação** representa o que cada pessoa/comunidade acredita; **proficiência**
representa capacidade aprendida. Nenhum deles deve virar uma barra universal
de “bem/mal” nem conceder onisciência às facções. Pesos, decaimento, evidência e
possibilidade de reparação são perguntas abertas a validar com jogadores.

Persistência significa salvar estado e consequências e simular regiões fora
da presença do jogador em menor detalhe. **Avançar tempo com o aplicativo
fechado ainda não é decisão tomada**: custo, consentimento, pausa e causalidade
devem ser definidos antes. Diálogo generativo é opcional e sem autoridade para
alterar inventários, fatos, missões ou decisões; templates oferecem o caminho
offline completo. O Forge assiste autoria e variação de conteúdo, com curadoria
humana, validação de orçamento e procedência antes de exportar qualquer ativo.

### Escala, clima e prova de integração

Chuva, neblina, neve, nevascas, tempestades e estações devem mudar visibilidade,
som, deslocamento, abrigo e produção. Iluminação e sombras preservam leitura
artística e furtividade entre qualidades; RT não é obrigatório. Áudio procedural
deriva de impacto, material, ressonância e propagação, com aproximações limitadas
por orçamento, não uma promessa de simulação acústica integral.

Antes de Living Village, um laboratório de combate deve validar latência,
alcance, resposta e leitura em primeira e terceira pessoa com abordagens
violentas, furtivas, diplomáticas e ambientais viáveis. A criatividade amplia
opções; não deve se tornar requisito para vencer encontros comuns.

O HTML propõe Living Village em cerca de **500 m e 20 NPCs**; a faixa **20–40**
acima é envelope de investigação, não expansão já aprovada. Para Northern Valley,
**2 km, 30–50 NPCs e 3–5 horas** são hipóteses de recorte, não promessa de mapa ou
conteúdo. A ambição de **1440p/120 Hz** precisa de cena representativa, perfil de
qualidade e orçamento conjunto CPU/GPU; microbenchmarks não a demonstram.
Os laboratórios de streaming, economia, IA, áudio e magia preservam perguntas
de design. Só serão promovidos a requisitos fechados após experimentos do
[Research Backlog](../RESEARCH_BACKLOG.md) e decisões registradas em ADR.

## 6. Documentos Relacionados

- [Visão Técnica e Subsistemas (`TECHNICAL_VISION.md`)](TECHNICAL_VISION.md)
- [Master Roadmap Integrado (`../MASTER_ROADMAP.md`)](../MASTER_ROADMAP.md)
- [Backlog de Pesquisa (`../RESEARCH_BACKLOG.md`)](../RESEARCH_BACKLOG.md)
- [Princípios de Engenharia (`../ENGINE_PRINCIPLES.md`)](../ENGINE_PRINCIPLES.md)
