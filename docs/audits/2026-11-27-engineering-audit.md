# Auditoria independente e consolidação — 2026-11-27

**Conclusão:** há uma fundação funcional e testada em hardware real, mas a
aceitação da próxima release exige resolver consistência do profiler, caminhos
de falha DX12 e limitações do harness. Esta auditoria não implementa gameplay,
Job System, broadphase espacial ou um novo renderer. Correções locais foram
aplicadas quando a causa era delimitada; problemas estruturais têm plano e gate.

## Estado real e preservação

- Ponto de partida: `main`, HEAD `1904cc4`, versão **0.2.1** em CMake e
  `Engine.hpp`; 14 commits locais, sem tags, remotes ou outras branches.
  `v0.2.1` é versão declarada, não uma tag de release encontrada.
- Havia uma alteração do usuário: `docs/vision/AGI_Master_Roadmap.html`
  (6 linhas adicionadas/6 removidas). O arquivo já estava em `docs/vision`, não
  na raiz. Foi preservado byte a byte: SHA-256
  `CF94AB241848E4CB22AF7323F31F90BB57593F48389A2362A0DA79F1FCDC8B84`.
- Os 12 JSON/CSV históricos v0.2.0/v0.2.1 conferem com os hashes declarados;
  baselines, READMEs históricos e relatório de encerramento não foram editados.
  Não houve reset, exclusão de arquivos desconhecidos, commit, tag ou push.
- Não havia instruções `AGENTS.md`, `GEMINI.md` ou `CLAUDE.md` no repositório.
  Criado [AGENTS.md](../../AGENTS.md) conciso; a atribuição histórica no HTML
  não governa sessões futuras. Nenhum framework de agentes/dependência foi criado.

## Escopo, dependências e divergências documentais

Revisados código de núcleo, matemática, cena, física, backend/renderer DX12,
shaders, testes, harness, CMake, histórico e documentação. A leitura do HTML
incluiu texto integral, CSS, SVG, diagramas, dados e script dos laboratórios.
A auditoria combina inspeção estática e execução; não é prova formal de todo UB.

O projeto é C++20, Windows/MSVC, biblioteca estática, objetos de hooks globais,
sandbox, testes e benchmarks. Dependências efetivas são STL, Win32, D3D12,
DXGI e D3DCompiler; não há biblioteca externa obrigatória nem razão demonstrada
para adicioná-la. Núcleo→plataforma e cena/física→renderer têm acoplamentos
simples adequados ao tamanho atual. Os 21 subsistemas da visão são responsabilidades
futuras, não 21 módulos implementados. Código usa FXC/Shader Model 5.1, não DXC.

Reutilizada a estrutura documental existente: [índice](../README.md), visão de
jogo/técnica, arquitetura, princípios, roadmap, pesquisa, formação e releases.
Criados ADRs, gates e este relatório. Não foi necessário mover arquivos.
Corrigidas afirmações excessivas sobre concorrência, custo de instrumentação,
determinismo entre plataformas, QPC, DWM, warmup estacionário e causalidade térmica.
Os 16 estágios da visão foram mantidos; diálogo generativo é opcional e não
bloqueia Living Village. Metas futuras permanecem propostas, não funcionalidades.

## Achados prioritários e encaminhamento

P1 indica requisito de correção antes de aceitar a capacidade afetada; P2 indica
correção/validação delimitada necessária antes de ampliar o uso; P3 é melhoria
dependente de evidência. “Código” significa causalidade visível na implementação;
“reproduzido” inclui teste executado; “hipótese” exige nova medição.

