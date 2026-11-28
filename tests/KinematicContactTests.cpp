// v0.5 regression tests for contacts between kinematic, dynamic and static
// bodies (Performance Backlog P3): a kinematic body pressing a dynamic body
// against something that cannot yield is an infeasible constraint pair. The
// solver must settle it with bounded impulses (the kinematic contact yields)
// instead of accumulating impulse without limit and releasing it as velocity.
// Feasible kinematic contacts (carrying, pushing) must keep working.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

using namespace agi;

int g_failures = 0;
bool g_trace = false; // --trace: per-step dump of the vertical crush
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kDt = 1.0f / 120.0f;
// Before the fix these scenes reached 1,300 to 2,000 m/s (v0.4) and saturated
// the 16 CCD substeps. With bounded kinematic pushes the fastest body is a
// rubber ball between closing walls (about 17 m/s). Crates in a jam reached
// 13 m/s in v0.5.0 from restitution read after warm start; since v0.5.1 they
// stay near the pusher's speed (see kChainSpeed and agi_sleep_solver_tests).
constexpr f32 kBoundedSpeed = 25.0f;
constexpr f32 kChainSpeed   = 6.0f; // pusher at 2.5 m/s, crates only

struct RunStats {
    f32 maxSpeed{0.0f};        // fastest dynamic body over the whole run (m/s)
    f32 maxAngularSpeed{0.0f}; // rad/s
    u32 maxCcdSubSteps{0};
    u32 yieldSteps{0};         // steps in which a kinematic contact hit its limit
    bool finite{true};
};

void observe(const PhysicsWorld& world, RunStats& stats) {
    stats.maxCcdSubSteps = std::max(stats.maxCcdSubSteps, world.lastStepStats().ccdSubSteps);
    stats.yieldSteps += world.lastStepStats().kinematicYields > 0u ? 1u : 0u;
    for (const RigidBody& b : world.bodies()) {
        if (b.type != BodyType::Dynamic) continue;
        const f32 speed = b.linearVelocity.length();
        const f32 spin  = b.angularVelocity.length();
        stats.finite &= std::isfinite(speed) && std::isfinite(spin) && std::isfinite(b.position.x + b.position.y + b.position.z);
        stats.maxSpeed        = std::max(stats.maxSpeed, speed);
        stats.maxAngularSpeed = std::max(stats.maxAngularSpeed, spin);
    }
}

void report(const char* name, const RunStats& s) {
    std::cout << name << ": max speed " << s.maxSpeed << " m/s, max spin " << s.maxAngularSpeed << " rad/s, max ccd "
              << s.maxCcdSubSteps << (s.finite ? "" : " [NON-FINITE]") << '\n';
}

BodyHandle addStatic(PhysicsWorld& w, const math::Vec3& half, const math::Vec3& pos) {
    return w.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), pos);
}

// A kinematic box drives a crate into a static wall and keeps going.
void testHorizontalCrush(BroadphaseMode mode) {
    PhysicsConfig cfg{};
    cfg.broadphaseMode = mode;
    PhysicsWorld world{cfg};
    addStatic(world, {30.0f, 0.5f, 30.0f}, {0.0f, -0.5f, 0.0f});
    addStatic(world, {0.5f, 3.0f, 6.0f}, {6.0f, 3.0f, 0.0f}); // wall face at x = 5.5
    std::vector<BodyHandle> crates;
    for (int i = 0; i < 3; ++i) {
        crates.push_back(world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(),
                                          {3.0f, 0.4f, -1.2f + 1.2f * static_cast<f32>(i)}));
    }
    world.createBody(BodyType::Dynamic, Collider::makeSphere(0.35f), PhysicsMaterial::rubber(), {3.2f, 0.35f, 2.4f});
    const BodyHandle pusher = world.createBody(BodyType::Kinematic, Collider::makeBox({0.5f, 0.6f, 3.5f}),
                                               PhysicsMaterial::metal(), {0.0f, 0.65f, 0.0f});
    RunStats stats{};
    const f32 speed = 3.2f;
    for (int s = 0; s < 720; ++s) {
        // Drives through the crates and into the wall (stops overlapping it).
        const RigidBody* p = world.getBody(pusher);
        world.getBodyMut(pusher)->linearVelocity = {p->position.x < 5.6f ? speed : 0.0f, 0.0f, 0.0f};
        world.stepFixed(kDt);
        observe(world, stats);
    }
    report(mode == BroadphaseMode::BruteForce ? "horizontal crush (brute)" : "horizontal crush", stats);
    AGI_EXPECT(stats.finite);
    // The rubber ball bounces between the closing pusher and the wall: with
    // restitution e its outgoing speed tends to w * (1 + e / (1 - e)), 21 m/s here.
    AGI_EXPECT(stats.maxSpeed < kBoundedSpeed);
    AGI_EXPECT(stats.maxCcdSubSteps <= 4u);
    // The statics hold: nothing is pushed through the wall or the floor.
    for (const RigidBody& b : world.bodies()) {
        if (b.type != BodyType::Dynamic) continue;
        AGI_EXPECT(b.position.x < 5.5f + 0.05f);
        AGI_EXPECT(b.position.y > -0.05f);
    }
}

