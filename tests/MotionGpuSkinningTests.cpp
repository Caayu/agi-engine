// AGI Motion — GPU skinning against the scalar CPU reference, on a headless
// D3D12 device with the Debug Layer and GPU-based validation when available.
// Parity per vertex, frames in flight, instance and asset destruction while
// frames are in flight, rejected inconsistent draws, both passes fed by the
// same deformed vertices, no allocation per frame (profiling builds), and the
// embedded copy of the kernel equal to shaders/Skinning.hlsl.
#include "agi/Engine.hpp"
#include "agi/assets/GltfSkinnedModel.hpp"
#include "agi/core/MemoryStats.hpp"
#include "agi/motion/Skinning.hpp"
#include "agi/renderer/SkinnedMesh.hpp"
#include "../engine/src/renderer/BuiltinShaders.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace agi;
using math::Affine3x4;
using math::Vec3;

namespace {
int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "[FAIL] " << __LINE__ << ": " #x "\n"; ++g_failures; } } while (false)

const std::filesystem::path kRoot{AGI_SOURCE_ROOT};

struct Character {
    const SkinnedModelData* data{nullptr};
    std::unique_ptr<motion::Pose> pose;
    std::vector<Affine3x4> palette;
    motion::SkinBounds bounds;
    bool sample(f32 t) {
        const motion::Skeleton& sk = *data->skeleton;
        if (data->clips[0].clip.sample(sk, *pose, t, motion::TimeMode::Loop) != motion::SampleError::None) return false;
        if (!pose->evaluate(sk)) return false;
        return motion::buildSkinningPalette(sk, *pose, data->skeletonRoot, data->inverseBind, palette, data->jointBounds,
                                            &bounds);
    }
};

Character makeCharacter(const SkinnedModelData& d) {
    Character c;
    c.data = &d;
    c.pose = std::make_unique<motion::Pose>(*d.skeleton);
    c.palette.resize(d.skeleton->size());
    return c;
}

std::vector<SkinnedMeshRange> ranges(const SkinnedModelData& d) {
    std::vector<SkinnedMeshRange> r;
    for (const SkinnedSubmesh& s : d.submeshes) r.push_back({s.firstIndex, s.indexCount});
    return r;
}

SkinnedDraw drawOf(const SkinnedMesh& mesh, SkinnedMeshInstance* inst, const Character& c, SkinningPath path,
                   const Transform& t = {}) {
    SkinnedDraw d{};
    d.mesh = &mesh;
    d.instance = inst;
    d.palette = c.palette;
    d.cpuBindVertices = c.data->vertices;
    d.cpuInfluences = c.data->influences;
    d.transform = t;
    d.modelBounds = AABB{c.bounds.min, c.bounds.max};
    d.path = path;
    return d;
}

struct Diff { f32 position{0}; f32 normal{0}; bool sameAttributes{true}; };

Diff compare(const SkinnedModelData& d, std::span<const Affine3x4> palette, const std::vector<Vertex>& gpu) {
    Diff diff;
    if (gpu.size() != d.vertices.size()) { diff.position = std::numeric_limits<f32>::infinity(); return diff; }
    for (usize v = 0; v < gpu.size(); ++v) {
        Vec3 p, n;
        motion::skinVertex(d.vertices[v].position, d.vertices[v].normal, d.influences[v], palette, p, n);
        diff.position = std::max(diff.position, (gpu[v].position - p).length());
        diff.normal = std::max(diff.normal, (gpu[v].normal - n).length());
        diff.sameAttributes = diff.sameAttributes && gpu[v].uv.x == d.vertices[v].uv.x &&
                              gpu[v].uv.y == d.vertices[v].uv.y && gpu[v].color.w == d.vertices[v].color.w;
    }
    return diff;
}

std::string normalised(std::string s) {
    std::string out;
    for (const char c : s) if (c != '\r') out += c;
    while (!out.empty() && (out.front() == '\n')) out.erase(out.begin());
    return out;
}

} // namespace

