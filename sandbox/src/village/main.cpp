#include "VillageApp.hpp"
#include <charconv>
#include <cstdio>
#include <string_view>

namespace {

bool parseU32(const char* text, agi::u32& out) {
    const std::string_view s{text};
    agi::u32 value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc{} || ptr != s.data() + s.size()) return false;
    out = value;
    return true;
}

void printUsage() {
    std::puts(
        "agi_village [opcoes]\n"
        "  --perf-csv PREFIX    exportar instrumentos existentes em PREFIX.{frames,gpu,memory}.csv\n"
        "  --perf-scenario NOME walk, magic (elements-e), physics (gravity), menus, gravity (bancada de gravidade); tempo real\n"
        "  --perf-seconds N     duracao do roteiro (3 a 60, padrao 8); warmup separado na analise\n"
        "  --scene ARQ          carregar arquivo de cenario .scene customizado\n"
        "  --third-person       comecar em terceira pessoa (padrao: primeira pessoa)\n"
        "  --character ARQ      personagem animado (GLB com pele e clipes; padrao: assets/characters/villager.glb)\n"
        "  --character-actions ARQ  acoes do personagem (manifesto .actions; padrao: o .actions ao lado do GLB)\n"
        "  --hand-camera AZ DIST    diagnostico: desenhar da camera que olha a mao direita (graus a partir da mira, metros)\n"
        "  --no-character       sem personagem animado: o jogador volta a ser a capsula\n"
        "  --no-motion-showcase sem a vitrine de personagens animados na estrada de chegada\n"
        "  --cpu-skinning       deformar na CPU (referencia escalar) em vez do compute shader\n"
        "  --d3d12-validation   Debug Layer e validacao de GPU do D3D12 (diagnostico, nunca medicao)\n"
        "  --capture-every N    com --screenshot ARQ: gravar tambem ARQ_NNNNN.bmp a cada N frames (gravacao)\n"
        "  --no-vsync           desativar VSync\n"
        "  --smoke-frames N     executar N frames roteirizados pelo vilarejo e sair\n"
        "  --screenshot ARQ     com --smoke-frames: gravar o ultimo frame em ARQ (BMP)\n"
        "  --pose X Y Z YAW PITCH   com --smoke-frames: vista pausada desse ponto (graus)\n"
        "  --arcana-demo NOME   com --smoke-frames: roteiro de Arcana pelo caminho real de input, ate o fim dele\n"
        "                       (telekinesis, gravity, combat, slash, enhance, nullify, reflect, absorb)\n"
        "  --demo-time S        com --arcana-demo: parar (e capturar) aos S segundos simulados\n"
        "  --collision-debug    comecar com a visualizacao de colisores (F3) ligada\n"
        "  --reload-check N     recarregar o cenario N vezes ao iniciar e conferir corpos e entidades\n"
        "  --progression-file ARQ   onde as teclas , e . salvam e carregam a progressao (padrao: build/saves/)\n"
        "  --resolution W H    tamanho da janela\n"
        "  --ui-page NOME      captura: magic, gravity, favorites, equipment, inventory, armor, legacy, lab, pause (menu aberto);\n"
        "                      absorber, hud, progress (roteiro curto pelo proprio jogo)\n"
        "  --ui-scale N        escala (0.85 a 1.25; ajustada para caber na tela)\n"
        "  --ui-config ARQ     preferencias de favoritos, atalhos e escala\n"
        "Controles: WASD, mouse, Espaco, Shift, Ctrl, V (camera), E (interagir / arremessar).\n"
        "M magia | Q favoritos | X armas | 1-8 atalhos | F conjurar | R encerrar.\n"
        "Mouse esquerdo: ataque; direito: defesa; meio: ataque forte. Roda/setas: telecinese.\n"
        "Esc pausa/voltar | F1 diagnostico | F10 laboratorio (teleportes, recursos, perfis, saves).\n"
        "Menus: clique/Enter equipar, F favorito, 1-8 associar, setas/roda navegar.\n"
        "--arcana-demo habilita explicitamente os bindings legados dos roteiros existentes.");
}

} // namespace

