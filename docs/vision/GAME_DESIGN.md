# Visão de Produto e Game Design — *The Northern Valley* (Título Provisório)

**Estado documental:** Visão Oficial Consolidada de Produto (`v0.5.3` / `2abbbf9`)  
**Título provisório:** *The Northern Valley* (identidade comercial definitiva em desenvolvimento)  
**Autoridade e sequência:** [../MASTER_ROADMAP.md](../MASTER_ROADMAP.md) · **Pilares e Anti-Slop:** [../ENGINE_PRINCIPLES.md](../ENGINE_PRINCIPLES.md) · **Arquitetura técnica:** [TECHNICAL_VISION.md](TECHNICAL_VISION.md) · **Design Bible interativo:** [AGI_Master_Roadmap.html](AGI_Master_Roadmap.html)

> [!IMPORTANT]
> **Fronteira entre Aprovado e Proposta:** Este documento consolida a direção criativa, sistêmica, científica e artística do RPG. Até `v0.5.3`, o runtime C++ implementa a fundação física, personagem 1ª/3ª pessoa, importação de assets e o ambiente espacial do vilarejo (`agi_village`). Os sistemas de RPG, magia, narrativa e sociedade abaixo guiam a implementação a partir da `v0.6.x`, distinguindo explicitamente **decisões criativas aprovadas** de **material exploratório sujeito à aprovação humana**.

---

## 1. Visão do Produto e Referências Conceituais

Construímos um **RPG de mundo aberto em primeira e terceira pessoa** com operação **100% offline**, combinando liberdade de exploração, gameplay sistêmico, combate responsivo, magia integrada ao mundo físico, progressão orgânica, identidade persistente, NPCs coerentes, narrativa com consequências, arquitetura monumental em superfície e subterrâneos, e atmosfera nórdica, misteriosa e melancólica.

### Referências de Direção (Orientação Conceitual, Sem Cópia de IP)
- **Skyrim:** liberdade de exploração, descoberta autônoma e estrutura aberta de progressão de RPG.
- **Avowed:** responsividade imediata, impacto tátil e legibilidade de combate e magia em primeira pessoa, estendida em paridade total à terceira pessoa.
- **Death Stranding 2:** ambição de qualidade ambiental, leitura física de terreno/clima e aproveitamento inteligente da tecnologia em favor da atmosfera.
- **Noruega (*Lofoten, Tromsø, Bergen, Jotunheimen, Telemark*):** geologia glacial, luz rasante de alta latitude, crepúsculo azulado, noite polar, florestas úmidas, neblina e contraste entre cabanas acolhedoras e natureza austera.

*Regra estrita:* referências orientam sensações e metas de design; é vedado copiar conteúdo, sistemas proprietários, nomes, identidade visual ou propriedade intelectual de terceiros.

---

## 2. First Playable — Prioridade Imediata de Gameplay (`v0.7.x`)

Antes de expandir o mapa ou aguardar arte definitiva, o projeto convergirá os sistemas da `v0.6.x` em uma **primeira aventura completa** (escopo possível de `~20 a 40 minutos` como referência, não requisito rígido), usando assets temporários onde necessário:

1. Entrar no vilarejo $\rightarrow$ 2. Explorar o ambiente $\rightarrow$ 3. Conversar com NPCs $\rightarrow$ 4. Receber uma missão $\rightarrow$ 5. Preparar o personagem $\rightarrow$ 6. Equipar armas e itens $\rightarrow$ 7. Utilizar combate e magia $\rightarrow$ 8. Entrar em uma *dungeon* compacta $\rightarrow$ 9. Enfrentar desafios, inimigos e interações $\rightarrow$ 10. Resolver o objetivo $\rightarrow$ 11. Retornar ou alcançar conclusão $\rightarrow$ 12. Receber consequências e recompensas $\rightarrow$ 13. Salvar e carregar a progressão.

A aprovação exige experiência contínua sem bloqueios críticos, combate e objetivos compreensíveis, magia e persistência funcionais e **validação por playtest humano**.

