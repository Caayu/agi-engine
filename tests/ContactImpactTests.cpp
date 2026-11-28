// v0.6.1 — PhysicsWorld::impacts(): the evidence the solver leaves of a hard
// contact, for whoever turns collisions into consequences (damage, sound).
//
//   asked        only bodies with RigidBody::reportImpacts are listed, and
//                listening changes nothing in the simulation (bit for bit)
//   measure      closing speed and effective mass of a drop; light and heavy
//   relative     two bodies moving together have no impact; head-on they have
//                the energy of the relative motion; who approached whom
//   kinematic    a crate thrown at a kinematic body, and the kinematic body
//                walking into a crate at rest (the character's proxies)
//   persistent   resting, stacked and sliding contacts are never listed
//   substeps     a fast body is listed once, in the substep it arrives
//   lifetime     cleared by the next step and by clear(); no allocation once
//                the list has grown
//
// `--report` prints the measurements.

#include "agi/Engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <vector>

namespace {

using namespace agi;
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

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

void listen(PhysicsWorld& world, BodyHandle body) { world.getBodyMut(body)->reportImpacts = true; }

BodyHandle floorOf(PhysicsWorld& world) {
    return world.createBody(BodyType::Static, Collider::makeBox({40.0f, 0.5f, 40.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
}

// What a run heard: every impact of every step, and the strongest one.
struct Heard {
    u32           count{0};
    ContactImpact strongest{};
    f32           firstTime{-1.0f};
};

void runAndHear(PhysicsWorld& world, f32 seconds, Heard& heard, f32 timeOffset = 0.0f) {
    const int ticks = static_cast<int>(std::lround(seconds / kDt));
    for (int i = 0; i < ticks; ++i) {
        world.stepFixed(kDt);
        for (const ContactImpact& impact : world.impacts()) {
            if (heard.count == 0u) {
                heard.firstTime = timeOffset + static_cast<f32>(i + 1) * kDt;
            }
            ++heard.count;
            if (impact.energy() > heard.strongest.energy()) {
                heard.strongest = impact;
            }
        }
    }
}

// ---------------------------------------------------------------------------
void testOnlyWhoAsks() {
    // The same pile falling in two worlds, one of them listening to everything:
    // every pose is the same bit for bit, and only that one hears anything.
    PhysicsWorld quiet, loud;
    std::vector<BodyHandle> bodies;
    for (PhysicsWorld* world : {&quiet, &loud}) {
        floorOf(*world);
        for (int layer = 0; layer < 4; ++layer) {
            for (int i = 0; i < 4 - layer; ++i) {
                const BodyHandle h = world->createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.3f, 0.4f}), PhysicsMaterial::wood(),
                                                       {static_cast<f32>(i) * 0.9f + static_cast<f32>(layer) * 0.45f,
                                                        1.5f + static_cast<f32>(layer) * 1.4f, 0.0f});
                if (world == &loud) {
                    bodies.push_back(h);
                }
            }
        }
        world->createBody(BodyType::Dynamic, Collider::makeSphere(0.3f), PhysicsMaterial::rubber(), {1.2f, 9.0f, 0.2f});
    }
    for (usize i = 0; i < loud.bodyCount(); ++i) {
        listen(loud, loud.bodyHandleAt(i));
    }
    u32 heardQuiet = 0, heardLoud = 0;
    bool same      = true;
    for (int i = 0; i < 600; ++i) {
        quiet.stepFixed(kDt);
        loud.stepFixed(kDt);
        heardQuiet += static_cast<u32>(quiet.impacts().size());
        heardLoud  += static_cast<u32>(loud.impacts().size());
    }
    for (usize i = 0; i < loud.bodyCount(); ++i) {
        const RigidBody& a = quiet.bodies()[i];
        const RigidBody& b = loud.bodies()[i];
        same = same && std::memcmp(&a.position, &b.position, sizeof(Vec3)) == 0 &&
               std::memcmp(&a.rotation, &b.rotation, sizeof(a.rotation)) == 0 &&
               std::memcmp(&a.linearVelocity, &b.linearVelocity, sizeof(Vec3)) == 0;
    }
    report(std::format("pile of 10 crates and a ball, 5 s: {} impacts heard when listening, {} when not; poses identical: {}",
                       heardLoud, heardQuiet, same));
    AGI_EXPECT(same && heardQuiet == 0u && heardLoud >= 10u);
}

// ---------------------------------------------------------------------------
void testDropMeasure() {
    // A crate landing flat from 2 m: v = sqrt(2 g h) = 6.26 m/s, and the whole
    // of its mass behind the contact. The floor is the one listening.
    f32 energy[2]{};
    const f32 scales[2] = {1.0f, 1.6f};
    for (int k = 0; k < 2; ++k) {
        PhysicsWorld world;
        listen(world, floorOf(world));
        const Vec3 half       = Vec3{0.4f, 0.3f, 0.4f} * scales[k];
        const BodyHandle crate = world.createBody(BodyType::Dynamic, Collider::makeBox(half), PhysicsMaterial::wood(), {0.0f, 2.0f + half.y, 0.0f});
        const f32 mass         = world.getBody(crate)->mass;
        Heard heard;
        runAndHear(world, 1.5f, heard);
        const f32 expected = std::sqrt(2.0f * 9.81f * 2.0f);
        report(std::format("drop of {:.1f} kg from 2 m: first impact at {:.3f} s, closing {:.2f} m/s (free fall {:.2f}), effective mass {:.1f} kg, {:.0f} J, {} listed",
                           mass, heard.firstTime, heard.strongest.closingSpeed, expected, heard.strongest.effectiveMass,
                           heard.strongest.energy(), heard.count));
        AGI_EXPECT(heard.count >= 1u && near(heard.firstTime, std::sqrt(2.0f * 2.0f / 9.81f), 0.03f));
        AGI_EXPECT(near(heard.strongest.closingSpeed, expected, 0.03f * expected));
        AGI_EXPECT(near(heard.strongest.effectiveMass, mass, 0.02f * mass));
        // The falling body is the one that approached; the floor did not move.
        const bool floorIsA = world.getBody(heard.strongest.bodyA)->type == BodyType::Static;
        const f32 ofCrate   = floorIsA ? heard.strongest.approachB : heard.strongest.approachA;
        const f32 ofFloor   = floorIsA ? heard.strongest.approachA : heard.strongest.approachB;
        AGI_EXPECT(near(ofCrate, expected, 0.05f * expected) && ofFloor == 0.0f);
        energy[k] = heard.strongest.energy();

        // At rest afterwards: a contact that persists is not struck again.
        Heard resting;
        runAndHear(world, 3.0f, resting);
        AGI_EXPECT(resting.count == 0u);
    }
    // The heavier crate (1.6^3 the mass) brings that many times the energy.
    AGI_EXPECT(near(energy[1] / energy[0], 1.6f * 1.6f * 1.6f, 0.15f));
}

// ---------------------------------------------------------------------------
void testRelativeMotion() {
    // No gravity: only what the bodies themselves do.
    auto makeWorld = []() {
        PhysicsConfig config{};
        config.gravity = Vec3::zero();
        return PhysicsWorld{config};
    };
    auto ball = [](PhysicsWorld& world, const Vec3& position, const Vec3& velocity) {
        const BodyHandle h = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::wood(), position);
        RigidBody* body       = world.getBodyMut(h);
        body->linearVelocity  = velocity;
        body->material.linearDamping = 0.0f;
        body->reportImpacts   = true;
        return h;
    };

