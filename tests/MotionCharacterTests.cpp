// AGI Motion — the locomotion runtime on the real character (headless).
// Gait analysis (ground speed, front, phase), feet that stay planted while the
// character moves at the controller's speed, no jumps between frames across
// speed ramps and dodges, the dodge shown on the frame it starts and left on
// the frame it ends, independent and deterministic instances on one shared
// asset, rejected inputs that keep the last pose, no allocation per update.
//   agi_motion_character_tests [--character FILE] [--trace CLIP] [--report]
#include "../sandbox/src/motion/AnimatedCharacter.hpp"
#include "agi/core/MemoryStats.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace agi;
using math::Vec3;

namespace {
int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "[FAIL] " << __LINE__ << ": " #x "\n"; ++g_failures; } } while (false)

const std::filesystem::path kRoot{AGI_SOURCE_ROOT};

struct FootSample { Vec3 left, right; };

// World positions of both feet: the character stands at `position`, facing +Z
// (the asset's front already turned onto +Z).
FootSample feetOf(const sandbox::AnimatedCharacter& c, const Vec3& position, u32 left, u32 right) {
    const SkinnedModelData& d = c.asset().data();
    const auto models = c.animator().pose().models();
    auto world = [&](u32 j) {
        const math::Affine3x4 m = d.skeletonRoot * models[j];
        return position + c.asset().modelToCharacter().rotate(Vec3{m.m[0][3], m.m[1][3], m.m[2][3]});
    };
    return {world(left), world(right)};
}

f32 percentile(std::vector<f32> v, f32 p) {
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<usize>(p * static_cast<f32>(v.size())))];
}

struct SlideResult { f32 median{0}, p95{0}; usize planted{0}; };

// Moves the character at `speed` for `seconds` at 60 Hz, exactly as the
// controller would, and measures how fast the planted feet slide on the ground.
SlideResult slide(const std::shared_ptr<const sandbox::CharacterAsset>& asset, f32 speed, u32 left, u32 right,
                  f32 seconds = 4.0f) {
    sandbox::AnimatedCharacter c(asset, nullptr);
    const f32 dt = 1.0f / 60.0f;
    Vec3 pos{};
    std::vector<FootSample> feet;
    for (int i = 0; i < static_cast<int>(seconds / dt); ++i) {
        pos.z += speed * dt;
        CHECK(c.update({dt, speed, true, false, 0.0f}));
        feet.push_back(feetOf(c, pos, left, right));
    }
    // Skip the first second (start from idle phase), then planted = within
    // 3 cm of that foot's lowest point.
    std::vector<f32> slides;
    for (int side = 0; side < 2; ++side) {
        f32 low = std::numeric_limits<f32>::max();
        for (usize i = 60; i < feet.size(); ++i) low = std::min(low, side ? feet[i].right.y : feet[i].left.y);
        for (usize i = 61; i < feet.size(); ++i) {
            const Vec3 a = side ? feet[i - 1].right : feet[i - 1].left;
            const Vec3 b = side ? feet[i].right : feet[i].left;
            if (a.y < low + 0.03f && b.y < low + 0.03f)
                slides.push_back(std::sqrt((b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z)) / dt);
        }
    }
    return {percentile(slides, 0.5f), percentile(slides, 0.95f), slides.size()};
}

// Largest per-frame displacement of any joint (model space) over a script.
f32 largestJump(sandbox::AnimatedCharacter& c, const std::vector<motion::AnimatorInput>& script, int* worstFrame = nullptr, u32* worstJoint = nullptr) {
    std::vector<Vec3> previous;
    f32 worst = 0.0f;
    int frame = -1;
    for (const motion::AnimatorInput& in : script) {
        ++frame;
        CHECK(c.update(in));
        const auto models = c.animator().pose().models();
        if (!previous.empty())
            for (usize j = 0; j < models.size(); ++j)
                if (const f32 step = (Vec3{models[j].m[0][3], models[j].m[1][3], models[j].m[2][3]} - previous[j]).length(); step > worst) {
                    worst = step;
                    if (worstFrame) *worstFrame = frame;
                    if (worstJoint) *worstJoint = static_cast<u32>(j);
                }
        previous.resize(models.size());
        for (usize j = 0; j < models.size(); ++j) previous[j] = {models[j].m[0][3], models[j].m[1][3], models[j].m[2][3]};
    }
    return worst;
}