---

## 3. `AGI Arcana` — Magia Sistêmica Integrada ao Mundo (`v0.6.0`+)

A magia é uma infraestrutura física e social do universo — não uma lista de animações isoladas que subtraem pontos de vida. Ela manipula propriedades e fenômenos reais (forças, gravidade, temperatura, eletricidade, vento, água, matéria, movimento, energia, percepção, espaço, propriedades biológicas e armas), obedecendo regras compatíveis para jogador e NPCs.

### 3.1. Escopo Inicial Representativo (`v0.6.0`)
1. **Telecinese:** seleção espacial de objetos, levantamento, atração, repulsão, controle de distância e rotação, manipulação espacial e arremesso governados por massa, força, torque, inércia e colisão reais.
2. **Gravidade Local:** redução, aumento, inversão, redirecionamento e campos localizados afetando corpos rígidos e `CharacterController`.
3. **Magia Aplicada a Armas:** aprimoramento temporário de propriedades, manipulação espacial de armas, projeção de cortes de energia e integração fluida entre golpe marcial e manifestação arcana.

### 3.2. Composição Futura (Investigação)
Evoluir para uma gramática combinatória estruturada por **fundamento, disciplina, técnica, meio de manifestação, forma, intensidade, gatilho, duração, custo e restrições**, permitindo criação e combinação de técnicas com limites claros contra ciclos de energia infinita. *(Os nomes das 12 escolas exploradas no HTML permanecem vocabulário provisório; nenhuma taxonomia definitiva foi aprovada.)*

---

## 4. Artefatos Demoníacos e Antimagia (`v0.6.0`+)

### 4.1. Decisão Criativa Aprovada
- **A antimagia é um poder raro associado a artefatos demoníacos**, com peso narrativo, mecânico e social profundo. **Não existe como escola convencional facilmente aprendida.**
- Existem **três conceitos fundamentais aprovados de espadas demoníacas**:
  1. Uma espada capaz de **anular** magia;
  2. Uma espada capaz de **refletir** magia;
  3. Uma espada capaz de **absorver** magia.
- *Em aberto para aprovação humana:* nomes definitivos, origens históricas, portadores, demônios associados e mitologia.

### 4.2. Regras Técnicas Propostas para Experimentação
- **Anulação:** interrompe efeitos mágicos ativos elegíveis, mas **não reverte automaticamente consequências físicas já produzidas** (ex.: uma rocha sustentada magicamente perde sustentação e cai pela gravidade; o calor físico já transferido para um metal ou madeira não desaparece instantaneamente quando a fonte mágica cessa).
- **Reflexão:** redireciona manifestações elegíveis preservando atribuição causal e direção coerentes, com salvaguarda explícita contra ciclos infinitos entre refletores.
- **Absorção:** captura manifestações elegíveis até uma capacidade finita, comunicando visualmente o estado de carga no artefato. *(A reutilização da energia absorvida é hipótese experimental, não cânone.)*

---

## 5. RPG Core, Progressão Orgânica, Combate e Inventário (`v0.6.1`–`v0.6.3`)

### 5.1. RPG Core e Progressão por Uso
- **Fundação sistêmica:** vida, dano, defesa, recursos vitais, atributos, resistências, efeitos temporários, morte, recuperação, equipamentos, nível, habilidades e experiência integrados diretamente aos contratos de física e combate.
- **Progressão orgânica:** inspirada conceitualmente na liberdade sem classes rígidas de *Skyrim*. As habilidades evoluem pela **prática significativa** das ações correspondentes, permitindo especialização emergente e preservando treinamento legítimo, mas evitando *grind* artificial repetitivo sem risco ou consequência.
- **Diferenciação futura (proposta):** separar **conhecimento** (compreender um princípio), **proficiência** (execução técnica), **capacidade** (reserva/escala suportada), **domínio** (eficiência e controle sob pressão) e **experiência prática**.
- **Escalabilidade de mundo:** atributos finais, curvas de experiência e balanceamento dependem de playtest e aprovação humana. **Não adotar autoescalonamento universal de inimigos como decisão definitiva.**

