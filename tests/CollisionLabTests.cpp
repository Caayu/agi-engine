// v0.6.6F Collision Integrity Lab: the bench that agi_village hosts
// (sandbox/src/lab/CollisionLab.cpp), run without a window. Every station is
// exercised the way a visitor would and checked against what the physics
// promises there.
//
//   rest        everything settles, sleeps and stays above the floor; an idle
//               bench runs nothing
//   doors       a free door, the door that closes by itself, the locked door
//   mechanism   the lever and the pressure plate raise the gate, and it comes down
//   zone        a ball rolled through the sensor is counted once in, once out
//   connected   the chain, the hammer and the tether hold
//   range       a swept shot stops at the plate, a shot with substeps does not
//   character   the thin wall, the corner and the steps of the corridor
//   blade       the dummy in the open and the one behind the wall
//   lifetime    destroy() leaves the world as it was; build() again works
//
// `--report` prints the measurements, `--bench` times the idle bench.

#include "agi/Engine.hpp"
#include "../sandbox/src/lab/CollisionLab.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <vector>

namespace {

using namespace agi;
using agi::sandbox::CollisionLab;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

constexpr f32 kDt = 1.0f / 120.0f;

// The bench on a platform of its own, away from the origin as in the village.
struct Bench {
    PhysicsWorld world{};
    CollisionLab lab{};
    Vec3         origin{120.0f, 30.0f, -80.0f};

    Bench() {
        world.config().fixedDeltaTime = kDt;
        lab.build(world, origin);
    }
    void tick() {
        lab.tick(world, kDt);
        world.stepFixed(kDt);
    }
    void run(f32 seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds / kDt)); ++i) tick();
    }
    [[nodiscard]] const RigidBody& body(BodyHandle h) const { return *world.getBody(h); }
    [[nodiscard]] f32 height(BodyHandle h) const { return body(h).position.y - origin.y; }
};

void testRestAndIdle() {
    Bench bench;
    const usize bodies = bench.world.bodyCount();
    AGI_EXPECT(bench.lab.built() && bodies == bench.lab.bodyCount() && bench.world.jointCount() >= 10u && bench.world.sensorCount() == 2u);
    bench.run(8.0f);
    u32 dynamic = 0, asleep = 0;
    f32 lowest = 100.0f, fastest = 0.0f;
    for (const RigidBody& b : bench.world.bodies()) {
        if (b.type != BodyType::Dynamic) continue;
        ++dynamic;
        asleep += b.isSleeping ? 1u : 0u;
        lowest  = std::min(lowest, b.position.y - bench.origin.y);
        fastest = std::max(fastest, b.linearVelocity.length());
    }
    const PhysicsStepStats& stats = bench.world.lastStepStats();
    report(std::format("\n== The bench after 8 s: {} bodies ({} dynamic, {} asleep), {} joints, 2 sensors; lowest dynamic body {:.3f} m above the floor,"
                       " fastest {:.3f} m/s; last step: {} awake, {} joints solved, {} manifolds ==",
                       bodies, dynamic, asleep, bench.world.jointCount(), lowest, fastest, stats.awakeBodies, stats.joints, stats.manifolds));
    AGI_EXPECT(asleep == dynamic);                 // everything came to rest, hanging things included
    AGI_EXPECT(lowest > 0.0f);                     // nothing in or under the floor
    AGI_EXPECT(stats.awakeBodies == 0u && stats.joints == 0u && stats.manifolds == 0u); // an idle bench runs nothing
    // And ticking it does not wake it.
    bench.run(3.0f);
    AGI_EXPECT(bench.world.lastStepStats().awakeBodies == 0u);
    AGI_EXPECT(std::fabs(bench.lab.gateHeight(bench.world)) < 0.01f && bench.lab.leverAngle(bench.world) < -0.5f);
    AGI_EXPECT(!bench.lab.statusLine(bench.world).empty());
}

