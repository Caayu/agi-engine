#include "PlaygroundApp.hpp"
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
        "agi_playground [opcoes]\n"
        "  --third-person       comecar em terceira pessoa\n"
        "  --no-vsync           desativar VSync\n"
        "  --smoke-frames N     executar N frames com entrada roteirizada e sair (validacao automatica)\n"
        "  --screenshot ARQ     com --smoke-frames: gravar o ultimo frame em ARQ (BMP)\n"
        "  --pose X Y Z YAW PITCH   com --smoke-frames: vista pausada desse ponto (graus), sem roteiro\n"
        "Controles: WASD, mouse, Espaco, Shift, Ctrl/C, V (camera), F1 (painel com a lista completa).");
}

} // namespace

int main(int argc, char** argv) {
    agi::playground::PlaygroundOptions options{};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--third-person") {
            options.thirdPerson = true;
        } else if (arg == "--no-vsync") {
            options.vsync = false;
        } else if (arg == "--smoke-frames" && i + 1 < argc && parseU32(argv[i + 1], options.smokeFrames)) {
            ++i;
        } else if (arg == "--screenshot" && i + 1 < argc) {
            options.screenshotPath = argv[++i];
        } else if (arg == "--pose" && i + 5 < argc) {
            // x y z yaw pitch (degrees): a paused view for inspection shots.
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
    agi::playground::PlaygroundApp app{options};
    return app.run();
}