### 5.2. Combate Responsivo em 1ª e 3ª Pessoa
- **Repertório:** ataques leves e fortes, defesa/bloqueio, esquiva, contra-ataques, armas variadas, conjuração integrada e interações físicas/ambientais.
- **Engenharia de sensação:** *input buffering* justo, janelas legíveis de preparação/ataque/recuperação, cancelamentos intencionais delimitados, colisões varridas precisas, controle firme de câmera e feedback visual/sonoro/físico imediato. Ações possuem peso intencional sem controles arrastados nem travamento excessivo por animação.
- **Regra de liberdade:** o **combate convencional** deve ser sempre viável e satisfatório; o jogador jamais é forçado a resolver todo confronto por truques sistêmicos complexos.

### 5.3. Inventário e Equipamentos Orientados a Dados
- **Dados desacoplados da arte:** definição estática do item e instância persistente (quantidade, estado/durabilidade, propriedades, efeitos, valor, vínculo com combate/progressão e slots de equipamento) existem independentemente de modelo 3D definitivo.
- **Preparação incremental:** suportar artefatos únicos e interações físicas desde cedo, preparando extensão limpa para comércio, fabricação, reparos e materiais apenas quando exigidos pelo jogo.

---

## 6. Identidade, Karma, NPCs e Simulação Social (`v0.6.4`–`v0.9.x`)

### 6.1. Mundo Não-Onisciente: Identidade, Karma e Reputação
Distinguir seis estruturas independentes: **identidade persistente**, **karma**, **reputação**, **relacionamentos**, **conhecimento individual de NPCs** e **histórico de ações**.
- **Zero onisciência:** ações sem testemunhas ou vestígios descobertos não alteram automaticamente o conhecimento global. Informações propagam-se por testemunhas, rumores, relatos, instituições e laços sociais, variando entre regiões, facções e indivíduos.
- **Sem barra moral única:** evitar reduzir moralidade a um escalar universal de "bem/mal"; os eixos morais e culturais definitivos permanecem em elaboração para aprovação humana.

### 6.2. Evolução dos NPCs e IA Híbrida
- **Fundação inicial (*First Playable*):** identidade, diálogo determinístico, estado, interação direta, comportamento básico de combate/rotina e participação em missões.
- **Evolução sistêmica:** percepção visual/auditiva limitada, memória estruturada, necessidades, traços, rotinas sazonais, objetivos, reação a clima e eventos, atividades econômicas e comportamentos coletivos, investigando arquitetura híbrida (**Utility AI + GOAP + máquinas de estado** onde cada técnica for mais simples e auditável) sobre estado determinístico e **orçamento adaptativo (LOD sistêmico)** para NPCs distantes.
- **Papel estrito de modelos de linguagem locais (opcional):** um único modelo local compartilhado e quantizado poderá futuramente auxiliar expressão textual, **sem autoridade direta sobre estado, inventário ou missões**, sempre validado pelo runtime C++ e com operação 100% funcional *offline* sem IA generativa. Jamais instanciar um modelo por NPC.

---

## 7. Narrativa, Missões e Tensão Central

A narrativa combina autoria humana com consequências sistêmicas. O **tema central em exploração** é o surgimento ou presença de poderes capazes de **anular magia em uma civilização estruturalmente dependente dela** como infraestrutura cotidiana (aquecimento em clima subpolar, transporte, medicina, agricultura, construção, produção, defesa e organização econômica), investigando conflitos de dependência, liberdade, poder, progresso, desigualdade e ruptura social.

- **Abordagens em missões:** quando coerente com o contexto, missões admitem combate, furtividade, diplomacia, investigação, exploração ou interação sistêmica — sem obrigar que toda missão force artificialmente todas as vias.
- **Reserva de cânone:** nomes de países, facções, religiões, origem dos demônios, protagonista, cronologia e conflitos específicos são **material de exploração** até aprovação explícita do responsável humano.

---

