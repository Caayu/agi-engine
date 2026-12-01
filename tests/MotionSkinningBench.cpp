// AGI Motion — cost of each stage of an animated character, measured apart.
// Not in CTest (timings). Headless D3D12 device with GPU timestamps; the scene
// has nothing else, so the shadow and forward passes are the characters'.
//   agi_motion_skinning_bench [--character FILE] [--frames N] [--counts 1,8,32] [--m7]
// --m7: every character also holds a sword in its hand (the grip: IK of the
// arm, fingers closed) and swings light attacks over and over (the action
// layer: clip, torso additive, off arm, freeze and fade at each change), as
// the M7 player does. Without it: locomotion only, as until M6.
// Prints, per character count: CPU microseconds per frame of sampling, pose
// blending, hierarchy, palette, CPU skinning, renderScene (GPU path and CPU
// path), GPU microseconds of the skinning dispatches and of the two passes,
// upload bytes, memory, allocations per frame (profiling builds).
#include "../sandbox/src/motion/AnimatedCharacter.hpp"
#include "agi/Engine.hpp"
#include "agi/core/MemoryStats.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace agi;
using BenchClock = std::chrono::steady_clock;

namespace {

const std::filesystem::path kRoot{AGI_SOURCE_ROOT};

f64 us(BenchClock::time_point a, BenchClock::time_point b) { return std::chrono::duration<f64, std::micro>(b - a).count(); }

struct Stat {
    std::vector<f64> v;
    void add(f64 x) { v.push_back(x); }
    f64 q(f64 p) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, static_cast<usize>(p * v.size()))]; }
};

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path file = kRoot / "assets" / "characters" / "villager.glb";
    u32 frames = 300;
    std::vector<u32> counts{1, 8, 32};
    bool m7 = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--character" && i + 1 < argc) file = argv[++i];
        else if (a == "--m7") m7 = true;
        else if (a == "--frames" && i + 1 < argc) frames = static_cast<u32>(std::stoul(argv[++i]));
        else if (a == "--counts" && i + 1 < argc) {
            counts.clear();
            std::stringstream ss(argv[++i]);
            std::string tok;
            while (std::getline(ss, tok, ',')) counts.push_back(static_cast<u32>(std::stoul(tok)));
        }
    }

    GraphicsDeviceDesc desc{};
    desc.width = 1280;
    desc.height = 720;
    desc.vsync = false;
    desc.enableGpuProfiling = true;
    GraphicsDevice device;
    if (!device.initialize(desc)) { std::cerr << "no device\n"; return 77; }
    Renderer renderer;
    if (!renderer.initialize(device, kRoot / "shaders")) return 1;
    renderer.setFrustumCullingEnabled(false);
    std::string error;
    const auto asset = sandbox::CharacterAsset::load(&device, file, sandbox::CharacterAssetConfig{}, &error);
    if (!asset) { std::cerr << error << '\n'; return 1; }
    const SkinnedModelData& d = asset->data();
    const motion::Skeleton& sk = *d.skeleton;
    std::cout << "adapter: " << device.adapterName() << (device.isWarpAdapter() ? " (WARP)" : "") << '\n';
    std::cout << "asset: " << d.skeleton->size() << " joints, " << d.vertices.size() << " vertices, " << d.indices.size() / 3
              << " triangles, " << d.submeshes.size() << " submeshes; CPU " << d.memoryBytes() / 1024 << " KB (shared), GPU "
              << asset->gpuBytes() / 1024 << " KB (shared: mesh + textures)\n";
    std::cout << "MemoryTracker " << (MemoryTracker::isEnabled() ? "on" : "off (allocation counts need a profiling build)") << "\n\n";

    Scene scene;
    scene.camera().setPosition({0.0f, 1.6f, -9.0f});
    const math::Vec4 clear{0.2f, 0.2f, 0.2f, 1.0f};
    const f32 dt = 1.0f / 60.0f;

    for (const u32 count : counts) {
        std::vector<std::unique_ptr<sandbox::AnimatedCharacter>> characters;
        for (u32 c = 0; c < count; ++c) characters.push_back(std::make_unique<sandbox::AnimatedCharacter>(asset, &device));
        std::vector<SkinnedDraw> draws(count);
        std::vector<Vertex> cpuOut(d.vertices.size());
        // Stage probes on one extra pose set (the same calls the animator makes).
        motion::Pose a(sk), b(sk), blended(sk);
        std::vector<math::Affine3x4> palette(sk.size());
        const auto& gaits = asset->locomotion().gaits;
        // M7: where the sword is held (outside the timed loop): before the right shoulder.
        const math::Quat m7c2s = asset->locomotion().rig.skeletonToCharacter.conjugate();
        math::Vec3 m7Shoulder{};
        const u16 m7Action = asset->actionIndex("light_attack", "one_handed_blade");
        if (m7 && asset->actions().hand.valid()) {
            motion::Pose bind(sk);
            if (bind.evaluate(sk)) {
                const math::Affine3x4& sh = bind.models()[static_cast<usize>(asset->actions().hand.upper)];
                m7Shoulder = {sh.m[0][3], sh.m[1][3], sh.m[2][3]};
            }
        }

        for (const SkinningPath path : {SkinningPath::Gpu, SkinningPath::Cpu}) {
            Stat sample, blend, hierarchy, pal, cpuSkin, animate, render, gpuSkin, gpuShadow, gpuForward, uploads, allocs;
            for (u32 f = 0; f < frames + 30; ++f) {
                const bool warm = f >= 30;
                // Stage probes (per character, scaled to `count`).
                const f32 t = f * dt;
                auto t0 = BenchClock::now();
                for (u32 c = 0; c < count; ++c) {
                    (void)gaits[0].clip->sample(sk, a, t + 0.1f * c, motion::TimeMode::Loop);
                    (void)gaits[1].clip->sample(sk, b, t + 0.1f * c, motion::TimeMode::Loop);
                }
                auto t1 = BenchClock::now();
                for (u32 c = 0; c < count; ++c) (void)motion::PoseBlender::two(sk, a, b, 0.37f, blended);
                auto t2 = BenchClock::now();
                for (u32 c = 0; c < count; ++c) { blended.invalidateModels(); (void)blended.evaluate(sk); }
                auto t3 = BenchClock::now();
                for (u32 c = 0; c < count; ++c)
                    (void)motion::buildSkinningPalette(sk, blended, d.skeletonRoot, d.inverseBind, palette);
                auto t4 = BenchClock::now();
                if (path == SkinningPath::Cpu)
                    for (u32 c = 0; c < count; ++c)
                        for (usize v = 0; v < d.vertices.size(); ++v)
                            motion::skinVertex(d.vertices[v].position, d.vertices[v].normal, d.influences[v], palette,
                                               cpuOut[v].position, cpuOut[v].normal);
                auto t5 = BenchClock::now();
                // The real thing: every character animated (sampling, gait
                // blend, hierarchy, palette) and drawn.
                const CpuMemorySnapshot m0 = MemoryTracker::captureSnapshot();
                auto t6 = BenchClock::now();
                for (u32 c = 0; c < count; ++c) {
                    motion::AnimatorInput in{dt, 1.0f + 0.25f * static_cast<f32>(c % 24), true, false, 0.0f};
                    motion::ActionInput action{};
                    motion::GripRequest grip{};
                    if (m7) {
                        // A light attack every 0.46 s (windup 0.10, active 0.12, recovery 0.24) and a sword in the hand.
                        const f32 tm = std::fmod(static_cast<f32>(f) * dt + 0.05f * static_cast<f32>(c), 0.46f);
                        action.action = m7Action;
                        action.phase = tm < 0.10f ? motion::ActionPhase::Enter : tm < 0.22f ? motion::ActionPhase::Active : motion::ActionPhase::Recover;
                        action.progress = tm < 0.10f ? tm / 0.10f : tm < 0.22f ? (tm - 0.10f) / 0.12f : (tm - 0.22f) / 0.24f;
                        action.instance = 1u + static_cast<u32>((static_cast<f32>(f) * dt + 0.05f * static_cast<f32>(c)) / 0.46f);
                        grip.active = true;
                        grip.origin = m7Shoulder + m7c2s.rotate({0.10f, -0.05f, 0.38f + 0.05f * std::sin(tm * 12.0f)});
                        grip.axis = m7c2s.rotate(math::Vec3{0.1f, 0.5f, 1.0f}.normalized());
                        in.action = &action;
                        in.grip = &grip;
                    }
                    (void)characters[c]->update(in);
                    Transform tr{};
                    tr.position = {static_cast<f32>(c % 8) * 1.2f - 4.2f, 0.0f, static_cast<f32>(c / 8) * 1.5f};
                    draws[c] = characters[c]->draw(tr, path);
                }
                auto t7 = BenchClock::now();
                if (!device.beginFrame(clear)) return 1;
                auto t8 = BenchClock::now();
                renderer.renderScene(device, scene, {0, 0, 0}, draws);
                auto t9 = BenchClock::now();
                const CpuMemorySnapshot m1 = MemoryTracker::captureSnapshot();
                const RenderStats rs = renderer.lastFrameStats();
                if (!device.endFrame()) return 1;
                for (const GpuFrameProfile& p : device.takeCompletedGpuProfiles()) {
                    if (!warm || !p.valid) continue;
                    if (p.pass(GpuPassId::SkinningPass).active) gpuSkin.add(p.pass(GpuPassId::SkinningPass).gpuDurationUs);
                    gpuShadow.add(p.pass(GpuPassId::ShadowPass).gpuDurationUs);
                    gpuForward.add(p.pass(GpuPassId::ForwardPass).gpuDurationUs);
                }
                if (!warm) continue;
                sample.add(us(t0, t1)); blend.add(us(t1, t2)); hierarchy.add(us(t2, t3)); pal.add(us(t3, t4)); cpuSkin.add(us(t4, t5));
                animate.add(us(t6, t7)); render.add(us(t8, t9));
                uploads.add(static_cast<f64>(rs.skinningUploadBytes));
                allocs.add(static_cast<f64>(MemoryTracker::diff(m0, m1).allocations));
            }
            (void)device.waitIdle();
            for (const GpuFrameProfile& p : device.takeCompletedGpuProfiles()) (void)p;
            std::printf("%2u characters, %s path (median / p95 over %u frames, us per frame):\n", count,
                        path == SkinningPath::Gpu ? "GPU" : "CPU", frames);
            std::printf("  stages      sample %.1f / %.1f | blend %.1f / %.1f | hierarchy %.1f / %.1f | palette %.1f / %.1f | CPU skin %.1f / %.1f\n",
                        sample.q(0.5), sample.q(0.95), blend.q(0.5), blend.q(0.95), hierarchy.q(0.5), hierarchy.q(0.95),
                        pal.q(0.5), pal.q(0.95), cpuSkin.q(0.5), cpuSkin.q(0.95));
            std::printf("  animate     %.1f / %.1f (all characters: sampling, gaits, hierarchy, palette)\n", animate.q(0.5), animate.q(0.95));
            std::printf("  renderScene %.1f / %.1f CPU (culling, constants, %s, recording)\n", render.q(0.5), render.q(0.95),
                        path == SkinningPath::Gpu ? "palettes + dispatches" : "CPU skinning into the arena");
            std::printf("  GPU         skinning %.1f / %.1f | shadow pass %.1f / %.1f | forward pass %.1f / %.1f (%zu samples)\n",
                        gpuSkin.q(0.5), gpuSkin.q(0.95), gpuShadow.q(0.5), gpuShadow.q(0.95), gpuForward.q(0.5), gpuForward.q(0.95),
                        gpuForward.v.size());
            std::printf("  upload      %.0f bytes per frame | allocations in update+render %.0f (max %.0f)\n", uploads.q(0.5),
                        allocs.q(0.5), allocs.q(1.0));
        }
        std::printf("  memory      CPU per character %zu B; GPU per character %llu B\n\n", characters[0]->cpuBytes(),
                    static_cast<unsigned long long>(characters[0]->gpuReady() ? d.vertices.size() * sizeof(Vertex) : 0));
    }
    return 0;
}
