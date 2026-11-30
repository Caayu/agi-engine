// v0.6.7A: the blade bench the village hosts (sandbox/src/lab/BladeLab.cpp),
// every station played without a window by a sword held where the game holds
// the player's (ArcanaGame::swordFrame: 22 cm under the eye, 20 cm to the
// right, 15 cm ahead) and ticked as the game ticks it: update, the physics
// step, settle.
//
//   open         both attacks land on the dummy, and end on it
//   wall         the sword gives way at rest; both cuts answer to the wall
//   corridor     the light cut has no room, the overhead one reaches the dummy
//   locked door  nothing behind it is struck and the door holds
//   swing door   the cut ends on the doorway, the dummy behind is not struck by it
//   loose        the cut ends on the first thing on the table and that thing flies
//   barrier      the dummy behind the slab is not struck from the front, and is from the side
//   everywhere   the drawn sword is never more than 1.5 cm in anything, at the
//                ticks and between them, and keeps its length
//   reset        puts everything back; at rest every body of the bench sleeps
//
// `--report` prints the measurements.

#include "../sandbox/src/lab/BladeLab.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::combat;
using agi::sandbox::BladeLab;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line, const std::string& where) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << (where.empty() ? "" : "   [" + where + "]") << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__, std::string{})
#define AGI_EXPECT_IN(cond, where) check((cond), #cond, __FILE__, __LINE__, std::string{where})

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

constexpr f32 kDt            = 1.0f / 120.0f;
constexpr f32 kGateTolerance = 0.015f;

struct Bench {
    PhysicsWorld world{};
    BladeLab     lab{};
    Bench() {
        world.config().fixedDeltaTime = kDt;
        lab.build(world, {60.0f, 40.0f, -160.0f});
        for (int i = 0; i < 120; ++i) {
            world.stepFixed(kDt); // everything comes to rest
        }
    }
};

struct Visit {
    u32        dummyHits{0};
    u32        otherHits{0};
    u32        stops{0};
    BodyHandle stoppedBy{};
    f32        worst{0.0f};       // of the drawn sword in anything, at the ticks and between them
    f32        lengthError{0.0f};
    u32        gaveWay{0};        // ticks
    u32        nowhere{0};
};

// The sword arm's pivot of somebody standing at `feet` and facing `yaw` (0: +z).
[[nodiscard]] SwordFrame frameAt(const Vec3& feet, f32 yaw) {
    const Vec3 forward{std::sin(yaw), 0.0f, std::cos(yaw)};
    const Vec3 right = Vec3::cross({0.0f, 1.0f, 0.0f}, forward);
    return {feet + Vec3{0.0f, 1.64f - 0.22f, 0.0f} + right * 0.20f + forward * 0.15f, forward, {0.0f, 1.0f, 0.0f}};
}

// How deep the drawn sword is in a body held where a renderer draws it.
[[nodiscard]] f32 depthIn(const RigidBody& body, const BladePose& pose, const BladeShape& shape) {
    f32 depth = 0.0f;
    const auto in = [&](const Vec3& a, const Vec3& b, f32 half) {
        const SegmentSeparation s = SpatialQuery::separationSegmentBody(body, a, b, half);
        if (s.valid) {
            depth = std::max(depth, -s.separation);
        }
    };
    in(pose.guard(), pose.tip(shape), shape.halfWidth);
    in(pose.guard(), pose.guard(), shape.guardHalfWidth);
    in(pose.pommel(shape), pose.guard(), 0.028f);
    return depth;
}