void testDoors() {
    Bench bench;
    bench.run(2.0f);
    const auto shove = [&](u32 door, f32 speed) {
        RigidBody* leaf = bench.world.getBodyMut(bench.lab.doorLeaf(door));
        leaf->applyImpulseAtPoint({0.0f, 0.0f, leaf->mass * speed}, leaf->position + leaf->rotation.rotate({0.45f, 0.0f, 0.0f}));
    };
    // The free door swings open and stops at its limit.
    shove(0, 3.0f);
    f32 widest = 0.0f;
    for (int i = 0; i < 3 * 120; ++i) {
        bench.tick();
        widest = std::max(widest, std::fabs(bench.lab.doorAngle(bench.world, 0)));
    }
    // The second one comes back by itself.
    shove(1, 3.0f);
    f32 widestCloser = 0.0f;
    for (int i = 0; i < 8 * 120; ++i) {
        bench.tick();
        widestCloser = std::max(widestCloser, std::fabs(bench.lab.doorAngle(bench.world, 1)));
    }
    const f32 closerNow = std::fabs(bench.lab.doorAngle(bench.world, 1));
    // The third one is locked: a shove and a crate do nothing to it.
    shove(2, 6.0f);
    const BodyHandle crate = bench.world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(),
                                                    bench.lab.local({-6.0f, 0.9f, -8.0f + 0.9f}));
    bench.world.getBodyMut(crate)->linearVelocity = {0.0f, 0.5f, 12.0f};
    f32 lockedWidest = 0.0f, crateFurthest = -100.0f;
    for (int i = 0; i < 3 * 120; ++i) {
        bench.tick();
        lockedWidest  = std::max(lockedWidest, std::fabs(bench.lab.doorAngle(bench.world, 2)));
        crateFurthest = std::max(crateFurthest, bench.body(crate).position.z - bench.origin.z);
    }
    bench.world.removeBody(crate);
    // Unlocked, it is a door like the first.
    bench.lab.setDoorLocked(bench.world, false);
    shove(2, 3.0f);
    f32 unlockedWidest = 0.0f;
    for (int i = 0; i < 2 * 120; ++i) {
        bench.tick();
        unlockedWidest = std::max(unlockedWidest, std::fabs(bench.lab.doorAngle(bench.world, 2)));
    }
    report(std::format("\n== Doors: free door opens to {:.1f} deg (limit 100.3); the closer opens to {:.1f} deg and is back at {:.2f} deg;"
                       " the locked door opens {:.3f} deg under a shove and a crate at 12 m/s (whose centre gets to z = {:.2f}, the door is at -5);"
                       " unlocked it opens to {:.1f} deg ==", math::degrees(widest), math::degrees(widestCloser), math::degrees(closerNow),
                       math::degrees(lockedWidest), crateFurthest, math::degrees(unlockedWidest)));
    AGI_EXPECT(widest > math::radians(40.0f) && widest < math::radians(100.8f));
    AGI_EXPECT(widestCloser > math::radians(20.0f) && closerNow < math::radians(2.0f));
    AGI_EXPECT(lockedWidest < math::radians(1.0f) && crateFurthest < -5.0f - 0.25f);
    AGI_EXPECT(unlockedWidest > math::radians(40.0f) && !bench.lab.doorLocked());
}

void testMechanismAndZone() {
    Bench bench;
    bench.run(2.0f);
    AGI_EXPECT(bench.lab.gateHeight(bench.world) < 0.01f && !bench.lab.plateDown());
    // The lever thrown up: the gate rises to its stop and stays.
    bench.lab.throwLever(bench.world, true);
    bench.run(4.0f);
    const f32 raised = bench.lab.gateHeight(bench.world);
    const f32 lever  = bench.lab.leverAngle(bench.world);
    bench.lab.throwLever(bench.world, false);
    bench.run(4.0f);
    const f32 lowered = bench.lab.gateHeight(bench.world);
    // The crate put on the plate does the same; taken off, the gate comes down.
    bench.world.teleportBody(bench.lab.plateCrate(), bench.lab.local({-1.6f, 0.31f, -3.2f}), Quat::identity());
    bench.run(4.0f);
    const f32 byPlate   = bench.lab.gateHeight(bench.world);
    const bool pressed  = bench.lab.plateDown();
    const bool sleeping = bench.body(bench.lab.plateCrate()).isSleeping && bench.body(bench.lab.gate()).isSleeping;
    bench.world.teleportBody(bench.lab.plateCrate(), bench.lab.local({-3.0f, 0.31f, -3.2f}), Quat::identity());
    bench.run(4.0f);
    const f32 released = bench.lab.gateHeight(bench.world);
    report(std::format("\n== Mechanism: lever at {:+.1f} deg, gate up to {:.3f} m (travel {:.1f}); lever down, gate at {:.3f} m; crate on the plate,"
                       " gate at {:.3f} m (plate down: {}, crate and gate asleep: {}); crate off, gate at {:.3f} m ==",
                       math::degrees(lever), raised, CollisionLab::kGateTravel, lowered, byPlate, pressed, sleeping, released));
    AGI_EXPECT(lever > 0.5f && std::fabs(raised - CollisionLab::kGateTravel) < 0.01f);
    AGI_EXPECT(std::fabs(lowered) < 0.01f);
    AGI_EXPECT(pressed && std::fabs(byPlate - CollisionLab::kGateTravel) < 0.01f && sleeping); // held up by a sleeping crate, at no cost
    AGI_EXPECT(std::fabs(released) < 0.01f && !bench.lab.plateDown());
    AGI_EXPECT(bench.lab.stats().plateEnters == 1u);

    // The ball rolled through the zone and out the other side.
    RigidBody* ball = bench.world.getBodyMut(bench.lab.zoneBall());
    ball->applyImpulse({0.0f, 0.0f, -ball->mass * 6.0f});
    bench.run(4.0f);
    report(std::format("== Zone: the ball crossed it and is at z = {:.2f}; {} enter, {} exit ==",
                       bench.body(bench.lab.zoneBall()).position.z - bench.origin.z, bench.lab.stats().zoneEnters, bench.lab.stats().zoneExits));
    AGI_EXPECT(bench.lab.stats().zoneEnters == 1u && bench.lab.stats().zoneExits == 1u);
}

