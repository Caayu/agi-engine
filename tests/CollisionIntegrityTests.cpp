// v0.6.6E Advanced CCD & Collision Integrity: what must not be passed through.
//
//   sweep       a small fast body against a thin wall, with the substeps
//               (which give up beyond 16) and with the sweep; other shapes; a
//               glancing hit; two bodies closing on each other; a kinematic
//               wall coming the other way; a free plate; a corner; a start
//               inside the wall; a bar that spins past a post; what a sweep
//               costs the rest of the world; what it reports
//   doors       the locked door of the joint tests, hit by a swept crate
//   telekinesis a body held against a wall and flung at one
//   character   run, pushed and squeezed against walls and corners
//   blade       a wall, a door and a pillar between the sword and its target
//   kinematic   a platform that cannot go on says so
//
// `--report` prints the measurements the assertions are made on.

#include "agi/Engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace agi;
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

BodyHandle addFloor(PhysicsWorld& world) {
    return world.createBody(BodyType::Static, Collider::makeBox({60.0f, 0.5f, 60.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
}
BodyHandle addBox(PhysicsWorld& world, const Vec3& half, const Vec3& position, BodyType type = BodyType::Dynamic,
                  const PhysicsMaterial& material = PhysicsMaterial::wood()) {
    return world.createBody(type, Collider::makeBox(half), material, position);
}
bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// ---------------------------------------------------------------------------
// Sweep
// ---------------------------------------------------------------------------
struct Shot {
    f32  furthest{-1.0e9f}; // of the body's leading surface along +X
    f32  speedAfter{0.0f};
    u32  mostSubSteps{0};
    u32  sweptHits{0};
    u32  impacts{0};
    f32  impactSpeed{0.0f};
    u32  begins{0};
    bool passed{false};
};

// A ball of 4 cm radius fired along +X at a wall 3 cm thick whose near face is at x = 0.
Shot fireAtWall(f32 speed, bool swept, f32 angleDegrees = 0.0f) {
    PhysicsWorld world{};
    world.config().gravity = {0.0f, 0.0f, 0.0f};
    const BodyHandle wall = addBox(world, {0.015f, 40.0f, 40.0f}, {0.015f, 0.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
    const BodyHandle ball = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.04f), PhysicsMaterial::metal(), {-6.0f, 0.0f, 0.0f});
    const f32 angle       = math::radians(angleDegrees);
    RigidBody* b          = world.getBodyMut(ball);
    b->linearVelocity     = {speed * std::cos(angle), speed * std::sin(angle), 0.0f};
    b->sweptCcd           = swept;
    b->reportImpacts      = true;
    b->reportContacts     = true;
    b->material.linearDamping = 0.0f;
    Shot shot{};
    for (int i = 0; i < 60; ++i) {
        world.stepFixed(kDt);
        const RigidBody& now = *world.getBody(ball);
        shot.furthest     = std::max(shot.furthest, now.position.x + 0.04f);
        shot.mostSubSteps = std::max(shot.mostSubSteps, world.lastStepStats().ccdSubSteps);
        shot.sweptHits   += world.lastStepStats().sweptHits;
        for (const ContactImpact& impact : world.impacts()) {
            ++shot.impacts;
            shot.impactSpeed = std::max(shot.impactSpeed, impact.closingSpeed);
            AGI_EXPECT((impact.bodyA == ball && impact.bodyB == wall) || (impact.bodyA == wall && impact.bodyB == ball));
        }
        for (const ContactEvent& e : world.contactEvents()) shot.begins += e.type == ContactEventType::Begin ? 1u : 0u;
        AGI_EXPECT(finite(now.position) && finite(now.linearVelocity));
    }
    const RigidBody& end = *world.getBody(ball);
    shot.passed     = end.position.x > 0.03f;
    shot.speedAfter = end.linearVelocity.length();
    return shot;
}

void testFastBodyThinWall() {
    report("\n== Ball of 4 cm at a wall of 3 cm: substeps (v0.6.5) and sweep ==");
    bool substepsFailSomewhere = false;
    for (const f32 speed : {60.0f, 150.0f, 400.0f, 900.0f}) {
        const Shot legacy = fireAtWall(speed, false);
        const Shot swept  = fireAtWall(speed, true);
        report(std::format("  {:>4.0f} m/s ({:.2f} m a step): substeps {:>2} -> {}; sweep: 1 substep, reaches x = {:+.4f} m, {} hit(s),"
                           " impact heard at {:.1f} m/s, leaves at {:.1f} m/s",
                           speed, speed * kDt, legacy.mostSubSteps, legacy.passed ? "PASSES THROUGH" : "stopped",
                           swept.furthest, swept.sweptHits, swept.impactSpeed, swept.speedAfter));
        substepsFailSomewhere |= legacy.passed;
        AGI_EXPECT(!swept.passed);
        AGI_EXPECT(swept.furthest < 0.004f);                 // its surface never beyond the wall's face (plus the slop)
        AGI_EXPECT(swept.mostSubSteps == 1u);                // the world took no substeps for it
        AGI_EXPECT(swept.sweptHits >= 1u && swept.impacts >= 1u && swept.begins >= 1u);
        AGI_EXPECT(std::fabs(swept.impactSpeed - speed) < 0.02f * speed); // the impact is reported as it was
        AGI_EXPECT(swept.speedAfter < speed);                // it bounced, with the materials' restitution
    }
    AGI_EXPECT(substepsFailSomewhere); // the limit the sweep exists for is a real one

    // A glancing hit: deflected along the wall, not through it.
    const Shot glancing = fireAtWall(300.0f, true, 60.0f);
    report(std::format("  300 m/s at 60 deg from the normal: reaches x = {:+.4f} m, leaves at {:.1f} m/s", glancing.furthest, glancing.speedAfter));
    AGI_EXPECT(!glancing.passed && glancing.furthest < 0.004f && glancing.speedAfter > 100.0f);
}

void testShapesAndThinPlates() {
    // Every convex type, swept, at 200 m/s against a plate 2 cm thick.
    const std::vector<Vec3> corners = [] {
        std::vector<Vec3> out;
        for (int i = 0; i < 8; ++i) out.push_back({(i & 1) ? 0.06f : -0.06f, (i & 2) ? 0.04f : -0.04f, (i & 4) ? 0.05f : -0.05f});
        return out;
    }();
    const CompoundChild parts[2] = {{Collider::makeSphere(0.05f), {-0.06f, 0.0f, 0.0f}, Quat::identity()},
                                    {Collider::makeBox({0.04f, 0.04f, 0.04f}), {0.06f, 0.0f, 0.0f}, Quat::identity()}};
    struct Kind {
        const char* name;
        Collider    collider;
    };
    const Kind kinds[] = {{"box", Collider::makeBox({0.05f, 0.05f, 0.05f})},
                          {"capsule", Collider::makeCapsule(0.03f, 0.08f)},
                          {"hull", CollisionShapes::collider(CollisionShapes::createHull(corners).id)},
                          {"compound", CollisionShapes::collider(CollisionShapes::createCompound(parts).id)}};
    std::string line = "\n== Swept at 200 m/s against a plate of 2 cm, tumbling: leading point reaches (m) ==\n ";
    for (const Kind& kind : kinds) {
        PhysicsWorld world{};
        world.config().gravity = {0.0f, 0.0f, 0.0f};
        addBox(world, {0.01f, 4.0f, 4.0f}, {0.01f, 0.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const BodyHandle body = world.createBody(BodyType::Dynamic, kind.collider, PhysicsMaterial::wood(), {-5.0f, 0.0f, 0.0f},
                                                 Quat::fromAxisAngle(Vec3{0.3f, 1.0f, 0.5f}.normalized(), 0.6f));
        RigidBody* b       = world.getBodyMut(body);
        b->linearVelocity  = {200.0f, 0.0f, 0.0f};
        b->angularVelocity = {3.0f, 9.0f, -5.0f};
        b->sweptCcd        = true;
        f32 furthest = -10.0f;
        const f32 reach = kind.collider.type == ColliderType::Box ? kind.collider.halfExtents.length()
                        : kind.collider.type == ColliderType::Capsule ? kind.collider.halfExtents.y : kind.collider.radius;
        for (int i = 0; i < 40; ++i) {
            world.stepFixed(kDt);
            // No point of it can be further than its centre plus its reach;
            // the centre alone must stay on the near side by the inner radius.
            furthest = std::max(furthest, world.getBody(body)->position.x);
            AGI_EXPECT(world.lastStepStats().ccdSubSteps == 1u);
        }
        line += std::format("  {} centre {:+.4f} (reach {:.3f})", kind.name, furthest, reach);
        AGI_EXPECT(furthest < 0.0f);                                  // the centre never crossed the near face
        AGI_EXPECT(world.getBody(body)->position.x < 0.0f);
        AGI_EXPECT(finite(world.getBody(body)->position));
    }
    report(line);
}

void testRelativeMotion() {
    // Two swept balls fired at each other: each is only 8 cm wide and they
    // close 5 m a step. They must meet, not pass.
    {
        PhysicsWorld world{};
        world.config().gravity = {0.0f, 0.0f, 0.0f};
        const BodyHandle left  = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.04f), PhysicsMaterial::metal(), {-4.0f, 0.0f, 0.0f});
        const BodyHandle right = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.04f), PhysicsMaterial::metal(), {4.013f, 0.01f, 0.0f});
        world.getBodyMut(left)->linearVelocity  = {300.0f, 0.0f, 0.0f};
        world.getBodyMut(right)->linearVelocity = {-300.0f, 0.0f, 0.0f};
        world.getBodyMut(left)->sweptCcd  = true;
        world.getBodyMut(right)->sweptCcd = true;
        bool crossed = false;
        for (int i = 0; i < 30; ++i) {
            world.stepFixed(kDt);
            crossed |= world.getBody(left)->position.x > world.getBody(right)->position.x;
        }
        report(std::format("\n== Two balls at 300 m/s head on: crossed {}, leave at {:+.1f} and {:+.1f} m/s ==", crossed,
                           world.getBody(left)->linearVelocity.x, world.getBody(right)->linearVelocity.x));
        AGI_EXPECT(!crossed);
        AGI_EXPECT(world.getBody(left)->linearVelocity.x < 0.0f && world.getBody(right)->linearVelocity.x > 0.0f);
    }
    // A kinematic wall coming the other way at 40 m/s.
    {
        PhysicsWorld world{};
        world.config().gravity = {0.0f, 0.0f, 0.0f};
        const BodyHandle wall = addBox(world, {0.02f, 3.0f, 3.0f}, {3.0f, 0.0f, 0.0f}, BodyType::Kinematic, PhysicsMaterial::stone());
        const BodyHandle ball = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.04f), PhysicsMaterial::metal(), {-3.0f, 0.0f, 0.0f});
        world.getBodyMut(wall)->linearVelocity = {-40.0f, 0.0f, 0.0f};
        world.getBodyMut(ball)->linearVelocity = {250.0f, 0.0f, 0.0f};
        world.getBodyMut(ball)->sweptCcd       = true;
        bool behind = false;
        for (int i = 0; i < 20; ++i) {
            world.stepFixed(kDt);
            behind |= world.getBody(ball)->position.x > world.getBody(wall)->position.x;
        }
        report(std::format("== Ball at 250 m/s into a kinematic wall coming at 40 m/s: got behind it {}, leaves at {:+.1f} m/s ==", behind,
                           world.getBody(ball)->linearVelocity.x));
        AGI_EXPECT(!behind && world.getBody(ball)->linearVelocity.x < -40.0f); // thrown back faster than the wall comes
    }
    // A free plate: the ball gives it its momentum and does not go through.
    {
        PhysicsWorld world{};
        world.config().gravity = {0.0f, 0.0f, 0.0f};
        const BodyHandle plate = addBox(world, {0.02f, 0.5f, 0.5f}, {0.0f, 0.0f, 0.0f});
        const BodyHandle ball  = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.05f), PhysicsMaterial::metal(), {-3.0f, 0.0f, 0.0f});
        world.getBodyMut(ball)->linearVelocity = {200.0f, 0.0f, 0.0f};
        world.getBodyMut(ball)->sweptCcd       = true;
        world.getBodyMut(ball)->material.linearDamping  = 0.0f;
        world.getBodyMut(plate)->material.linearDamping = 0.0f;
        const f32 before = world.getBody(ball)->mass * 200.0f;
        bool behind = false;
        for (int i = 0; i < 20; ++i) {
            world.stepFixed(kDt);
            behind |= world.getBody(ball)->position.x > world.getBody(plate)->position.x;
        }
        const f32 after = world.getBody(ball)->mass * world.getBody(ball)->linearVelocity.x +
                          world.getBody(plate)->mass * world.getBody(plate)->linearVelocity.x;
        report(std::format("== Ball ({:.2f} kg) at 200 m/s into a free plate ({:.1f} kg): behind it {}, plate leaves at {:+.2f} m/s,"
                           " momentum {:.2f} -> {:.2f} kg m/s ==", world.getBody(ball)->mass, world.getBody(plate)->mass, behind,
                           world.getBody(plate)->linearVelocity.x, before, after));
        AGI_EXPECT(!behind && world.getBody(plate)->linearVelocity.x > 1.0f);
        AGI_EXPECT(std::fabs(after - before) < 0.02f * before);
    }
}