| ID | Prioridade / evidência | Achado e efeito | Estado / próximo passo |
| --- | --- | --- | --- |
| CPU-01 | P1, código | Atomics separados não formam snapshot; begin pode apagar publicação parcial | Aberto; ADR 0002 antes de jobs |
| GPU-01 | P1, código | Falhas de Signal/Wait/Reset/Close/Present não propagadas com segurança | Aberto; estado de erro e testes de falha |
| GPU-02 | P1, código | `UINT64_MAX` por device removal passa como fence concluída | Aberto; interromper submissão/coleta/reciclagem normal |
| PHY-01 | P1, reproduzido | Força/torque apagados no primeiro substep CCD; impulso dividido por N | Corrigido e regressão testada |
| PHY-02 | P2, reproduzido/código | NaN/inf de dt corrompe mundo/acumulador; ceil convertido antes do limite pode exceder u32 | Guardas e clamp antes do cast aplicados |
| MATH-01 | P2, código | Flatten de `float[4][4]` via ponteiro da primeira subarray atravessa limites C++ | Corrigido com cópia explícita; inversa geral testada |
| BUILD-01 | P2, código | Teste strip definia profiling=0 mas vinculava engine instrumentada; definições inline divergentes | Target isolado header-only |
| BENCH-01 | P1 para conclusões, código | Observação parcial permite DCE de componentes matemáticos | Harness preservado; assembly e identidade de workload pendentes |
| BENCH-02 | P2, código | Último frame GPU não preserva toda a janela nem drena cauda para os resultados | Fila por ID, contagem e exportação pendentes |
| PHY-03 | P2, código/medido | Broadphase quadrática, sync linear por corpo e alocações temporárias | Plano mantido, sem reescrita nesta etapa |
| LIFE-01 | P2, código | Referências de vetores expiram; IDs não geracionais podem ser reutilizados | Contrato documentado; handles futuros exigem testes |
| CPU-02 | P2, código | Recursão A→B→A subconta tempo exclusivo | Aberto; pilha por instância no ADR |

### Correções locais e justificativa

Em [PhysicsWorld.cpp](../../engine/src/physics/PhysicsWorld.cpp), força/torque
agora permanecem ativos durante todos os substeps internos e são consumidos
ao fim de `stepFixed`. Uma esfera isolada, sem damping, deve receber
`Δv = F·dt/m` e `Δω = I⁻¹·τ·dt` independentemente de 1 ou 16 subdivisões.
O teste usa velocidades 0/20/400 e verifica também que a força não vaze para o
tick seguinte. Isso **não** resolve aplicar uma força uma vez por frame de render
quando `step` executa vários ticks: o caller precisa produzir força por tick.

`step`/`stepFixed` rejeitam dt não finito/não positivo e configuração inválida;
o cálculo de substeps limita o float antes do cast para u32. Dimensões, massa,
velocidades e outros parâmetros arbitrários ainda não têm validação completa.
A declaração sem implementação/uso de `solvePositionConstraints` foi removida;
o solver posicional real permanece em `stepSingleInternal`.