void testConnectedAndColliders() {
    Bench bench;
    bench.run(6.0f);
    Vec3 a{}, b{}, axis{};
    f32 worstGap = 0.0f;
    for (const JointHandle link : bench.lab.chain()) {
        AGI_EXPECT(bench.world.jointWorldFrame(link, a, b, axis));
        worstGap = std::max(worstGap, (b - a).length());
    }
    const f32 tether = bench.world.jointPosition(bench.lab.tether());
    // Everything shoved about: it all stays on the bench and holds together.
    for (const BodyHandle h : bench.lab.loose()) {
        RigidBody* body = bench.world.getBodyMut(h);
        body->applyImpulse({body->mass * 2.0f, body->mass * 3.0f, body->mass * -1.5f});
    }
    f32 lowest = 100.0f, worstGapShaken = 0.0f, longestTether = 0.0f;
    for (int i = 0; i < 6 * 120; ++i) {
        bench.tick();
        for (const BodyHandle h : bench.lab.loose()) lowest = std::min(lowest, bench.height(h));
        for (const JointHandle link : bench.lab.chain()) {
            bench.world.jointWorldFrame(link, a, b, axis);
            worstGapShaken = std::max(worstGapShaken, (b - a).length());
        }
        longestTether = std::max(longestTether, bench.world.jointPosition(bench.lab.tether()));
    }
    u32 asleep = 0;
    for (const BodyHandle h : bench.lab.loose()) asleep += bench.body(h).isSleeping ? 1u : 0u;
    report(std::format("\n== Connected: chain gaps {:.3f} mm at rest, tether {:.4f} m (max 1.5). Loose colliders (log, rock, two hull crates, an L,"
                       " a table) thrown about: lowest centre {:.3f} m above the floor, {} of {} asleep again ==",
                       worstGap * 1000.0f, tether, lowest, asleep, bench.lab.loose().size()));
    AGI_EXPECT(worstGap < 0.002f && worstGapShaken < 0.004f);
    AGI_EXPECT(tether <= 1.5f + 0.003f && longestTether <= 1.5f + 0.01f);
    AGI_EXPECT(lowest > 0.03f && asleep == bench.lab.loose().size());
}

void testRange() {
    Bench bench;
    bench.run(1.0f);
    bench.lab.fire(bench.world, CollisionLab::Shot::Swept);
    const BodyHandle swept = bench.lab.lastShot();
    f32 sweptFurthest = -100.0f;
    for (int i = 0; i < 120; ++i) {
        bench.tick();
        if (bench.world.isAlive(swept)) sweptFurthest = std::max(sweptFurthest, bench.body(swept).position.x + CollisionLab::kShotRadius);
    }
    const CollisionLab::Stats afterSwept = bench.lab.stats();
    const usize trail = bench.lab.trail().size();
    bench.lab.fire(bench.world, CollisionLab::Shot::Substeps);
    const BodyHandle discrete = bench.lab.lastShot();
    f32 discreteFurthest = -100.0f;
    for (int i = 0; i < 120; ++i) {
        bench.tick();
        if (bench.world.isAlive(discrete)) discreteFurthest = std::max(discreteFurthest, bench.body(discrete).position.x);
    }
    const CollisionLab::Stats after = bench.lab.stats();
    report(std::format("\n== Range ({:.0f} m/s at a plate of 2 cm whose face is at x = {:.2f}): the swept shot reaches x = {:.4f} m ({} stopped, {} passed,"
                       " {} points of trail); the shot with substeps reaches x = {:.2f} m ({} stopped, {} passed) ==",
                       CollisionLab::kShotSpeed, bench.lab.plateFaceX(), sweptFurthest, afterSwept.shotsStopped, afterSwept.shotsPassed, trail,
                       discreteFurthest, after.shotsStopped, after.shotsPassed));
    AGI_EXPECT(afterSwept.shotsFired == 1u && afterSwept.shotsStopped == 1u && afterSwept.shotsPassed == 0u);
    AGI_EXPECT(sweptFurthest < bench.lab.plateFaceX() + 0.004f && trail > 10u);
    AGI_EXPECT(after.shotsFired == 2u && after.shotsPassed == 1u); // what the sweep is for
    AGI_EXPECT(discreteFurthest > bench.lab.plateFaceX() + 1.0f);
    // Old shots are taken away; the range never holds more than eight.
    for (int i = 0; i < 12; ++i) {
        bench.lab.fire(bench.world, CollisionLab::Shot::Swept);
        bench.run(0.1f);
    }
    AGI_EXPECT(bench.world.bodyCount() <= bench.lab.bodyCount() + 8u);
    bench.run(7.0f);
    AGI_EXPECT(bench.world.bodyCount() == bench.lab.bodyCount()); // and none after six seconds
}