void testCornerAndStartInside() {
    // A room of thin walls and a ball that will not stop bouncing in it.
    PhysicsWorld world{};
    world.config().gravity = {0.0f, 0.0f, 0.0f};
    const f32 half = 2.0f, thick = 0.02f;
    for (int axis = 0; axis < 3; ++axis) {
        for (const f32 side : {-1.0f, 1.0f}) {
            Vec3 size{half + 2.0f * thick, half + 2.0f * thick, half + 2.0f * thick};
            Vec3 at{};
            (axis == 0 ? size.x : axis == 1 ? size.y : size.z) = thick;
            (axis == 0 ? at.x : axis == 1 ? at.y : at.z)       = side * (half + thick);
            addBox(world, size, at, BodyType::Static, PhysicsMaterial::rubber());
        }
    }
    const BodyHandle ball = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.05f), PhysicsMaterial::rubber(), {0.3f, -0.2f, 0.1f});
    RigidBody* b      = world.getBodyMut(ball);
    b->linearVelocity = Vec3{1.0f, 0.83f, 0.61f}.normalized() * 350.0f; // towards a corner
    b->sweptCcd       = true;
    b->material.linearDamping = 0.0f;
    f32 farthest = 0.0f;
    u32 hits = 0;
    for (int i = 0; i < 5 * 120; ++i) {
        world.stepFixed(kDt);
        const Vec3& p = world.getBody(ball)->position;
        farthest = std::max({farthest, std::fabs(p.x), std::fabs(p.y), std::fabs(p.z)});
        hits    += world.lastStepStats().sweptHits;
    }
    report(std::format("\n== Rubber ball at 350 m/s in a 4 m room of 4 cm walls, 5 s: {} swept impacts, farthest coordinate {:.4f} m"
                       " (the walls are at 2.0, its radius is 0.05), still at {:.0f} m/s ==",
                       hits, farthest, world.getBody(ball)->linearVelocity.length()));
    AGI_EXPECT(hits > 20u);
    AGI_EXPECT(farthest < half - 0.05f + 0.005f);

    // Started inside a wall, moving deeper: nothing explodes, and it comes
    // out on the side its centre was on.
    PhysicsWorld stuck{};
    stuck.config().gravity = {0.0f, 0.0f, 0.0f};
    addBox(stuck, {0.1f, 3.0f, 3.0f}, {0.1f, 0.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
    const BodyHandle inside = stuck.createBody(BodyType::Dynamic, Collider::makeSphere(0.05f), PhysicsMaterial::metal(), {-0.02f, 0.0f, 0.0f});
    stuck.getBodyMut(inside)->linearVelocity = {120.0f, 0.0f, 0.0f};
    stuck.getBodyMut(inside)->sweptCcd       = true;
    f32 fastest = 0.0f, deepest = -1.0f;
    for (int i = 0; i < 60; ++i) {
        stuck.stepFixed(kDt);
        fastest = std::max(fastest, stuck.getBody(inside)->linearVelocity.length());
        deepest = std::max(deepest, stuck.getBody(inside)->position.x);
    }
    report(std::format("== Started 3 cm inside a wall at 120 m/s into it: centre gets to x = {:+.3f} m at most, ends at {:+.3f} m, fastest {:.1f} m/s ==",
                       deepest, stuck.getBody(inside)->position.x, fastest));
    AGI_EXPECT(finite(stuck.getBody(inside)->position) && fastest <= 121.0f);
    AGI_EXPECT(stuck.getBody(inside)->position.x < 0.0f); // back out on its side
}

// A bar spinning about Y at the origin and a thin post inside the circle its
// ends describe. Returns how far the bar turned in a second.
f32 spinPastPost(bool swept, f32& outSpinAfter) {
    PhysicsWorld world{};
    world.config().gravity = {0.0f, 0.0f, 0.0f};
    addBox(world, {0.03f, 1.0f, 0.03f}, {0.0f, 0.0f, 0.9f}, BodyType::Static, PhysicsMaterial::stone()); // 0.9 m out along +Z
    const BodyHandle bar = addBox(world, {1.0f, 0.03f, 0.03f}, {0.0f, 0.0f, 0.0f});                      // along X, 2 m long
    RigidBody* b         = world.getBodyMut(bar);
    b->angularVelocity   = {0.0f, 80.0f, 0.0f}; // the tip does 80 m/s: 0.67 m a step, past a post 6 cm wide
    b->sweptCcd          = swept;
    b->material.angularDamping = 0.0f;
    b->material.linearDamping  = 0.0f;
    f32 turned = 0.0f;
    for (int i = 0; i < 120; ++i) {
        const Quat before = world.getBody(bar)->rotation;
        world.stepFixed(kDt);
        const Quat d = (world.getBody(bar)->rotation * before.conjugate()).normalized();
        turned += 2.0f * std::atan2(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), std::fabs(d.w)) * (d.y * d.w >= 0.0f ? 1.0f : -1.0f);
    }
    outSpinAfter = world.getBody(bar)->angularVelocity.y;
    return turned;
}