// Stands at `feet` for half a second, then makes the attacks asked for.
Visit visit(Bench& bench, const Vec3& feet, f32 yaw, BodyHandle dummy, std::initializer_list<AttackKind> attacks) {
    SwordFighter fighter{};
    fighter.setDeferredSettle(true);
    const BladeShape shape = fighter.config().bladeShape();
    const SwordFrame frame = frameAt(feet, yaw);
    std::vector<BodyStart> before;
    Visit v{};
    const auto tick = [&](const SwordInput& input) {
        fighter.update(input, frame, bench.world, QueryFilter{}, 1.0f, kDt);
        for (const MeleeHit& hit : fighter.hits()) {
            (hit.body == dummy ? v.dummyHits : v.otherHits) += 1u;
        }
        if (fighter.events().bladeStopped) {
            ++v.stops;
            v.stoppedBy = fighter.events().bladeContact.body;
        }
        const std::span<const RigidBody> bodies = bench.world.bodies();
        before.resize(bodies.size());
        for (usize i = 0; i < bodies.size(); ++i) {
            before[i] = {bodies[i].position, bodies[i].rotation};
        }
        bench.world.stepFixed(kDt);
        fighter.settle(frame, bench.world, QueryFilter{}, kDt);
        v.gaveWay += fighter.solid().status() != BladeStatus::Free ? 1u : 0u;
        v.nowhere += fighter.solid().status() == BladeStatus::Obstructed ? 1u : 0u;
        for (const f32 alpha : {0.33f, 0.67f, 1.0f}) {
            const BladePose drawn = fighter.renderPose(alpha);
            v.lengthError         = std::max(v.lengthError, std::fabs((drawn.tip(shape) - drawn.guard()).length() - shape.length));
            for (usize i = 0; i < bodies.size(); ++i) {
                RigidBody body = bodies[i];
                if (body.type != BodyType::Static && !body.isSleeping && i < before.size()) {
                    body.position = before[i].position + (bodies[i].position - before[i].position) * alpha;
                    body.rotation = Quat::slerp(before[i].rotation, bodies[i].rotation, alpha);
                }
                v.worst = std::max(v.worst, depthIn(body, drawn, shape));
            }
        }
    };
    for (int i = 0; i < 60; ++i) {
        tick({});
    }
    for (const AttackKind kind : attacks) {
        SwordInput press{};
        press.lightPressed = kind == AttackKind::Light;
        press.heavyPressed = kind == AttackKind::Heavy;
        tick(press);
        for (int i = 0; i < 360 && fighter.phase() != SwordPhase::Idle; ++i) {
            tick({});
        }
        AGI_EXPECT(fighter.phase() == SwordPhase::Idle);
        for (int i = 0; i < 30; ++i) {
            tick({});
        }
    }
    return v;
}

void testStations() {
    report("\n== The blade bench, station by station (light then heavy attack from where the laboratory puts the visitor) ==");
    using S = BladeLab::Station;
    const auto tell = [](const char* what, const Visit& v) {
        report(std::format("  {:<28} dummy struck {} | other things struck {} | cuts ended on something {} | worst clipping {:.1f} cm | gave way"
                           " {} ticks | steel off by {:.1e} m", what, v.dummyHits, v.otherHits, v.stops, v.worst * 100.0f, v.gaveWay, v.lengthError));
        AGI_EXPECT_IN(v.worst <= kGateTolerance, what);
        AGI_EXPECT_IN(v.lengthError < 1.0e-4f, what);
        AGI_EXPECT_IN(v.nowhere == 0u, what);
    };
    const std::initializer_list<AttackKind> both = {AttackKind::Light, AttackKind::Heavy};
    {
        // Open: each attack lands, and ends on the dummy.
        Bench bench;
        const Visit v = visit(bench, bench.lab.stand(S::Open), 0.0f, bench.lab.dummy(S::Open), {AttackKind::Light});
        tell("open, light", v);
        AGI_EXPECT(v.dummyHits == 1u && v.stops == 1u && v.stoppedBy == bench.lab.dummy(S::Open));
        Bench again;
        const Visit h = visit(again, again.lab.stand(S::Open), 0.0f, again.lab.dummy(S::Open), {AttackKind::Heavy});
        tell("open, heavy", h);
        AGI_EXPECT(h.dummyHits == 1u && h.stops == 1u);
    }
    {
        // Wall: the sword gives way at rest, and the wall answers both blows.
        Bench bench;
        const Visit v = visit(bench, bench.lab.stand(S::Wall), 0.0f, {}, both);
        tell("wall", v);
        AGI_EXPECT(v.gaveWay > 30u && v.stops + v.otherHits >= 2u);
    }
    {
        // Corridor: a metre wide. The light cut (2 m from side to side) has no
        // room; the overhead one does, and reaches the dummy.
        Bench bench;
        const Visit light = visit(bench, bench.lab.stand(S::Corridor), 0.0f, bench.lab.dummy(S::Corridor), {AttackKind::Light});
        tell("corridor, light", light);
        Bench again;
        const Visit heavy = visit(again, again.lab.stand(S::Corridor), 0.0f, again.lab.dummy(S::Corridor), {AttackKind::Heavy});
        tell("corridor, heavy", heavy);
        AGI_EXPECT(heavy.dummyHits == 1u);
    }
    {
        // Locked door: nothing behind it is struck, and it holds.
        Bench bench;
        const Visit v = visit(bench, bench.lab.stand(S::LockedDoor), 0.0f, bench.lab.dummy(S::LockedDoor), both);
        tell("locked door", v);
        AGI_EXPECT(v.dummyHits == 0u && v.stops + v.otherHits >= 2u);
        AGI_EXPECT(std::fabs(bench.lab.doorAngle(bench.world, S::LockedDoor)) < math::radians(1.0f));
    }
    {
        // Swing door: the light cut comes from the side and ends on the post; the dummy behind is not struck.
        Bench bench;
        const Visit v = visit(bench, bench.lab.stand(S::SwingDoor), 0.0f, bench.lab.dummy(S::SwingDoor), {AttackKind::Light});
        tell("swing door, light", v);
        AGI_EXPECT(v.dummyHits == 0u && v.stops + v.otherHits >= 1u);
        // The overhead cut lands on the leaf (nothing is over this door): it ends there, the leaf
        // takes the blow and swings, and the dummy behind is not struck by that cut.
        Bench again;
        f32 widest = 0.0f;
        const Visit pushed = visit(again, again.lab.stand(S::SwingDoor), 0.0f, again.lab.dummy(S::SwingDoor), {AttackKind::Heavy});
        for (int i = 0; i < 240; ++i) {
            again.world.stepFixed(kDt);
            widest = std::max(widest, std::fabs(again.lab.doorAngle(again.world, S::SwingDoor)));
        }
        tell("swing door, heavy", pushed);
        report(std::format("    the leaf swings to {:.0f} degrees", math::degrees(widest)));
        AGI_EXPECT(pushed.dummyHits == 0u && pushed.stops == 1u && pushed.stoppedBy == again.lab.obstacle(S::SwingDoor));
        AGI_EXPECT(widest > math::radians(5.0f));
    }
    {
        // Loose: the light cut comes from the right, at the height of the table:
        // it ends on the first thing it meets, and what it struck has moved.
        Bench bench;
        std::vector<Vec3> was;
        for (const BodyHandle h : bench.lab.loose()) {
            was.push_back(bench.world.getBody(h)->position);
        }
        const Visit v = visit(bench, bench.lab.stand(S::Loose), 0.0f, {}, {AttackKind::Light});
        tell("loose things", v);
        f32 moved = 0.0f;
        for (usize i = 0; i < was.size(); ++i) {
            moved = std::max(moved, (bench.world.getBody(bench.lab.loose()[i])->position - was[i]).length());
        }
        report(std::format("    what was struck went {:.2f} m", moved));
        AGI_EXPECT(v.stops == 1u && v.otherHits >= 1u && moved > 0.05f);
        // reset() puts every one of them back.
        bench.lab.reset(bench.world);
        for (int i = 0; i < 120; ++i) {
            bench.world.stepFixed(kDt);
        }
        for (usize i = 0; i < was.size(); ++i) {
            AGI_EXPECT((bench.world.getBody(bench.lab.loose()[i])->position - was[i]).length() < 0.02f);
        }
    }
    {
        // Barrier: from the front the dummy behind the slab is not struck. From
        // beside the slab, facing the dummy, it is.
        Bench bench;
        const Visit front = visit(bench, bench.lab.stand(S::Barrier), 0.0f, bench.lab.dummy(S::Barrier), both);
        tell("barrier, from the front", front);
        AGI_EXPECT(front.dummyHits == 0u && front.stops + front.otherHits >= 2u);
        Bench again;
        const Vec3 beside = again.lab.stand(S::Barrier) + Vec3{1.9f, 0.0f, 1.45f};
        const Visit side  = visit(again, beside, math::radians(-90.0f), again.lab.dummy(S::Barrier), {AttackKind::Heavy});
        tell("barrier, from the side", side);
        AGI_EXPECT(side.dummyHits == 1u);
    }
}

