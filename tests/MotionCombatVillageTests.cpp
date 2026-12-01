// AGI Motion M7: the player's body and the solid sword together, in the real
// village (the scene, the CharacterController, ArcanaGame) and at the blade
// bench (a wall, a corridor, a locked and a swinging door, loose things, a
// barrier), each frame built as agi_village builds it (CombatPresentation ->
// VillageMotion), headless.
//
// What it protects:
//   - authority: the hand goes to the sword, never the other way: the sword
//     the body is given is the solid pose (renderPose), its axis is kept
//     exactly, and the gameplay is the same bit for bit with the body and
//     without it;
//   - the arm is never stretched (each bone keeps its length) and the hand,
//     when it holds, is on the handle (measured in the world, independently
//     of the solver); what cannot be reached is reported (Short), and its
//     share and size are bounded by what was measured;
//   - a sword that is not in the hand (Withdrawn, Obstructed) is let go on the
//     same frame;
//   - the action the body shows is the gameplay's, on the same frame (phase,
//     instance); a cut or an end freezes and fades, never extends;
//   - nothing in hand (the fist): no sword in the hand, the carried one stowed;
//   - no allocation per update (counted in dev-profiling and dev-debug).
// Options: --report prints every scenario's numbers; --trace CLIP prints a
// clip's hands and trunk over time (to write its windows) and exits; --bench
// times one character's update with and without the M7 layers, interleaved
// frame by frame in one process (noise cancels; minimum and median), for 1
// and 8 characters, and exits.

#include "VillageYardHarness.hpp"

#include "../sandbox/src/lab/BladeLab.hpp"
#include "../sandbox/src/motion/CombatPresentation.hpp"
#include "agi/core/MemoryStats.hpp"

#include <chrono>

namespace {

const std::filesystem::path kRoot{AGI_SOURCE_ROOT};
constexpr Vec3 kBench{60.0f, 40.0f, -160.0f}; // where agi_village builds the blade bench

struct Stats {
    u32 frames{0}, held{0}, shortGrip{0}, released{0}, none{0};
    f32 maxShort{0.0f}, sumShort{0.0f};
    f32 maxHandError{0.0f};   // m, hold point to handle, world, while Held
    f32 maxBoneError{0.0f};   // m, change of an arm bone's length
    f32 maxAxisError{0.0f};   // rad, drawn axis vs the solid sword's
    f32 minElbow{10.0f}, maxElbow{0.0f};
    f32 maxWristStep{0.0f};   // m between two frames while held
    f32 maxSwordStep{0.0f};   // m the handle's nominal hold moved between the same two frames (the authority's own jump)
    f32 maxStepExcess{0.0f};  // m the hand moved more than the handle did
    u32 notInHandHeld{0};     // frames the sword was not in the hand and the hand still held
    u32 actionMismatch{0};    // frames the body's action was not the gameplay's
    f32 minFinger{1.0f};      // m, nearest finger joint (2nd, 3rd phalanx) to the grip axis while held
    f32 maxFinger{0.0f};
};

f32 pointSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = b - a;
    const f32 t = std::clamp(Vec3::dot(p - a, ab) / std::max(ab.lengthSquared(), 1.0e-12f), 0.0f, 1.0f);
    return (p - (a + ab * t)).length();
}

Vec3 jointAt(const motion::Pose& pose, i32 j) {
    const math::Affine3x4& m = pose.models()[static_cast<usize>(j)];
    return {m.m[0][3], m.m[1][3], m.m[2][3]};
}

struct Body {
    VillageMotion       motion;
    CombatPresentation  show;
    bool                ok{false};
    f32                 upperLen{0.0f}, foreLen{0.0f};
    Vec3                lastWrist{};
    Vec3                lastHold{};
    bool                haveWrist{false};
    bool                cut{true}; // a teleport since the last frame: the feet forget where they stood

    explicit Body(const std::filesystem::path& actions = {}) {
        VillageMotionOptions o{};
        o.characterPath = kRoot / "assets" / "characters" / "villager.glb";
        o.actionsPath = actions;
        o.showcase = false;
        std::string error;
        ok = motion.loadHeadless(o, &error);
        if (!ok) std::cerr << error << '\n';
        AGI_EXPECT(ok);
        if (!ok) return;
        const motion::HandRig& h = motion.player()->asset().actions().hand;
        AGI_EXPECT(h.valid());
        // The asset's own manifest is accepted whole (villager.actions).
        if (actions.empty()) {
            AGI_EXPECT(motion.player()->asset().actionsError().empty());
            AGI_EXPECT(motion.player()->asset().actionSpecs().size() == 8u);
        }
        motion::Pose bind(*motion.player()->asset().data().skeleton);
        AGI_EXPECT(bind.evaluate(*motion.player()->asset().data().skeleton));
        upperLen = (jointAt(bind, h.lower) - jointAt(bind, h.upper)).length();
        foreLen = (jointAt(bind, h.hand) - jointAt(bind, h.lower)).length();
    }