int main(int argc, char** argv) {
    agi::village::VillageOptions options{};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--perf-csv" && i+1<argc) {
            options.perfCsv=argv[++i];
        } else if (arg == "--perf-scenario" && i+1<argc) {
            options.perfScenario=argv[++i];
        } else if (arg == "--perf-seconds" && i+1<argc && parseU32(argv[i+1],options.perfSeconds)) {
            ++i;
        } else if (arg == "--ui-check") {
            options.uiCheck=true; options.smokeFrames=1800; options.vsync=false; // 270 until v0.6.5; then the collision bench, the blade bench (to 990) and the gravity bench
        } else if (arg == "--resolution" && i+2<argc && parseU32(argv[i+1],options.width) && parseU32(argv[i+2],options.height)) {
            i+=2;
            if (options.width<640 || options.height<480 || options.width>7680 || options.height>4320) return 2;
        } else if (arg == "--ui-page" && i+1<argc) {
            options.uiPage=argv[++i];
        } else if (arg == "--ui-config" && i+1<argc) {
            options.uiConfigPath=argv[++i];
        } else if (arg == "--ui-scale" && i+1<argc) {
            const std::string_view value{argv[++i]};
            if (std::from_chars(value.data(),value.data()+value.size(),options.uiScale).ec!=std::errc{}) return 2;
        } else if (arg == "--scene" && i + 1 < argc) {
            options.scenePath = argv[++i];
        } else if (arg == "--character" && i + 1 < argc) {
            options.characterPath = argv[++i];
        } else if (arg == "--character-actions" && i + 1 < argc) {
            options.characterActions = argv[++i];
        } else if (arg == "--hand-camera" && i + 2 < argc) {
            options.handCamera         = true;
            options.handCameraAzimuth  = static_cast<float>(std::atof(argv[++i]));
            options.handCameraDistance = static_cast<float>(std::atof(argv[++i]));
        } else if (arg == "--no-character") {
            options.animatedCharacter = false;
        } else if (arg == "--no-motion-showcase") {
            options.motionShowcase = false;
        } else if (arg == "--capture-every" && i + 1 < argc && parseU32(argv[i + 1], options.captureEvery)) {
            ++i;
        } else if (arg == "--d3d12-validation") {
            options.d3d12Validation = true;
        } else if (arg == "--cpu-skinning") {
            options.cpuSkinning = true;
        } else if (arg == "--third-person") {
            options.thirdPerson = true;
        } else if (arg == "--collision-debug") {
            options.collisionDebug = true;
        } else if (arg == "--reload-check" && i + 1 < argc && parseU32(argv[i + 1], options.reloadChecks)) {
            ++i;
        } else if (arg == "--no-vsync") {
            options.vsync = false;
        } else if (arg == "--smoke-frames" && i + 1 < argc && parseU32(argv[i + 1], options.smokeFrames)) {
            ++i;
        } else if (arg == "--screenshot" && i + 1 < argc) {
            options.screenshotPath = argv[++i];
        } else if (arg == "--progression-file" && i + 1 < argc) {
            options.progressionPath = argv[++i];
        } else if (arg == "--arcana-demo" && i + 1 < argc) {
            options.arcanaDemo = argv[++i];
        } else if (arg == "--demo-time" && i + 1 < argc) {
            const std::string_view s{argv[++i]};
            if (std::from_chars(s.data(), s.data() + s.size(), options.demoEndTime).ec != std::errc{}) {
                printUsage();
                return 2;
            }
        } else if (arg == "--script" && i + 1 < argc) {
            options.scriptPath = argv[++i];
        } else if (arg == "--probe-log" && i + 1 < argc) {
            options.probeLog = argv[++i];
        } else if (arg == "--tick-log" && i + 1 < argc) {
            options.tickLog = argv[++i];
        } else if (arg == "--pose" && i + 5 < argc) {
            float v[5]{};
            bool ok = true;
            for (int k = 0; k < 5; ++k) {
                const std::string_view s{argv[i + 1 + k]};
                ok &= std::from_chars(s.data(), s.data() + s.size(), v[k]).ec == std::errc{};
            }
            if (!ok) {
                printUsage();
                return 2;
            }
            options.hasPose          = true;
            options.posePosition     = {v[0], v[1], v[2]};
            options.poseYawDegrees   = v[3];
            options.posePitchDegrees = v[4];
            i += 5;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else {
            std::fprintf(stderr, "opcao invalida: %s\n", argv[i]);
            printUsage();
            return 2;
        }
    }
    if (!options.perfCsv.empty()) {
        if (options.perfSeconds<3 || options.perfSeconds>60 || options.uiCheck || options.hasPose ||
            !options.uiPage.empty() || !options.arcanaDemo.empty() ||
            (options.perfScenario!="walk" && options.perfScenario!="magic" && options.perfScenario!="physics" && options.perfScenario!="menus" &&
             options.perfScenario!="gravity")) return 2;
        options.smokeFrames=1000000; // safety ceiling; elapsed wall time normally stops capture
        if (options.perfScenario=="magic" || options.perfScenario=="physics") {
            options.arcanaDemo=options.perfScenario=="physics" ? "gravity" : "elements-e";
            options.demoEndTime=static_cast<float>(options.perfSeconds)+10.f;
        }
    }
    agi::village::VillageApp app{options};
    const int result=app.run();
    return result!=0 ? result : app.uiCheckFailed() ? 1 : 0;
}