    // Side by side at 10 m/s, touching: any amount of energy, none of it relative.
    {
        PhysicsWorld world = makeWorld();
        ball(world, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 10.0f});
        ball(world, {0.999f, 0.0f, 0.0f}, {0.0f, 0.0f, 10.0f});
        Heard heard;
        runAndHear(world, 1.0f, heard);
        AGI_EXPECT(heard.count == 0u);
    }
    // Head-on at 5 m/s each: closing at 10, each approaching at 5, and the
    // effective mass is half of one of them: 0.5 * (m/2) * 10^2 is the whole
    // kinetic energy the pair had (2 * 0.5 * m * 5^2).
    {
        PhysicsWorld world = makeWorld();
        const BodyHandle a = ball(world, {-2.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f});
        ball(world, {2.0f, 0.0f, 0.0f}, {-5.0f, 0.0f, 0.0f});
        const f32 mass = world.getBody(a)->mass;
        Heard heard;
        runAndHear(world, 1.0f, heard);
        report(std::format("head-on at 5 m/s each ({:.0f} kg): closing {:.2f}, effective mass {:.1f}, {:.0f} J (the pair had {:.0f} J)",
                           mass, heard.strongest.closingSpeed, heard.strongest.effectiveMass, heard.strongest.energy(), mass * 25.0f));
        AGI_EXPECT(heard.count == 1u && near(heard.strongest.closingSpeed, 10.0f, 0.05f));
        AGI_EXPECT(near(heard.strongest.effectiveMass, 0.5f * mass, 0.01f * mass));
        AGI_EXPECT(near(heard.strongest.approachA, 5.0f, 0.05f) && near(heard.strongest.approachB, 5.0f, 0.05f));
        AGI_EXPECT(near(heard.strongest.energy(), mass * 25.0f, 0.02f * mass * 25.0f));
    }
    // One at rest, struck by the other at 8 m/s: the same listing says who came.
    {
        PhysicsWorld world = makeWorld();
        const BodyHandle still  = ball(world, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
        const BodyHandle moving = ball(world, {3.0f, 0.0f, 0.0f}, {-8.0f, 0.0f, 0.0f});
        Heard heard;
        runAndHear(world, 1.0f, heard);
        const bool stillIsA = heard.strongest.bodyA == still;
        AGI_EXPECT(heard.count == 1u && (stillIsA || heard.strongest.bodyA == moving));
        AGI_EXPECT(near(stillIsA ? heard.strongest.approachA : heard.strongest.approachB, 0.0f, 1.0e-3f));
        AGI_EXPECT(near(stillIsA ? heard.strongest.approachB : heard.strongest.approachA, 8.0f, 0.05f));
        // The normal goes from A to B.
        const Vec3 fromAToB = (world.getBody(heard.strongest.bodyB)->position - world.getBody(heard.strongest.bodyA)->position).normalized();
        AGI_EXPECT(Vec3::dot(heard.strongest.normal, fromAToB) > 0.9f);
    }
}

