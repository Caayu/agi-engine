// AGI Motion — feet against the ground, measured in the world (M6, stage F).
// The real CharacterController walks a small world (flat floor, a ramp, a
// flight of steps) by scripted input; the player's body is VillageMotion's,
// as the village draws it (feet, up, visual facing, model front). Every tick
// the toe and ankle joints are put in the world and compared with the ground
// under them (a ray): how fast a planted foot slides, how deep a foot goes
// into the ground, how high the lower foot floats while the character stands
// on the ground, and how far any joint jumps between two ticks.
//   agi_motion_locomotion_tests [--character FILE] [--report] [--csv OUT]
// Without --report it checks the bounds this milestone promises; with it, it
// prints every scenario (the numbers of the M6 document).
#include "../sandbox/src/motion/VillageMotion.hpp"

#include "agi/motion/CharacterController.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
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
constexpr f32 kDt = 1.0f / 120.0f;

f32 percentile(std::vector<f32> v, f32 p) {
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<usize>(p * static_cast<f32>(v.size())))];
}

struct World {
    PhysicsWorld physics{};
    World() {
        physics.config().fixedDeltaTime = kDt;
        auto box = [&](Vec3 half, Vec3 pos, math::Quat r = math::Quat::identity()) {
            physics.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), pos, r);
        };
        box({80.0f, 0.5f, 80.0f}, {0.0f, -0.5f, 0.0f});                          // floor
        // A 15-degree ramp along +X from x = 20 to x = 32, then a landing.
        const f32 slope = math::radians(15.0f);
        const f32 run = 12.0f, rise = run * std::tan(slope);
        box({run / std::cos(slope) * 0.5f, 0.25f, 3.0f}, {26.0f, rise * 0.5f - 0.25f / std::cos(slope), 30.0f},
            math::Quat::fromAxisAngle({0, 0, 1}, slope));
        box({4.0f, rise * 0.5f, 3.0f}, {36.0f, rise * 0.5f, 30.0f});
        // Steps along -X: eight of 0.18 m by 0.32 m, from x = -20.
        for (int i = 0; i < 8; ++i) {
            const f32 h = 0.18f * static_cast<f32>(i + 1);
            box({0.16f, h * 0.5f, 3.0f}, {-20.0f - 0.32f * static_cast<f32>(i) - 0.16f, h * 0.5f, -30.0f});
        }
        box({4.0f, 0.72f, 3.0f}, {-20.0f - 2.56f - 4.0f, 0.72f, -30.0f});
    }
};

struct FootStats {
    std::vector<f32> slide;       // m/s, planted toe, horizontal
    std::vector<f32> slideRatio;  // slide / character speed
    std::vector<f32> depth;       // m, toe or ankle below the ground (positive = inside)
    std::vector<f32> lowFloat;    // m, the lower foot above the ground while grounded and walking
    f32 worstJump{0.0f};          // m, largest per-tick move of any joint, model space
    std::vector<f32> ik;          // m, how far the contact IK moved a toe from the animation
    u32 ticks{0};
    // M6, air.
    f32 airDepth{-1.0f};          // m, deepest sole under the ground while the controller is airborne (> 0: shown landing early)
    f32 landJump{0.0f};           // m, largest per-tick joint move in the 0.3 s after a touch-down
    u32 jumps{0}, lands{0}, dodges{0};
    f32 dodgeTurn{0.0f};          // rad, how far the drawn hips turned during a dodge (a dodge keeps its facing)
    std::vector<f32> animateUs;   // the player's whole update (ground rays, animator, palette), as the village times it
    f32 reachShort{0.0f};         // m, worst IK target the leg could not reach while grounded
    f32 pelvisStep{0.0f};         // m, largest per-tick change of the pelvis drop
};

struct Scenario {
    std::string name;
    Vec3 start;
    // Input of tick i (time t): world move, sprint.
    std::function<CharacterInput(f32 t)> input;
    f32 seconds;
    f32 skip{1.0f}; // seconds before measuring
    bool strafe{false}; // the facing held along +Z (guard): directional clips
    // M6: a dodge asked for at time t (non-zero direction), as ArcanaGame asks it.
    std::function<Vec3(f32 t)> dodge{};
};

struct Probe {
    sandbox::VillageMotion body;
    i32 toe[2]{-1, -1}, ankle[2]{-1, -1}, thigh[2]{-1, -1};
    f32 toeRest{0.0f}, ankleRest{0.0f};  // joint heights over the soles in the bind pose
    std::ofstream* csv{nullptr};

