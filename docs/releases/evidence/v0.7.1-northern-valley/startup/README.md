# Inicialização do Northern Valley — diagnóstico, correção e medidas

2026-12-01, branch `feat/first-playable-living-village`, commits `6b5e16d`..`f042050` sobre
`1d12368`. Máquina: Ryzen 7 5800X (16 threads), 32 GB, Radeon RX 7700 XT, Windows 11,
preset `dev` (Release). Sintoma do playtest: o jogo levava quase um minuto para abrir e a
janela ficava sem responder.

## Método

- **Instrumento:** `StartupTrace` (`engine/include/agi/core/StartupTrace.hpp`), sempre ligado.
  Fases somadas onde acontecem (aninhadas; nas threads de decodificação somam tempo de CPU
  de todas as threads) e marcas em segundos desde a criação do processo (o caminho crítico).
  O `agi_village` imprime linhas `STARTUP` depois do primeiro quadro jogável.
- **"Antes" com fases:** o commit da instrumentação sozinho (`6b5e16d`, nenhum outro código
  mudado). **"Antes" sem instrumento:** o executável de `1d12368`.
- **Execuções:** `agi_village --smoke-frames 30` a partir da raiz da worktree (mesmos assets e
  shaders para os três executáveis), intercaladas. "Primeiro quadro jogável" = quadro
  apresentado depois do primeiro tick fixo que roda o input do jogador.
- **Carga da máquina:** durante parte da sessão um job do AGI Forge (`build_ulfar.py`, 18
  processos Python, depois Blender com ~10 núcleos) ocupava a máquina e a memória. Cada tabela
  diz em que condição foi medida. Não matei esses processos.

## Causa raiz

1. **A mesma imagem decodificada por modelo.** Os 482 modelos do vale nomeiam 26 arquivos de
   imagem (cada maciço de árvores nomeia as mesmas cascas e agulhas). `loadGltfModelData`
   decodificava cada arquivo de novo para cada modelo, e só depois o `AssetCache` procurava a
   textura pelo caminho: **947 decodificações para 170 texturas, 17,5 s de 22,8 s**, 996 MB
   lidos do disco e **8,1 GB de memória privada** (cada modelo guardava os pixels).
2. **Malhas uma a uma.** 992 malhas, quatro recursos *committed* cada (vértice, índice e dois
   de staging, ~0,7 ms cada) e uma espera de fence: **3,2 s**; as esperas eram só 0,2 s.
3. **Nenhuma mensagem da janela durante a carga** (`onInit` inteiro sem bombear mensagens).
4. Com a máquina ocupada, os 8 GB viram paginação: o mesmo executável levou de 37 a 130 s
   (tabela abaixo). É o "quase um minuto" do playtest.

O que **não** era causa (medido): compilação de shaders (0,3 s), criação de PSOs (2 ms),
esperas de fence (0,2 s), parse do `.scene` (0,1 s), terreno (0,16 s), colisores (13 ms),
broadphase (7 ms), entidades (1 ms), áudio (0,1 s).

## Etapas antes e depois (vale, Release)

Antes: `6b5e16d` (só instrumento), máquina sem o job do Forge, 00h4x. Depois: `f042050`, a
terceira das cinco execuções da tabela de totais (2,874 s; a mediana é 2,854 s).

| Marca (s desde o processo) | Antes | Depois |
| --- | ---: | ---: |
| janela criada | 0,057 | 0,383 ¹ |
| dispositivo D3D12 pronto | 0,253 | 0,644 |
| renderer pronto (shaders, PSOs, sombra) | 0,558 | 0,896 |
| cenário lido | 0,721 | 1,073 |
| cenário instanciado (modelos, uploads, corpos, entidades) | 22,539 | 2,654 |
| bancadas, regras, conversas, áudio | 22,753 | 2,844 |
| primeiro quadro apresentado | 22,758 | 2,850 |
| **primeiro quadro jogável** | **22,765** | **2,874** |

¹ Depois, o processo levou 0,35 s até `main` nessa execução (máquina ocupada); de "janela
criada" a "jogável" foram 22,71 s antes e 2,49 s depois.

| Fase (soma) | Antes | Depois |
| --- | ---: | ---: |
| leitura de arquivos | 190 ms, 996 MB, 1.750 leituras | 168 ms, 64 MB, 980 leituras |
| decodificação de imagens | 17.471 ms, 947 | 1.342 ms de CPU em threads, 177 |
| modelos na CPU (inclui leitura e decodificação) | 18.106 ms | 953 ms de CPU em threads |
| geração de mips | 318 ms | 340 ms |
| upload de malhas | 3.228 ms, 992 | 45 ms, 14 lotes |
| upload de texturas | 1.025 ms, 170 | 824 ms, 170 |
| espera de fence nos uploads | 184 ms, 1.162 | 60 ms, 184 |
| compilação de shaders | 301 ms | 353 ms de CPU (4 threads) |
| dispositivo D3D12 | 196 ms | 261 ms |
| terreno / colisores / broadphase | 157 / 15 / 8 ms | 172 / 13 / 7 ms |
| áudio | 111 ms | 83 ms |
| **memória privada após carregar** | **8.064 MB** | **1.020 MB** |
| pico do working set | 7.583 MB | 589 MB |

