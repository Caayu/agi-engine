#include "PhysicsDemoApp.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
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
        "agi_physics_demo [opcoes]\n"
        "  --cells N          celulas de terreno por lado (40 m cada; padrao 8)\n"
        "  --props N          props estaticos por celula comum (vilas: 4x; padrao 110)\n"
        "  --dynamic N        corpos dinamicos iniciais (padrao 800)\n"
        "  --stress-batch N   corpos por tecla N (padrao 1000)\n"
        "  --brute            iniciar com a broadphase O(N^2) de referencia\n"
        "  --no-vsync         desativar VSync\n"
        "Exemplo de estresse: agi_physics_demo --cells 16 --props 150 --dynamic 4000");
}

} // namespace

int main(int argc, char** argv) {
    agi::physics_demo::DemoOptions options{};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        auto value = [&](agi::u32& out) {
            if (i + 1 >= argc || !parseU32(argv[i + 1], out)) {
                std::fprintf(stderr, "valor invalido para %s\n", argv[i]);
                return false;
            }
            ++i;
            return true;
        };
        bool ok = true;
        if (arg == "--cells") ok = value(options.cells);
        else if (arg == "--props") ok = value(options.propsPerCell);
        else if (arg == "--dynamic") ok = value(options.dynamicBodies);
        else if (arg == "--stress-batch") ok = value(options.stressBatch);
        else if (arg == "--brute") options.bruteForce = true;
        else if (arg == "--no-vsync") options.vsync = false;
        else if (arg == "--headless-steps") ok = value(options.headlessSteps);
        else if (arg == "--help" || arg == "-h") { printUsage(); return 0; }
        else { std::fprintf(stderr, "opcao desconhecida: %s\n", argv[i]); ok = false; }
        if (!ok) { printUsage(); return 2; }
    }
    options.cells = std::clamp(options.cells, 1u, 64u);

    agi::physics_demo::PhysicsDemoApp app{options};
    return app.run();
}