    bool load(const std::filesystem::path& file) {
        sandbox::VillageMotionOptions o{};
        o.characterPath = file;
        o.showcase = false;
        std::string error;
        if (!body.loadHeadless(o, &error)) { std::cerr << error << '\n'; return false; }
        const SkinnedModelData& d = body.player()->asset().data();
        toe[0] = d.findJoint("ball_l"); toe[1] = d.findJoint("ball_r");
        ankle[0] = d.findJoint("foot_l"); ankle[1] = d.findJoint("foot_r");
        thigh[0] = d.findJoint("thigh_l"); thigh[1] = d.findJoint("thigh_r");
        if (toe[0] < 0 || toe[1] < 0 || ankle[0] < 0 || ankle[1] < 0) { std::cerr << "no foot joints\n"; return false; }
        // Bind pose: the sole is the mesh's lowest point.
        motion::Pose bind(*d.skeleton);
        if (!bind.evaluate(*d.skeleton)) return false;
        auto h = [&](i32 j) { const math::Affine3x4 m = d.skeletonRoot * bind.models()[static_cast<usize>(j)]; return m.m[1][3] - d.bindBounds.min.y; };
        toeRest = 0.5f * (h(toe[0]) + h(toe[1]));
        ankleRest = 0.5f * (h(ankle[0]) + h(ankle[1]));
        return true;
    }