## 8. World Bible, Fundamentação Científica e Autoria Matemática

### 8.1. Separação em Três Camadas Documentais
1. **Research Library:** estudos e referências científicas levantadas (astronomia, geologia, climatologia, ecologia, história material).
2. **World Bible:** exclusivamente o **cânone criativo e histórico aprovado** pelo diretor humano.
3. **World Specification:** parâmetros técnicos e tabelas efetivamente consumidos pela engine e ferramentas.

### 8.2. Domínios Científicos para Coerência Perceptível
A ciência serve para produzir coerência tangível ao explorar o mundo, **não** para simular integralmente um planeta:
- **Astronomia:** planeta, estrela, órbita, rotação, inclinação axial de alta latitude, estações, ciclos de luz/noite polar, marés e **estudo de estabilidade orbital para a hipótese de três luas** (ideia em análise, sem parâmetros fechados).
- **Geologia e Hidrografia:** orogênese, vales glaciais, erosão, solos, distribuição mineral, sistemas de cavernas, rios e bacias de sedimentos.
- **Climatologia e Ecologia:** pressão, ventos orográficos, umidade, frentes, microclimas, biomas boreais/alpinos, fertilidade, disponibilidade hídrica e cadeias ecológicas.
- **Sociedade e Infraestrutura:** localização lógica de assentamentos, rotas comerciais, agricultura de estação curta, metalurgia, cultura, religião e estratos históricos.

### 8.3. Mundo Fixo e Autoral com Autoria Assistida por Matemática (*Decisão Aprovada*)
**O mundo final do jogo é fixo, autoral e persistente** — não gerado proceduralmente a cada nova partida. Estados dinâmicos (clima, NPCs, física, elementos e consequências do jogador) evoluem sobre essa geografia autoral.

**Fluxo oficial de autoria em 10 etapas:**
`1. Definir intenção` $\rightarrow$ `2. Modelo matemático` $\rightarrow$ `3. Expor parâmetros` $\rightarrow$ `4. Gerar alternativas` $\rightarrow$ `5. Comparar resultados` $\rightarrow$ `6. Experimentar` $\rightarrow$ `7. Editar manualmente` $\rightarrow$ `8. Aprovar humanamente` $\rightarrow$ `9. Fixar / fazer bake` $\rightarrow$ `10. Integrar ao mundo definitivo`.

Preservam-se obrigatoriamente *seeds*, parâmetros, versão do algoritmo, edições manuais, máscaras/elementos bloqueados e histórico de aprovação, **proibindo regeneração automática de conteúdo já aprovado**. Ferramentas candidatas (aplicadas apenas onde úteis): *Poisson disk sampling*, *blue noise*, campos de ruído, grafos, distribuições condicionadas, máscaras ecológicas, modelos de erosão e sistemas paramétricos.

---

## 9. Dungeons, Subterrâneos e Arquitetura Monumental

O mundo abriga fortalezas, templos, ruínas, cavernas naturais, cidades e mercados subterrâneos, grandes salões, pontes, aquedutos, minas, santuários, bibliotecas, túneis, refúgios e construções escavadas nas montanhas. **Nem toda estrutura subterrânea é uma *dungeon* hostil:** diversas possuem habitantes, comércio, cultos, refúgios e vida cotidiana.

- **Historical Layering:** evidenciar função original, civilização construtora, período histórico, abandono, reocupação, reformas, mudanças de uso, colapsos estruturais e justaposição de materiais de épocas distintas.
- **Monumentalidade e Ritmo Espacial:** trabalhar o contraste deliberado entre espaços comprimidos/humanos e vazios ancestrais colossais — verticalidade, colunas gigantescas, portões, pontes sobre abismos, revelações progressivas de perspectiva, feixes de luz, neblina e reverberação acústica (nem todo ambiente deve ser gigantesco).
- **Plausibilidade física e histórica:** considerar sustentação estrutural, geologia encaixante, ventilação, drenagem/água, iluminação, rotas de acesso, logística, manutenção e papel estrutural da magia.
- **Escopo no First Playable:** uma primeira *dungeon* enxuta em tempo de conclusão, mas já desenhada com contraste de escala e camadas históricas claras.

