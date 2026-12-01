// AGI Motion M7: the two-bone limb solver, the hand's hold and grip, sockets
// and the mapping of gameplay phases to clip windows, on a synthetic right arm.
//
// What it protects: a solved limb never changes the length of a bone (a target
// beyond reach is a shortfall, never a stretch); the elbow bends towards the
// pole; the hand ends where it is asked with the piece's axis along the
// request; a request beyond the arm says so (Short) and the clavicle helps at
// most its bound; the hold slides along the handle only inside its range;
// small moves of the target are small moves of the hand (no flips); weight 0
// changes nothing; nothing allocates (counted where the build counts:
// dev-profiling, dev-debug). Exit code: number of failures.

#include "agi/core/MemoryStats.hpp"
#include "agi/motion/ActionLayer.hpp"
#include "agi/motion/ActionManifest.hpp"
#include "agi/motion/Equipment.hpp"
#include "agi/motion/LimbIk.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <vector>

namespace {

using namespace agi;
using namespace agi::motion;
using math::Quat;
using math::Vec3;

int failures = 0;
void check(bool ok, const char* expression, int line) {
    if (!ok) {
        std::cerr << "[FAIL] MotionEquipmentTests.cpp:" << line << " -> " << expression << '\n';
        ++failures;
    }
}
#define EXPECT(x) check((x), #x, __LINE__)

Vec3 at(const Pose& p, u32 j) {
    const math::Affine3x4& m = p.models()[j];
    return {m.m[0][3], m.m[1][3], m.m[2][3]};
}

// Input order of the synthetic rig.
enum In : u32 { kRoot, kSpine, kClavicle, kUpper, kLower, kHand, kIndex, kMiddle, kPinky, kThumb, kCount };

struct Rig {
    Skeleton skeleton;
    std::array<u32, kCount> j{}; // input -> runtime index
};

// A right arm hanging at the side (+X right, +Y up, +Z front): upper arm
// 0.30 m, forearm 0.27 m, palm towards the body, thumb forward.
std::optional<Rig> makeRig() {
    std::array<JointInput, kCount> in{};
    const auto set = [&](In i, In parent, Vec3 t) {
        in[i].parent = parent == kCount ? kNoParent : static_cast<u32>(parent);
        in[i].bindLocal.translation = t;
    };
    set(kRoot, kCount, {0, 0, 0});
    set(kSpine, kRoot, {0, 1.40f, 0});
    set(kClavicle, kSpine, {0.03f, 0.05f, 0});
    set(kUpper, kClavicle, {0.15f, 0, 0});
    set(kLower, kUpper, {0, -0.30f, 0});
    set(kHand, kLower, {0, -0.27f, 0});
    set(kIndex, kHand, {0, -0.085f, 0.025f});
    set(kMiddle, kHand, {0, -0.09f, 0});
    set(kPinky, kHand, {0, -0.08f, -0.03f});
    set(kThumb, kHand, {-0.015f, -0.03f, 0.025f});
    auto sk = Skeleton::build(in);
    if (!sk) return std::nullopt;
    Rig r{*sk, {}};
    const auto source = r.skeleton.sourceIndices();
    for (u32 rt = 0; rt < source.size(); ++rt) r.j[source[rt]] = rt;
    return r;
}

f32 boneLength(const Pose& p, u32 a, u32 b) { return (at(p, a) - at(p, b)).length(); }

} // namespace