int main() {
    // 0. The embedded kernel is the file, byte for byte (line endings aside).
    {
        std::ifstream f(kRoot / "shaders" / "Skinning.hlsl", std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        CHECK(normalised(ss.str()) == normalised(std::string(shaders::kSkinningHlsl)));
    }

    SkinnedModelData cesium, figure;
    std::string err;
    CHECK(loadGltfSkinnedModel(kRoot / "assets" / "characters" / "cesium_man.glb", cesium, &err));
    CHECK(loadGltfSkinnedModel(kRoot / "assets" / "characters" / "rigged_figure.glb", figure, &err));
    if (!cesium.skeleton || !figure.skeleton) { std::cerr << err << '\n'; return 1; }

    GraphicsDeviceDesc desc{};
    desc.width = 320;
    desc.height = 240;
    desc.vsync = false;
    desc.enableDebugLayer = true;
    desc.enableGpuValidation = true;
    auto device = std::make_unique<GraphicsDevice>();
    bool validated = device->initialize(desc);
    if (!validated) {
        device = std::make_unique<GraphicsDevice>();
        desc.enableDebugLayer = false;
        desc.enableGpuValidation = false;
        if (!device->initialize(desc)) { std::cout << "no D3D12 device: skipped\n"; return 77; }
        std::cout << "NOTE: Debug Layer / GPU-based validation unavailable; parity checked without them\n";
    }
    Renderer renderer;
    CHECK(renderer.initialize(*device, kRoot / "shaders"));
    CHECK(renderer.gpuSkinningAvailable());

    Scene scene;
    scene.camera().setPosition({0.0f, 1.0f, -4.0f});

    auto cesiumMesh = std::make_unique<SkinnedMesh>();
    const auto cesiumRanges = ranges(cesium);
    CHECK(cesiumMesh->upload(*device, cesium.vertices, cesium.influences, cesium.indices, cesiumRanges,
                             static_cast<u32>(cesium.skeleton->size())));
    auto instA = std::make_unique<SkinnedMeshInstance>();
    auto instB = std::make_unique<SkinnedMeshInstance>();
    CHECK(instA->create(*device, *cesiumMesh) && instB->create(*device, *cesiumMesh));
    std::cout << "GPU memory: shared mesh " << cesiumMesh->gpuBytes() << " B, per character " << instA->gpuBytes()
              << " B; CPU asset " << cesium.memoryBytes() << " B\n";

    Character a = makeCharacter(cesium), b = makeCharacter(cesium);
    const f32 duration = cesium.clips[0].clip.duration();
    const math::Vec4 clear{0.1f, 0.1f, 0.1f, 1.0f};

    // 1. Parity at several times, two characters sharing one asset (B a phase ahead).
    f32 worstP = 0, worstN = 0;
    for (const f32 t : {0.0f, 0.13f, 0.5f * duration, 0.77f * duration, 0.99f * duration}) {
        CHECK(a.sample(t) && b.sample(t + 0.3f));
        const SkinnedDraw draws[2] = {drawOf(*cesiumMesh, instA.get(), a, SkinningPath::Gpu),
                                      drawOf(*cesiumMesh, instB.get(), b, SkinningPath::Gpu)};
        CHECK(device->beginFrame(clear));
        renderer.renderScene(*device, scene, Vec3::zero(), draws);
        const RenderStats s = renderer.lastFrameStats();
        CHECK(s.skinnedDraws == 2 && s.skinningDispatches == 2 && s.skinnedRejected == 0);
        CHECK(s.skinnedVerticesGpu == 2 * cesium.vertices.size());
        // Both passes draw every submesh of both characters (culling off).
        CHECK(s.shadowDrawCalls == 2 * cesium.submeshes.size() && s.drawCalls == 2 * cesium.submeshes.size());
        CHECK(device->endFrame());
        std::vector<Vertex> ga, gb;
        CHECK(instA->readBackForDiagnostics(*device, ga) && instB->readBackForDiagnostics(*device, gb));
        const Diff da = compare(cesium, a.palette, ga), db = compare(cesium, b.palette, gb);
        CHECK(da.sameAttributes && db.sameAttributes);
        worstP = std::max({worstP, da.position, db.position});
        worstN = std::max({worstN, da.normal, db.normal});
    }
    std::cout << "parity CPU vs GPU: worst position " << worstP << " m, worst normal " << worstN << '\n';
    CHECK(worstP <= 2.0e-5f && worstN <= 2.0e-5f);

    // 2. Frames in flight: ten frames with new palettes, no wait in between;
    //    the buffer then holds exactly the last frame's deformation.
    for (int f = 0; f < 10; ++f) {
        CHECK(a.sample(0.05f * f));
        const SkinnedDraw draw = drawOf(*cesiumMesh, instA.get(), a, SkinningPath::Gpu);
        CHECK(device->beginFrame(clear));
        renderer.renderScene(*device, scene, Vec3::zero(), std::span<const SkinnedDraw>(&draw, 1));
        CHECK(device->endFrame());
    }
    {
        std::vector<Vertex> g;
        CHECK(instA->readBackForDiagnostics(*device, g));
        const Diff d = compare(cesium, a.palette, g);
        CHECK(d.position <= 2.0e-5f);
    }

    // 3. CPU reference path in the same frame as the GPU path; destroying an
    //    instance and a whole asset right after a frame that used them (the
    //    retirement queue keeps them alive for the frames in flight).
    auto figureMesh = std::make_unique<SkinnedMesh>();
    const auto figureRanges = ranges(figure);
    CHECK(figureMesh->upload(*device, figure.vertices, figure.influences, figure.indices, figureRanges,
                             static_cast<u32>(figure.skeleton->size())));
    auto figureInst = std::make_unique<SkinnedMeshInstance>();
    CHECK(figureInst->create(*device, *figureMesh));
    Character f = makeCharacter(figure);
    for (int frame = 0; frame < 6; ++frame) {
        CHECK(a.sample(0.1f * frame) && b.sample(0.2f * frame));
        std::vector<SkinnedDraw> draws{drawOf(*cesiumMesh, instA.get(), a, SkinningPath::Gpu),
                                       drawOf(*cesiumMesh, nullptr, b, SkinningPath::Cpu)};
        if (figureMesh) {
            CHECK(f.sample(0.1f * frame));
            draws.push_back(drawOf(*figureMesh, figureInst.get(), f, SkinningPath::Gpu));
        }
        CHECK(device->beginFrame(clear));
        renderer.renderScene(*device, scene, Vec3::zero(), draws);
        const RenderStats s = renderer.lastFrameStats();
        CHECK(s.skinnedVerticesCpu == cesium.vertices.size() && s.skinnedRejected == 0);
        CHECK(device->endFrame());
        if (frame == 2) { // destroyed while this frame may still be on the GPU
            figureInst.reset();
            figureMesh.reset();
            instB.reset();
            instB = std::make_unique<SkinnedMeshInstance>();
            CHECK(instB->create(*device, *cesiumMesh));
        }
    }

    // 4. Inconsistent draws are rejected, never drawn: wrong palette size, an
    //    instance made for another mesh, a non-finite palette, CPU path
    //    without its data.
    {
        auto other = std::make_unique<SkinnedMesh>();
        CHECK(other->upload(*device, cesium.vertices, cesium.influences, cesium.indices, cesiumRanges,
                            static_cast<u32>(cesium.skeleton->size())));
        auto otherInst = std::make_unique<SkinnedMeshInstance>();
        CHECK(otherInst->create(*device, *other));
        CHECK(a.sample(0.2f));
        std::vector<Affine3x4> shortPalette(a.palette.begin(), a.palette.end() - 1);
        std::vector<Affine3x4> nanPalette = a.palette;
        nanPalette[3].m[1][2] = std::numeric_limits<f32>::quiet_NaN();
        std::vector<SkinnedDraw> bad(4, drawOf(*cesiumMesh, instA.get(), a, SkinningPath::Gpu));
        bad[0].palette = shortPalette;
        bad[1].instance = otherInst.get();
        bad[2].palette = nanPalette;
        bad[3].path = SkinningPath::Cpu;
        bad[3].cpuInfluences = {};
        CHECK(device->beginFrame(clear));
        renderer.renderScene(*device, scene, Vec3::zero(), bad);
        const RenderStats s = renderer.lastFrameStats();
        CHECK(s.skinnedRejected == 4 && s.skinnedDraws == 0 && s.skinningDispatches == 0);
        CHECK(device->endFrame());
    }

    // 5. Steady state: no heap allocation inside renderScene (profiling builds count).
    {
        const SkinnedDraw draws[2] = {drawOf(*cesiumMesh, instA.get(), a, SkinningPath::Gpu),
                                      drawOf(*cesiumMesh, instB.get(), b, SkinningPath::Cpu)};
        u64 allocations = 0;
        for (int frame = 0; frame < 8; ++frame) {
            CHECK(a.sample(0.03f * frame) && b.sample(0.05f * frame));
            CHECK(device->beginFrame(clear));
            const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
            renderer.renderScene(*device, scene, Vec3::zero(), draws);
            const CpuMemorySnapshot after = MemoryTracker::captureSnapshot();
            if (frame >= 4) allocations += MemoryTracker::diff(before, after).allocations;
            CHECK(device->endFrame());
        }
        if (MemoryTracker::isEnabled()) {
            std::cout << "allocations in renderScene (4 steady frames, GPU + CPU character): " << allocations << '\n';
            CHECK(allocations == 0);
        } else {
            std::cout << "allocation counting is off in this configuration (profiling builds count it)\n";
        }
    }

    CHECK(device->waitIdle());
    instA.reset();
    instB.reset();
    cesiumMesh.reset();
    const GraphicsDiagnostics diag = device->diagnostics();
    std::map<std::string, u32> unique;
    for (const std::string& m : device->diagnosticMessages(true)) ++unique[m];
    for (const auto& [m, n] : unique) std::cout << "    x" << n << " " << m << '\n';
    std::cout << "diagnostics (" << (validated ? "Debug Layer + GBV" : "no validation") << "): errors " << diag.errors
              << " warnings " << diag.warnings << " discarded " << diag.discarded << '\n';
    CHECK(diag.errors == 0 && diag.discarded == 0);
    if (g_failures == 0) std::cout << "agi_motion_gpu_skinning_tests: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