// A kinematic press comes down on crates resting on the floor.
void testVerticalCrush() {
    PhysicsWorld world{};
    addStatic(world, {30.0f, 0.5f, 30.0f}, {0.0f, -0.5f, 0.0f});
    world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(), {0.0f, 0.4f, 0.0f});
    world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {1.0f, 0.3f, 0.3f});
    world.createBody(BodyType::Dynamic, Collider::makeSphere(0.3f), PhysicsMaterial::rubber(), {-1.0f, 0.3f, -0.2f});
    const BodyHandle press = world.createBody(BodyType::Kinematic, Collider::makeBox({2.0f, 0.25f, 2.0f}),
                                              PhysicsMaterial::metal(), {0.0f, 3.0f, 0.0f});
    RunStats stats{};
    for (int s = 0; s < 600; ++s) {
        const RigidBody* p = world.getBody(press);
        // Down to the floor, a pause, then back up.
        f32 vy = 0.0f;
        if (s < 300) vy = p->position.y > 0.30f ? -2.0f : 0.0f;
        else vy = p->position.y < 3.0f ? 2.0f : 0.0f;
        world.getBodyMut(press)->linearVelocity = {0.0f, vy, 0.0f};
        world.stepFixed(kDt);
        observe(world, stats);
    }
    report("vertical crush", stats);
    AGI_EXPECT(stats.yieldSteps > 0u); // the press reached its limit and went through
    AGI_EXPECT(stats.finite);
    AGI_EXPECT(stats.maxSpeed < kBoundedSpeed);
    AGI_EXPECT(stats.maxCcdSubSteps <= 4u);
    for (const RigidBody& b : world.bodies()) {
        if (b.type == BodyType::Dynamic) AGI_EXPECT(b.position.y > -0.05f);
    }
}

void traceBodies(const PhysicsWorld& world, int step) {
    std::cout << "-- step " << step << " ccd " << world.lastStepStats().ccdSubSteps << " yields "
              << world.lastStepStats().kinematicYields << '\n';
    for (usize i = 0; i < world.bodyCount(); ++i) {
        const RigidBody& b = world.bodies()[i];
        if (b.type == BodyType::Static) continue;
        std::cout << "   body " << i << (b.type == BodyType::Kinematic ? " K" : " D") << " pos (" << b.position.x << ", "
                  << b.position.y << ", " << b.position.z << ") v (" << b.linearVelocity.x << ", " << b.linearVelocity.y
                  << ", " << b.linearVelocity.z << ") w " << b.angularVelocity.length() << '\n';
    }
    for (const ContactManifold& m : world.activeManifolds()) {
        f32 jn = 0.0f, pen = 0.0f;
        for (u32 p = 0; p < m.pointCount; ++p) { jn += m.points[p].normalImpulse; pen = std::max(pen, m.points[p].penetration); }
        std::cout << "   [" << m.indexA << "-" << m.indexB << "] n (" << m.normal.x << ", " << m.normal.y << ", " << m.normal.z
                  << ") pts " << m.pointCount << " Jn " << jn << " limit " << m.normalImpulseLimit << " pen " << pen << '\n';
    }
}