int main() {
    std::optional<Rig> rigOpt = makeRig();
    EXPECT(rigOpt.has_value());
    if (!rigOpt) return 1;
    const Rig& rig = *rigOpt;
    const Skeleton& sk = rig.skeleton;
    const u32 up = rig.j[kUpper], lo = rig.j[kLower], ha = rig.j[kHand];
    Pose bind(sk);
    EXPECT(bind.evaluate(sk));
    const f32 la = boneLength(bind, up, lo), lb = boneLength(bind, lo, ha);

    // 1. A target in reach: reached, lengths kept, the elbow towards the pole.
    {
        Pose p = bind;
        const Vec3 target{0.45f, 1.30f, 0.30f};
        const Vec3 pole = at(p, lo) + Vec3{0.0f, -1.0f, -0.3f};
        const TwoBoneResult r = solveTwoBone(sk, p, {up, lo, ha}, target, pole);
        EXPECT(r.applied);
        EXPECT((at(p, ha) - target).length() < 1.0e-4f);
        EXPECT(std::fabs(boneLength(p, up, lo) - la) < 1.0e-5f);
        EXPECT(std::fabs(boneLength(p, lo, ha) - lb) < 1.0e-5f);
        EXPECT(r.shortfall == 0.0f);
        const Vec3 a = at(p, up), u = (target - a).normalized();
        const Vec3 elbowSide = (at(p, lo) - a) - u * Vec3::dot(at(p, lo) - a, u);
        const Vec3 poleSide = (pole - a) - u * Vec3::dot(pole - a, u);
        EXPECT(Vec3::dot(elbowSide, poleSide) > 0.0f);
        EXPECT(r.bend > 0.0f && r.bend < 3.1416f);
    }
    // 2. Beyond reach: never stretched, short by exactly what is missing, on the line.
    {
        Pose p = bind;
        const Vec3 target{2.0f, 1.45f, 1.0f};
        const TwoBoneResult r = solveTwoBone(sk, p, {up, lo, ha}, target, at(p, lo) + Vec3{0, -1, 0});
        EXPECT(r.applied);
        EXPECT(std::fabs(boneLength(p, up, lo) - la) < 1.0e-5f);
        EXPECT(std::fabs(boneLength(p, lo, ha) - lb) < 1.0e-5f);
        const f32 expected = (target - at(p, up)).length() - (la + lb) * 0.999f;
        EXPECT(std::fabs(r.shortfall - expected) < 1.0e-4f);
        EXPECT(std::fabs((at(p, ha) - at(p, up)).length() - (la + lb) * 0.999f) < 1.0e-4f);
        const Vec3 dirHand = (at(p, ha) - at(p, up)).normalized(), dirTarget = (target - at(p, up)).normalized();
        EXPECT(Vec3::dot(dirHand, dirTarget) > 0.9999f);
    }
    // 2b. Nearer than the tightest bend: the elbow stops at minBend, the
    //     shortfall says how much nearer the target was; no bone shortened.
    {
        Pose p = bind;
        TwoBoneSettings s{};
        s.minBend = 0.55f;
        const Vec3 target = at(p, up) + Vec3{0.02f, -0.05f, 0.05f};
        const TwoBoneResult r = solveTwoBone(sk, p, {up, lo, ha}, target, at(p, lo) + Vec3{0, -1, 0}, s);
        EXPECT(r.applied);
        EXPECT(r.bend >= 0.55f - 1.0e-3f);
        EXPECT(r.shortfall > 0.05f);
        EXPECT(std::fabs(boneLength(p, up, lo) - la) < 1.0e-5f && std::fabs(boneLength(p, lo, ha) - lb) < 1.0e-5f);
    }
    // 3. An orientation for the end joint is kept exactly; a broken chain is refused untouched.
    {
        Pose p = bind;
        const Quat q = Quat::fromAxisAngle(Vec3{0.3f, 1.0f, 0.2f}.normalized(), 0.8f);
        const TwoBoneResult r = solveTwoBone(sk, p, {up, lo, ha}, {0.3f, 1.2f, 0.35f}, at(p, lo), {}, &q);
        EXPECT(r.applied);
        const Quat got = jointModelRotation(sk, p, ha);
        EXPECT(std::fabs(std::fabs(got.x * q.x + got.y * q.y + got.z * q.z + got.w * q.w) - 1.0f) < 1.0e-5f);
        Pose broken = bind;
        const TwoBoneResult b = solveTwoBone(sk, broken, {up, ha, lo}, {0.3f, 1.2f, 0.35f}, at(broken, lo));
        EXPECT(!b.applied);
        for (usize i = 0; i < sk.size(); ++i) EXPECT(broken.locals()[i].rotation.w == bind.locals()[i].rotation.w);
    }

    // 4. The hold measured from the fingers: in the palm, the piece out of the thumb's side.
    HandRig hand{};
    hand.clavicle = static_cast<i32>(rig.j[kClavicle]);
    hand.upper = static_cast<i32>(up);
    hand.lower = static_cast<i32>(lo);
    hand.hand = static_cast<i32>(ha);
    hand.elbowHint = Vec3{0.3f, -1.0f, -0.3f}.normalized();
    const HandMeasureJoints fingers{static_cast<i32>(rig.j[kIndex]), static_cast<i32>(rig.j[kMiddle]),
                                    static_cast<i32>(rig.j[kPinky]), static_cast<i32>(rig.j[kThumb])};
    EXPECT(measureHandHold(sk, bind, fingers, hand));
    {
        const f32 d = hand.holdPoint.length();
        EXPECT(d > 0.05f && d < 0.11f);
        // In the bind pose the hand hangs (identity rotations): the palm faces
        // the thumb's side (-X here), the piece points forward (+Z, thumb and index).
        EXPECT(hand.holdPoint.x < 0.0f);
        const Vec3 axis = hand.holdRotation.rotate({0, 0, 1});
        EXPECT(axis.z > 0.8f);
    }

    // 5. A grip in reach: held, on the handle, along the piece, nothing stretched.
    GripRequest req{};
    req.active = true;
    req.origin = Vec3{0.42f, 1.25f, 0.42f};
    req.axis = Vec3{0.1f, 0.3f, 1.0f}.normalized();
    {
        Pose p = bind;
        const GripResult r = solveHandGrip(sk, p, hand, req, 1.0f);
        EXPECT(r.state == GripState::Held);
        EXPECT(r.shortfall <= 0.002f);
        EXPECT(r.axisError < 1.0e-3f);
        EXPECT(r.hold == req.holdNominal);
        EXPECT(std::fabs(boneLength(p, up, lo) - la) < 1.0e-5f);
        EXPECT(std::fabs(boneLength(p, lo, ha) - lb) < 1.0e-5f);
        EXPECT((r.held.origin - req.origin).length() == 0.0f);
        EXPECT(Vec3::dot(r.held.axis(), req.axis) > 0.99999f);
        EXPECT(r.clavicle == 0.0f);
    }
    // 6. Out of reach: Short, by how much; the clavicle helps within its bound,
    //    the hold slides only inside the handle; no bone longer.
    {
        GripRequest far = req;
        far.origin = Vec3{0.9f, 1.3f, 0.6f};
        Pose p = bind;
        const GripResult r = solveHandGrip(sk, p, hand, far, 1.0f);
        EXPECT(r.state == GripState::Short);
        EXPECT(r.shortfall > 0.05f);
        EXPECT(r.clavicle > 0.0f && r.clavicle <= GripSettings{}.maxClavicle + 1.0e-6f);
        EXPECT(r.hold >= far.holdMin && r.hold <= far.holdMax);
        EXPECT(std::fabs(boneLength(p, up, lo) - la) < 1.0e-5f);
        EXPECT(std::fabs(boneLength(p, lo, ha) - lb) < 1.0e-5f);
        EXPECT((at(p, ha) - at(p, up)).length() <= (la + lb) * 0.999f + 1.0e-4f);
        // Without the clavicle the shortfall is larger: it did help.
        GripSettings none{};
        none.maxClavicle = 0.0f;
        Pose q = bind;
        const GripResult s = solveHandGrip(sk, q, hand, far, 1.0f, none);
        EXPECT(s.state == GripState::Short && s.shortfall > r.shortfall);
    }
    // 7. Weight 0 or an inactive request changes nothing; 0.5 is between.
    {
        Pose p = bind;
        EXPECT(solveHandGrip(sk, p, hand, req, 0.0f).state == GripState::None);
        GripRequest off = req;
        off.active = false;
        EXPECT(solveHandGrip(sk, p, hand, off, 1.0f).state == GripState::None);
        for (usize i = 0; i < sk.size(); ++i) EXPECT(p.locals()[i].rotation.w == bind.locals()[i].rotation.w);
        Pose h = bind, f = bind;
        (void)solveHandGrip(sk, h, hand, req, 0.5f);
        (void)solveHandGrip(sk, f, hand, req, 1.0f);
        const f32 toBind = (at(h, ha) - at(bind, ha)).length(), toFull = (at(h, ha) - at(f, ha)).length();
        EXPECT(toBind > 0.01f && toFull > 0.01f);
    }
    // 8. Continuity: the piece moved 5 mm a step round an arc moves the wrist
    //    by small steps (no flip of the elbow, no jump of the hold).
    {
        Pose p = bind;
        f32 worst = 0.0f;
        Vec3 last{};
        bool first = true;
        for (int i = 0; i <= 160; ++i) {
            const f32 a = -1.0f + 2.0f * static_cast<f32>(i) / 160.0f; // rad, round the shoulder
            GripRequest r = req;
            r.origin = at(bind, up) + Vec3{0.42f * std::sin(a), -0.15f, 0.42f * std::cos(a)};
            r.axis = Vec3{std::sin(a), 0.25f, std::cos(a)}.normalized();
            Pose q = bind; // every frame starts from the animation, as in the animator
            const GripResult g = solveHandGrip(sk, q, hand, r, 1.0f);
            EXPECT(g.state != GripState::None);
            if (!first) worst = std::max(worst, (at(q, ha) - last).length());
            last = at(q, ha);
            first = false;
            p = q;
        }
        // The origin moves 0.42 * 2/160 = 5.3 mm a step; the wrist may turn
        // with the axis about the hold (the hold point is 8 cm from it): 2x.
        EXPECT(worst < 0.012f);
    }
    // 9. Sockets: the equipment frame follows the joint.
    {
        Socket s{};
        s.joint = static_cast<i32>(ha);
        s.position = {0.0f, -0.05f, 0.0f};
        s.rotation = Quat::fromAxisAngle({1, 0, 0}, 1.5707963f);
        EquipmentFrame f{};
        EXPECT(socketFrame(bind, s, f));
        EXPECT((f.origin - (at(bind, ha) + Vec3{0.0f, -0.05f, 0.0f})).length() < 1.0e-5f);
        EXPECT((f.axis() - Vec3{0.0f, -1.0f, 0.0f}).length() < 1.0e-5f);
        Socket missing{};
        EXPECT(!socketFrame(bind, missing, f));
    }
    // 10. Phases to clip windows: progress maps onto the window, a held phase
    //     loops, a phase without a window shows nothing.
    {
        const std::array<QuatKey, 2> keys{QuatKey{0.0f, Quat::identity()}, QuatKey{2.0f, Quat::fromAxisAngle({0, 1, 0}, 1.0f)}};
        const JointTrackInput track{rig.j[kSpine], {}, keys, {}};
        const auto clip = AnimationClip::build(sk, 2.0f, std::span<const JointTrackInput>(&track, 1));
        EXPECT(clip.has_value());
        if (clip) {
            ActionClip a{};
            a.clip = &*clip;
            a.windows[static_cast<usize>(ActionPhase::Enter)] = {0.2f, 0.5f};
            a.windows[static_cast<usize>(ActionPhase::Active)] = {0.5f, 0.8f};
            a.windows[static_cast<usize>(ActionPhase::Hold)] = {1.0f, 1.5f};
            f32 t = -1.0f;
            EXPECT(actionClipTime(a, ActionPhase::Enter, 0.5f, 0.0f, t) && std::fabs(t - 0.35f) < 1.0e-6f);
            EXPECT(actionClipTime(a, ActionPhase::Active, 1.0f, 0.0f, t) && std::fabs(t - 0.8f) < 1.0e-6f);
            EXPECT(actionClipTime(a, ActionPhase::Active, 7.0f, 0.0f, t) && std::fabs(t - 0.8f) < 1.0e-6f); // clamped
            EXPECT(actionClipTime(a, ActionPhase::Hold, 0.0f, 1.2f, t) && std::fabs(t - 1.2f) < 1.0e-5f);   // 1.0 + (1.2 mod 0.5)
            EXPECT(!actionClipTime(a, ActionPhase::Recover, 0.5f, 0.0f, t));
            EXPECT(!actionClipTime(a, ActionPhase::None, 0.5f, 0.0f, t));
            ActionClip bad = a;
            bad.windows[static_cast<usize>(ActionPhase::Enter)] = {1.5f, 2.5f}; // past the clip
            EXPECT(!actionClipTime(bad, ActionPhase::Enter, 0.5f, 0.0f, t));
        }
    }
    // 10b. The manifest: a complete block is read; every missing or wrong
    //      field refuses the whole file with its line.
    {
        const char* good =
            "# a comment\n"
            "action guard\n  clip Sword_Idle\n  rig game_engine\n  duration 1.5\n  mode loop\n"
            "  window hold 0.0 1.5\n  override off_arm\n  additive torso\n  reference Idle_Loop 0.25\n"
            "  additive_weight 0.6\n  equipment one_handed_blade\n  source \"a library, take 3\"\n  license CC0-1.0\nend\n";
        std::vector<ActionClipSpec> specs;
        std::string why;
        EXPECT(parseActionManifest(good, specs, &why));
        EXPECT(specs.size() == 1u && specs[0].action == "guard" && specs[0].loop && specs[0].referenceClip == "Idle_Loop" &&
               specs[0].referenceTime == 0.25f && specs[0].additiveWeight == 0.6f && specs[0].source == "a library, take 3" &&
               specs[0].windows[static_cast<usize>(ActionPhase::Hold)].end == 1.5f && specs[0].overrideRegion == "off_arm");
        const char* bad[] = {
            "action a\n  clip C\n  rig r\n  duration 1\n  window active 0 1\n  source s\nend\n",               // no license
            "action a\n  clip C\n  rig r\n  duration 1\n  window active 0 2\n  source s\n  license L\nend\n",   // window past the clip
            "action a\n  clip C\n  rig r\n  duration 1\n  colour red\n",                                          // unknown key
            "action a\n  clip C\n  rig r\n  duration 1\n  window active 0 1\n  source s\n  license L\n",        // no end
            "action a\n  clip C\n  rig r\n  duration 1\n  override legs\n",                                       // unknown region
            "  clip C\n",                                                                                            // outside a block
        };
        for (const char* text : bad) {
            specs.assign(1, {});
            why.clear();
            EXPECT(!parseActionManifest(text, specs, &why));
            EXPECT(why.find("line") != std::string::npos);
            EXPECT(specs.size() == 1u); // nothing kept from a refused file
        }
    }

    // 11. Nothing allocates in the solvers.
    {
        Pose p = bind;
        GripRequest far = req;
        far.origin = Vec3{0.9f, 1.3f, 0.6f};
        const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
        for (int i = 0; i < 100; ++i) {
            (void)solveHandGrip(sk, p, hand, (i & 1) ? req : far, 1.0f);
            (void)solveTwoBone(sk, p, {up, lo, ha}, {0.3f, 1.2f, 0.3f}, at(p, lo));
        }
        const u64 allocations = MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
        if (MemoryTracker::isEnabled()) {
            std::cout << "  allocations in 200 solves: " << allocations << '\n';
            EXPECT(allocations == 0);
        }
    }

    if (failures == 0) std::cout << "agi_motion_equipment_tests: all passed\n";
    return failures;
}