void testSpinningBar() {
    f32 spinLegacy = 0.0f, spinSwept = 0.0f;
    const f32 legacy = spinPastPost(false, spinLegacy);
    const f32 swept  = spinPastPost(true, spinSwept);
    report(std::format("\n== Bar spinning at 80 rad/s with a post in its way, 1 s: without the sweep it turns {:.1f} rad (spin left {:+.1f} rad/s);"
                       " swept it turns {:+.2f} rad net (spin left {:+.1f} rad/s) ==", legacy, spinLegacy, swept, spinSwept));
    AGI_EXPECT(legacy > 6.3f);             // it went round, through the post, more than once
    AGI_EXPECT(std::fabs(swept) < 6.3f);   // it never completes a turn: the post is in the way either way round
    AGI_EXPECT(std::fabs(spinSwept) < 80.0f);
}

void testSweepCostIsLocal() {
    // One fast ball and a yard of crates falling into place. With substeps
    // the whole yard is stepped 16 times; swept, once.
    using Clock = std::chrono::steady_clock;
    f64 microseconds[2] = {};
    u32 subSteps[2]     = {};
    for (int mode = 0; mode < 2; ++mode) {
        PhysicsWorld world{};
        addFloor(world);
        for (int i = 0; i < 120; ++i) {
            addBox(world, {0.25f, 0.25f, 0.25f}, {static_cast<f32>(i % 12) * 0.9f - 5.0f, 0.6f + static_cast<f32>(i / 12) * 0.7f, 3.0f + static_cast<f32>(i % 3)});
        }
        const BodyHandle ball = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.04f), PhysicsMaterial::rubber(), {-20.0f, 6.0f, -20.0f});
        world.getBodyMut(ball)->gravityScale = 0.0f;
        world.getBodyMut(ball)->material.linearDamping = 0.0f;
        world.getBodyMut(ball)->sweptCcd = mode == 1;
        const auto t0 = Clock::now();
        for (int i = 0; i < 240; ++i) {
            if (i % 60 == 0) { // kept fast, kept in the sky
                world.teleportBody(ball, {-20.0f, 6.0f, -20.0f}, Quat::identity());
                world.getBodyMut(ball)->linearVelocity = {120.0f, 0.0f, 120.0f};
            }
            world.stepFixed(kDt);
            subSteps[mode] = std::max(subSteps[mode], world.lastStepStats().ccdSubSteps);
        }
        microseconds[mode] = std::chrono::duration<f64, std::micro>(Clock::now() - t0).count() / 240.0;
    }
    report(std::format("\n== 120 crates settling and one ball at 170 m/s: substeps {} a step, {:.0f} us a step; swept {} a step, {:.0f} us a step ==",
                       subSteps[0], microseconds[0], subSteps[1], microseconds[1]));
    AGI_EXPECT(subSteps[0] == 16u && subSteps[1] == 1u);
    AGI_EXPECT(microseconds[1] < 0.5 * microseconds[0]); // generous: measured about a tenth
}