bool samePose(const motion::Pose& a, const motion::Pose& b) {
    const auto ma = a.models(), mb = b.models();
    return ma.size() == mb.size() && std::memcmp(ma.data(), mb.data(), ma.size_bytes()) == 0;
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path file = kRoot / "assets" / "characters" / "villager.glb";
    std::string trace;
    bool report = false;
    f32 slideTrace = -1.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--character" && i + 1 < argc) file = argv[++i];
        else if (a == "--trace" && i + 1 < argc) trace = argv[++i];
        else if (a == "--report") report = true;
        else if (a == "--slide-trace" && i + 1 < argc) slideTrace = std::stof(argv[++i]);
    }
    std::string error;
    sandbox::CharacterAssetConfig config{};
    config.dodgeClip = "Roll"; // the runtime's dodge path, tested with the clip the file has
    const auto asset = sandbox::CharacterAsset::load(nullptr, file, config, &error);
    if (!asset) { std::cerr << error << '\n'; return 1; }
    const SkinnedModelData& d = asset->data();
    i32 left = -1, right = -1;
    for (const std::string& n : sandbox::CharacterAssetConfig{}.leftFoot) if (left < 0) left = d.findJoint(n);
    for (const std::string& n : sandbox::CharacterAssetConfig{}.rightFoot) if (right < 0) right = d.findJoint(n);
    CHECK(left >= 0 && right >= 0);

    if (!trace.empty()) {
        const i32 c = d.findClip(trace);
        if (c < 0) { std::cerr << "no clip " << trace << '\n'; return 1; }
        std::vector<Vec3> l, r;
        const motion::GaitAnalysis g = motion::analyseGait(*d.skeleton, d.clips[static_cast<usize>(c)].clip, d.skeletonRoot,
                                                           static_cast<u32>(left), static_cast<u32>(right), 120, 0.03f, &l, &r);
        std::cout << "i,lx,ly,lz,rx,ry,rz  (ground " << g.groundSpeed << ")\n";
        for (usize i = 0; i < l.size(); ++i)
            std::cout << i << ',' << l[i].x << ',' << l[i].y << ',' << l[i].z << ',' << r[i].x << ',' << r[i].y << ',' << r[i].z << '\n';
        return 0;
    }

    if (slideTrace >= 0.0f) { // frame, phase, rate, gaits, blend, idle, left toe (model y, z), world z
        sandbox::AnimatedCharacter c(asset, nullptr);
        Vec3 pos{};
        for (int i = 0; i < 180; ++i) {
            pos.z += slideTrace / 60.0f;
            c.update({1.0f / 60.0f, slideTrace, true, false, 0.0f});
            const auto& dbg = c.animator().debug();
            const FootSample f = feetOf(c, pos, static_cast<u32>(left), static_cast<u32>(right));
            std::cout << i << ' ' << dbg.phase << ' ' << dbg.rate << ' ' << dbg.gaitA << '/' << dbg.gaitB << ' ' << dbg.gaitBlend << ' '
                      << dbg.idleWeight << ' ' << f.left.y << ' ' << f.left.z - pos.z << ' ' << f.left.z << '\n';
        }
        return 0;
    }

    // 1. The asset: gaits measured, ascending, agreeing on the front.
    std::cout << file.filename().string() << ": " << d.skeleton->size() << " joints, " << d.vertices.size() << " vertices, "
              << d.clips.size() << " clips, height " << asset->height() << " m\n";
    for (const sandbox::GaitReport& g : asset->gaits())
        std::cout << "  gait " << g.name << ": ground " << g.analysis.groundSpeed << " m/s, stride " << g.analysis.strideLength
                  << " m, contact phase " << g.analysis.contactPhase << ", front (" << g.analysis.forward.x << ", "
                  << g.analysis.forward.z << "), agreement " << g.analysis.forwardAgreement << '\n';
    const auto& gaits = asset->locomotion().gaits;
    CHECK(gaits.size() == 4);
    for (const sandbox::GaitReport& g : asset->gaits()) CHECK(g.analysis.forwardAgreement > 0.8f);
    CHECK(asset->height() > 1.5f && asset->height() < 2.1f);

    // 2. Planted feet while moving at the controller's speed, across the range.
    const f32 vWalk = gaits.front().groundSpeed, vRun = gaits.back().groundSpeed;
    const f32 speeds[] = {0.6f * vWalk, vWalk, 0.5f * (vWalk + gaits[1].groundSpeed), gaits[1].groundSpeed,
                          0.5f * (gaits[1].groundSpeed + vRun), vRun, 1.2f * vRun};
    f32 worstMedian = 0.0f;
    for (const f32 s : speeds) {
        const SlideResult r = slide(asset, s, static_cast<u32>(left), static_cast<u32>(right));
        std::cout << "  foot slide at " << s << " m/s: median " << r.median << " m/s, p95 " << r.p95 << " m/s ("
                  << r.planted << " planted samples)\n";
        worstMedian = std::max(worstMedian, r.median / std::max(s, 1.0f));
        CHECK(r.planted > 8); // running stances are short
    }
    std::cout << "  worst median slide / speed: " << worstMedian << '\n';
    CHECK(worstMedian < 0.10f);

    // 3. No jump between frames: a ramp 0 -> sprint -> 0 with two dodges in it.
    {
        std::vector<motion::AnimatorInput> script;
        const f32 dt = 1.0f / 60.0f;
        for (int i = 0; i < 480; ++i) {
            const f32 t = i * dt;
            motion::AnimatorInput in{dt, vRun * std::sin(3.14159265f * t / 8.0f), true, false, 0.0f};
            // The dodge clip at its own pace (88 frames = 1.47 s); the second is
            // cancelled by the gameplay after a third of it.
            if ((i >= 100 && i < 188) || (i >= 300 && i < 330)) {
                in.dodging = true;
                in.dodgeProgress = (i - (i < 300 ? 100 : 300)) / 88.0f;
            }
            script.push_back(in);
        }
        sandbox::AnimatedCharacter c(asset, nullptr);
        int frame = -1;
        u32 joint = 0;
        const f32 jump = largestJump(c, script, &frame, &joint);
        std::cout << "  worst step at frame " << frame << " joint " << d.jointNames[joint] << " (speed " << script[static_cast<usize>(frame)].speed << ", dodging " << script[static_cast<usize>(frame)].dodging << ")\n";
        // Reference: the fastest clip played alone at rate 1.
        sandbox::AnimatedCharacter s(asset, nullptr);
        std::vector<motion::AnimatorInput> sprint(240, motion::AnimatorInput{dt, vRun, true, false, 0.0f});
        const f32 natural = largestJump(s, sprint);
        std::cout << "  largest joint step per 60 Hz frame: ramp+dodges " << jump << " m, sprint alone " << natural << " m\n";
        CHECK(jump <= 1.5f * natural + 0.01f);
        CHECK(c.animator().debug().failures == 0);
    }

    // 4. The dodge shows on the frame it starts and ends on the frame it ends.
    if (asset->locomotion().dodge) {
        sandbox::AnimatedCharacter c(asset, nullptr);
        for (int i = 0; i < 30; ++i) CHECK(c.update({1.0f / 60.0f, vWalk, true, false, 0.0f}));
        CHECK(c.update({1.0f / 60.0f, vWalk, true, true, 0.0f}));
        CHECK(c.animator().debug().state == motion::AnimatorState::Dodge && c.animator().debug().transitioning);
        for (int i = 1; i < 10; ++i) CHECK(c.update({1.0f / 60.0f, vWalk, true, true, i / 30.0f}));
        CHECK(c.update({1.0f / 60.0f, vWalk, true, false, 0.0f})); // cancelled by the gameplay
        CHECK(c.animator().debug().state == motion::AnimatorState::Locomotion);
    } else {
        std::cout << "  NOTE: no dodge clip in this asset\n";
    }

    // 5. Independence and determinism on one shared asset.
    {
        sandbox::AnimatedCharacter a(asset, nullptr), b(asset, nullptr), c(asset, nullptr);
        for (int i = 0; i < 90; ++i) {
            const motion::AnimatorInput in{1.0f / 60.0f, 0.04f * i, true, false, 0.0f};
            CHECK(a.update(in));
            CHECK(c.update(in));
            CHECK(b.update({1.0f / 60.0f, vRun, true, false, 0.0f}));
        }
        CHECK(samePose(a.animator().pose(), c.animator().pose()));
        CHECK(!samePose(a.animator().pose(), b.animator().pose()));
    }

    // 6. Rejected inputs keep the last pose, bit for bit.
    {
        sandbox::AnimatedCharacter a(asset, nullptr), ref(asset, nullptr);
        for (int i = 0; i < 20; ++i) { CHECK(a.update({1.0f / 60.0f, vWalk, true, false, 0.0f})); CHECK(ref.update({1.0f / 60.0f, vWalk, true, false, 0.0f})); }
        CHECK(!a.update({std::numeric_limits<f32>::quiet_NaN(), vWalk, true, false, 0.0f}));
        CHECK(!a.update({1.0f / 60.0f, std::numeric_limits<f32>::infinity(), true, false, 0.0f}));
        CHECK(!a.update({-1.0f, vWalk, true, false, 0.0f}));
        CHECK(samePose(a.animator().pose(), ref.animator().pose()));
        CHECK(a.animator().debug().failures == 3);
    }

    // 7. Same motion whatever the frame rate: two 1/120 s updates against one 1/60 s.
    {
        sandbox::AnimatedCharacter a(asset, nullptr), b(asset, nullptr);
        for (int i = 0; i < 60; ++i) {
            CHECK(a.update({1.0f / 60.0f, vWalk, true, false, 0.0f}));
            CHECK(b.update({1.0f / 120.0f, vWalk, true, false, 0.0f}));
            CHECK(b.update({1.0f / 120.0f, vWalk, true, false, 0.0f}));
        }
        const f32 dp = std::fabs(a.animator().debug().phase - b.animator().debug().phase);
        CHECK(std::min(dp, 1.0f - dp) < 1.0e-4f);
    }

    // 8. No heap allocation per update (profiling builds count).
    {
        sandbox::AnimatedCharacter a(asset, nullptr);
        for (int i = 0; i < 10; ++i) CHECK(a.update({1.0f / 60.0f, vWalk, true, false, 0.0f}));
        const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
        for (int i = 0; i < 200; ++i) {
            const bool dodge = (i / 50) % 2 == 1;
            CHECK(a.update({1.0f / 60.0f, 0.03f * i, true, dodge, (i % 50) / 50.0f}));
        }
        const u64 allocations = MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
        if (MemoryTracker::isEnabled()) {
            std::cout << "  allocations in 200 updates (speed ramp, dodges): " << allocations << '\n';
            CHECK(allocations == 0);
        }
    }

    // 9. M6 air: captured jumps measured; the phases follow the controller's
    //    vertical speed; touch-down gives the gait back at once and compresses.
    {
        const motion::LocomotionSet& set = asset->locomotion();
        CHECK(set.jumpStand.valid() && set.jumpRun[0].valid() && set.jumpRun[1].valid());
        for (const motion::JumpClip* j : {&set.jumpStand, &set.jumpRun[0], &set.jumpRun[1]}) {
            const f32 flight = j->at.touchdown - j->at.takeoff;
            CHECK(flight > 0.25f && flight < 0.6f);
        }
        CHECK(set.jumpRun[0].at.takeoffFoot == 0 && set.jumpRun[1].at.takeoffFoot == 1);
        sandbox::AnimatedCharacter c(asset, nullptr);
        const f32 dt = 1.0f / 120.0f;
        for (int i = 0; i < 120; ++i) CHECK(c.update({dt, vRun, true, false, 0.0f}));
        CHECK(c.animator().debug().air == motion::AirPhase::Ground && c.animator().debug().airWeight == 0.0f);
        // A jump at 5.8 m/s under 14.7 m/s^2, as the controller's.
        const f32 v0 = 5.8f, g = 14.7f;
        bool sawRising = false, sawApex = false, sawFalling = false;
        f32 v = v0;
        for (int i = 0; v > -v0; ++i) {
            motion::AnimatorInput in{dt, vRun, false, false, 0.0f};
            in.verticalSpeed = v;
            in.jumped = i == 0;
            CHECK(c.update(in));
            const motion::AirPhase p = c.animator().debug().air;
            sawRising |= p == motion::AirPhase::Rising;
            sawApex |= p == motion::AirPhase::Apex;
            sawFalling |= p == motion::AirPhase::Falling;
            if (i == 0) CHECK(c.animator().debug().airVoluntary && c.animator().debug().airWeight > 0.0f); // from the first frame
            v -= g * dt;
        }
        CHECK(sawRising && sawApex && sawFalling);
        CHECK(c.animator().debug().airWeight == 1.0f);
        const f32 phaseBefore = c.animator().debug().phase;
        motion::AnimatorInput land{dt, vRun, true, false, 0.0f};
        land.landed = true;
        land.landingSpeed = v0;
        CHECK(c.update(land));
        CHECK(c.animator().debug().air == motion::AirPhase::Landing);
        CHECK(c.animator().debug().airWeight < 1.0f);           // the gait comes back from the touch-down frame
        CHECK(c.animator().debug().phase != phaseBefore);       // and steps again at once
        for (int i = 0; i < 12; ++i) CHECK(c.update({dt, vRun, true, false, 0.0f}));
        CHECK(c.animator().debug().landDepth > 0.03f);          // compressed by the landing
        for (int i = 0; i < 60; ++i) CHECK(c.update({dt, vRun, true, false, 0.0f}));
        CHECK(c.animator().debug().air == motion::AirPhase::Ground && c.animator().debug().landDepth == 0.0f);
        // A fall (no jump) shows only after its delay, and never as a jump.
        motion::AnimatorInput fall{dt, vRun, false, false, 0.0f};
        fall.verticalSpeed = -0.5f;
        CHECK(c.update(fall));
        CHECK(!c.animator().debug().airVoluntary && c.animator().debug().airWeight == 0.0f);
        for (int i = 0; i < 30; ++i) CHECK(c.update(fall));
        CHECK(c.animator().debug().airWeight > 0.0f);
        CHECK(c.animator().debug().failures == 0);
    }

    // 10. M6 dodge (procedural): shows from its first frame, a cut fades from
    //     where it was, a chained dodge carries what showed (no step). The
    //     village's configuration (no dodge clip).
    const auto village = sandbox::CharacterAsset::load(nullptr, file, sandbox::CharacterAssetConfig{}, &error);
    CHECK(village && !village->locomotion().dodge);
    if (village) {
        sandbox::AnimatedCharacter c(village, nullptr);
        const f32 dt = 1.0f / 120.0f;
        for (int i = 0; i < 60; ++i) CHECK(c.update({dt, 0.0f, true, false, 0.0f}));
        motion::AnimatorInput in{dt, 12.0f, true, true, 0.0f};
        in.moveAngle = 3.14159265f; // back
        CHECK(c.update(in));
        CHECK(c.animator().debug().dodgeWeight > 0.0f);
        f32 dropBefore = 0.0f;
        for (int i = 1; i < 20; ++i) {
            in.dodgeProgress = i / 38.0f;
            CHECK(c.update(in));
            dropBefore = c.animator().debug().pelvisDrop;
        }
        // Chained: the progress starts again; the pelvis does not jump.
        in.dodgeProgress = 0.0f;
        CHECK(c.update(in));
        CHECK(std::fabs(c.animator().debug().pelvisDrop - dropBefore) < 0.03f);
        // Cut by the gameplay: fades, then gone.
        motion::AnimatorInput after{dt, 3.0f, true, false, 0.0f};
        CHECK(c.update(after));
        CHECK(c.animator().debug().dodgeWeight > 0.0f && c.animator().debug().dodgeWeight < 1.0f);
        for (int i = 0; i < 40; ++i) CHECK(c.update(after));
        CHECK(c.animator().debug().dodgeWeight == 0.0f);
    }

    // 11. M6 terrain: a slope under the feet pitches them, a step raises the
    //     pelvis' need only as far as the legs reach; no allocation per update
    //     with ground queries, jumps, landings and dodges all running.
    {
        struct Slope final : motion::GroundSampler {
            math::Vec3 up{0, 1, 0}, front{0, 0, 1};
            f32 groundHeight(const math::Vec3& p) const noexcept override { return 0.2f * math::Vec3::dot(p, front); }
        } slope;
        const math::Quat c2s = asset->locomotion().rig.skeletonToCharacter.conjugate();
        slope.up = c2s.rotate({0, 1, 0});
        slope.front = c2s.rotate({0, 0, 1});
        sandbox::AnimatedCharacter a(asset, nullptr);
        motion::AnimatorInput in{1.0f / 60.0f, 0.0f, true, false, 0.0f};
        in.ground = &slope;
        for (int i = 0; i < 60; ++i) CHECK(a.update(in));
        const auto& dbg = a.animator().debug();
        CHECK(dbg.footPitch[0] > 0.1f && dbg.footPitch[1] > 0.1f); // toes up on an uphill of about 11 degrees
        const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
        for (int i = 0; i < 240; ++i) {
            motion::AnimatorInput step{1.0f / 60.0f, 4.6f, (i % 60) > 30, (i % 80) > 70, ((i % 80) - 70) / 10.0f};
            step.ground = &slope;
            step.verticalSpeed = (i % 60) > 30 ? 0.0f : 5.8f - 14.7f * ((i % 60) / 60.0f);
            step.jumped = i % 60 == 0;
            step.landed = i % 60 == 31;
            step.landingSpeed = 5.8f;
            step.dodgeProgress = std::max(0.0f, step.dodgeProgress);
            CHECK(a.update(step));
        }
        const u64 allocations = MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
        if (MemoryTracker::isEnabled()) {
            std::cout << "  allocations in 240 updates (ground queries, jumps, landings, dodges): " << allocations << '\n';
            CHECK(allocations == 0);
        }
        CHECK(a.animator().debug().failures == 0);
    }

    if (report) std::cout << "  animator memory per character: " << sandbox::AnimatedCharacter(asset, nullptr).cpuBytes()
                          << " B; shared asset " << d.memoryBytes() << " B\n";
    if (g_failures == 0) std::cout << "agi_motion_character_tests: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