    // One frame of agi_village: the presentation, then the body (after the ticks).
    void frame(Yard& y, f32 dt, Stats& s) {
        const CombatFrame f = show.frame(y.game, 1.0f, y.dt);
        PlayerMotionState m{};
        m.feet = y.character->position();
        m.up = y.character->up();
        m.velocity = y.character->velocity();
        m.bodyFacing = Quat::fromAxisAngle({0, 1, 0}, std::atan2(y.lookDir.x, y.lookDir.z));
        m.aim = y.lookDir;
        m.grounded = y.character->isGrounded();
        m.dodging = y.character->isDodging();
        m.dodgeProgress = y.character->dodgeProgress();
        m.combat = y.game.fighter().phase() != combat::SwordPhase::Idle || f.faceAim;
        m.visible = true;
        m.dt = dt;
        m.physics = &y.world;
        m.groundFilter = y.character->queryFilter(kQueryStatic);
        m.held = f.held;
        m.stowed = f.stowed;
        m.action = f.action;
        m.equipment = f.equipment;
        m.teleported = cut;
        if (cut) haveWrist = false;
        cut = false;
        motion.beginFrame();
        motion.updatePlayer(m);
        measure(y, f, s);
    }

    void measure(Yard& y, const CombatFrame& f, Stats& s) {
        ++s.frames;
        const AnimatedCharacter& c = *motion.player();
        const motion::Pose& pose = c.animator().pose();
        const motion::HandRig& h = c.asset().actions().hand;
        const motion::GripResult& g = motion.equipment().grip;
        // Bones keep their lengths, whatever the grip did.
        s.maxBoneError = std::max({s.maxBoneError, std::fabs((jointAt(pose, h.lower) - jointAt(pose, h.upper)).length() - upperLen),
                                   std::fabs((jointAt(pose, h.hand) - jointAt(pose, h.lower)).length() - foreLen)});
        const bool inHand = y.game.fighter().hasSolidPose() && y.game.fighter().canStrike();
        switch (g.state) {
            case motion::GripState::Held: ++s.held; break;
            case motion::GripState::Short: ++s.shortGrip; break;
            case motion::GripState::Releasing: ++s.released; break;
            case motion::GripState::None: ++s.none; break;
        }
        if (!inHand && (g.state == motion::GripState::Held || g.state == motion::GripState::Short)) ++s.notInHandHeld;
        if (g.state == motion::GripState::Short) {
            s.maxShort = std::max(s.maxShort, g.shortfall);
            s.sumShort += g.shortfall;
        }
        if (g.state == motion::GripState::Held || g.state == motion::GripState::Short) {
            // The hold point, measured in the world from the drawn pose.
            const Vec3 hold = motion.skeletonToWorld(pose.models()[static_cast<usize>(h.hand)].transformPoint(h.holdPoint));
            const combat::BladePose sword = y.game.fighter().renderPose(1.0f);
            const f32 d = pointSegment(hold, sword.guard() + sword.direction * f.held.holdMin,
                                       sword.guard() + sword.direction * f.held.holdMax);
            if (g.state == motion::GripState::Held) s.maxHandError = std::max(s.maxHandError, d);
            const Vec3 axis = motion.equipment().heldRotation.rotate({0, 0, 1});
            s.maxAxisError = std::max(s.maxAxisError, std::atan2(Vec3::cross(axis, sword.direction).length(), Vec3::dot(axis, sword.direction)));
            // The fingers close round the handle, outside it: every 2nd and 3rd
            // phalanx at handle radius + finger radius from the hand's grip axis.
            {
                const Quat hr = motion::jointModelRotation(*c.asset().data().skeleton, pose, static_cast<u32>(h.hand));
                const Vec3 centre = pose.models()[static_cast<usize>(h.hand)].transformPoint(h.holdPoint);
                const Vec3 ax = (hr * h.holdRotation).rotate({0, 0, 1});
                for (const auto& finger : h.fingers)
                    for (usize k = 1; k < 3; ++k) {
                        if (finger[k] < 0) continue;
                        const Vec3 dv = jointAt(pose, finger[k]) - centre;
                        const f32 r = (dv - ax * Vec3::dot(dv, ax)).length();
                        s.minFinger = std::min(s.minFinger, r);
                        s.maxFinger = std::max(s.maxFinger, r);
                    }
            }
            s.minElbow = std::min(s.minElbow, g.elbow);
            s.maxElbow = std::max(s.maxElbow, g.elbow);
            const Vec3 wrist = motion.skeletonToWorld(jointAt(pose, h.hand));
            const Vec3 nominal = sword.guard() + sword.direction * f.held.holdNominal;
            if (haveWrist) {
                const f32 hand = (wrist - lastWrist).length(), handle = (nominal - lastHold).length();
                s.maxWristStep = std::max(s.maxWristStep, hand);
                s.maxSwordStep = std::max(s.maxSwordStep, handle);
                s.maxStepExcess = std::max(s.maxStepExcess, hand - handle);
            }
            lastWrist = wrist;
            lastHold = nominal;
            haveWrist = true;
        } else {
            haveWrist = false;
        }
        // The body's action is the gameplay's on this very frame.
        const motion::AnimatorDebug& dbg = c.animator().debug();
        const u16 expected = f.action.action == PlayerAction::None ? motion::kNoAction
                                                                   : c.asset().actionIndex(playerActionName(f.action.action), f.equipment);
        if (expected != motion::kNoAction && dbg.action != motion::kNoAction && dbg.action != expected) ++s.actionMismatch;
        if (expected == motion::kNoAction && dbg.action != motion::kNoAction) ++s.actionMismatch;
    }
};