void testCharacterInTheCorridor() {
    Bench bench;
    bench.run(1.0f);
    CharacterController character(bench.world);
    const f32 radius = character.config().radius;
    f32 highest = 0.0f;
    const auto walk = [&](const Vec3& direction, f32 seconds, bool sprint) {
        CharacterInput input{};
        input.move   = direction;
        input.sprint = sprint;
        for (int i = 0; i < static_cast<int>(seconds / kDt); ++i) {
            character.update(input, kDt);
            bench.tick();
            highest = std::max(highest, character.position().y - bench.origin.y);
        }
    };
    // Into the thin wall (its near face is at z = 2.975), then into the corner it makes.
    character.teleport(bench.lab.local({-9.0f, 0.02f, 1.0f}));
    walk({0.0f, 0.0f, 1.0f}, 3.0f, true);
    const f32 atWall = character.position().z - bench.origin.z;
    walk({-0.7071f, 0.0f, 0.7071f}, 3.0f, true);
    const Vec3 inCorner = character.position() - bench.origin;
    // Up the three steps (0.2 m each), over the top and down the far side.
    character.teleport(bench.lab.local({-8.2f, 0.02f, 0.8f}));
    highest = 0.0f;
    walk({1.0f, 0.0f, 0.0f}, 2.5f, false);
    const Vec3 onSteps{character.position().x - bench.origin.x, highest, 0.0f};
    report(std::format("\n== Corridor: sprinting into the 5 cm wall the character's axis stops at z = {:.3f} (the face less its radius: {:.3f});"
                       " in the corner at ({:.3f}, {:.3f}) (limits {:.3f}, {:.3f}); over the steps it gets as high as {:.3f} m and ends at x = {:.2f} ==",
                       atWall, 2.975f - radius, inCorner.x, inCorner.z, -10.975f + radius, 2.975f - radius, onSteps.y, onSteps.x));
    AGI_EXPECT(atWall < 2.975f - radius + 0.02f && atWall > 2.975f - radius - 0.1f);
    AGI_EXPECT(inCorner.z < 2.975f - radius + 0.02f && inCorner.x > -10.975f + radius - 0.02f);
    AGI_EXPECT(std::fabs(onSteps.y - 0.6f) < 0.03f && onSteps.x > -5.0f); // it climbed them and went on
}