// ---------------------------------------------------------------------------
// Doors
// ---------------------------------------------------------------------------
void testLockedDoorAndSweptCrate() {
    f32 sunk[2] = {}, opened[2] = {};
    for (int mode = 0; mode < 2; ++mode) {
        PhysicsWorld world{};
        addFloor(world);
        const BodyHandle frame = addBox(world, {0.1f, 1.1f, 0.1f}, {0.0f, 1.1f, -0.6f}, BodyType::Static, PhysicsMaterial::stone());
        addBox(world, {0.1f, 1.1f, 0.1f}, {0.0f, 1.1f, 0.6f}, BodyType::Static, PhysicsMaterial::stone());
        const BodyHandle leaf   = addBox(world, {0.04f, 1.0f, 0.49f}, {0.0f, 1.02f, -0.01f});
        const JointHandle hinge = world.createHingeJoint(frame, leaf, {0.0f, 1.02f, -0.5f}, {0.0f, 1.0f, 0.0f});
        Joint* j       = world.getJointMut(hinge);
        j->enableLimit = true; // 0 to 0: locked
        const BodyHandle crate = addBox(world, {0.3f, 0.3f, 0.3f}, {-3.0f, 1.0f, 0.1f});
        RigidBody* c      = world.getBodyMut(crate);
        c->linearVelocity = {15.0f, 0.5f, 0.0f};
        c->sweptCcd       = mode == 1;
        for (int i = 0; i < 3 * 120; ++i) {
            world.stepFixed(kDt);
            // How far the crate's face is into the leaf (whose near face is at x = -0.04).
            sunk[mode]   = std::max(sunk[mode], world.getBody(crate)->position.x + 0.3f + 0.04f);
            opened[mode] = std::max(opened[mode], std::fabs(world.jointPosition(hinge)));
        }
        AGI_EXPECT(world.getBody(crate)->position.x < -0.3f);
    }
    report(std::format("\n== Locked door hit by a 140 kg crate at 15 m/s: the crate sinks {:.1f} mm into the leaf and the door opens {:.3f} deg;"
                       " with the crate swept: {:.1f} mm and {:.3f} deg ==",
                       sunk[0] * 1000.0f, math::degrees(opened[0]), sunk[1] * 1000.0f, math::degrees(opened[1])));
    AGI_EXPECT(sunk[1] < 0.01f);                    // stopped at the leaf, not in it
    AGI_EXPECT(sunk[0] > 3.0f * sunk[1]);           // which the discrete step did not manage
    AGI_EXPECT(opened[1] < math::radians(0.5f));
}

