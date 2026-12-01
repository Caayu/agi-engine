// Evidence tool (not part of the suite): renders the render.offscreen_frame_1500
// scene layout once and writes RGBA8 pixels + draw counts. Built against v0.2.2
// (worktree) and v0.3.0 to compare images.
#include "agi/Engine.hpp"
#include <cmath>
#include <cstdio>
#include <format>
#include <random>
using namespace agi;
static Entity& spawn(Scene& s) {
#ifdef AGI_V030
    return *s.get(s.createEntity());
#else
    return s.createEntity("");
#endif
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    GraphicsDevice device{};
    GraphicsDeviceDesc d{};
    d.nativeWindowHandle = nullptr; d.width = 1280; d.height = 720; d.vsync = false;
    d.frameUploadArenaBytes = 512u * 1024u; d.maxFrameUploadArenaBytes = 64u * 1024u * 1024u; d.allowUploadArenaGrowth = true;
    if (!device.initialize(d)) return 3;
    Renderer renderer{};
    if (!renderer.initialize(device)) return 4;
    auto cube = Primitives::createCube(device, 1.0f);
    auto sphere = Primitives::createSphere(device, 0.5f, 16, 12);
    auto texA = Texture2D::createCheckerboard(device, 256, 8, {0.85f, 0.88f, 0.92f, 1.0f}, {0.35f, 0.38f, 0.44f, 1.0f});
    auto texB = Texture2D::createCheckerboard(device, 256, 4, {0.92f, 0.72f, 0.45f, 1.0f}, {0.52f, 0.38f, 0.22f, 1.0f});
    Scene scene{};
    scene.camera().setPerspective(math::radians(60.0f), 1280.0f / 720.0f, 0.1f, 220.0f);
    scene.camera().setPosition({0.0f, 18.0f, -28.0f});
    scene.camera().lookAt({0.0f, 0.0f, 0.0f});
    scene.directionalLight().castsShadows = true;
    scene.directionalLight().shadowOrthoSize = 44.0f;
    scene.directionalLight().shadowDistance = 55.0f;
    std::mt19937_64 rng(0xA61E0200ULL ^ 0x702ULL);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi), col(0.35f, 1.0f), scl(0.4f, 1.6f);
    const usize n = 1500, side = 39;
    for (usize i = 0; i < n; ++i) {
        Entity& e = spawn(scene);
        e.mesh = (i % 5u == 0u) ? sphere : cube;
        e.transform.position = {static_cast<f32>(i % side) * 1.25f - 24.4f, static_cast<f32>(i % 4u) * 0.45f, static_cast<f32>(i / side) * 1.25f - 24.4f};
        e.transform.rotation = math::Quat::fromEuler(ang(rng), ang(rng), ang(rng));
        e.transform.scale = {scl(rng), scl(rng), scl(rng)}; // non-uniform: exercises the normal matrix
        e.material.albedoTexture = (i % 2u == 0u) ? texA : texB;
        e.material.baseColor = {col(rng), col(rng), col(rng), 1.0f};
    }
    device.beginFrame({0.1f, 0.14f, 0.22f, 1.0f});
    renderer.renderScene(device, scene);
    device.endFrame();
    const RenderStats st = renderer.lastFrameStats();
    std::vector<u32> px; u32 w = 0, h = 0;
    if (!device.readBackbufferRGBA8(px, w, h)) return 5;
    FILE* f = std::fopen(argv[1], "wb");
    std::fwrite(px.data(), 4, px.size(), f); std::fclose(f);
    std::printf("w=%u h=%u draws=%u shadow=%u tris=%u\n", w, h, st.drawCalls, st.shadowDrawCalls, st.trianglesSubmitted);
    device.waitIdle();
    return 0;
}