---

## 10. Clima, Elementos e Consequências Ambientais (`v0.8.x`+)

`AGI Weather`, `AGI Cryosphere`, `AGI Hydrology` e `AGI Elements` operam sobre **propriedades materiais compartilhadas** (temperatura, umidade, combustão, condutividade elétrica, congelamento, atrito), evitando sistemas isolados:
- *Exemplo sistêmico:* calor derrete gelo $\rightarrow$ forma água líquida $\rightarrow$ altera atrito superficial e resposta elétrica da área/objeto.
- **Impacto real no mundo e nos agentes:** neblina reduz alcance visual tanto do jogador quanto dos NPCs; nevascas acumulam neve, dificultam ou bloqueiam estradas fisicamente (sem paredes invisíveis artificiais — jogadores preparados podem contornar com equipamento, rotas alternativas ou magia), levam habitantes a buscar abrigo e alteram rotinas e trocas econômicas. A fidelidade de simulação escala por relevância espacial (LOD sistêmico).

---

## 11. Direção Artística, VFX e UI/UX de Jogo

### 11.1. Identidade Artística e Fluxo de Aprovação Humana
- **Atmosfera:** nórdica, melancólica, misteriosa, naturalista e monumental — acolhedora à luz de fogo nos assentamentos e austera/contemplativa nas regiões selvagens (*Nordic Mythic Realism* é proposta descritiva, não rótulo final aprovado).
- **Governança criativa estrita:** **nenhum agente aprova sozinho** personagens, arquitetura final, armas finais, criaturas, materiais de identidade visual, vestuário, interface definitiva, conceitos narrativos ou VFX mágicos finais.
- **Pipeline de aprovação em 8 estágios:**
  `Placeholder` $\rightarrow$ `Conceito` $\rightarrow$ `Em revisão` $\rightarrow$ `Revisão solicitada` $\rightarrow$ `Arte aprovada` $\rightarrow$ `Produção` $\rightarrow$ `Validação técnica` $\rightarrow$ `Game ready` — registrando referências, intenção, alternativas descartadas, comentários humanos, motivos de rejeição e versão aprovada congelada contra substituição automática. A produção artística definitiva cresce gradualmente após validar as mecânicas fundamentais.

### 11.2. VFX com Identidade e Legibilidade
Cada efeito deve comunicar **natureza, origem, direção, intensidade, área de influência, duração, consequência e estado**, evitando excesso de partículas genéricas, brilho/néon indiscriminado, *overdraw* desnecessário e poluição que esconda telegrafia de combate:
- *Propostas conceituais de leitura:* **Telecinese** (deslocamento de matéria/poeira e tensão sutil de campo proporcional à força); **Gravidade** (curvatura de trajetórias, detritos suspensos/comprimidos e distorção contida); **Anulação** (corte seco e dissolução de manifestação); **Reflexão** (deflexão legível de vetor e impacto); **Absorção** (drenagem direcionada para a lâmina com estado de carga visível). Na `v0.6.0`, exige-se apenas feedback visual funcional e claro.

### 11.3. UI, UX e Acessibilidade Nativas para Jogos
- **Identidade própria de RPG (nunca layout genérico de aplicação web):** leitura rápida, hierarquia limpa, resposta imediata sem animações que bloqueiem comandos, e suporte de primeira classe tanto a **mouse/teclado** quanto a **controles (gamepad)** por navegação de foco previsível.
- **Escopo progressivo:** HUD vital/arcano, inventário, equipamentos, progressão, mapa, missões, diálogos, comércio e configurações — funcional no *First Playable* (`v0.7.x`) e refinado artisticamente sob revisão humana depois.
- **Acessibilidade planejada:** remapeamento completo de entradas, escala de fontes, alto contraste, legendas claras, indicadores independentes de cor, controle de intensidade de efeitos/câmera/*motion sickness* e ajuste de vibração.