Em [Mat4.hpp](../../engine/include/agi/math/Mat4.hpp), os 16 valores são copiados
por índices de linha/coluna antes dos cofatores; a saída usa índices 2D. Contiguidade
física não autoriza aritmética além da primeira subarray. O teste verifica inversa
geral dos dois lados; ASan não é prova desse UB formal. Referência: [C++ expr.add](https://eel.is/c++draft/expr.add).

`agi_tests_dist_strip` passou a testar a API desativada sem vincular a engine de
outro perfil. `agi_audit_tests` foi registrado no CTest. Presets schema 6 agora
declaram CMake mínimo 3.25, de acordo com a [documentação CMake](https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html);
configuração direta continua com o mínimo do projeto. Ignorados builds LTO/PGO
e presets pessoais. Não houve alteração de workload, versão ou flags de produção.

## Profiler CPU, concorrência e memória

[Profiler.cpp](../../engine/src/core/Profiler.cpp) mantém hierarquia TLS privada,
registro protegido e ownership dos estados durante coleta/saída de threads.
Isso corrige a race original da v0.2.0. Acumuladores alinhados em 64 B evitam
false sharing entre zonas na máquina alvo, mas o coletor escreve por exchange;
há compartilhamento real entre produtor e coletor. Registro inicial pode alocar
e adquirir mutex. Funções `noexcept` que alocam terminam em OOM.

Contraexemplo de consistência: produtor soma 100 ticks; coletor troca contagem
0 e total 100; produtor incrementa contagem; próximo begin a zera. Release/acquire
não congela os campos nem impede publicação seguinte. Sem reset intermediário,
exchanges podem conservar somas individuais, mas ainda separar duração, count,
min/max e filhos. O teste de conservação atual usa um begin seguido de múltiplos
ends; o stress begin/end testa integridade, não conservação por frame.

Recursão mútua também merece contrato: A(100)→B(60)→A(20) deveria atribuir 60
de exclusivo à zona A (40 externos +20 internos). O agregado atual subtrai B
integralmente de A externo, resultando 40. Clamp contra underflow apenas oculta
inconsistências. Soma entre threads é trabalho acumulado, não latência de frame.

O [ADR 0002](../adr/0002-profiler-publication.md) propõe bancos privados com
publicação release/acquire do banco imutável, ack antes de reutilizar, epoch
explícito e política limitada para atraso/overflow. Antes disso, sincronizar
produtores e fechar escopos dentro da janela. Não declarar o profiler inteiro
lock-free nem remover locks do registro sem protocolo de lifetime.

[MemoryStats](../../engine/include/agi/core/MemoryStats.hpp) usa contadores
atômicos individuais, mas snapshots de frame comuns exigem coordenador único.
Hooks medem new/delete do executável, não todo malloc/Win32/driver/DLL. Contadores
globais são compartilhamento real sob múltiplas threads. Distribution desativa
instrumentação; seus zeros não provam ausência de alocação. Overhead unitário
não foi isolado por comparação entre builds com múltiplas diferenças.

## Renderização e recursos GPU

O caminho de sucesso da [FrameUploadArena](../../engine/src/renderer/D3D12Internal.hpp)
usa páginas mapeadas estáveis, checagens de tamanho/alinhamento e dois slots
reciclados após fence. Crescer o vetor de páginas não move o recurso GPU. Páginas
ficam retidas no high-water mark; crescimento com `CreateCommittedResource` em
frame pode causar stutter, hipótese a medir. Alinhamento padrão de CB é 256 B;
alinhamentos arbitrários maiores que o da base do recurso precisam de contrato.

Mesh, textura, sombras e objetos de renderer usam descarte diferido; o renderer
também adia PSO/root signature. Não foi encontrado descarte imediato geral
como descrito em versões antigas. Porém, [GraphicsDevice.cpp](../../engine/src/renderer/GraphicsDevice.cpp)
ignora resultados de operações críticas no loop de frame. Signal pode falhar
após o contador/fence esperado ser escolhido; Wait/SetEvent podem falhar sem
garantir completion. O helper de idle não propaga a falha ao upload síncrono.
`GetCompletedValue() == UINT64_MAX` significa device removed, não conclusão
segura normal, conforme [Microsoft](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12fence-getcompletedvalue).

Resize com frame aberto e reinicialização do mesmo Impl precisam de contratos
explícitos: listas ainda não submetidas, fila pendente e wrappers de recursos
antigos não podem reutilizar heaps/contabilidade da nova geração. Proibir essas
operações durante frame aberto ou implementar cancelamento seguro é preferível
a continuar silenciosamente. Testes normais de lifetime não injetam essas falhas.

Heaps fixos (8 RTV, 8 DSV, 256 SRV) e APIs de criação são de thread coordenadora.
Textura recebe ponteiro sem extensão verificável; dimensões/mips precisam de
checagem antes de alocar. Mesh converte bytes para UINT e primitives aceitam
segmentos suscetíveis a overflow. Validar limites, falhas parciais e ownership
antes de expor entrada de assets não controlada.

Barriers e readback no caminho normal seguem render target/depth/copy/PS resource.
Uploads esperam idle na fila DIRECT; readback de imagem é síncrono. São custos
reais, mas espera de slot em voo é requisito de lifetime, não desperdício por si.
Separar COPY requer sincronização entre filas; não foi implementada prematuramente.

[Renderer.cpp](../../engine/src/renderer/Renderer.cpp) percorre a cena em shadow
e forward, sem culling/instancing. Dois draws para dois passes são necessários
no desenho atual; redundância confirmada está no cálculo repetido de world/normal,
inclusive normal no shadow sem uso. A fração de tempo atribuível exige A/B ou
captura, não extrapolação linear. Row-major com vetor-coluna/`mul(M,v)` é coerente;
CBs usam alinhamento 256 B, mas offsets CPU/HLSL merecem asserts de contrato.
Iluminação Blinn–Phong, gamma aproximada e ACES fit não constituem PBR completo;
mips em valores sRGB codificados são uma limitação visual a avaliar.

Queries GPU densas evitam resolver entradas não emitidas. Readback usa fence
do slot e não adiciona espera global apenas para profiling. Contudo, último
snapshot não é fila; warmup/cauda e perda de intermediários limitam a estatística.
Uma passagem tem um par por ID/frame, sem nesting/repetições independentes.
Frequência GPU deve ser consultada. CPU record/GPU duration não são relógios
calibrados entre si, utilização, input latency ou prova de 74% de ociosidade.

## Física, matemática e escalabilidade

Broadphase em [PhysicsWorld.cpp](../../engine/src/physics/PhysicsWorld.cpp) testa
todos os pares: 128/512/1024 corpos dão 8.128/130.816/523.776 pares. O custo é
O(B²), com `worldBounds` temporário. Sync procura entidade linearmente por corpo,
O(B·E); lookup de IDs e remoção também são lineares. A próxima comparação de BVH
dinâmica/SAP deve usar oracle exaustivo, distribuição densa/esparsa/móvel, teleportes,
raycasts e manutenção; trocar apenas big-O não garante ganho em cenas pequenas.

Narrowphase SAT testa 15 eixos e usa clipping/edge-edge, com até quatro contatos.
Tolerâncias fixas e epsilon de paralelismo não garantem colisão “exata” em todas
as escalas. Vetores de clipping, anchors e nós de cache alocam em hot paths;
2.532 alocações/188.560 B por 500 OBB são observados, não hipótese. Buffer fixo
de clipping só deve substituir vetores depois de provar capacidade e fallback.

Warm start associa contatos por proximidade mundial, sem feature IDs; pode casar
mais de um contato ao mesmo antigo e reusar componentes tangenciais sob base
mudada, sem reescala explícita por dt. NGS calcula rotações antes dos contatos
de um manifold e atualiza pose durante o loop: contatos seguintes podem usar
base antiga. Resistência de rolamento reaplica impulso acumulado por iteração,
portanto variar iterações altera damping. São riscos de correção visíveis no
código; magnitude de instabilidade precisa de testes direcionados, não foi medida.

CCD é substepping discreto limitado a 16 e raio mínimo efetivo de 0,05 m, guiado
por velocidade linear inicial. Não é swept CCD e não garante ausência de tunneling
para objetos finos, rotação rápida ou aceleração forte. Sleeping é local, sem
ilhas; remoção de suporte/troca de gravidade não desperta automaticamente todos
os dependentes. Manifolds após remove podem ficar obsoletos até a próxima detecção.
Heurísticas de chão/seam usam eixo Y, incompatíveis com gravidade arbitrária sem
adaptação. Gravimancia/telecinese exigem direção de suporte, wake e política de forças.

Scene/PhysicsWorld guardam objetos em vetores: crescimento/erase invalida pointers
e referências; clear reinicia IDs sem geração. Contratos foram comentados, sem
introduzir handles nesta auditoria. Inversa singular devolve identidade e pode
mascarar erro; projeção, escala zero, quaternions/dimensões inválidos e precisão
float em mundo grande precisam de contratos/testes. SoA/SIMD e branchless só
devem avançar após assembly/counters, sem refatoração estética.

## Benchmarks históricos e novas execuções

O harness mantém seed, warmup, amostras e 21 workloads; não foi reduzido para
melhorar números. Consumo parcial de resultados permite DCE; warmup não prova
estacionariedade física. Offscreen elimina Present, não interferência da GPU
compartilhada. JSON/CSV contêm agregados, **não séries de amostras individuais**.

| Workload/perfil | v0.2.0 mediana µs | v0.2.1 mediana µs | Diferença |
| --- | ---: | ---: | ---: |
| OBB ×500 / Profiling | 333,55 | 384,20 | +15,19% |
| OBB ×500 / Distribution | 299,70 | 366,00 | +22,12% |
| OBB ×500 / Release | 412,35 | 393,05 | −4,68% |
| Gravação 256 / Profiling | 112,90 | 136,25 | +20,68% |
| Gravação 2000 / Profiling | 867,00 | 849,05 | −2,07% |

Comparação do histórico entre a fundação `709ab62` e a correção `6074050` não
mostrou alteração do harness, narrowphase ou renderer nesses workloads. Isso
reduz uma hipótese de mudança de fonte, mas não isola compilação, layout, clocks,
driver ou estado da máquina. Distribution também mudou sem profiler ativo:
atribuir tudo aos atomics é incorreto. Não houve logs térmicos nem A/B histórico
recompilado nesta auditoria; causalidade permanece aberta.

Foram executadas **cinco suítes completas por perfil otimizado**, alternando
Release→Profiling→Distribution e a ordem inversa entre rodadas. Todos os 315
casos (15×21) retornaram `ok`. Há também uma suíte Release anterior às correções.
Resultados, checksums e limitações estão em
[benchmarks/audits/2026-11-27](../../benchmarks/audits/2026-11-27/README.md).

| Workload | Release: mediana das 5 medianas [mín–máx] µs | Profiling | Distribution |
| --- | ---: | ---: | ---: |
| OBB ×500 | 342,80 [326,90–370,10] | 332,80 [326,90–337,15] | 366,80 [365,50–383,00] |
| Gravação 256 | 122,90 [116,80–124,05] | 122,80 [118,75–123,95] | 118,40 [115,10–119,00] |
| Gravação 2000 | 909,20 [889,25–917,65] | 922,45 [894,20–929,65] | 883,40 [866,65–889,70] |
| Offscreen 1500 | 704,00 [683,95–715,15] | 711,60 [687,35–714,35] | 672,75 [668,70–682,70] |

Exemplo de cauda: OBB Release rodada 4 P99=717,047 µs e CV=21,3592%; offscreen
1500 Profiling rodada 4 P99=1334,488 µs/CV=19,9764%. Não foram removidos outliers.
Essas execuções reforçam a necessidade de repetição e metadados; não comprovam
melhoria/regressão causada pelas correções locais. Não foram feitas capturas
PIX/RGP, logs de clocks/temperatura nem análise de assembly; gates correspondentes
continuam abertos. A atualização de documentos ocorreu durante as medições,
sem builds/testes concorrentes, mas não é um ambiente isolado de SO/desktop.

## Builds, testes e diagnósticos executados

Hardware consultado pelo binário: **Ryzen 7 5800X, 8 núcleos/16 threads,
32.692 MB de RAM; Radeon RX 7700 XT, 12.080 MB dedicados, WARP=false**.
Windows 10.0.26300; MSVC 19.44.35228; SDK 10.0.26100.0; QPC 10 MHz;
timestamp GPU 100 MHz; LTO/PGO OFF. Frequências de timestamp não são clocks
de execução CPU/GPU. Consulta CIM não estava disponível; o harness confirmou
CPU/RAM/adaptador via APIs utilizadas pelo programa.

| Execução | Resultado |
| --- | --- |
| Release original | Build completo; 3/3 testes existentes passaram |
| Novos testes antes da correção | 9 assertions falharam, reproduzindo força/torque e dt inválido |
| Debug após correção | Build completo sem warnings; CTest 4/4 |
| Release após correção | Build completo sem warnings; CTest 4/4 |
| Profiling após correção | Build completo sem warnings; CTest 4/4 |
| Distribution após correção | Build completo sem warnings; CTest 4/4 |
| ASan Release, profiling/hooks OFF | CTest 4/4; nenhum diagnóstico reportado |

Evidências em [evidence](evidence/README.md). MSBuild paralelo 8 ficou sem
progresso e foi interrompido; build serial `/nr:false` funcionou. Primeira
linkedição ASan pediu `/DEBUG` (LNK4302); opção adicionada, relink sem warning
e execução concluída. Testes de imagem, arena/lifetime e profiler usam o backend;
o benchmark confirma GPU nativa, mas não foi coletada uma certificação separada
de InfoQueue/Debug Layer/GPU validation. Sem TSan, leak checker ou fault injection.

## HTML: preservação e interpretação dos laboratórios

O documento contém 12 seções, arte original SVG, navegação, tabelas de módulos,
16 marcos, escolas de magia e experimentos de clima, streaming, elementos,
gravidade/cinética, composição/exportação de feitiços, câmera, encontros, Utility
AI, economia, sombras/orçamento GPU, Forge/curadoria/exportação, áudio Web Audio
com waveform e pipeline CPU/GPU. Todos foram inspecionados no código; o script
passou verificação de sintaxe Node. Não houve teste visual/manual de sliders,
downloads e reprodução de áudio em navegador nesta auditoria.

Modelos são ilustrativos: redução de consultas de sombra não é economia real
de GPU; `max(CPU,GPU)+overhead` pressupõe pipeline ideal; áudio sintetizado por
material não é propagação acústica integrada; economia/Utility AI não implementam
persistência; exportação JSON de Forge não cria mesh de produção. Checkboxes
usam localStorage, sem vínculo com Git. O parse de progresso aceita JSON válido
que pode não ser array e falhar em `includes`; preservar o HTML agora não implica
certificar robustez a storage corrompido. Correção futura deve ser isolada e manter
a edição do usuário. Nenhuma funcionalidade interativa foi removida.

A checagem final encontrou 236 links locais válidos em 24 Markdown, nenhum ID
estático duplicado ou destino de navegação ausente no HTML. Os dois shaders
externos coincidem com os embutidos após remover comentários/espaços. Todos os
12 hashes históricos foram reconfirmados. `git diff --check` passa nas mudanças
desta auditoria; o HTML preservado já contém um trailing whitespace na alteração
local do usuário, mantido intencionalmente junto aos bytes originais.

## Ordem recomendada para continuidade

1. Fechar GPU-01/02 com estado de falha, contratos de resize/reinit e testes
   adversariais; não liberar resources pela comparação normal após device loss.
2. Aprovar contrato/ADR do profiler e construir repro determinístico de snapshots
   e recursão antes de implementar bancos; jobs dependem dessa decisão.
3. Fortalecer harness (observação/assembly, samples, janela GPU, metadados) e
   repetir A/B histórico controlado antes de anunciar ganho ou causa de regressão.
4. Só então executar pequenos passos do roadmap: temporários da física,
   TRS/cache e identidade; cada um com equivalência e benchmark. Broadphase,
   SIMD, jobs e streaming continuam fases posteriores, com critérios de descarte.

Auditoria e consolidação concluídas com limitações explícitas. **Próxima release
ainda não aprovada**; pendências e critérios estão nos [Quality Gates](../QUALITY_GATES.md).
