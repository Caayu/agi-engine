// D3D12 Debug Layer + GPU-based validation over the v0.3 renderer paths.
// Diagnostic gate only: never used for performance (GBV changes timing).
// Returns 77 when the debug layer, InfoQueue or GPU-based validation is
// unavailable, so CTest reports a skip instead of a pass.
#include "agi/Engine.hpp"
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace agi;

namespace {

int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "[FAIL] " << __LINE__ << ": " #x "\n"; ++g_failures; } } while (false)

GraphicsDeviceDesc validationDesc(u32 w, u32 h) {
    GraphicsDeviceDesc d{};
    d.nativeWindowHandle = nullptr;
    d.width = w;
    d.height = h;
    d.vsync = false;
    d.enableDebugLayer = true;
    d.enableGpuValidation = true;
    d.enableGpuProfiling = true; // exercise timestamp queries + resolve under validation
    return d;
}

// Reports every ERROR/CORRUPTION and WARNING and fails on errors or dropped messages.
bool report(const char* scenario, const GraphicsDevice& device) {
    const GraphicsDiagnostics diag = device.diagnostics();
    std::cout << "[" << scenario << "] errors=" << diag.errors << " warnings=" << diag.warnings
              << " discarded=" << diag.discarded << '\n';
    // Unique messages with counts (the InfoQueue is cumulative per device).
    std::map<std::string, u32> unique;
    for (const std::string& m : device.diagnosticMessages(true)) ++unique[m];
    for (const auto& [m, n] : unique) std::cout << "    x" << n << " " << m << '\n';
    const bool ok = diag.errors == 0 && diag.discarded == 0;
    if (!ok) ++g_failures;
    return ok;
}

struct Assets {
    std::shared_ptr<Mesh> cube, sphere;
    std::shared_ptr<Texture2D> texA, texB;
};

Assets makeAssets(GraphicsDevice& device) {
    Assets a{};
    a.cube   = Primitives::createCube(device, 1.0f);
    a.sphere = Primitives::createSphere(device, 0.5f, 16, 12);
    a.texA   = Texture2D::createCheckerboard(device, 64, 4, {1, 1, 1, 1}, {0.2f, 0.2f, 0.2f, 1});
    a.texB   = Texture2D::createCheckerboard(device, 64, 8, {0.9f, 0.6f, 0.3f, 1}, {0.3f, 0.2f, 0.1f, 1});
    CHECK(a.cube && a.sphere && a.texA && a.texB);
    return a;
}

void populate(Scene& scene, const Assets& a, usize count, f32 aspect) {
    scene.camera().setPerspective(math::radians(60.0f), aspect, 0.1f, 200.0f);
    scene.camera().setPosition({0.0f, 14.0f, -22.0f});
    scene.camera().lookAt({0.0f, 0.0f, 0.0f});
    scene.directionalLight().castsShadows = true;
    scene.directionalLight().shadowOrthoSize = 40.0f;
    scene.directionalLight().shadowDistance = 50.0f;
    for (usize i = 0; i < count; ++i) {
        Entity& e = *scene.get(scene.createEntity());
        e.mesh = (i % 5u == 0u) ? a.sphere : a.cube;
        e.castsShadow = (i % 7u) != 0u;
        e.material.albedoTexture = (i % 2u == 0u) ? a.texA : a.texB;
        e.transform.position = {static_cast<f32>(i % 20u) * 1.3f - 12.0f, static_cast<f32>(i % 3u) * 0.5f,
                                static_cast<f32>(i / 20u) * 1.3f - 8.0f};
        e.transform.scale = {0.6f, 0.6f + 0.05f * static_cast<f32>(i % 4u), 0.6f};
    }
}

bool frame(GraphicsDevice& device, Renderer& renderer, const Scene& scene) {
    if (!device.beginFrame({0.1f, 0.12f, 0.2f, 1.0f})) return false;
    renderer.renderScene(device, scene);
    return device.endFrame();
}

} // namespace

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    {
        GraphicsDevice probe;
        if (!probe.initialize(validationDesc(64, 64))) {
            std::cout << "UNAVAILABLE: D3D12 device\n";
            return 77;
        }
        const GraphicsDiagnostics d = probe.diagnostics();
        std::cout << "layer=" << d.debugLayer << " infoQueue=" << d.infoQueue << " gpuValidation=" << d.gpuValidation
                  << " warp=" << probe.isWarpAdapter() << " adapter=" << probe.adapterName() << '\n';
        if (!(d.debugLayer && d.infoQueue && d.gpuValidation)) {
            std::cout << "UNAVAILABLE: D3D12 debug layer/InfoQueue/GPU validation; gate remains open\n";
            return 77;
        }
        CHECK(probe.shutdown());
        report("probe", probe);
    }

    // 1. Steady state: shadow + forward with per-object constants shared by both
    //    passes, all frame slots cycling, timestamp queries, readback.
    {
        GraphicsDevice device;
        CHECK(device.initialize(validationDesc(320, 180)));
        Renderer renderer;
        CHECK(renderer.initialize(device));
        const Assets a = makeAssets(device);
        Scene scene;
        populate(scene, a, 300, 320.0f / 180.0f);
        for (int f = 0; f < 12; ++f) {
            scene.camera().setPosition({static_cast<f32>(f) - 6.0f, 14.0f, -22.0f});
            CHECK(frame(device, renderer, scene));
            (void)device.takeCompletedGpuProfiles();
        }
        CHECK(renderer.lastFrameStats().drawCalls == 300u && renderer.lastFrameStats().droppedDraws == 0u);
        std::vector<u32> px;
        u32 w = 0, h = 0;
        CHECK(device.readBackbufferRGBA8(px, w, h));
        CHECK(device.waitIdle());
        (void)device.takeCompletedGpuProfiles();
        report("steady shadow+forward x12", device);
        renderer.shutdown();
        CHECK(device.shutdown());
        report("steady shutdown", device);
    }

    // 2. Upload arena growth (2 KiB initial page, chained pages) and page reuse.
    {
        GraphicsDeviceDesc d = validationDesc(160, 120);
        d.frameUploadArenaBytes = 2048;
        d.maxFrameUploadArenaBytes = 4u * 1024u * 1024u;
        d.allowUploadArenaGrowth = true;
        GraphicsDevice device;
        CHECK(device.initialize(d));
        Renderer renderer;
        CHECK(renderer.initialize(device));
        const Assets a = makeAssets(device);
        Scene scene;
        populate(scene, a, 120, 160.0f / 120.0f);
        for (int f = 0; f < 6; ++f) CHECK(frame(device, renderer, scene));
        CHECK(device.currentUploadArenaStats().pageCount >= 2u);
        CHECK(renderer.lastFrameStats().droppedDraws == 0u);
        CHECK(device.waitIdle());
        report("arena growth + reuse", device);
        renderer.shutdown();
        CHECK(device.shutdown());
    }

    // 3. Capped arena: allocations fail, draws are dropped, no invalid CBV bound.
    {
        GraphicsDeviceDesc d = validationDesc(160, 120);
        d.frameUploadArenaBytes = 1024;
        d.maxFrameUploadArenaBytes = 1024;
        d.allowUploadArenaGrowth = false;
        GraphicsDevice device;
        CHECK(device.initialize(d));
        Renderer renderer;
        CHECK(renderer.initialize(device));
        const Assets a = makeAssets(device);
        Scene scene;
        populate(scene, a, 10, 160.0f / 120.0f);
        for (int f = 0; f < 3; ++f) CHECK(frame(device, renderer, scene));
        CHECK(renderer.lastFrameStats().droppedDraws > 0u);
        CHECK(device.waitIdle());
        report("capped arena drops", device);
        renderer.shutdown();
        CHECK(device.shutdown());
    }

    // 4. Destroy entities and release mesh/texture while a frame is recorded,
    //    then keep rendering (deferred release must wait for the fence).
    {
        GraphicsDevice device;
        CHECK(device.initialize(validationDesc(160, 120)));
        Renderer renderer;
        CHECK(renderer.initialize(device));
        Assets a = makeAssets(device);
        Scene scene;
        populate(scene, a, 40, 160.0f / 120.0f);
        CHECK(frame(device, renderer, scene));
        CHECK(device.beginFrame({0, 0, 0, 1}));
        renderer.renderScene(device, scene);
        while (scene.entityCount() > 20u) scene.destroyEntity(scene.handleAt(0));
        for (Entity& e : scene.entities()) { e.mesh = a.cube; e.material.albedoTexture = a.texA; }
        a.sphere.reset();
        a.texB.reset();
        CHECK(device.endFrame());
        for (int f = 0; f < 4; ++f) CHECK(frame(device, renderer, scene));
        CHECK(device.waitIdle());
        report("mid-frame destruction", device);
        renderer.shutdown();
        CHECK(device.shutdown());
    }

    // 5. Resize between frames, readback after resize.
    {
        GraphicsDevice device;
        CHECK(device.initialize(validationDesc(160, 120)));
        Renderer renderer;
        CHECK(renderer.initialize(device));
        const Assets a = makeAssets(device);
        Scene scene;
        populate(scene, a, 30, 160.0f / 120.0f);
        CHECK(frame(device, renderer, scene));
        CHECK(device.resize(256, 144));
        scene.camera().setAspectRatio(256.0f / 144.0f);
        for (int f = 0; f < 3; ++f) CHECK(frame(device, renderer, scene));
        std::vector<u32> px;
        u32 w = 0, h = 0;
        CHECK(device.readBackbufferRGBA8(px, w, h) && w == 256u && h == 144u);
        CHECK(device.waitIdle());
        report("resize + readback", device);
        renderer.shutdown();
        CHECK(device.shutdown());
    }

    // 6. Renderer shutdown/reinit on a live device, then device reinit.
    {
        GraphicsDevice device;
        CHECK(device.initialize(validationDesc(160, 120)));
        Renderer renderer;
        CHECK(renderer.initialize(device));
        {
            const Assets a = makeAssets(device);
            Scene scene;
            populate(scene, a, 20, 160.0f / 120.0f);
            CHECK(frame(device, renderer, scene));
            renderer.shutdown();
            CHECK(renderer.initialize(device));
            for (int f = 0; f < 3; ++f) CHECK(frame(device, renderer, scene));
            CHECK(device.waitIdle());
        }
        report("renderer reinit", device);
        renderer.shutdown();
        CHECK(device.shutdown());
        CHECK(device.initialize(validationDesc(160, 120)));
        CHECK(renderer.initialize(device));
        const Assets a = makeAssets(device);
        Scene scene;
        populate(scene, a, 20, 160.0f / 120.0f);
        for (int f = 0; f < 3; ++f) CHECK(frame(device, renderer, scene));
        CHECK(device.waitIdle());
        report("device reinit", device);
        renderer.shutdown();
        CHECK(device.shutdown());
    }

    std::cout << "GPU validation failures: " << g_failures << '\n';
    return g_failures ? 1 : 0;
}
