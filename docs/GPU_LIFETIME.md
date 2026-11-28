# Backend DX12 — estados, sincronização e lifetime

Contrato implementado na v0.2.2. APIs do backend e wrappers GPU são usados
pela thread coordenadora; não suportam mutação concorrente.

## Estados e propagação

`Uninitialized → Ready → Failed/Stopped`. Inicialização cria uma nova instância
interna: fences, descriptors, slots, contadores e arenas não atravessam gerações.
`beginFrame`, `endFrame`, `waitIdle`, `resize`, upload e readback retornam falha.
`state()` e `failure()` preservam a primeira operação/HRESULT fatal. Reset de
allocator/lista, Close, Signal, SetEventOnCompletion, espera Win32 e Present têm
checagem. A aplicação interrompe seu loop ao detectar `Failed`.

`GetCompletedValue()==UINT64_MAX` significa device removal, jamais uma fence
normal concluída. Nenhuma submissão, reset/reuso de arena, coleta de timestamps
ou reciclagem normal é permitida após falha. `lastCompletedGpuProfile()` não
retorna um sucesso antigo quando detectar remoção. Signal só avança o valor
aceito e finaliza retirements depois de sucesso. Valores de fence nunca usam
a sentinela máxima. Espera exige WAIT_OBJECT_0 **e** confirmação da fence;
WAIT_FAILED/timeout e falha de SetEvent são propagados. Timeout é 5 segundos.

## Recursos em voo

Wrappers guardam ownership fraco da geração; os COM objects possuem RAII.
Destruição durante gravação atribui uma sentinela pendente, substituída pela
fence da submissão apenas após Signal bem-sucedido. Sem frame aberto, usa-se
a última fence sinalizada. Objetos/slots só são liberados após confirmação
normal válida. Em falha ficam retidos; não são associados à fence anterior.
Uploads/readbacks preservam inclusive os buffers temporários quando submissão
ou espera falha. Uma falha em upload nunca é convertida em sucesso.

Resize rejeita frame aberto e só libera alvos após espera confirmada. Reiniciar
não torna meshes, textures, shadow maps ou renderers antigos utilizáveis na
nova geração; guardas de ownership evitam comandos/handles entre gerações.
O guarda de hot path compara o ID de geração único do `Impl` (nunca reutilizado),
não `weak_ptr::lock()`: o lock por draw custou +78% na submissão de 2000 entidades.
O `weak_ptr` permanece para devolver recursos ao device na destruição.
Recrie os wrappers necessários para o novo backend.

## Teardown terminal

Shutdown abandona gravação não submetida e faz uma sincronização terminal
independente do estado `Ready`. Esse caminho não restaura operação normal.
Uma confirmação real de conclusão ou remoção permite desmontar a geração.
Sem nenhuma das duas, `shutdown()` retorna false e mantém ownership da geração
em quarentena: liberar recursos potencialmente em execução seria inseguro.
A aplicação deve encerrar; não existe recuperação automática de device loss.
Uma nova tentativa explícita pode concluir somente a limpeza terminal. Se a
falha persistir até término, a retenção deliberada dura até encerramento do
processo. Não se apresenta esse caminho como leak-free.

## Diagnóstico e testes

`enableFaultInjection` é opt-in por dispositivo; `injectFailureOnce()` afeta
uma única operação e não muda drivers/hardware. Exercita Reset/Close/frame,
Reset/Close/upload, Signal/SetEvent/Wait, Present, retorno UINT64_MAX e falha
terminal de shutdown. A injeção de Present também funciona offscreen para
validar a transição de estado sem requerer hardware defeituoso.

`enableDebugLayer` e `enableGpuValidation` são explícitos. `diagnostics()`
reporta disponibilidade real e mensagens ERROR/CORRUPTION da InfoQueue.
O teste `agi_gpu_diagnostics` retorna 77 se faltar infraestrutura: **gate aberto**,
mesmo que CTest mostre testes funcionais aprovados. Benchmarks não habilitam
essas opções. Não há certificação DRED/PIX/RGP sem captura correspondente.

A fila de perfis GPU guarda até 256 amostras completas. O consumidor drena
`takeCompletedGpuProfiles()` a cada frame e após `waitIdle()`; overflow descarta
novas amostras com `droppedGpuProfileCount()`. O perfil sempre conserva o ID da
submissão original. O benchmark filtra o intervalo medido, exclui warmup e
contabiliza esperadas/coletadas/ausentes antes da agregação final.