// Ticks the yard for `seconds`, two ticks a frame (60 Hz frames, 120 Hz ticks), the body every frame.
void play(Yard& y, Body* b, f32 seconds, Stats& s, const PlayerCommands& held = {}, const CharacterInput& input = {}) {
    const int frames = static_cast<int>(std::lround(seconds * 60.0f));
    for (int i = 0; i < frames; ++i) {
        for (int t = 0; t < 2; ++t) {
            y.tick(held, input);
            if (b) b->show.afterTick(y.game, y.dt);
        }
        if (b) b->frame(y, 2.0f * y.dt, s);
    }
}
void press(Yard& y, Body* b, bool PlayerCommands::*command, Stats& s, const PlayerCommands& held = {}, const CharacterInput& input = {}) {
    PlayerCommands c = held;
    c.*command = true;
    y.tick(c, input);
    if (b) b->show.afterTick(y.game, y.dt);
    y.tick(held, input);
    if (b) {
        b->show.afterTick(y.game, y.dt);
        b->frame(y, 2.0f * y.dt, s);
    }
}

std::string line(const char* name, const Stats& s) {
    const f32 n = static_cast<f32>(std::max(s.frames, 1u));
    return std::format("  {:<26} frames {:4} held {:5.1f}% short {:5.1f}% (max {:.3f} m, mean {:.3f}) released {:4.1f}% none {:4.1f}% | "
                       "hand err {:.4f} m bone err {:.6f} m axis err {:.6f} rad elbow {:.0f}..{:.0f} deg step: wrist {:.3f} handle {:.3f} excess {:.3f} m fingers {:.3f}..{:.3f} m",
                       name, s.frames, 100.0f * s.held / n, 100.0f * s.shortGrip / n, s.maxShort,
                       s.shortGrip ? s.sumShort / static_cast<f32>(s.shortGrip) : 0.0f, 100.0f * s.released / n, 100.0f * s.none / n,
                       s.maxHandError, s.maxBoneError, s.maxAxisError, s.minElbow * 57.2958f, s.maxElbow * 57.2958f, s.maxWristStep, s.maxSwordStep, s.maxStepExcess, s.minFinger, s.maxFinger);
}

// The script every scenario at one place runs: rest, light chain, heavy, guard
// (and an attack out of it), a walk in guard, a light attack cut by a dodge.
void routine(Yard& y, Body* b, Stats& s) {
    play(y, b, 0.4f, s);
    press(y, b, &PlayerCommands::lightAttack, s);
    play(y, b, 0.15f, s);
    press(y, b, &PlayerCommands::lightAttack, s);
    play(y, b, 0.15f, s);
    press(y, b, &PlayerCommands::lightAttack, s);
    play(y, b, 0.6f, s);
    press(y, b, &PlayerCommands::heavyAttack, s);
    play(y, b, 1.0f, s);
    PlayerCommands guard{};
    guard.guardHeld = true;
    play(y, b, 0.5f, s, guard);
    press(y, b, &PlayerCommands::lightAttack, s, guard);
    play(y, b, 0.5f, s);
    CharacterInput walk{};
    walk.move = Vec3{0.7f, 0.0f, 0.0f};
    play(y, b, 0.6f, s, guard, walk);
    play(y, b, 0.3f, s);
    press(y, b, &PlayerCommands::lightAttack, s);
    PlayerCommands dodge{};
    dodge.dodge = true;
    dodge.dodgeDirection = Vec3{1.0f, 0.0f, 0.0f};
    y.tick(dodge);
    if (b) b->show.afterTick(y.game, y.dt);
    play(y, b, 0.8f, s);
    y.rest();
    if (b) b->show.afterTick(y.game, y.dt);
}

// Where the player stands: the yard (open ground at the spawn) and each station of the bench.
struct Place {
    const char* name;
    Vec3 feet;
    Vec3 look;
};

} // namespace

// Where the hands go and how fast, and how the chest turns, through a clip,
// in the character's frame (+X right, +Y up, +Z front): what a window is read from.
int traceClip(const char* name) {
    VillageMotionOptions o{};
    o.characterPath = kRoot / "assets" / "characters" / "villager.glb";
    o.showcase = false;
    VillageMotion m;
    std::string error;
    if (!m.loadHeadless(o, &error)) { std::cerr << error << '\n'; return 1; }
    const CharacterAsset& a = m.player()->asset();
    const SkinnedModelData& d = a.data();
    const i32 c = d.findClip(name);
    if (c < 0) { std::cerr << "no clip " << name << '\n'; return 1; }
    const motion::AnimationClip& clip = d.clips[static_cast<usize>(c)].clip;
    const motion::Skeleton& sk = *d.skeleton;
    const Quat s2c = a.locomotion().rig.skeletonToCharacter;
    const i32 hr = d.findJoint("hand_r"), hl = d.findJoint("hand_l"), chest = d.findJoint("spine_03");
    motion::Pose pose(sk);
    Vec3 lastR{}, lastL{};
    f32 yaw0 = 0.0f;
    std::cout << std::format("{} {:.3f} s\n   t   R speed  R (x y z)            L speed  L (x y z)            chest yaw pitch\n", name, clip.duration());
    const int n = static_cast<int>(std::ceil(clip.duration() * 30.0f));
    for (int i = 0; i <= n; ++i) {
        const f32 t = std::min(static_cast<f32>(i) / 30.0f, clip.duration());
        if (clip.sample(sk, pose, t, motion::TimeMode::Clamp) != motion::SampleError::None || !pose.evaluate(sk)) return 1;
        const Vec3 r = s2c.rotate(jointAt(pose, hr)), l = s2c.rotate(jointAt(pose, hl));
        const Vec3 fwd = s2c.rotate(motion::jointModelRotation(sk, pose, static_cast<u32>(chest)).rotate({0, 0, 1}));
        const f32 yaw = std::atan2(fwd.x, fwd.z), pitch = std::asin(std::clamp(fwd.y, -1.0f, 1.0f));
        if (i == 0) yaw0 = yaw;
        std::cout << std::format("{:5.2f} {:7.2f}  ({:5.2f} {:5.2f} {:5.2f})  {:7.2f}  ({:5.2f} {:5.2f} {:5.2f})  {:6.0f} {:5.0f}\n", t,
                                 i ? (r - lastR).length() * 30.0f : 0.0f, r.x, r.y, r.z, i ? (l - lastL).length() * 30.0f : 0.0f, l.x, l.y,
                                 l.z, (yaw - yaw0) * 57.2958f, pitch * 57.2958f);
        lastR = r;
        lastL = l;
    }
    return 0;
}

