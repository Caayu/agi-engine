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
        "  --scene ARQ          carregar arquivo de cenario .scene customizado\n"
        "  --third-person       comecar em terceira pessoa (padrao: primeira pessoa)\n"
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
        "Controles: WASD, mouse, Espaco, Shift, Ctrl/C, V (1a/3a pessoa), E (empurrar),\n"
        "           6-9 (teleporte pontos do vilarejo; 9 = area de Arcana), F5/Backspace (recarregar .scene),\n"
        "           F1 (ajuda), F3 (colisores fisicos: mira e bloqueio identificados), F6 (limite de FPS).\n"
        "Espada:    clique esq. (ataque leve), botao do meio ou 4 (ataque forte), clique dir. (defesa),\n"
        "           X (trocar espada: aco, anulacao, reflexao, absorcao).\n"
        "Arcana:    Tab (habilidade), Z (tipo de campo), F (conjurar; telecinese: pegar/soltar), H (encerrar),\n"
        "           roda/setas/E (distancia, giro e arremesso do objeto seguro), 0 (reiniciar a experimentacao).\n"
        "Progressao: U (estacoes, a leste do Circulo), J (usar a estacao na mira), O (perfil: bancada, iniciante,\n"
        "           experiente), virgula (salvar a progressao), ponto (carregar). Roteiros: --arcana-demo progress-a .. progress-g.");
}

} // namespace

int main(int argc, char** argv) {
    agi::village::VillageOptions options{};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--scene" && i + 1 < argc) {
            options.scenePath = argv[++i];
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
    agi::village::VillageApp app{options};
    return app.run();
}