// The infeasibility travels through a chain: pusher -> crate -> crate -> wall.
void testChainCrush() {
    if (g_trace) {
        // First pass finds the step where a body first exceeds 20 m/s; the
        // second prints the steps around it.
        int blowUp = -1;
        for (int pass = 0; pass < 2; ++pass) {
            PhysicsWorld w{};
            addStatic(w, {30.0f, 0.5f, 30.0f}, {0.0f, -0.5f, 0.0f});
            addStatic(w, {0.5f, 3.0f, 6.0f}, {6.0f, 3.0f, 0.0f});
            w.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(), {2.0f, 0.4f, 0.0f});
            w.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(), {3.0f, 0.4f, 0.05f});
            w.createBody(BodyType::Dynamic, Collider::makeBox({0.25f, 0.25f, 0.25f}), PhysicsMaterial::wood(), {4.0f, 0.25f, -0.05f});
            const BodyHandle k = w.createBody(BodyType::Kinematic, Collider::makeBox({0.5f, 0.6f, 2.0f}),
                                              PhysicsMaterial::metal(), {0.0f, 0.65f, 0.0f});
            for (int s = 0; s < 720; ++s) {
                const RigidBody* p = w.getBody(k);
                w.getBodyMut(k)->linearVelocity = {p->position.x < 5.6f ? 2.5f : 0.0f, 0.0f, 0.0f};
                w.stepFixed(kDt);
                if (pass == 0 && blowUp < 0) {
                    for (const RigidBody& b : w.bodies()) {
                        if (b.type == BodyType::Dynamic && b.linearVelocity.length() > kBoundedSpeed) blowUp = s;
                    }
                }
                if (pass == 1 && s >= blowUp - 5 && s <= blowUp + 1) traceBodies(w, s);
            }
        }
    }
    PhysicsWorld world{};
    addStatic(world, {30.0f, 0.5f, 30.0f}, {0.0f, -0.5f, 0.0f});
    addStatic(world, {0.5f, 3.0f, 6.0f}, {6.0f, 3.0f, 0.0f});
    world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(), {2.0f, 0.4f, 0.0f});
    world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(), {3.0f, 0.4f, 0.05f});
    world.createBody(BodyType::Dynamic, Collider::makeBox({0.25f, 0.25f, 0.25f}), PhysicsMaterial::wood(), {4.0f, 0.25f, -0.05f});
    const BodyHandle pusher = world.createBody(BodyType::Kinematic, Collider::makeBox({0.5f, 0.6f, 2.0f}),
                                               PhysicsMaterial::metal(), {0.0f, 0.65f, 0.0f});
    RunStats stats{};
    for (int s = 0; s < 720; ++s) {
        const RigidBody* p = world.getBody(pusher);
        world.getBodyMut(pusher)->linearVelocity = {p->position.x < 5.6f ? 2.5f : 0.0f, 0.0f, 0.0f};
        world.stepFixed(kDt);
        observe(world, stats);
    }
    report("chain crush", stats);
    AGI_EXPECT(stats.finite);
    AGI_EXPECT(stats.maxSpeed < kChainSpeed);
    AGI_EXPECT(stats.maxCcdSubSteps <= 4u);
}

// The v0.4 demo condition: platforms sweeping at ground level through props.
void testSweepThroughClutter() {
    PhysicsWorld world{};
    addStatic(world, {40.0f, 0.5f, 40.0f}, {0.0f, -0.5f, 0.0f});
    u64 rng = 0x9E3779B97F4A7C15ULL;
    auto unit = [&rng]() {
        rng ^= rng >> 12u; rng ^= rng << 25u; rng ^= rng >> 27u;
        return static_cast<f32>(((rng * 2685821657736338717ULL) >> 40u) & 0xFFFFFFu) / static_cast<f32>(0x1000000u);
    };
    for (int i = 0; i < 40; ++i) { // static rocks and pillars
        const math::Vec3 he{0.2f + 0.6f * unit(), 0.2f + 1.2f * unit(), 0.2f + 0.6f * unit()};
        world.createBody(BodyType::Static, Collider::makeBox(he), PhysicsMaterial::stone(),
                         {(unit() - 0.5f) * 24.0f, he.y * 0.8f, (unit() - 0.5f) * 12.0f},
                         math::Quat::fromEuler(unit() * 0.4f, unit() * 3.0f, unit() * 0.4f));
    }
    for (int i = 0; i < 120; ++i) {
        const math::Vec3 pos{(unit() - 0.5f) * 22.0f, 0.5f + 3.0f * unit(), (unit() - 0.5f) * 10.0f};
        if (i % 2 == 0) {
            const f32 s = 0.2f + 0.3f * unit();
            world.createBody(BodyType::Dynamic, Collider::makeBox({s, s, s}), PhysicsMaterial::wood(), pos);
        } else {
            world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f + 0.3f * unit()), PhysicsMaterial::wood(), pos);
        }
    }
    std::vector<BodyHandle> platforms;
    for (int i = 0; i < 3; ++i) {
        platforms.push_back(world.createBody(BodyType::Kinematic, Collider::makeBox({2.5f, 0.3f, 2.5f}),
                                             PhysicsMaterial::metal(), {-8.0f + 8.0f * static_cast<f32>(i), 0.6f, -3.0f + 3.0f * static_cast<f32>(i)}));
    }
    RunStats stats{};
    f32 time = 0.0f;
    for (int s = 0; s < 1800; ++s) {
        time += kDt;
        for (usize i = 0; i < platforms.size(); ++i) {
            world.getBodyMut(platforms[i])->linearVelocity = {8.0f * 0.4f * std::cos(0.4f * time + 1.3f * static_cast<f32>(i)), 0.0f, 0.0f};
        }
        world.stepFixed(kDt);
        if (s > 240) observe(world, stats); // after the initial rain has landed
    }
    report("sweep through clutter", stats);
    AGI_EXPECT(stats.finite);
    AGI_EXPECT(stats.maxSpeed < kBoundedSpeed);
    AGI_EXPECT(stats.maxCcdSubSteps <= 4u);
}