    FootStats run(World& w, const Scenario& s) {
        CharacterController c(w.physics);
        c.teleport(s.start);
        const QueryFilter ground = c.queryFilter(kQueryStatic);
        auto groundY = [&](Vec3 p, f32 fallback) {
            const RaycastHit hit = w.physics.raycast(p + Vec3{0, 1.5f, 0}, {0, -1, 0}, 4.0f, ground);
            return hit.hit ? hit.point.y : fallback;
        };
        FootStats out;
        Vec3 prevToe[2]{}, prevAnkle[2]{};
        std::vector<Vec3> prevModels;
        bool have = false;
        f32 sinceLanding = 1.0e9f, prevDrop = 0.0f, dodgeYaw0 = 0.0f;
        bool inDodge = false;
        const int ticks = static_cast<int>(s.seconds / kDt);
        for (int i = 0; i < ticks; ++i) {
            const f32 t = static_cast<f32>(i) * kDt;
            const CharacterInput in = s.input(t);
            if (s.dodge) {
                const Vec3 d = s.dodge(t);
                if (d.lengthSquared() > 0.0f && c.dodge(d)) ++out.dodges;
            }
            c.update(in, kDt);
            w.physics.stepFixed(kDt);
            sandbox::PlayerMotionState st{};
            st.feet = c.position();
            st.up = c.up();
            st.velocity = c.velocity();
            const Vec3 f = s.strafe ? Vec3{0, 0, 1} : in.facing.lengthSquared() > 0.0f ? in.facing : Vec3{0, 0, 1};
            st.bodyFacing = math::Quat::fromAxisAngle({0, 1, 0}, std::atan2(f.x, f.z));
            st.grounded = c.isGrounded();
            st.dodging = c.isDodging();
            st.dodgeProgress = c.dodgeProgress();
            st.visible = true;
            st.combat = s.strafe;
            st.dt = kDt;
            st.physics = &w.physics;
            st.groundFilter = ground;
            st.teleported = i == 0;
            st.jumped = c.events().jumped;
            st.landed = c.events().landed;
            st.landingSpeed = c.events().landingSpeed;
            if (st.jumped) ++out.jumps;
            if (st.landed) { ++out.lands; sinceLanding = 0.0f; } else sinceLanding += kDt;
            body.beginFrame();
            body.updatePlayer(st);
            if (t >= s.skip) out.animateUs.push_back(static_cast<f32>(body.stats().animateUs));
            Vec3 toeW[2], ankleW[2];
            for (int k = 0; k < 2; ++k) {
                (void)body.playerJointWorld(static_cast<u32>(toe[k]), toeW[k]);
                (void)body.playerJointWorld(static_cast<u32>(ankle[k]), ankleW[k]);
            }
            const auto models = body.player()->animator().pose().models();
            // Facing of the drawn hips: across from the left thigh to the right one.
            Vec3 hipL{}, hipR{};
            (void)body.playerJointWorld(static_cast<u32>(thigh[0]), hipL);
            (void)body.playerJointWorld(static_cast<u32>(thigh[1]), hipR);
            const f32 hipsYaw = std::atan2(-(hipR.z - hipL.z), hipR.x - hipL.x);
            if (c.isDodging()) {
                if (!inDodge) { dodgeYaw0 = hipsYaw; inDodge = true; }
                out.dodgeTurn = std::max(out.dodgeTurn, std::fabs(std::remainder(hipsYaw - dodgeYaw0, 6.2831853f)));
            } else inDodge = false;
            if (t >= s.skip) {
                ++out.ticks;
                const Vec3 v = c.velocity();
                const f32 speed = std::sqrt(v.x * v.x + v.z * v.z);
                f32 lower = std::numeric_limits<f32>::max();
                for (int k = 0; k < 2; ++k) {
                    const f32 g = groundY(toeW[k], c.position().y);
                    const f32 ht = toeW[k].y - toeRest - g;
                    const f32 ha = ankleW[k].y - ankleRest - groundY(ankleW[k], c.position().y);
                    out.depth.push_back(std::max(-ht, -ha));
                    lower = std::min(lower, std::min(ht, ha));
                    if (have && ht < 0.03f) {
                        const f32 pg = groundY(prevToe[k], c.position().y);
                        if (prevToe[k].y - toeRest - pg < 0.03f) {
                            const f32 dx = toeW[k].x - prevToe[k].x, dz = toeW[k].z - prevToe[k].z;
                            const f32 sl = std::sqrt(dx * dx + dz * dz) / kDt;
                            out.slide.push_back(sl);
                            if (speed > 0.3f) out.slideRatio.push_back(sl / speed);
                        }
                    }
                }
                if (c.isGrounded() && speed < 3.0f) out.lowFloat.push_back(lower);
                // Airborne: no sole may be drawn under what is below it.
                if (!c.isGrounded()) out.airDepth = std::max(out.airDepth, -lower);
                const auto& dbg = body.player()->animator().debug();
                out.ik.push_back(std::max(dbg.lockError[0], dbg.lockError[1]));
                if (c.isGrounded()) out.reachShort = std::max({out.reachShort, dbg.reachShort[0], dbg.reachShort[1]});
                out.pelvisStep = std::max(out.pelvisStep, std::fabs(dbg.pelvisDrop - prevDrop));
                f32 tickMove = 0.0f;
                usize tickJoint = 0;
                if (!prevModels.empty())
                    for (usize j = 0; j < models.size(); ++j) {
                        const f32 move = (Vec3{models[j].m[0][3], models[j].m[1][3], models[j].m[2][3]} - prevModels[j]).length();
                        out.worstJump = std::max(out.worstJump, move);
                        if (sinceLanding < 0.3f) out.landJump = std::max(out.landJump, move);
                        if (move > tickMove) { tickMove = move; tickJoint = j; }
                    }
                if (csv)
                    *csv << s.name << ',' << t << ',' << c.position().x << ',' << c.position().y << ',' << c.position().z << ','
                         << speed << ',' << c.isGrounded() << ',' << toeW[0].y - toeRest - groundY(toeW[0], 0) << ','
                         << toeW[1].y - toeRest - groundY(toeW[1], 0) << ',' << static_cast<int>(dbg.air) << ','
                         << dbg.airWeight << ',' << dbg.dodgeWeight << ',' << dbg.pelvisDrop << ',' << dbg.landDepth << ','
                         << tickMove << ',' << body.player()->asset().data().jointNames[tickJoint] << ','
                         << dbg.gaitA << ',' << dbg.gaitB << ',' << dbg.gaitBlend << ',' << dbg.idleWeight << '\n';
            }
            prevDrop = body.player()->animator().debug().pelvisDrop;
            prevModels.resize(models.size());
            for (usize j = 0; j < models.size(); ++j) prevModels[j] = {models[j].m[0][3], models[j].m[1][3], models[j].m[2][3]};
            for (int k = 0; k < 2; ++k) { prevToe[k] = toeW[k]; prevAnkle[k] = ankleW[k]; }
            have = true;
        }
        return out;
    }
};

CharacterInput moveAlong(Vec3 dir, f32 amount, bool sprint = false) {
    CharacterInput in{};
    in.move = dir.normalized() * amount;
    in.sprint = sprint;
    in.facing = dir.normalized();
    return in;
}

