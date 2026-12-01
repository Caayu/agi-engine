---
name: agi-delivery
description: "Fechamento de trabalho na AGI Engine: commits tipo(escopo), branch temporária e integração à main por fast-forward, handoff em docs/handoffs, evidências em docs/releases/evidence, versão no CMake e em kEngineVersion, status dos documentos, backlog e o relato final que separa o que foi medido, o que é hipótese e o que não foi validado. Use ao concluir uma tarefa ou milestone, antes de commitar ou integrar, ao escrever handoff ou relatório de entrega, ao declarar algo como pronto, validado ou jogável, ou ao retomar o trabalho deixado por outro agente."
---

# AGI — entrega

Caminhos relativos à raiz do repositório. As regras de Git e de commit estão em
`AGENTS.md` (*Git Workflow*, *Entrega e commits*) e valem como estão; esta skill
cobre o que fazer com elas e os erros que já aconteceram.

## Escopo

Tudo entre "o código funciona" e "outra pessoa ou agente consegue continuar
amanhã sem me perguntar nada". Não cobre como testar (`agi-testing`) nem como
medir (`agi-performance`).

## O que uma entrega honesta contém

O critério deste projeto é que cada afirmação possa ser conferida:

- **Mudou:** arquivos e símbolos, não adjetivos.
- **Evidência:** comando, perfil, contagem (`18/18`), número antes e depois,
  caminho da captura. Só o que você executou nesta sessão.
- **Causa:** medida, não suposta. O handoff da v0.5.3 abre com "Causas reais
  (medidas, não supostas)" e uma tabela sintoma → causa; esse é o padrão.
- **Investigado sem achado:** o que foi verificado e não era o problema.
- **Limitações:** o que continua errado ou aproximado, com número.
- **Não validado:** o que só uma pessoa pode confirmar (sensação de movimento,
  estabilidade visual em movimento, controle físico) e o que não foi executado
  (campanha de benchmark, um perfil, ASan).
- **Decisões que ficam para o responsável:** valores de jogo, arte, exceções a gates.
- **Próxima ação concreta:** uma, com o ponto de entrada no código.

## Sinais de entrega que não serve

Reescreva quando encontrar um destes no seu texto:

- "validado", "robusto", "pronto para produção", "jogável" sem o comando e o
  resultado ao lado;
- "playtest" para algo que foi um roteiro `--smoke-frames`: playtest é uma
  pessoa jogando, e um agente não faz isso;
- número copiado de um handoff anterior como se fosse desta execução;
- "integrado à `main`" escrito antes de a integração existir (confira com
  `git branch --contains` ou `git log main`);
- hipótese no indicativo ("a causa é o cache") sem medição;
- número histórico citado sem versão, cena e máquina, ou usado como orçamento;
- "é assim que o código funciona" como resposta a um contrato aprovado que o
  código contraria: isso é defeito ou dívida a registrar, não contrato novo;
- recurso do roadmap descrito como existente;
- lista do que foi feito sem nenhuma linha do que não foi;
- teste pulado contado como aprovado;
- documento longo onde uma tabela de dez linhas bastava.

## Procedimento de fechamento

1. **Estado do repositório.** `git status`, `git log -1`, `git worktree list`,
   versão em `CMakeLists.txt`. Há alterações que não são suas? Elas ficam como
   estão e fora dos seus commits.
2. **Validação proporcional ao risco** do que mudou (tabela em `agi-testing`):
   dos testes da área em Release até os quatro perfis e ASan num fechamento.
   O relato diz o que rodou e o que ficou de fora. A matriz roda nos presets
   persistentes (`docs/DEVELOPMENT_WORKFLOW.md`, seção Fechamento), não em
   diretórios `build/v0xy` novos; resultado já aprovado sobre o mesmo código
   é citado, não repetido.
3. **Commits pequenos**, um assunto cada, `tipo(escopo): descrição`. Se um
   commit deixa a suíte quebrada até outro (como os três commits de física da
   v0.5.1 até a regeneração dos golden), diga isso no handoff.
4. **Versão**, quando a entrega declara uma: `project(... VERSION x.y.z)` em
   `CMakeLists.txt` **e** `kEngineVersion` em `engine/include/agi/Engine.hpp`,
   no mesmo commit `chore(release)`.