// ---------------------------------------------------------------------------
void testKinematicBody() {
    PhysicsConfig config{};
    config.gravity = Vec3::zero();
    // A crate thrown at a kinematic body at rest (what a character's proxy is
    // to a thrown crate): the crate's mass, the crate's approach.
    {
        PhysicsWorld world{config};
        const BodyHandle proxy = world.createBody(BodyType::Kinematic, Collider::makeSphere(0.3f), PhysicsMaterial::wood(), {0.0f, 1.0f, 0.0f});
        listen(world, proxy);
        const BodyHandle crate = world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {0.0f, 1.0f, 4.0f});
        world.getBodyMut(crate)->linearVelocity = {0.0f, 0.0f, -12.0f};
        const f32 mass = world.getBody(crate)->mass;
        Heard heard;
        runAndHear(world, 1.0f, heard);
        const bool proxyIsA = heard.strongest.bodyA == proxy;
        report(std::format("{:.0f} kg crate at 12 m/s into a kinematic body: closing {:.2f}, effective mass {:.1f}, {:.0f} J, {} listed",
                           mass, heard.strongest.closingSpeed, heard.strongest.effectiveMass, heard.strongest.energy(), heard.count));
        AGI_EXPECT(heard.count == 1u && near(heard.strongest.closingSpeed, 12.0f, 0.2f));
        AGI_EXPECT(near(heard.strongest.effectiveMass, mass, 0.02f * mass));
        AGI_EXPECT(near(proxyIsA ? heard.strongest.approachA : heard.strongest.approachB, 0.0f, 1.0e-4f));
        AGI_EXPECT(near(proxyIsA ? heard.strongest.approachB : heard.strongest.approachA, 12.0f, 0.2f));
    }
    // The kinematic body walking into a crate at rest: listed too, and the
    // approach speeds say it was the kinematic body that came.
    {
        PhysicsWorld world{config};
        const BodyHandle proxy = world.createBody(BodyType::Kinematic, Collider::makeSphere(0.3f), PhysicsMaterial::wood(), {0.0f, 1.0f, 0.0f});
        listen(world, proxy);
        world.getBodyMut(proxy)->linearVelocity = {0.0f, 0.0f, 5.0f};
        const BodyHandle crate = world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {0.0f, 1.0f, 2.0f});
        Heard heard;
        runAndHear(world, 0.6f, heard);
        const bool proxyIsA = heard.strongest.bodyA == proxy;
        AGI_EXPECT(heard.count >= 1u && near(heard.strongest.closingSpeed, 5.0f, 0.1f));
        AGI_EXPECT(near(proxyIsA ? heard.strongest.approachA : heard.strongest.approachB, 5.0f, 0.1f));
        AGI_EXPECT(near(proxyIsA ? heard.strongest.approachB : heard.strongest.approachA, 0.0f, 0.1f));
        (void)crate;
    }
}