// ---------------------------------------------------------------------------
// Telekinesis
// ---------------------------------------------------------------------------
void testTelekinesisAndWalls() {
    using namespace agi::arcana;
    // A crate held by telekinesis with the hold point on the far side of a
    // thin wall, then flung at the wall: it must stay on its side, with the
    // substeps and swept (ArcanaConfig::sweepHeldBodies, the default since
    // the closing of v0.6.6).
    for (const bool swept : {false, true})
    for (const f32 thickness : {0.10f, 0.03f}) {
        PhysicsWorld world{};
        world.config().fixedDeltaTime = kDt;
        addFloor(world);
        const f32 face = 3.0f; // the wall's near face
        addBox(world, {0.5f * thickness, 2.0f, 4.0f}, {face + 0.5f * thickness, 2.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        ArcanaConfig config{};
        config.sweepHeldBodies = swept;
        ArcanaWorld arcana{world, config};
        const Vec3 half{0.246f, 0.105f, 0.123f}; // the small crate of the village, 16.5 kg
        const BodyHandle crate = addBox(world, half, {0.0f, half.y + 0.002f, 0.0f});
        TelekinesisDesc desc{};
        desc.target    = crate;
        desc.anchor    = {-1.0f, 1.5f, 0.0f};
        desc.holdPoint = {face + 2.0f, 1.5f, 0.0f}; // two metres behind the wall
        const ManifestationHandle hold = arcana.castTelekinesis(1u, desc);
        AGI_EXPECT(!hold.isNull() && world.getBody(crate)->sweptCcd == swept);
        f32 furthest = -10.0f, fastest = 0.0f;
        u32 mostSubSteps = 0;
        const auto watch = [&] {
            const RigidBody& b = *world.getBody(crate);
            furthest     = std::max(furthest, b.position.x);
            fastest      = std::max(fastest, b.linearVelocity.length());
            mostSubSteps = std::max(mostSubSteps, world.lastStepStats().ccdSubSteps);
        };
        f32 settled = -10.0f; // once it has stopped arriving and is only being pressed
        for (int i = 0; i < 5 * 120; ++i) {
            arcana.update(kDt);
            world.stepFixed(kDt);
            watch();
            if (i >= 3 * 120) settled = std::max(settled, world.getBody(crate)->position.x);
        }
        const f32 pressed = furthest;
        // Pulled back and flung at the wall as hard as telekinesis throws.
        arcana.setTelekinesisHold(hold, {-1.0f, 1.5f, 0.0f}, {0.0f, 1.5f, 0.0f}, Quat::identity());
        for (int i = 0; i < 2 * 120; ++i) {
            arcana.update(kDt);
            world.stepFixed(kDt);
        }
        AGI_EXPECT(arcana.throwTelekinesis(hold, {1.0f, 0.05f, 0.0f}));
        furthest = -10.0f;
        for (int i = 0; i < 3 * 120; ++i) {
            arcana.update(kDt);
            world.stepFixed(kDt);
            watch();
        }
        // The crate's centre can come no nearer the wall than its smallest half extent.
        report(std::format("{}== Telekinesis ({}) and a wall of {:.0f} cm: held against it for 5 s the crate's centre reaches x = {:.3f} m, {:.3f} m once"
                           " settled (face at {:.1f}; flat against it: {:.3f}); flung at it ({:.1f} m/s) it reaches {:.3f} m; world substeps at most {} ==",
                           (thickness > 0.05f && !swept) ? "\n" : "", swept ? "swept" : "substeps", thickness * 100.0f, pressed, settled, face,
                           face - 0.105f, fastest, furthest, mostSubSteps));
        // Pressed with up to 6 kN it sinks into the wall by centimetres at
        // most (a number, not a crossing): its centre stays more than half
        // its smallest half extent short of the face.
        AGI_EXPECT(pressed < face - 0.07f && settled < face - 0.08f && furthest < face - 0.07f);
        AGI_EXPECT(world.getBody(crate)->position.x < face);
        AGI_EXPECT(fastest > 8.0f);
        AGI_EXPECT(swept ? mostSubSteps == 1u : mostSubSteps >= 2u); // swept, its speed costs the world nothing
    }
}

// ---------------------------------------------------------------------------
// Character
// ---------------------------------------------------------------------------
void testCharacterAgainstWalls() {
    PhysicsWorld world{};
    addFloor(world);
    // A corner of two thin walls (5 cm): the faces are x = 4 and z = 4.
    addBox(world, {0.025f, 2.0f, 6.0f}, {4.025f, 2.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
    addBox(world, {6.0f, 2.0f, 0.025f}, {0.0f, 2.0f, 4.025f}, BodyType::Static, PhysicsMaterial::stone());
    CharacterController character(world);
    const f32 radius = character.config().radius;
    character.teleport({0.0f, 0.0f, 0.0f});
    f32 furthestX = -10.0f, furthestZ = -10.0f, lowest = 0.0f;
    const auto step = [&](const CharacterInput& input) {
        character.update(input, kDt);
        world.stepFixed(kDt);
        furthestX = std::max(furthestX, character.position().x);
        furthestZ = std::max(furthestZ, character.position().z);
        lowest    = std::min(lowest, character.position().y);
    };
    // Running and jumping into the corner for six seconds.
    CharacterInput run{};
    run.move   = {0.7071f, 0.0f, 0.7071f};
    run.sprint = true;
    for (int i = 0; i < 6 * 120; ++i) {
        run.jumpPressed = (i % 45) == 0;
        step(run);
    }
    const f32 runX = furthestX, runZ = furthestZ;
    // Thrown at the wall at 60 m/s (half a metre a tick, ten wall thicknesses).
    character.teleport({0.0f, 0.0f, 0.0f});
    character.setVelocity({60.0f, 2.0f, 0.0f});
    for (int i = 0; i < 120; ++i) step({});
    const f32 thrownX = furthestX;
    // A blast from behind every tick, straight into the corner.
    character.teleport({2.0f, 0.0f, 2.0f});
    for (int i = 0; i < 240; ++i) {
        character.addImpulse(Vec3{1.0f, 0.0f, 1.0f} * (character.config().mass * 6.0f));
        step({});
    }
    report(std::format("\n== Character (radius {:.2f}) and walls of 5 cm at x = 4 and z = 4: running into the corner its axis reaches ({:.3f}, {:.3f});"
                       " thrown at 60 m/s, x = {:.3f}; blasted into the corner for 2 s, ({:.3f}, {:.3f}); lowest {:.3f} m ==",
                       radius, runX, runZ, thrownX, furthestX, furthestZ, lowest));
    // The axis of the capsule never gets nearer a wall than its radius (less a skin).
    AGI_EXPECT(furthestX < 4.0f - radius + 0.02f && furthestZ < 4.0f - radius + 0.02f);
    AGI_EXPECT(runX > 4.0f - radius - 0.1f); // it did reach the wall
    AGI_EXPECT(lowest > -0.02f);

    // Squeezed: a kinematic slab comes at the character standing by the wall.
    // It cannot be pushed through the wall; it is crushed, says so, and the
    // slab passes.
    character.teleport({4.0f - radius - 0.05f, 0.0f, -3.0f});
    for (int i = 0; i < 30; ++i) step({});
    const BodyHandle slab = addBox(world, {0.2f, 1.0f, 0.8f}, {1.5f, 1.0f, -3.0f}, BodyType::Kinematic, PhysicsMaterial::stone());
    world.getBodyMut(slab)->linearVelocity = {1.5f, 0.0f, 0.0f};
    bool crushed = false;
    f32 squeezedX = -10.0f;
    for (int i = 0; i < 2 * 120; ++i) {
        character.update({}, kDt);
        world.stepFixed(kDt);
        crushed  |= character.events().crushed;
        squeezedX = std::max(squeezedX, character.position().x);
    }
    report(std::format("== Squeezed against the wall by a kinematic slab at 1.5 m/s: axis reaches x = {:.3f} m (limit {:.3f}), crushed reported: {} ==",
                       squeezedX, 4.0f - radius, crushed));
    AGI_EXPECT(squeezedX < 4.0f - radius + 0.02f);
    AGI_EXPECT(crushed);

    // A locked door (a dynamic leaf on a hinge that leaves it no room): the
    // character walks into it and it stays shut.
    PhysicsWorld house{};
    addFloor(house);
    const BodyHandle post = addBox(house, {0.1f, 1.1f, 0.1f}, {3.0f, 1.1f, -0.6f}, BodyType::Static, PhysicsMaterial::stone());
    addBox(house, {0.1f, 1.1f, 0.1f}, {3.0f, 1.1f, 0.6f}, BodyType::Static, PhysicsMaterial::stone());
    const BodyHandle leaf   = addBox(house, {0.04f, 1.0f, 0.49f}, {3.0f, 1.02f, -0.01f});
    const JointHandle hinge = house.createHingeJoint(post, leaf, {3.0f, 1.02f, -0.5f}, {0.0f, 1.0f, 0.0f});
    house.getJointMut(hinge)->enableLimit = true;
    CharacterController walker(house);
    walker.teleport({0.0f, 0.0f, 0.0f});
    CharacterInput forward{};
    forward.move   = {1.0f, 0.0f, 0.0f};
    forward.sprint = true;
    f32 doorOpened = 0.0f, walkerX = 0.0f;
    for (int i = 0; i < 5 * 120; ++i) {
        walker.update(forward, kDt);
        house.stepFixed(kDt);
        doorOpened = std::max(doorOpened, std::fabs(house.jointPosition(hinge)));
        walkerX    = std::max(walkerX, walker.position().x);
    }
    report(std::format("== Character sprinting into a locked door for 5 s: the door opens {:.3f} deg at most, the character's axis reaches x = {:.3f} m"
                       " (the leaf's face is at 2.96) ==", math::degrees(doorOpened), walkerX));
    AGI_EXPECT(doorOpened < math::radians(1.0f));
    AGI_EXPECT(walkerX < 2.96f - walker.config().radius + 0.03f && walkerX > 2.3f);
}

// ---------------------------------------------------------------------------
// Blade
// ---------------------------------------------------------------------------
struct Duel {
    PhysicsWorld        world{};
    combat::SwordFighter fighter{};
    combat::SwordFrame   frame{};
    BodyHandle           target{};
    u32                  struck{0};
    u32                  blocked{0};
    u32                  stops{0};     // cuts that ended against something (v0.6.7A)
    BodyHandle           stoppedBy{};  // the last body one ended against
    u32                  strikes{0};   // bodies struck, the target or not

    // solid == false: the volume that strikes alone, as until v0.6.6
    // (SwordConfig::solidBlade off), whose cases are kept as they were.
    explicit Duel(bool solid = true) {
        fighter.config().solidBlade = solid;
        addFloor(world);
        frame.origin  = {0.0f, 1.4f, 0.0f};
        frame.forward = {1.0f, 0.0f, 0.0f};
        // A post of flesh 1.3 m ahead: well inside the reach of 1.8 m.
        target = world.createBody(BodyType::Dynamic, Collider::makeBox({0.2f, 0.7f, 0.2f}), PhysicsMaterial::flesh(), {1.3f, 0.71f, 0.0f});
    }
    // One whole attack of the given kind.
    void attack(bool heavy) {
        struck = blocked = stops = strikes = 0;
        stoppedBy = {};
        combat::SwordInput input{};
        (heavy ? input.heavyPressed : input.lightPressed) = true;
        for (int i = 0; i < 150; ++i) {
            fighter.update(input, frame, world, QueryFilter{}, 1.0f, kDt);
            input = {};
            for (const combat::MeleeHit& hit : fighter.hits()) struck += hit.body == target ? 1u : 0u;
            strikes += static_cast<u32>(fighter.hits().size());
            blocked += fighter.events().hitsBlocked;
            if (fighter.events().bladeStopped) {
                ++stops;
                stoppedBy = fighter.events().bladeContact.body;
            }
            world.stepFixed(kDt);
        }
    }
};

// The same yard as testBladeAndObstacles() with the solid sword (v0.6.7A, the
// default): the cut ends at the first solid thing its steel meets, whatever
// kind of body that is, and only what the sword travelled to is struck.
void testSolidBladeAndObstacles() {
    std::string lines = "\n== The solid sword and what is in its way (light / heavy attack: times the target was struck; cuts stopped) ==";
    bool lightThere = false, heavyThere = false;
    const auto tell = [&](const char* what, Duel& duel, BodyHandle obstacle) {
        duel.attack(false);
        const u32 light = duel.struck, lightStops = duel.stops;
        lightThere      = duel.stops == 1u && duel.stoppedBy == obstacle;
        duel.attack(true);
        heavyThere      = duel.stops == 1u && duel.stoppedBy == obstacle;
        lines += std::format("\n  {:<44} {} / {}   stopped {} / {}{}", what, light, duel.struck, lightStops, duel.stops,
                             !obstacle.isNull() && lightThere && heavyThere ? " (both by what is named)" : "");
        return std::pair<u32, u32>{light, duel.struck};
    };
    {
        // Nothing but the target: struck once per attack, and the sword stops on it.
        Duel open;
        const auto hits = tell("nothing in the way", open, open.target);
        AGI_EXPECT(hits.first == 1u && hits.second == 1u);
        AGI_EXPECT(lightThere && heavyThere); // steel does not pass through flesh either
    }
    {
        // A thin wall between the two: the cut ends at the wall. Nothing behind
        // is struck, and this time because the sword was never there.
        Duel walled;
        const BodyHandle wall = addBox(walled.world, {0.03f, 1.5f, 2.0f}, {0.8f, 1.5f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const auto hits = tell("a wall of 6 cm between them", walled, wall);
        AGI_EXPECT(hits.first == 0u && hits.second == 0u);
        AGI_EXPECT(walled.strikes >= 1u); // the wall is struck: a blow that had no room
    }
    {
        // A locked door (dynamic, on a hinge, a barrier): it stops the sword and holds.
        Duel door;
        const BodyHandle post = addBox(door.world, {0.1f, 1.1f, 0.1f}, {0.8f, 1.1f, -0.6f}, BodyType::Static, PhysicsMaterial::stone());
        const BodyHandle leaf = addBox(door.world, {0.04f, 1.0f, 0.49f}, {0.8f, 1.02f, -0.01f});
        door.world.setCollisionFilter(leaf, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
        const JointHandle hinge = door.world.createHingeJoint(post, leaf, {0.8f, 1.02f, -0.5f}, {0.0f, 1.0f, 0.0f});
        door.world.getJointMut(hinge)->enableLimit = true; // locked
        const auto hits = tell("a locked door (dynamic, barrier) between them", door, leaf);
        AGI_EXPECT(hits.first == 0u && hits.second == 0u);
        AGI_EXPECT(std::fabs(door.world.jointPosition(hinge)) < math::radians(1.0f));
    }
    {
        // The same leaf loose, with no category: until v0.6.6 the blade went
        // through it and struck what was behind. A dynamic body is solid too:
        // the cut ends on the plank, the plank takes the blow and the target
        // behind it is not struck by that cut.
        Duel plank;
        const BodyHandle loose = addBox(plank.world, {0.04f, 1.0f, 0.49f}, {0.8f, 1.02f, 0.0f});
        plank.attack(false);
        lines += std::format("\n  {:<44} {}       stopped {} (by the plank: {}), the plank left at {:.2f} m/s", "a loose plank (dynamic, no barrier category)",
                             plank.struck, plank.stops, plank.stoppedBy == loose ? "yes" : "no",
                             plank.world.getBody(loose)->linearVelocity.length());
        AGI_EXPECT(plank.struck == 0u);
        AGI_EXPECT(plank.stops == 1u && plank.stoppedBy == loose);
        AGI_EXPECT(plank.strikes >= 1u);
    }
    {
        // A pillar beside the line to the target: never through it.
        Duel pillar;
        addBox(pillar.world, {0.15f, 1.5f, 0.15f}, {0.9f, 1.5f, -0.45f}, BodyType::Static, PhysicsMaterial::stone());
        const auto hits = tell("a pillar beside the line to the target", pillar, {});
        AGI_EXPECT(hits.first <= 1u && hits.second <= 1u);
    }
    {
        // The target against a wall, struck from where the wall is beyond the
        // sword's reach (the tip gets to 1.8 m; the wall is 1.86 m away): the
        // cut ends on the target. From closer the arc meets the wall beside
        // the target first and ends there: a sword that cannot pass through a
        // wall needs room to swing. That case is measured, not asserted: how
        // a cut answers a wall it only grazes is a decision of combat that
        // is still open (docs/V0_6_7_BLADE_COLLISION.md).
        Duel backed;
        backed.frame.origin.x = -0.35f;
        addBox(backed.world, {0.05f, 1.5f, 2.0f}, {1.56f, 1.5f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const auto hits = tell("a wall behind the target, out of reach", backed, backed.target);
        AGI_EXPECT(hits.first == 1u && hits.second == 1u);
        Duel close;
        addBox(close.world, {0.05f, 1.5f, 2.0f}, {1.56f, 1.5f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const auto near = tell("a wall behind the target, within reach", close, {});
        AGI_EXPECT(near.first <= 1u && near.second <= 1u);
    }
    report(lines);
}

// The cases of v0.6.6, as they were, on the volume that strikes alone
// (SwordConfig::solidBlade off): what keeps a blow from what is behind
// something there is the blade's line of sight (SwordFighter::blockedFrom).
void testBladeAndObstacles() {
    std::string lines = "\n== The blade and what is in its way, the striking volume alone (light / heavy attack: times the target was struck, poses blocked) ==";
    const auto tell = [&](const char* what, Duel& duel) {
        duel.attack(false);
        const u32 light = duel.struck, lightBlocked = duel.blocked;
        duel.attack(true);
        lines += std::format("\n  {:<44} {} / {}   blocked {} / {}", what, light, duel.struck, lightBlocked, duel.blocked);
        return std::pair<u32, u32>{light, duel.struck};
    };
    {
        Duel open{false};
        const auto hits = tell("nothing in the way", open);
        AGI_EXPECT(hits.first == 1u && hits.second == 1u); // once per attack, as always
    }
    {
        // A thin wall between the two: the blade's arc passes through where
        // the wall is, and the target is not struck.
        Duel walled{false};
        addBox(walled.world, {0.03f, 1.5f, 2.0f}, {0.8f, 1.5f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const auto hits = tell("a wall of 6 cm between them", walled);
        AGI_EXPECT(hits.first == 0u && hits.second == 0u);
        AGI_EXPECT(walled.blocked > 0u);
    }
    {
        // A closed door: a dynamic body, held by a hinge, with the barrier category.
        Duel door{false};
        const BodyHandle post = addBox(door.world, {0.1f, 1.1f, 0.1f}, {0.8f, 1.1f, -0.6f}, BodyType::Static, PhysicsMaterial::stone());
        const BodyHandle leaf = addBox(door.world, {0.04f, 1.0f, 0.49f}, {0.8f, 1.02f, -0.01f});
        door.world.setCollisionFilter(leaf, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
        const JointHandle hinge = door.world.createHingeJoint(post, leaf, {0.8f, 1.02f, -0.5f}, {0.0f, 1.0f, 0.0f});
        door.world.getJointMut(hinge)->enableLimit = true; // locked
        const auto hits = tell("a locked door (dynamic, barrier) between them", door);
        AGI_EXPECT(hits.first == 0u && hits.second == 0u);
        // The door itself is a body the blade reaches: it is struck, it holds.
        AGI_EXPECT(std::fabs(door.world.jointPosition(hinge)) < math::radians(1.0f));
    }
    {
        // The same leaf without the category is an ordinary object: the
        // blade strikes it and what is behind it, as until v0.6.5.
        Duel plank{false};
        addBox(plank.world, {0.04f, 1.0f, 0.49f}, {0.8f, 1.02f, 0.0f});
        const auto hits = tell("a loose plank (dynamic, no barrier category)", plank);
        AGI_EXPECT(hits.first == 1u);
        (void)hits;
    }
    {
        // A pillar beside the line to the target: the shoulder sees the
        // target, the blade would have to pass through the pillar early in a
        // light cut (it comes from the right) and reaches the target once
        // past it, or not at all. Either way never through the pillar: the
        // contact is refused while the line along the blade crosses it.
        Duel pillar{false};
        addBox(pillar.world, {0.15f, 1.5f, 0.15f}, {0.9f, 1.5f, -0.45f}, BodyType::Static, PhysicsMaterial::stone());
        const auto hits = tell("a pillar beside the line to the target", pillar);
        AGI_EXPECT(hits.first <= 1u && hits.second <= 1u);
    }
    {
        // The target right against a wall behind it is still struck (the
        // last 5 cm of the line are not looked at).
        Duel backed{false};
        addBox(backed.world, {0.05f, 1.5f, 2.0f}, {1.56f, 1.5f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const auto hits = tell("a wall right behind the target", backed);
        AGI_EXPECT(hits.first == 1u && hits.second == 1u);
    }
    report(lines);
}

// ---------------------------------------------------------------------------
// Kinematic bodies that cannot go on
// ---------------------------------------------------------------------------
void testKinematicBlocks() {
    PhysicsWorld world{};
    addFloor(world);
    // A gate coming down on a crate that stands on the floor.
    const BodyHandle crate = addBox(world, {0.3f, 0.3f, 0.3f}, {0.0f, 0.301f, 0.0f});
    const BodyHandle gate  = addBox(world, {1.0f, 0.1f, 0.2f}, {0.0f, 2.0f, 0.0f}, BodyType::Kinematic, PhysicsMaterial::metal());
    world.getBodyMut(gate)->linearVelocity = {0.0f, -0.8f, 0.0f};
    int blockedAt = -1;
    f32 gateAtBlock = 0.0f;
    for (int i = 0; i < 4 * 120; ++i) {
        world.stepFixed(kDt);
        AGI_EXPECT(world.kinematicBlocks().size() == world.lastStepStats().kinematicYields);
        if (!world.kinematicBlocks().empty() && blockedAt < 0) {
            const PhysicsWorld::KinematicBlock& block = world.kinematicBlocks()[0];
            AGI_EXPECT(block.kinematic == gate && block.blockedBy == crate && block.normal.y < -0.9f);
            blockedAt   = i;
            gateAtBlock = world.getBody(gate)->position.y;
            // Whoever drives the gate decides: here it stops.
            world.getBodyMut(gate)->linearVelocity = Vec3::zero();
        }
    }
    report(std::format("\n== Gate lowered on a crate: blocked at tick {} with its underside at {:.3f} m (the crate's top is at 0.60); the gate"
                       " was stopped there and the crate is at {:.3f} m, asleep {} ==",
                       blockedAt, gateAtBlock - 0.1f, world.getBody(crate)->position.y, world.getBody(crate)->isSleeping));
    AGI_EXPECT(blockedAt > 0);
    AGI_EXPECT(gateAtBlock - 0.1f > 0.57f);                             // told within 3 cm of touching
    AGI_EXPECT(std::fabs(world.getBody(crate)->position.y - 0.3f) < 0.02f); // and the crate is whole, where it was
    AGI_EXPECT(world.kinematicBlocks().empty());                        // nothing is blocked any more
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testFastBodyThinWall();
    testShapesAndThinPlates();
    testRelativeMotion();
    testCornerAndStartInside();
    testSpinningBar();
    testSweepCostIsLocal();
    testLockedDoorAndSweptCrate();
    testTelekinesisAndWalls();
    testCharacterAgainstWalls();
    testBladeAndObstacles();
    testSolidBladeAndObstacles();
    testKinematicBlocks();

    if (g_failures != 0) {
        std::cerr << g_failures << " collision integrity check(s) failed\n";
        return 1;
    }
    std::cout << "Collision integrity tests passed\n";
    return 0;
}