void testBlade() {
    Bench bench;
    bench.run(1.0f);
    // solid == false: the volume that strikes alone, as until v0.6.6 (what
    // spares the dummy behind the wall is the blade's line of sight); true:
    // the solid sword of v0.6.7A, whose cut ends at the wall.
    u32 stops = 0;
    const auto attack = [&stops](Bench& yard, const Vec3& shoulder, BodyHandle target, u32& blocked, bool solid) {
        combat::SwordFighter fighter{};
        fighter.config().solidBlade = solid;
        stops                       = 0;
        combat::SwordFrame frame{};
        frame.origin  = yard.lab.local(shoulder);
        frame.forward = {0.0f, 0.0f, 1.0f};
        u32 struck = 0;
        blocked    = 0;
        combat::SwordInput input{};
        input.lightPressed = true;
        for (int i = 0; i < 90; ++i) {
            fighter.update(input, frame, yard.world, QueryFilter{}, 1.0f, kDt);
            input = {};
            for (const combat::MeleeHit& hit : fighter.hits()) struck += hit.body == target ? 1u : 0u;
            blocked += fighter.events().hitsBlocked;
            stops   += fighter.events().bladeStopped ? 1u : 0u;
            yard.tick();
        }
        return struck;
    };
    u32 blockedOpen = 0, blockedHidden = 0;
    const u32 open   = attack(bench, {-1.0f, 1.4f, 0.7f}, bench.lab.openDummy(), blockedOpen, false);
    const u32 hidden = attack(bench, {1.2f, 1.4f, 0.6f}, bench.lab.hiddenDummy(), blockedHidden, false);
    report(std::format("\n== Blade: the dummy in the open is struck {} time(s); the one behind the 6 cm wall {} time(s), {} poses of the cut blocked ==",
                       open, hidden, blockedHidden));
    AGI_EXPECT(open == 1u && blockedOpen == 0u);
    AGI_EXPECT(hidden == 0u && blockedHidden > 0u);
    // The solid sword (v0.6.7A), on a bench of its own: the dummies are where they were put.
    Bench again;
    again.run(1.0f);
    u32 unused            = 0;
    const u32 solidOpen   = attack(again, {-1.0f, 1.4f, 0.7f}, again.lab.openDummy(), unused, true);
    const u32 openStops   = stops;
    const u32 solidHidden = attack(again, {1.2f, 1.4f, 0.6f}, again.lab.hiddenDummy(), unused, true);
    report(std::format("== Solid sword: the dummy in the open is struck {} time(s) (cuts that ended on something: {}); the one behind the wall {} time(s),"
                       " cuts that ended at the wall: {} ==", solidOpen, openStops, solidHidden, stops));
    AGI_EXPECT(solidOpen == 1u && openStops == 1u);
    AGI_EXPECT(solidHidden == 0u && stops == 1u);
}

void testLifetime() {
    PhysicsWorld world{};
    const BodyHandle mine = world.createBody(BodyType::Static, Collider::makeBox({1.0f, 1.0f, 1.0f}), PhysicsMaterial::stone(), {});
    const usize shapes    = CollisionShapes::count();
    CollisionLab lab{};
    lab.build(world, {50.0f, 10.0f, 50.0f});
    AGI_EXPECT(world.bodyCount() > 40u && CollisionShapes::count() > shapes);
    lab.fire(world, CollisionLab::Shot::Swept);
    for (int i = 0; i < 60; ++i) {
        lab.tick(world, kDt);
        world.stepFixed(kDt);
    }
    lab.destroy(world);
    AGI_EXPECT(!lab.built() && world.bodyCount() == 1u && world.isAlive(mine));
    AGI_EXPECT(world.jointCount() == 0u && world.sensorCount() == 0u && CollisionShapes::count() == shapes);
    lab.tick(world, kDt); // a bench that is not there does nothing
    lab.fire(world, CollisionLab::Shot::Swept);
    AGI_EXPECT(world.bodyCount() == 1u);
    // Built again, somewhere else; building over itself replaces it.
    lab.build(world, {-20.0f, 0.0f, 0.0f});
    const usize once = world.bodyCount();
    lab.build(world, {-20.0f, 0.0f, 0.0f});
    AGI_EXPECT(lab.built() && world.bodyCount() == once && world.sensorCount() == 2u);
}

void bench() {
    using Clock = std::chrono::steady_clock;
    Bench b;
    b.run(10.0f);
    constexpr int kSteps = 12000;
    const auto t0 = Clock::now();
    for (int i = 0; i < kSteps; ++i) b.lab.tick(b.world, kDt);
    const f64 tickNs = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / kSteps;
    const auto t1 = Clock::now();
    for (int i = 0; i < kSteps; ++i) b.world.stepFixed(kDt);
    const f64 stepNs = std::chrono::duration<f64, std::nano>(Clock::now() - t1).count() / kSteps;
    std::cout << std::format("idle bench ({} bodies, {} joints, 2 sensors, all asleep): CollisionLab::tick {:.0f} ns, PhysicsWorld::stepFixed {:.0f} ns\n",
                             b.world.bodyCount(), b.world.jointCount(), tickNs, stepNs);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
        if (std::strcmp(argv[i], "--bench") == 0) {
            bench();
            return 0;
        }
    }
    testRestAndIdle();
    testDoors();
    testMechanismAndZone();
    testConnectedAndColliders();
    testRange();
    testCharacterInTheCorridor();
    testBlade();
    testLifetime();

    if (g_failures != 0) {
        std::cerr << g_failures << " collision lab check(s) failed\n";
        return 1;
    }
    std::cout << "Collision lab tests passed\n";
    return 0;
}
