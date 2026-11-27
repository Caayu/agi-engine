# AGI Engine — Advanced Graphics & Interaction

**AGI** (**Advanced Graphics & Interaction**) é uma engine 3D modular escrita em **C++20 moderno** para Windows (**Win32 + Direct3D 12 + Motor de Física de Corpos Rígidos 3D**), sem dependências externas obrigatórias (compila diretamente com CMake + MSVC + Windows SDK).

## Arquitetura & Sistemas Principais

- **Backend Explícito Direct3D 12 (`agi::renderer`)**:
  - `IDXGISwapChain3` Flip-Model (`DXGI_SWAP_EFFECT_FLIP_DISCARD`), múltiplos `ID3D12CommandAllocator` *per-frame-in-flight* e sincronização CPU-GPU via `ID3D12Fence`.
  - `ID3D12RootSignature` unificada com **Root CBVs**, Descriptor Tables `SHADER_VISIBLE` e *Static Samplers* (Anisotrópico 8x + Comparison PCF).
  - *Persistently Mapped Upload Arenas* alinhadas em `256` bytes e recursos de malha/textura/sombras em VRAM (`D3D12_HEAP_TYPE_DEFAULT`) com transições explícitas via `D3D12_RESOURCE_BARRIER`.
  - **2-Pass Forward Lighting**: Shadow Mapping `2048x2048` (`D32_FLOAT`) com filtro PCF 3x3 + Iluminação Linear (Ambiente Hemisférico + Sol Direcional + Luz Pontual Orbital) + Neblina + **ACES Filmic Tone Mapping**.
- **Motor de Física 3D, Colisões Exatas & Materiais Físicos (`agi::physics`)**:
  - **Detecção Narrowphase 3D Completa**:
    - **OBB vs OBB**: *Separating Axis Theorem* (15 eixos) + recorte poligonal **Sutherland-Hodgman** gerando *manifolds* de até **4 pontos de contato** para empilhamento estável + contatos exatos *Edge-Edge* em 3D.
    - **Esfera vs OBB** (incluindo tratamento analítico de penetração profunda), **Esfera vs Esfera** e **Raycasting 3D** analítico (Kay-Kajiya OBB & Esfera).
  - **Solver Sequential Impulse (6-DOF Linear + Angular)**:
    - Tensores de inércia 3x3 em espaço de mundo ($\mathbf{I}_{\text{world}}^{-1} = \mathbf{R}\mathbf{I}_{\text{local}}^{-1}\mathbf{R}^T$) e integração por Quaternions.
    - **Warm-Starting** com cache persistente de impulsos, **Cone de Atrito de Coulomb Estático e Dinâmico** em base tangente 2D, correção posicional **Split-Impulse NGS** (zero injeção de energia fantasma), **Sleeping** automático de pilhas em repouso e **CCD adaptativo** (*Continuous Collision Detection* por sub-passos para evitar *tunneling* em altas velocidades).

## Sistema de Materiais Físicos (`PhysicsMaterial`)

Cada corpo possui propriedades físicas reais e regras de combinação inspiradas no NVIDIA PhysX (`CombineMode`: `Average < Minimum < Multiply < Maximum`):

| Tecla | Material | Densidade ($\text{kg/m}^3$) | Restituição ($e$) | Atrito Estático ($\mu_s$) | Atrito Dinâmico ($\mu_d$) | Comportamento |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| **`1`** | **Borracha** | `1100` | `0.85` (`Max`) | `1.05` | `0.85` | Quica alto diversas vezes e trava firme em rampas inclinadas |
| **`2`** | **Metal** | `7850` | `0.24` (`Avg`) | `0.26` | `0.18` | Muito pesado (~8x madeira), impacto seco, atropela pilhas leves |
| **`3`** | **Madeira** | `650` | `0.52` (`Avg`) | `0.52` | `0.38` | Leve, ótimo para caixas empilhadas e arremessos |
| **`4`** | **Gelo** | `917` | `0.08` (`Min`) | `0.03` (`Min`) | `0.015` | Ultra-escorregadio; desliza em rampas e faz outros materiais derraparem |
| **`5`** | **Concreto** | `2400` | `0.20` (`Avg`) | `0.68` | `0.52` | Pesado, aderência rugosa e baixa elasticidade |

## Como Compilar e Executar

```powershell
# 1. Configurar o projeto
cmake -B build -G "Visual Studio 17 2022" -A x64

# 2. Compilar em modo Release
cmake --build build --config Release

# 3. Rodar a suíte de testes (Matemática, Física de Materiais, Pilhas, CCD e Render D3D12)
ctest --test-dir build -C Release --output-on-failure

# 4. Executar o laboratório 3D interativo
.\build\sandbox\Release\agi_sandbox.exe
```

## Controles no Sandbox (`agi_sandbox`)

| Entrada | Ação |
| :--- | :--- |
| **`1` / `2` / `3` / `4` / `5`** | Troca em tempo real o **Material** do cubo do jogador e dos disparos (**Borracha, Metal, Madeira, Gelo, Concreto**) |
| **`W` / `A` / `S` / `D`** | Move o cubo aplicando forças físicas reais (tração varia conforme o material e o piso!) |
| **`Left Shift`** | Corre / aumenta a velocidade de disparo (ativa substeps CCD) |
| **`Espaço`** | Aplica impulso vertical de pulo (funciona no chão, na rampa de 20° e sobre caixas) |
| **`Q` / `E`** | Aplica torque de rotação no cubo |
| **`Clique Esquerdo`** ou **`V`** | Dispara uma **Esfera** física do material selecionado na direção da câmera |
| **`C`** | Dispara um **Cubo (OBB)** físico do material selecionado na direção da câmera |
| **`T`** | Solta uma fileira comparativa (**Borracha, Madeira, Metal, Gelo**) sobre a rampa inclinada |
| **`Botão Direito + Mouse`** (ou **`I/J/K/L`**) | Orbita a câmera ao redor do cubo (`Scroll` para Zoom) |
| **`Setas`** | Gira o Sol em tempo real |
| **`F` / `G`** | Pausa luz pontual (`F`) / Alterna sombras PCF (`G`) |
| **`Home` / `Backspace`** | Reconstrói toda a arena e a pirâmide de caixas |
| **`Esc`** | Fecha a aplicação |