void testBenchAtRest() {
    Bench bench;
    for (int i = 0; i < 240; ++i) {
        bench.world.stepFixed(kDt);
    }
    u32 awake = 0, dynamic = 0;
    for (const BodyHandle h : bench.lab.bodies()) {
        const RigidBody* body = bench.world.getBody(h);
        AGI_EXPECT(body != nullptr);
        if (body != nullptr && body->type == BodyType::Dynamic) {
            ++dynamic;
            awake += body->isSleeping ? 0u : 1u;
        }
    }
    report(std::format("\n== The bench at rest: {} bodies, {} of them dynamic, {} awake after 3 s ==", bench.lab.bodyCount(), dynamic, awake));
    AGI_EXPECT(dynamic >= 9u && awake == 0u);
    // Every station has a place to stand, on the floor, and the dummies are where the header says.
    for (u32 i = 0; i < BladeLab::kStations; ++i) {
        const auto station = static_cast<BladeLab::Station>(i);
        AGI_EXPECT(!BladeLab::stationName(station).empty());
        AGI_EXPECT(std::fabs(bench.lab.stand(station).y - bench.lab.origin().y) < 0.05f);
    }
    // Built twice, destroyed: nothing of it is left in the world.
    const usize before = bench.world.bodies().size();
    bench.lab.build(bench.world, bench.lab.origin());
    AGI_EXPECT(bench.world.bodies().size() == before);
    bench.lab.destroy(bench.world);
    AGI_EXPECT(bench.world.bodies().empty() && !bench.lab.built());
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testStations();
    testBenchAtRest();
    if (g_failures != 0) {
        std::cerr << g_failures << " blade bench check(s) failed\n";
        return 1;
    }
    std::cout << "Blade bench tests passed\n";
    return 0;
}