// The added cost of the M7 layers (a light attack over and over and a sword in
// the hand) against locomotion alone, same asset, same process, alternated.
int benchLayers() {
    VillageMotionOptions o{};
    o.characterPath = kRoot / "assets" / "characters" / "villager.glb";
    o.showcase = false;
    VillageMotion m;
    std::string error;
    if (!m.loadHeadless(o, &error)) { std::cerr << error << '\n'; return 1; }
    const CharacterAsset& a = m.player()->asset();
    std::shared_ptr<const CharacterAsset> shared(&a, [](const CharacterAsset*) {});
    const motion::Skeleton& sk = *a.data().skeleton;
    motion::Pose bind(sk);
    (void)bind.evaluate(sk);
    const math::Affine3x4& sh = bind.models()[static_cast<usize>(a.actions().hand.upper)];
    const Vec3 shoulder{sh.m[0][3], sh.m[1][3], sh.m[2][3]};
    const Quat c2s = a.locomotion().rig.skeletonToCharacter.conjugate();
    const u16 light = a.actionIndex("light_attack", "one_handed_blade");
    for (const u32 count : {1u, 8u}) {
        std::vector<std::unique_ptr<AnimatedCharacter>> base, layered;
        for (u32 c = 0; c < count; ++c) {
            base.push_back(std::make_unique<AnimatedCharacter>(shared, nullptr));
            layered.push_back(std::make_unique<AnimatedCharacter>(shared, nullptr));
        }
        std::vector<f64> tb, tl;
        const f32 dt = 1.0f / 60.0f;
        u32 allocations = 0;
        for (u32 f = 0; f < 1230; ++f) {
            const auto run = [&](bool m7, std::vector<std::unique_ptr<AnimatedCharacter>>& set) {
                const auto t0 = std::chrono::steady_clock::now();
                for (u32 c = 0; c < count; ++c) {
                    motion::AnimatorInput in{dt, 1.0f + 0.25f * static_cast<f32>(c), true, false, 0.0f};
                    motion::ActionInput act{};
                    motion::GripRequest grip{};
                    if (m7) {
                        const f32 clock = static_cast<f32>(f) * dt + 0.05f * static_cast<f32>(c);
                        const f32 t = std::fmod(clock, 0.46f);
                        act.action = light;
                        act.phase = t < 0.10f ? motion::ActionPhase::Enter : t < 0.22f ? motion::ActionPhase::Active : motion::ActionPhase::Recover;
                        act.progress = t < 0.10f ? t / 0.10f : t < 0.22f ? (t - 0.10f) / 0.12f : (t - 0.22f) / 0.24f;
                        act.instance = 1u + static_cast<u32>(clock / 0.46f);
                        grip.active = true;
                        grip.origin = shoulder + c2s.rotate({0.10f, -0.05f, 0.38f + 0.05f * std::sin(t * 12.0f)});
                        grip.axis = c2s.rotate(Vec3{0.1f, 0.5f, 1.0f}.normalized());
                        in.action = &act;
                        in.grip = &grip;
                    }
                    (void)set[c]->update(in);
                }
                return std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count();
            };
            const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
            const f64 b = (f & 1u) ? run(false, base) : 0.0;
            const f64 l = run(true, layered);
            const f64 b2 = (f & 1u) ? 0.0 : run(false, base);
            allocations += static_cast<u32>(MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations);
            if (f >= 30) {
                tb.push_back(b + b2);
                tl.push_back(l);
            }
        }
        std::sort(tb.begin(), tb.end());
        std::sort(tl.begin(), tl.end());
        std::cout << std::format("{} character(s), us per frame (update + palette), 1200 frames interleaved:\n"
                                 "  locomotion only     min {:7.1f}  median {:7.1f}  p95 {:7.1f}\n"
                                 "  M7 action + grip    min {:7.1f}  median {:7.1f}  p95 {:7.1f}\n"
                                 "  added (median)      {:+.1f} us ({:+.1f} per character); allocations {}{}\n",
                                 count, tb.front(), tb[tb.size() / 2], tb[tb.size() * 95 / 100], tl.front(), tl[tl.size() / 2],
                                 tl[tl.size() * 95 / 100], tl[tl.size() / 2] - tb[tb.size() / 2],
                                 (tl[tl.size() / 2] - tb[tb.size() / 2]) / count, allocations,
                                 MemoryTracker::isEnabled() ? "" : " (not counted in this build)");
    }
    return 0;
}