5. **Documentos vivos:** handoff novo em `docs/handoffs/vX.Y.Z.md`
   ([estrutura](references/handoff-outline.md)), compacto: estado, decisões,
   evidências (caminho e `N/N`, não logs colados) e próximas ações, sem repetir
   a especificação; linha de status em
   `docs/README.md`; backlog (`docs/PERFORMANCE_BACKLOG.md`) com o que ficou;
   comentário do cabeçalho se o contrato mudou. Registros históricos
   (relatórios de encerramento, baselines) não são reescritos.
6. **Evidência** que outra pessoa consiga abrir: `docs/releases/evidence/<versão>/`
   com capturas nomeadas e, se houver medição, um `README.md` com números e reprodução.
7. **Integração:** fast-forward da `main` a partir da branch temporária, depois
   confirmar que a `main` compila. Só então o texto pode dizer "integrado".
   Branch temporária sai com `git branch -d` depois de `git branch --merged main`.
8. **Sem push, tag ou publicação** a menos que pedidos nesta conversa.

## Invariantes

- Alterações locais do usuário nunca entram num commit seu. Em particular, as
  edições locais de `docs/vision/AGI_Master_Roadmap.html` e a avaliação técnica
  não versionada que fica em `docs/audits/` foram preservadas fora dos commits
  em todas as entregas.
- Nada de reescrever histórico, `reset` destrutivo ou `-D`.
- Gate obrigatório pendente = release não aprovada. Exceção só por decisão
  explícita do responsável, registrada com data (o gate de cauda P95/P99 está
  adiado assim desde a v0.3; não o declare aprovado).
- Gameplay só é aprovada pela validação manual do responsável no executável
  real; testes, benchmarks e integração à `main` não a substituem
  (`docs/ENGINE_PRINCIPLES.md`, "Aprovação de gameplay").
- A decisão é de uma pessoa. O agente propõe, mede e registra; valores de
  jogo, direção de arte, escopo de milestone e exceções não são decididos em
  silêncio.

## Erros conhecidos

- **Versão não declarada:** a 0.5.2 nunca foi declarada e a janela do vilarejo
  continuou mostrando 0.5.1 até a v0.5.3.
- **Teste que não via o jogo:** a v0.5.2 relatou 18/18 e o playtest humano
  encontrou caixas flutuando e obstáculos invisíveis. Suíte verde não é
  entrega validada quando o caminho testado difere do jogado.
- **Recurso entregue que o responsável não encontrou** (v0.6.6): a bancada
  de colisão passava em todos os testes e as cinco linhas do `F10` que levam a
  ela nunca tinham sido usadas pelo executável (o handoff até dizia isso em
  *Não validado*). Estavam cinco telas abaixo, e quem chegava ficava de costas
  para as portas. Antes de dizer "está no `F10`", percorra o caminho que a
  pessoa vai percorrer: a captura do menu, a captura da chegada, e um roteiro
  no laço real que use o recurso pelas teclas.
- **Refactor parcial deixado sem commit** na branch: quem chega depois precisa
  revisar e decidir. Não deixe trabalho pela metade sem dizer no handoff.
- **Mensagem de commit no PowerShell 5.1:** `git commit -m` com aspas duplas no
  texto quebra o argumento. Escreva a mensagem num arquivo e use `git commit -F`.
- **`LF will be replaced by CRLF`** no HTML do roadmap é só aviso; não "corrija"
  o arquivo.

## Performance

Uma entrega sem campanha de benchmark diz "sem campanha (fora do escopo)" e dá,
no máximo, a medição de uso do smoke. Não promova medição de uso a resultado
de performance.

## Pronto quando

- a `main` contém o trabalho e compila; a branch temporária foi removida;
- handoff, `docs/README.md` e backlog refletem o estado real, com links locais válidos;
- o relato tem as oito partes da primeira seção, inclusive as negativas;
- `git status` mostra só o que já estava lá antes de você começar.

## Referências

- `AGENTS.md`, `docs/QUALITY_GATES.md`, `docs/adr/0001-documentation-authority.md`
- `docs/handoffs/v0.5.3.md` e `docs/handoffs/v0.5.1.md` (os dois moldes mais completos)
- `docs/releases/evidence/v0.5.1/README.md`, `docs/README.md`