CharacterInput withJump(CharacterInput in, bool press) {
    in.jumpPressed = press;
    in.jumpHeld = true; // the full height
    return in;
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path file = kRoot / "assets" / "characters" / "villager.glb";
    bool report = false;
    std::string csvPath;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--character" && i + 1 < argc) file = argv[++i];
        else if (a == "--report") report = true;
        else if (a == "--csv" && i + 1 < argc) csvPath = argv[++i];
    }
    Probe probe;
    if (!probe.load(file)) return 1;
    std::ofstream csv;
    if (!csvPath.empty()) { csv.open(csvPath); csv << "scenario,t,x,y,z,speed,grounded,toeL,toeR,air,airWeight,dodgeWeight,pelvisDrop,landDepth,tickMove,tickJoint,gaitA,gaitB,gaitBlend,idle\n"; probe.csv = &csv; }

    const Vec3 fwd{0, 0, 1};
    std::vector<Scenario> scenarios = {
        {"walk 25%", {0, 0, -30}, [&](f32) { return moveAlong(fwd, 0.25f); }, 6.0f},
        {"walk 50%", {0, 0, -30}, [&](f32) { return moveAlong(fwd, 0.5f); }, 6.0f},
        {"run 75%", {0, 0, -30}, [&](f32) { return moveAlong(fwd, 0.75f); }, 6.0f},
        {"run (keys)", {0, 0, -30}, [&](f32) { return moveAlong(fwd, 1.0f); }, 6.0f},
        {"sprint", {-10, 0, -40}, [&](f32) { return moveAlong(fwd, 1.0f, true); }, 6.0f},
        {"start-stop", {5, 0, -30}, [&](f32 t) { return moveAlong(fwd, std::fmod(t, 2.0f) < 1.0f ? 1.0f : 0.0f); }, 8.0f},
        {"turn 90", {-5, 0, -10}, [&](f32 t) {
             const int k = static_cast<int>(t / 1.2f) % 4;
             const Vec3 d[4] = {{0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {-1, 0, 0}};
             return moveAlong(d[k], 1.0f); }, 8.0f},
        {"turn 180", {0, 0, 0}, [&](f32 t) { return moveAlong(static_cast<int>(t / 1.2f) % 2 ? Vec3{0, 0, -1} : fwd, 1.0f); }, 8.0f},
        {"ramp up/down", {16, 0, 30}, [&](f32 t) { return moveAlong(t < 4.0f ? Vec3{1, 0, 0} : Vec3{-1, 0, 0}, 0.5f); }, 8.0f, 0.5f},
        {"steps up", {-17, 0, -30}, [&](f32) { return moveAlong({-1, 0, 0}, 0.5f); }, 4.0f, 0.3f},
        {"guard left 25%", {0, 0, -10}, [&](f32) { return moveAlong({-1, 0, 0}, 0.25f); }, 5.0f, 1.0f, true},
        {"guard right 50%", {0, 0, -10}, [&](f32) { return moveAlong({1, 0, 0}, 0.5f); }, 5.0f, 1.0f, true},
        {"guard back 50%", {0, 0, 10}, [&](f32) { return moveAlong({0, 0, -1}, 0.5f); }, 5.0f, 1.0f, true},
        {"guard diag 50%", {0, 0, -10}, [&](f32) { return moveAlong({1, 0, 1}, 0.5f); }, 5.0f, 1.0f, true},
        {"guard 8-way", {0, 0, 0}, [&](f32 t) {
             const f32 a = 0.7853982f * static_cast<f32>(static_cast<int>(t / 0.9f) % 8);
             return moveAlong({std::sin(a), 0, std::cos(a)}, 0.5f); }, 8.0f, 1.0f, true},
        {"guard right (keys)", {0, 0, -10}, [&](f32) { return moveAlong({1, 0, 0}, 1.0f); }, 5.0f, 1.0f, true},
        // M6, stage F: down the same steps, from the landing.
        {"steps down", {-24.0f, 1.44f, -30}, [&](f32) { return moveAlong({1, 0, 0}, 0.5f); }, 3.5f, 0.3f},
        {"steps up run", {-17, 0, -30}, [&](f32) { return moveAlong({-1, 0, 0}, 1.0f); }, 2.6f, 0.3f},
        // M6, stage C: jumps from rest and running, a fall off the landing, a landing into the run.
        {"jump in place", {10, 0, -20}, [&](f32 t) { return withJump(moveAlong(fwd, 0.0f), std::fmod(t, 1.6f) < kDt); }, 6.5f, 0.5f},
        {"run jump", {12, 0, -60}, [&](f32 t) { return withJump(moveAlong(fwd, 1.0f), t > 1.0f && std::fmod(t, 1.7f) < kDt); }, 8.0f, 0.5f},
        {"sprint jump", {14, 0, -60}, [&](f32 t) { return withJump(moveAlong(fwd, 1.0f, true), t > 1.0f && std::fmod(t, 1.7f) < kDt); }, 8.0f, 0.5f},
        {"walk off ledge", {-26.0f, 1.44f, -30}, [&](f32) { return moveAlong({-1, 0, 0}, 0.5f); }, 4.0f, 0.3f},
        {"run off ledge", {-23.0f, 1.44f, -30}, [&](f32) { return moveAlong({-1, 0, 0}, 1.0f); }, 3.0f, 0.3f},
        // M6, stage D: dodges in four directions from a run, and from rest (backstep).
        {"dodge run", {-12, 0, -60}, [&](f32) { return moveAlong(fwd, 1.0f); }, 7.0f, 0.5f, false, [](f32 t) {
             const int k = static_cast<int>(t / 1.2f);
             const Vec3 d[5] = {{0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {-1, 0, 0}, {0, 0, 1}};
             return std::fmod(t, 1.2f) < kDt && t > 1.0f && k < 5 ? d[k] : Vec3{}; }},
        {"dodge guard", {-14, 0, -40}, [&](f32) { return moveAlong(fwd, 0.0f); }, 6.0f, 0.5f, true, [](f32 t) {
             const int k = static_cast<int>(t / 1.0f);
             const Vec3 d[6] = {{0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 0, -1}};
             return std::fmod(t, 1.0f) < kDt && t > 0.9f && k < 6 ? d[k] : Vec3{}; }},
        {"backstep rest", {-18, 0, -40}, [&](f32) { return moveAlong(fwd, 0.0f); }, 4.0f, 0.5f, false, [](f32 t) {
             return std::fmod(t, 1.0f) < kDt && t > 0.9f ? Vec3{0, 0, -1} : Vec3{}; }},
        {"sidestep rest", {-20, 0, -40}, [&](f32) { return moveAlong(fwd, 0.0f); }, 4.0f, 0.5f, false, [](f32 t) {
             return std::fmod(t, 1.0f) < kDt && t > 0.9f ? Vec3{1, 0, 0} : Vec3{}; }},
        {"dodge chain", {-16, 0, -60}, [&](f32) { return moveAlong(fwd, 1.0f); }, 4.0f, 0.5f, false, [](f32 t) {
             return t > 1.0f && t < 2.0f ? Vec3{0, 0, -1} : Vec3{}; }},
    };
    std::cout << "scenario            ticks  slide med  p95 m/s  slide/speed med  depth max  depth p95  float med  float p95  jump max  ik p95"
                 "  air depth  land jump  reach  pelvis/tick  jumps lands dodges  dodge turn  us med  us p95\n";
    for (const Scenario& s : scenarios) {
        World w;
        const FootStats r = probe.run(w, s);
        const f32 depthMax = r.depth.empty() ? 0.0f : *std::max_element(r.depth.begin(), r.depth.end());
        std::printf("%-18s %6u  %9.3f  %7.3f  %15.3f  %9.3f  %9.3f  %9.3f  %9.3f  %8.3f  %6.3f  %9.3f  %9.3f  %5.3f  %11.4f  %5u %5u %6u  %10.3f  %6.1f  %6.1f\n",
                    s.name.c_str(), r.ticks, percentile(r.slide, 0.5f), percentile(r.slide, 0.95f),
                    percentile(r.slideRatio, 0.5f), depthMax, percentile(r.depth, 0.95f), percentile(r.lowFloat, 0.5f),
                    percentile(r.lowFloat, 0.95f), r.worstJump, percentile(r.ik, 0.95f), r.airDepth, r.landJump,
                    r.reachShort, r.pelvisStep, r.jumps, r.lands, r.dodges, r.dodgeTurn, percentile(r.animateUs, 0.5f),
                    percentile(r.animateUs, 0.95f));
        CHECK(r.ticks > 0);
        // The landing is never shown before the controller touches (2 cm: one tick of a fall).
        CHECK(r.airDepth < 0.02f);
        if (report) continue;
        // Bounds of M6 (stage F): no sole deeper than this in the ground on flat, ramp or steps.
        CHECK(depthMax < 0.06f);
        if (s.name.find("jump") != std::string::npos) { CHECK(r.jumps >= 3); CHECK(r.lands >= 3); }
        if (s.name.find("dodge") != std::string::npos) CHECK(r.dodges >= 1);
    }
    if (g_failures == 0) std::cout << "agi_motion_locomotion_tests: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