// Feasible contacts keep working: an elevator carries a stack up and down
// and a pusher shoves a crate across the floor at its own speed.
void testCarryAndPushStillWork() {
    PhysicsWorld world{};
    addStatic(world, {30.0f, 0.5f, 30.0f}, {0.0f, -0.5f, 0.0f});
    const BodyHandle lift = world.createBody(BodyType::Kinematic, Collider::makeBox({1.5f, 0.2f, 1.5f}),
                                             PhysicsMaterial::metal(), {-8.0f, 1.0f, 0.0f});
    std::vector<BodyHandle> stack;
    for (int i = 0; i < 4; ++i) {
        stack.push_back(world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(),
                                         {-8.0f, 1.2f + 0.4f + 0.8f * static_cast<f32>(i), 0.0f}));
    }
    const BodyHandle pusher = world.createBody(BodyType::Kinematic, Collider::makeBox({0.3f, 0.5f, 1.0f}),
                                               PhysicsMaterial::metal(), {0.0f, 0.55f, 6.0f});
    const BodyHandle crate = world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(),
                                              {1.0f, 0.4f, 6.0f});
    RunStats stats{};
    f32 time = 0.0f;
    for (int s = 0; s < 960; ++s) {
        time += kDt;
        world.getBodyMut(lift)->linearVelocity   = {0.0f, 1.5f * std::sin(0.8f * time), 0.0f}; // y in [1.0, 4.75]
        world.getBodyMut(pusher)->linearVelocity = {1.5f, 0.0f, 0.0f};
        world.stepFixed(kDt);
        observe(world, stats);
        if (s == 119) stats.yieldSteps = 0; // the stack settles on the lift in the first second
        if (g_trace && world.lastStepStats().kinematicYields > 0u) traceBodies(world, s);
    }
    report("carry and push", stats);
    const RigidBody* l = world.getBody(lift);
    // The stack is still on the lift, in order, without sinking into it.
    f32 expectedY = l->position.y + 0.2f + 0.4f;
    for (const BodyHandle h : stack) {
        const RigidBody* b = world.getBody(h);
        AGI_EXPECT(std::fabs(b->position.y - expectedY) < 0.06f);
        AGI_EXPECT(std::fabs(b->position.x - l->position.x) < 0.3f && std::fabs(b->position.z) < 0.3f);
        expectedY += 0.8f;
    }
    // The crate stays ahead of the pusher and moves with it.
    const RigidBody* p = world.getBody(pusher);
    const RigidBody* c = world.getBody(crate);
    AGI_EXPECT(c->position.x > p->position.x + 0.3f + 0.4f - 0.05f);
    AGI_EXPECT(c->position.x < p->position.x + 0.3f + 0.4f + 0.6f);
    AGI_EXPECT(std::fabs(c->linearVelocity.x - 1.5f) < 0.5f);
    AGI_EXPECT(stats.finite && stats.maxSpeed < 6.0f);
    AGI_EXPECT(stats.yieldSteps == 0u); // settled, feasible contacts never reach the limit
}

} // namespace

int main(int argc, char** argv) {
    g_trace = argc > 1 && std::string_view{argv[1]} == "--trace";
    testHorizontalCrush(BroadphaseMode::Auto);
    testHorizontalCrush(BroadphaseMode::BruteForce);
    testVerticalCrush();
    testChainCrush();
    testSweepThroughClutter();
    testCarryAndPushStillWork();
    if (g_failures != 0) {
        std::cerr << g_failures << " kinematic contact test failure(s)\n";
        return 1;
    }
    std::cout << "All kinematic contact tests passed.\n";
    return 0;
}