## Tempo total

| Execução | Antes | Depois |
| --- | ---: | ---: |
| Vale, máquina livre, total da execução `--smoke-frames 2` (`1d12368`) | 27,4 e 27,5 s | — |
| Vale, máquina livre, primeiro quadro jogável (5 execuções) | 22,8 s (instrumento) | mediana **2,85 s** (2,79 a 2,89); 2,37 s numa execução anterior com a máquina mais livre |
| Vale, máquina ocupada (Forge + Blender), 5 rodadas intercaladas, total | 37 a 84 s (mediana 68) | 4,0 a 15,3 s (mediana 5,3) |
| Vale, máquina ocupada, primeiro quadro jogável | 24 a 115 s (mediana 67) | 3,0 a 4,6 s (mediana 4,1) |
| `--lab`, 3 rodadas intercaladas (máquina com ruído), primeiro quadro jogável | 5,4 a 7,4 s | 2,5 a 4,2 s |
| `--lab`, memória privada | 1.655 MB | 1.312 MB |

Primeira execução contra as seguintes: a primeira depois do build de `1d12368` levou 33,6 s
contra 27,4 s das seguintes (exe e DLLs frios); a primeira do build novo 2,83 s contra 2,78 s.
Um arranque com cache de disco frio (depois de reiniciar) **não foi medido**: limpar a
*standby list* exige administrador. Extrapolação, não medida: o novo arranque lê 64 MB
(o antigo, 996 MB); num SSD isso é uma fração de segundo.

## Responsividade da janela

Sonda externa (`WM_NULL` por `SendMessageTimeout` a cada 20 ms, limite de 1 s; `IsHungAppWindow`):

| | Antes (`1d12368`, máquina ocupada) | Depois |
| --- | --- | --- |
| amostras em que o Windows marcou a janela como travada | 4.157 de 4.498 | 0 |
| maior espera de uma mensagem durante a carga | > 1 s, repetidamente | ≤ ~0,3 s |
| maior espera em toda a abertura | > 1 s | 0,57 a 0,69 s, antes do `onInit` (dispositivo e shaders) |

A tela de carga ([captura](tela_de_carga.png)) mostra as etapas reais, a que roda e os
segundos desde o início da carga; sem porcentagem. Nada do jogo roda antes do fim da carga.

## Sem regressão visual

Sete poses das capturas do vale (`n01`, `n03`, `n04`, `n05`, `n07`, `n09`, `n11`,
`--smoke-frames 40 --pose ... --resolution 1280 720`) pelos executáveis de `1d12368` e da
correção: **0 pixels diferentes** em 230.400 amostrados por pose (um a cada dois em x e y).

## `agi_world_integration_tests` em Debug (timeout de 300 s)

O teste carrega o vilarejo de bancadas 45 vezes (cada cenário um harness) e lê a geometria dos
modelos por `VisualWorld`, pelo `archetype_model_hull` do `.scene` e pelas caixas ajustadas de
`instantiatePhysicsOnly`. Esses leitores só querem geometria, mas decodificavam todas as
imagens. Em Debug o stb_image roda sem otimização:

| Debug, isolado | Antes | Depois |
| --- | ---: | ---: |
| tempo do teste | 313,6 s (com o Forge ocupando a máquina) | 109,5 s (o Forge terminou durante esta execução) |
| decodificações de imagem | 9.315 (200 s) | 0 |
| lido do disco | 2,4 GB | 1,5 GB |

As duas execuções não estão nas mesmas condições: a comparação válida é a das fases, não a do
tempo total. Não há regressão de código: o teste ficou caro quando o First Playable vestiu o
vilarejo com fotografias CC0 (texturas de 1K e 2K), e qualquer contenção de CPU (CTest com 8
processos, outros jobs) o empurrava para além dos 300 s. O timeout não foi alterado.
Na suíte Debug inteira em paralelo (CTest, 8 processos) depois da correção: **59/59**, o teste
em **93,4 s**. Release 59/59.

## Repetir

```powershell
.\tools\agi.ps1 -Target agi_village
.\build\dev\sandbox\agi_village.exe --smoke-frames 30 | Select-String STARTUP
```