// Where the fingers of the closed hand are around the hold: distance of every
// finger joint from the grip axis and its angle round it (hand frame), for the
// grip clip's fingers on the bind pose.
int argc_ = 0;
int handReport() {
    VillageMotionOptions o{};
    o.characterPath = kRoot / "assets" / "characters" / "villager.glb";
    o.showcase = false;
    VillageMotion m;
    std::string error;
    if (!m.loadHeadless(o, &error)) { std::cerr << error << '\n'; return 1; }
    const CharacterAsset& a = m.player()->asset();
    const SkinnedModelData& d = a.data();
    const motion::Skeleton& sk = *d.skeleton;
    const motion::ActionSet& set = a.actions();
    motion::Pose pose(sk);
    if (!pose.evaluate(sk)) return 1;
    if (!set.gripPose.empty() && set.fingerMask)
        (void)motion::PoseBlender::maskedTwo(sk, pose, set.gripPose[0], *set.fingerMask, 1.0f, pose);
    if (!pose.evaluate(sk)) return 1;
    const bool wrap = !(argc_ > 2); // --hand raw: the grip clip's fingers only
    if (wrap) {
        std::cout << std::format("phalanges placed round the handle: {}\n", motion::wrapFingers(sk, pose, set.hand, 0.019f, 1.0f));
        if (!pose.evaluate(sk)) return 1;
    }
    const i32 h = set.hand.hand;
    const math::Affine3x4& hm = pose.models()[static_cast<usize>(h)];
    const Vec3 wrist = jointAt(pose, h);
    const Quat hr = motion::jointModelRotation(sk, pose, static_cast<u32>(h));
    const Vec3 hold = hm.transformPoint(set.hand.holdPoint);
    const Quat eq = (hr * set.hand.holdRotation).normalized();
    const Vec3 ax = eq.rotate({0, 0, 1}), ex = eq.rotate({1, 0, 0}), ey = eq.rotate({0, 1, 0});
    std::cout << std::format("hold {:.3f} m from the wrist; axis in skeleton ({:.2f} {:.2f} {:.2f})\n", (hold - wrist).length(), ax.x, ax.y, ax.z);
    std::cout << "joint            along(m)  radius(m)  angle(deg)   [equipment frame: z along the grip, x edge, y flat]\n";
    for (const char* f : {"thumb", "index", "middle", "ring", "pinky"})
        for (int k = 1; k <= 3; ++k) {
            const std::string name = std::format("{}_0{}_r", f, k);
            const i32 j = d.findJoint(name);
            if (j < 0) continue;
            const Vec3 p = jointAt(pose, j) - hold;
            const f32 along = Vec3::dot(p, ax);
            const Vec3 r = p - ax * along;
            std::cout << std::format("{:<14} {:9.3f} {:10.3f} {:11.0f}\n", name, along, r.length(),
                                     std::atan2(Vec3::dot(r, ey), Vec3::dot(r, ex)) * 57.2958f);
        }
    return 0;
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) g_report |= std::strcmp(argv[i], "--report") == 0;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--hand") == 0) {
            argc_ = argc - i;
            return handReport();
        }
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--bench") == 0) return benchLayers();
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--trace") == 0) return traceClip(argv[i + 1]);
    Yard yard;
    if (!yard.ok) return 1;
    sandbox::BladeLab lab;
    lab.build(yard.world, kBench);
    Body body;
    if (!body.ok) return 1;

    std::vector<Place> places{{"yard (spawn)", yard.manifest.spawnPosition(), {0, 0, 1}}};
    for (usize st = 0; st < sandbox::BladeLab::kStations; ++st) {
        const auto station = static_cast<sandbox::BladeLab::Station>(st);
        places.push_back({sandbox::BladeLab::stationName(station).data(), lab.stand(station), {0, -0.05f, 1}});
    }
    // Close to the wall: half a metre from its face.
    places.push_back({"wall, 0.5 m", lab.stand(sandbox::BladeLab::Station::Wall) + Vec3{0, 0, 0.30f}, {0, -0.05f, 1}});
    places.push_back({"corridor, turned", lab.stand(sandbox::BladeLab::Station::Corridor) + Vec3{0, 0, 0.6f}, {1, 0, 0.2f}});

    Stats total{};
    report("M7 grip of the solid sword (60 Hz frames, 120 Hz ticks):");
    for (const Place& p : places) {
        Stats s{};
        yard.stand(p.feet);
        yard.look(p.look);
        body.cut = true;
        lab.reset(yard.world);
        routine(yard, &body, s);
        report(line(p.name, s));
        // Per place: the arm is never stretched, the hand on the handle when
        // it holds, the drawn axis the sword's, nothing held out of the hand.
        AGI_EXPECT(s.maxBoneError < 1.0e-4f);
        AGI_EXPECT(s.maxHandError < 0.003f);
        AGI_EXPECT(s.maxAxisError < 1.0e-3f);
        AGI_EXPECT(s.notInHandHeld == 0u);
        AGI_EXPECT(s.actionMismatch == 0u);
        // The elbow never folds tighter than the arm allows (GripSettings: 0.55 rad).
        AGI_EXPECT(s.minElbow >= 0.55f - 0.01f);
        // Fingers on the handle's surface: 0.019 + 0.009 m, within 1 mm (none inside the grip).
        AGI_EXPECT(s.minFinger >= 0.027f && s.maxFinger <= 0.029f);
        // In the open (nothing near), the sword is in reach: measured 1.6 % of
        // frames short by at most 8 mm (the heavy cut passing by the shoulder).
        if (p.feet.x == yard.manifest.spawnPosition().x && p.feet.z == yard.manifest.spawnPosition().z) {
            AGI_EXPECT(s.shortGrip * 20u <= s.frames); // 5 %
            AGI_EXPECT(s.maxShort < 0.02f);
        }
        total.frames += s.frames;
        total.held += s.held;
        total.shortGrip += s.shortGrip;
        total.maxShort = std::max(total.maxShort, s.maxShort);
        total.sumShort += s.sumShort;
        total.released += s.released;
        total.none += s.none;
        total.maxHandError = std::max(total.maxHandError, s.maxHandError);
        total.maxBoneError = std::max(total.maxBoneError, s.maxBoneError);
        total.maxAxisError = std::max(total.maxAxisError, s.maxAxisError);
        total.minElbow = std::min(total.minElbow, s.minElbow);
        total.maxElbow = std::max(total.maxElbow, s.maxElbow);
        total.maxWristStep = std::max(total.maxWristStep, s.maxWristStep);
        total.maxSwordStep = std::max(total.maxSwordStep, s.maxSwordStep);
        total.maxStepExcess = std::max(total.maxStepExcess, s.maxStepExcess);
        total.minFinger = std::min(total.minFinger, s.minFinger);
        total.maxFinger = std::max(total.maxFinger, s.maxFinger);
    }
    report(line("all", total));

    // A closet 0.8 m wide with a block over the sword's shoulder: the solid
    // sword finds the only pose there is in the hand (down beside the body,
    // stopped at contact) and the hand holds it there; never one frame held
    // while the sword is not in the hand.
    {
        const Vec3 at = kBench + Vec3{-4.0f, 0.0f, -4.5f};
        std::vector<BodyHandle> walls;
        const auto wall = [&](const Vec3& half, const Vec3& p) {
            walls.push_back(yard.world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), at + p));
        };
        wall({0.03f, 1.5f, 0.46f}, {0.43f, 1.5f, 0.0f});
        wall({0.03f, 1.5f, 0.46f}, {-0.43f, 1.5f, 0.0f});
        wall({0.46f, 1.5f, 0.03f}, {0.0f, 1.5f, 0.43f});
        wall({0.46f, 1.5f, 0.03f}, {0.0f, 1.5f, -0.43f});
        wall({0.46f, 0.05f, 0.46f}, {0.0f, 1.95f, 0.0f});
        const BodyHandle block = yard.world.createBody(BodyType::Static, Collider::makeBox({0.115f, 0.08f, 0.14f}), PhysicsMaterial::stone(),
                                                       at + Vec3{0.285f, 1.82f, 0.26f});
        yard.world.updateBroadphase();
        yard.stand(at + Vec3{0.0f, 0.02f, 0.0f});
        yard.look({0, 0, 1});
        body.cut = true;
        Stats s{};
        play(yard, &body, 0.6f, s);
        const combat::BladeStatus status = yard.game.fighter().solid().status();
        const Vec3 feet = yard.character->position() - at;
        const combat::BladePose kept = yard.game.fighter().solidPose();
        report(std::format("  closet with a block over the shoulder: feet ({:.2f}, {:.2f}, {:.2f}) from the closet, sword {} (dir {:.2f} {:.2f} {:.2f}, grip {:.2f}), "
                           "grip {} ({} frames held while not in the hand)",
                           feet.x, feet.y, feet.z, combat::bladeStatusName(status), kept.direction.x, kept.direction.y, kept.direction.z, kept.grip,
                           motion::gripStateName(body.motion.equipment().grip.state), s.notInHandHeld));
        AGI_EXPECT(s.notInHandHeld == 0u);
        AGI_EXPECT(yard.game.fighter().canStrike() == (body.motion.equipment().grip.state == motion::GripState::Held ||
                                                       body.motion.equipment().grip.state == motion::GripState::Short));
        AGI_EXPECT(s.maxHandError < 0.003f && s.maxBoneError < 1.0e-4f);
        (void)yard.world.removeBody(block);
        yard.world.updateBroadphase();
        Stats back{};
        play(yard, &body, 0.6f, back);
        report(std::format("  block removed: sword {}, grip {}", combat::bladeStatusName(yard.game.fighter().solid().status()),
                           motion::gripStateName(body.motion.equipment().grip.state)));
        AGI_EXPECT(yard.game.fighter().canStrike());
        AGI_EXPECT(body.motion.equipment().grip.state == motion::GripState::Held ||
                   body.motion.equipment().grip.state == motion::GripState::Short);
        for (const BodyHandle w : walls) (void)yard.world.removeBody(w);
        yard.world.updateBroadphase();
    }

    // The sword leaves the hand (Withdrawn, Obstructed, or nothing to hold):
    // the hand stops holding on that same frame and goes back to the
    // animation over ActionSet::gripRelease, never holding a pose that is gone.
    {
        yard.stand(yard.manifest.spawnPosition());
        yard.look({0, 0, 1});
        body.cut = true;
        Stats s{};
        play(yard, &body, 0.3f, s);
        AGI_EXPECT(body.motion.equipment().grip.state == motion::GripState::Held);
        const CombatFrame f = body.show.frame(yard.game, 1.0f, yard.dt);
        PlayerMotionState m{};
        m.feet = yard.character->position();
        m.up = yard.character->up();
        m.aim = yard.lookDir;
        m.combat = true;
        m.visible = true;
        m.dt = 1.0f / 60.0f;
        m.held = f.held;
        m.held.active = false; // what the presentation says when the sword is not in the hand
        body.motion.beginFrame();
        body.motion.updatePlayer(m);
        AGI_EXPECT(body.motion.equipment().grip.state == motion::GripState::Releasing);
        const f32 release = body.motion.player()->asset().actions().gripRelease;
        for (int i = 0; i < static_cast<int>(std::ceil(release * 60.0f)) + 1; ++i) {
            body.motion.beginFrame();
            body.motion.updatePlayer(m);
        }
        AGI_EXPECT(body.motion.equipment().grip.state == motion::GripState::None);
        m.held.active = true; // back in the hand: held at once
        body.motion.beginFrame();
        body.motion.updatePlayer(m);
        AGI_EXPECT(body.motion.equipment().grip.state == motion::GripState::Held);
    }

    // The gameplay with the body and without it: the same, bit for bit (the
    // presentation and the body only read).
    {
        const auto run = [&](bool withBody) {
            Yard y;
            Stats s{};
            if (withBody) {
                Body b;
                routine(y, &b, s);
            } else {
                routine(y, nullptr, s);
            }
            const rpg::RpgWorld& rpg = y.game.rpg();
            return std::format("{:a} {:a} {:a} | {:a} {:a} | {} {} {}", y.character->position().x, y.character->position().y,
                               y.character->position().z, rpg.resource(y.game.player(), rpg::Resource::Stamina),
                               rpg.resource(y.game.player(), rpg::Resource::Mana), y.game.fighter().attackSerial(), y.game.dodges(),
                               static_cast<int>(y.game.fighter().phase()));
        };
        const std::string a = run(true), b = run(false);
        report("  gameplay with body:    " + a);
        report("  gameplay without body: " + b);
        AGI_EXPECT(a == b);
    }

    // One clip replaced by another (tests/data/villager_alternate.actions: the
    // light attack with a sword shows Punch_Cross, other windows, other
    // duration), nothing else changed: the gameplay is the same bit for bit,
    // the body shows the other clip on the same frames.
    {
        struct Run {
            std::string gameplay;
            std::vector<f32> chest;      // chest yaw, every frame
            std::vector<std::string> clip; // the clip shown, every frame
        };
        const auto run = [&](const std::filesystem::path& actions) {
            Yard y;
            Body b(actions);
            Run r{};
            Stats s{};
            const auto sample = [&]() {
                const AnimatedCharacter& c = *b.motion.player();
                const motion::AnimatorDebug& d = c.animator().debug();
                r.clip.push_back(d.action == motion::kNoAction ? std::string("-") : c.asset().actionSpecs()[d.action].clip);
                const i32 chest = c.asset().data().findJoint("spine_03");
                const Vec3 f = motion::jointModelRotation(*c.asset().data().skeleton, c.animator().pose(), static_cast<u32>(chest)).rotate({0, 0, 1});
                r.chest.push_back(std::atan2(f.x, f.z));
            };
            for (int k = 0; k < 3; ++k) {
                press(y, &b, &PlayerCommands::lightAttack, s);
                sample();
                for (int i = 0; i < 40; ++i) {
                    play(y, &b, 1.0f / 60.0f, s);
                    sample();
                }
            }
            const rpg::RpgWorld& rpg = y.game.rpg();
            r.gameplay = std::format("{:a} {:a} {:a} | {:a} | {} {} {}", y.character->position().x, y.character->position().y,
                                     y.character->position().z, rpg.resource(y.game.player(), rpg::Resource::Stamina),
                                     y.game.fighter().attackSerial(), static_cast<int>(y.game.fighter().phase()), s.actionMismatch);
            AGI_EXPECT(s.actionMismatch == 0u && s.maxBoneError < 1.0e-4f);
            return r;
        };
        const Run base = run({});
        const Run swap = run(kRoot / "tests" / "data" / "villager_alternate.actions");
        report("  clip swap, gameplay (Sword_Attack): " + base.gameplay);
        report("  clip swap, gameplay (Punch_Cross):  " + swap.gameplay);
        AGI_EXPECT(base.gameplay == swap.gameplay);
        u32 swordFrames = 0, punchFrames = 0, differ = 0;
        f32 chestDiff = 0.0f;
        for (usize i = 0; i < base.clip.size() && i < swap.clip.size(); ++i) {
            swordFrames += base.clip[i] == "Sword_Attack" ? 1u : 0u;
            punchFrames += swap.clip[i] == "Punch_Cross" ? 1u : 0u;
            differ += (base.clip[i] == "-") != (swap.clip[i] == "-") ? 1u : 0u; // shown on the same frames
            chestDiff = std::max(chestDiff, std::fabs(base.chest[i] - swap.chest[i]));
        }
        report(std::format("  clip swap: Sword_Attack on {} frames, Punch_Cross on {} (frames where only one shows: {}), chest differs up to {:.0f} deg",
                           swordFrames, punchFrames, differ, chestDiff * 57.2958f));
        AGI_EXPECT(swordFrames > 0u && swordFrames == punchFrames && differ == 0u);
        AGI_EXPECT(chestDiff > 0.05f);
    }
    // Responsiveness. Frames of four ticks (30 Hz frames, 120 Hz ticks): a
    // spell cast inside a frame is seen once, on that frame, never twice;
    // a dodge that cuts an attack is shown cut on the frame it happened; the
    // body's action is the gameplay's on every one of those frames.
    {
        Yard y;
        Body b;
        Stats s{};
        y.look({0.0f, -0.4f, 1.0f}); // the ground ahead: where the field goes
        y.rest();
        y.select(Ability::GravityField);
        const auto frame4 = [&](const PlayerCommands& first) {
            for (int t = 0; t < 4; ++t) {
                y.tick(t == 0 ? first : PlayerCommands{});
                b.show.afterTick(y.game, y.dt);
            }
            b.frame(y, 4.0f * y.dt, s);
        };
        for (int i = 0; i < 10; ++i) frame4({});
        u32 casts = 0;
        for (int k = 0; k < 3; ++k) {
            PlayerCommands c{};
            c.cast = true;
            const u32 before = b.show.castsSeen();
            frame4(c);
            const u32 seen = b.show.castsSeen() - before;
            casts += seen;
            const motion::AnimatorDebug& d = b.motion.player()->animator().debug();
            AGI_EXPECT(seen == 1u);
            AGI_EXPECT(d.action != motion::kNoAction && b.motion.player()->asset().actionSpecs()[d.action].action == "cast_release");
            for (int i = 0; i < 20; ++i) frame4({});
            y.rest();
        }
        report(std::format("  casts in 4-tick frames: {} seen for 3 cast", casts));
        // A light attack, then a dodge in its windup: the frame of the dodge shows the recovery.
        PlayerCommands light{};
        light.lightAttack = true;
        frame4(light);
        const u32 changes = b.motion.player()->animator().debug().actionChanges;
        PlayerCommands dodge{};
        dodge.dodge = true;
        dodge.dodgeDirection = Vec3{-1.0f, 0.0f, 0.0f};
        y.tick(dodge);
        b.show.afterTick(y.game, y.dt);
        b.frame(y, y.dt, s);
        const combat::SwordPhase after = y.game.fighter().phase();
        const motion::AnimatorDebug& d = b.motion.player()->animator().debug();
        report(std::format("  dodge in an attack: fighter {}, body {} ({} changes)", combat::swordPhaseName(after),
                           motion::actionPhaseName(d.actionPhase), d.actionChanges - changes));
        AGI_EXPECT(after == combat::SwordPhase::Recovery || after == combat::SwordPhase::Idle);
        AGI_EXPECT(after != combat::SwordPhase::Recovery || d.actionPhase == motion::ActionPhase::Recover);
        AGI_EXPECT(s.actionMismatch == 0u);
    }
    // Equipment from the inventory, as the weapons menu changes it: the sword
    // in the hand (drawn there, none stowed), taken off (none in the hand, the
    // carried one on the back), put back (in the hand again). Never two drawn,
    // never one missing; the hand holds what the fighter holds in every case.
    {
        Yard y;
        Body b;
        Stats s{};
        play(y, &b, 0.2f, s);
        const auto drawn = [&]() {
            const CombatFrame f = b.show.frame(y.game, 1.0f, y.dt);
            return std::pair<bool, bool>{f.drawInHand, b.motion.equipment().stowed};
        };
        AGI_EXPECT(y.game.armed() && drawn() == std::make_pair(true, false));
        const inventory::ItemId sword = y.game.inventory().equipped(kPlayerHolder, inventory::EquipSlot::MainHand);
        AGI_EXPECT(sword != inventory::kNoItem);
        (void)y.game.activateItem(sword); // takes it off
        play(y, &b, 0.2f, s);
        AGI_EXPECT(!y.game.armed() && drawn() == std::make_pair(false, true));
        AGI_EXPECT(b.motion.equipment().grip.state == motion::GripState::Held); // the fist where the fighter strikes from
        (void)y.game.activateItem(sword); // puts it back
        play(y, &b, 0.2f, s);
        AGI_EXPECT(y.game.armed() && drawn() == std::make_pair(true, false));
        report(std::format("  equipment: armed -> unarmed (sword on the back) -> armed; {} frames, notInHandHeld {}", s.frames, s.notInHandHeld));
        AGI_EXPECT(s.notInHandHeld == 0u && s.actionMismatch == 0u);
    }
    // A manifest made for another rig is refused whole, with the reason; the
    // body then shows no action and nothing else changes.
    {
        Body wrong(kRoot / "tests" / "data" / "villager_wrong_rig.actions");
        const std::string& why = wrong.motion.player()->asset().actionsError();
        report("  wrong rig: " + why);
        AGI_EXPECT(why.find("rig 'mixamo'") != std::string::npos);
        AGI_EXPECT(wrong.motion.player()->asset().actionSpecs().empty());
    }

    // No allocation per frame of the body (counted where the build counts).
    {
        yard.stand(yard.manifest.spawnPosition());
        Stats s{};
        play(yard, &body, 0.3f, s);
        const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
        routine(yard, &body, s);
        const u64 allocations = MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
        if (MemoryTracker::isEnabled()) {
            report(std::format("  allocations in a routine (gameplay and body): {}", allocations));
            // The gameplay allocates on its own (messages); the body must not add any: measured alone below.
        }
        const CpuMemorySnapshot b0 = MemoryTracker::captureSnapshot();
        for (int i = 0; i < 120; ++i) body.frame(yard, 1.0f / 60.0f, s);
        const u64 bodyAllocations = MemoryTracker::diff(b0, MemoryTracker::captureSnapshot()).allocations;
        if (MemoryTracker::isEnabled()) {
            report(std::format("  allocations in 120 body frames: {}", bodyAllocations));
            AGI_EXPECT(bodyAllocations == 0u);
        }
    }

    if (g_failures == 0) std::cout << "agi_motion_combat_tests: all passed\n";
    return g_failures;
}