// ---------------------------------------------------------------------------
void testPersistentContacts() {
    PhysicsWorld world;
    listen(world, floorOf(world));
    // A kinematic body with a stack of three crates resting on it, all listened to.
    const BodyHandle shelf = world.createBody(BodyType::Kinematic, Collider::makeBox({1.0f, 0.2f, 1.0f}), PhysicsMaterial::wood(), {0.0f, 1.0f, 0.0f});
    listen(world, shelf);
    std::array<BodyHandle, 3> crates{};
    for (int i = 0; i < 3; ++i) {
        crates[static_cast<usize>(i)] = world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.3f, 0.4f}), PhysicsMaterial::wood(),
                                                         {0.0f, 1.5f + 0.6f * static_cast<f32>(i) + 0.002f, 0.0f});
        world.getBodyMut(crates[static_cast<usize>(i)])->canSleep = false; // awake the whole time: contacts solved every step
        listen(world, crates[static_cast<usize>(i)]);
    }
    // A crate sliding across the floor at 4 m/s: fast, but not into anything.
    const BodyHandle slider = world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.3f, 0.4f}), PhysicsMaterial::ice(), {-20.0f, 0.3f, 6.0f});
    world.getBodyMut(slider)->linearVelocity = {4.0f, 0.0f, 0.0f};
    world.getBodyMut(slider)->canSleep       = false;
    listen(world, slider);

    Heard heard;
    runAndHear(world, 6.0f, heard);
    report(std::format("stack of 3 on a kinematic shelf and a crate sliding, all awake for 6 s ({} contact points in the last step): {} impacts",
                       world.lastStepStats().contactPoints, heard.count));
    AGI_EXPECT(world.lastStepStats().contactPoints >= 12u);
    AGI_EXPECT(heard.count == 0u);
    // The shelf rising slowly under them (0.5 m/s): a push, not an impact.
    world.getBodyMut(shelf)->linearVelocity = {0.0f, 0.5f, 0.0f};
    runAndHear(world, 1.0f, heard);
    AGI_EXPECT(heard.count == 0u);
}

// ---------------------------------------------------------------------------
void testFastBodyIsHeardOnce() {
    PhysicsConfig config{};
    config.gravity = Vec3::zero();
    PhysicsWorld world{config};
    const BodyHandle wall = world.createBody(BodyType::Static, Collider::makeBox({3.0f, 3.0f, 0.25f}), PhysicsMaterial::stone(), {0.0f, 0.0f, 0.0f});
    listen(world, wall);
    PhysicsMaterial dead = PhysicsMaterial::wood();
    dead.restitution     = 0.0f;
    const BodyHandle shot = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.12f), dead, {0.0f, 0.0f, 8.0f});
    world.getBodyMut(shot)->linearVelocity         = {0.0f, 0.0f, -60.0f};
    world.getBodyMut(shot)->material.linearDamping = 0.0f;
    Heard heard;
    u32 mostSubSteps = 0;
    for (int i = 0; i < 60; ++i) {
        world.stepFixed(kDt);
        mostSubSteps = std::max(mostSubSteps, world.lastStepStats().ccdSubSteps);
        for (const ContactImpact& impact : world.impacts()) {
            ++heard.count;
            heard.strongest = impact;
        }
    }
    report(std::format("12 cm ball at 60 m/s into a wall ({} CCD substeps): {} impact, closing {:.1f} m/s", mostSubSteps, heard.count,
                       heard.strongest.closingSpeed));
    AGI_EXPECT(mostSubSteps > 4u);
    AGI_EXPECT(heard.count == 1u && near(heard.strongest.closingSpeed, 60.0f, 1.0f));
    AGI_EXPECT(world.getBody(shot)->position.z > 0.0f); // it stopped at the wall
}

// ---------------------------------------------------------------------------
void testLifetime() {
    PhysicsWorld world;
    listen(world, floorOf(world));
    PhysicsMaterial bouncy = PhysicsMaterial::rubber();
    const BodyHandle ball  = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.3f), bouncy, {0.0f, 3.0f, 0.0f});
    world.getBodyMut(ball)->canSleep = false;
    // The list is of one step: full in the step of the bounce, empty in the next.
    u32 stepsWithImpact = 0;
    bool emptyAfter     = true;
    bool previous       = false;
    for (int i = 0; i < 240; ++i) {
        world.stepFixed(kDt);
        const bool now = !world.impacts().empty();
        stepsWithImpact += now ? 1u : 0u;
        emptyAfter       = emptyAfter && !(now && previous);
        previous         = now;
    }
    AGI_EXPECT(stepsWithImpact >= 2u && emptyAfter); // it bounced at least twice, each heard in one step only

    // No allocation while it goes on bouncing (the list keeps its capacity).
    world.teleportBody(ball, {0.0f, 3.0f, 0.0f}, math::Quat::identity());
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    u32 heard = 0;
    for (int i = 0; i < 2400; ++i) {
        world.stepFixed(kDt);
        heard += static_cast<u32>(world.impacts().size());
        if ((i % 300) == 299) {
            world.getBodyMut(ball)->linearVelocity = {0.0f, -7.0f, 0.0f}; // thrown down again
        }
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("bouncing for 20 s: {} impacts, {} allocations{}", heard, delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    AGI_EXPECT(heard >= 8u);
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }

    // A step that is not a step leaves the list alone; clear() empties it.
    world.getBodyMut(ball)->linearVelocity = {0.0f, -9.0f, 0.0f};
    usize listed = 0;
    for (int i = 0; i < 120 && listed == 0u; ++i) {
        world.stepFixed(kDt);
        listed = world.impacts().size();
    }
    AGI_EXPECT(listed == 1u);
    world.stepFixed(std::numeric_limits<f32>::quiet_NaN());
    world.stepFixed(0.0f);
    AGI_EXPECT(world.impacts().size() == 1u);
    world.clear();
    AGI_EXPECT(world.impacts().empty());
    world.stepFixed(kDt); // an empty world: a step that runs, with nothing to hear
    AGI_EXPECT(world.impacts().empty());
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
    }
    testOnlyWhoAsks();
    testDropMeasure();
    testRelativeMotion();
    testKinematicBody();
    testPersistentContacts();
    testFastBodyIsHeardOnce();
    testLifetime();
    if (g_failures != 0) {
        std::cerr << g_failures << " contact impact test failure(s)\n";
        return 1;
    }
    std::cout << "All contact impact tests passed.\n";
    return 0;
}
