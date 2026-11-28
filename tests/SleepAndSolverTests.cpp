// v0.5.1 (Arcana Readiness) regression tests.
//
// Sleeping: a dynamic body at rest must cost no narrowphase or solver work,
// stay visible to spatial queries, and wake (with everything resting on it)
// whenever what holds it changes: a support is removed, teleported, filtered
// out or starts to move, gravity changes, something active touches it, or a
// force pulls a body out of its pile.
//
// Solver: restitution is read before any warm start (chain crush), a slow
// kinematic press yields instead of sinking a body into a static, and sphere
// rolling resistance does not depend on the number of velocity iterations.
//
// --bench prints a short timing of a resting scene (no assertions).
#include "agi/Engine.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;

int g_failures = 0;
bool g_trace = false; // --trace: per-step dump of the slow press on two crates
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kDt = 1.0f / 120.0f;

BodyHandle addBox(PhysicsWorld& w, BodyType type, const Vec3& half, const Vec3& pos,
                  const PhysicsMaterial& material = PhysicsMaterial::wood()) {
    return w.createBody(type, Collider::makeBox(half), material, pos);
}

BodyHandle addFloor(PhysicsWorld& w) {
    return addBox(w, BodyType::Static, {40.0f, 0.5f, 40.0f}, {0.0f, -0.5f, 0.0f}, PhysicsMaterial::stone());
}

u32 countAwake(const PhysicsWorld& w) {
    u32 awake = 0;
    for (const RigidBody& b : w.bodies()) awake += (b.type == BodyType::Dynamic && !b.isSleeping) ? 1u : 0u;
    return awake;
}

// Steps until every dynamic body sleeps. Returns the steps taken, or -1.
int settle(PhysicsWorld& w, int maxSteps = 1200) {
    for (int s = 0; s < maxSteps; ++s) {
        w.stepFixed(kDt);
        if (countAwake(w) == 0u) return s + 1;
    }
    return -1;
}

void run(PhysicsWorld& w, int steps) {
    for (int s = 0; s < steps; ++s) w.stepFixed(kDt);
}

bool asleep(const PhysicsWorld& w, BodyHandle h) {
    const RigidBody* b = w.getBody(h);
    return b != nullptr && b->isSleeping;
}

// True when the body touches another one (its shape grown by 3 cm overlaps
// something else): a body left hanging in the air after its support went
// away fails this.
bool touchesSomething(const PhysicsWorld& w, BodyHandle h) {
    const RigidBody* b = w.getBody(h);
    if (b == nullptr) return false;
    QueryFilter filter{};
    filter.ignoreBody = h;
    std::vector<BodyHandle> out;
    if (b->collider.type == ColliderType::Sphere) {
        return w.overlapSphere(b->position, b->collider.radius + 0.03f, out, filter) > 0u;
    }
    return w.overlapBox(b->position, b->collider.halfExtents + Vec3{0.03f, 0.03f, 0.03f}, b->rotation, out, filter) > 0u;
}

std::vector<BodyHandle> addStack(PhysicsWorld& w, const Vec3& base, int count, f32 half = 0.4f) {
    std::vector<BodyHandle> stack;
    for (int i = 0; i < count; ++i) {
        stack.push_back(addBox(w, BodyType::Dynamic, {half, half, half},
                               {base.x, base.y + half + 2.0f * half * static_cast<f32>(i), base.z}));
    }
    return stack;
}

// ---------------------------------------------------------------------------
// Sleeping
// ---------------------------------------------------------------------------

// P0-01: bodies asleep on static or still kinematic geometry reach neither
// the narrowphase nor the solver, and queries still see them.
void testDormantBodiesDoNoContactWork(BroadphaseMode mode) {
    PhysicsConfig cfg{};
    cfg.broadphaseMode = mode;
    PhysicsWorld world{cfg};
    addFloor(world);
    std::vector<BodyHandle> boxes;
    for (int i = 0; i < 25; ++i) {
        boxes.push_back(addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f},
                               {-3.0f + 1.5f * static_cast<f32>(i % 5), 0.4f, -3.0f + 1.5f * static_cast<f32>(i / 5)}));
    }
    addBox(world, BodyType::Kinematic, {1.0f, 0.15f, 1.0f}, {20.0f, 0.15f, 0.0f}, PhysicsMaterial::metal()); // never moves
    const BodyHandle rider = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {20.0f, 0.7f, 0.0f});
    const std::vector<BodyHandle> stack = addStack(world, {10.0f, 0.0f, 0.0f}, 3);

    AGI_EXPECT(settle(world) > 0);
    run(world, 5);
    AGI_EXPECT(countAwake(world) == 0u);
    AGI_EXPECT(world.activeManifolds().empty());
    AGI_EXPECT(world.lastStepStats().manifolds == 0u);

    // Sleeping bodies are still found by every kind of query.
    const RaycastHit ray = world.raycast({-3.0f, 10.0f, -3.0f}, {0.0f, -1.0f, 0.0f});
    AGI_EXPECT(ray.hit && ray.body == boxes[0]);
    std::vector<BodyHandle> found;
    QueryFilter dynamicOnly{};
    dynamicOnly.bodyTypes = kQueryDynamic;
    AGI_EXPECT(world.overlapSphere({20.0f, 0.7f, 0.0f}, 0.2f, found, dynamicOnly) == 1u && found[0] == rider);
    AGI_EXPECT(world.overlapAabb(AABB{{9.5f, 0.0f, -0.5f}, {10.5f, 3.0f, 0.5f}}, found, dynamicOnly) == 3u);
    const ShapeCastHit cast = world.sphereCast({10.0f, 6.0f, 0.0f}, 0.2f, {0.0f, -1.0f, 0.0f}, 10.0f, dynamicOnly);
    AGI_EXPECT(cast.hit && cast.body == stack[2]);
    AGI_EXPECT(asleep(world, boxes[0]) && asleep(world, rider) && asleep(world, stack[2])); // queries wake nothing
}

// P1-05: removing the body under a sleeping stack wakes what rested on it.
void testRemovedSupportWakesTheStack() {
    PhysicsWorld world{};
    addFloor(world);
    const std::vector<BodyHandle> stack = addStack(world, {0.0f, 0.0f, 0.0f}, 4);
    const std::vector<BodyHandle> other = addStack(world, {6.0f, 0.0f, 0.0f}, 3); // unrelated pile
    AGI_EXPECT(settle(world) > 0);
    std::vector<f32> before;
    for (const BodyHandle h : stack) before.push_back(world.getBody(h)->position.y);

    AGI_EXPECT(world.removeBody(stack[0]));
    run(world, 240);
    for (usize i = 1; i < stack.size(); ++i) {
        const RigidBody* b = world.getBody(stack[i]);
        AGI_EXPECT(std::fabs(b->position.y - (before[i] - 0.8f)) < 0.05f); // one box lower
    }
    AGI_EXPECT(settle(world) > 0);
    for (usize i = 1; i < stack.size(); ++i) AGI_EXPECT(touchesSomething(world, stack[i]));
    for (const BodyHandle h : other) AGI_EXPECT(std::fabs(world.getBody(h)->position.x - 6.0f) < 0.01f);
}

// P1-05: a static support that is teleported, moved by a raw pose write,
// removed, or filtered out lets go of the sleeping bodies on it.
void testStaticSupportChanges(int how) {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle shelf = addBox(world, BodyType::Static, {1.0f, 0.1f, 1.0f}, {0.0f, 2.0f, 0.0f}, PhysicsMaterial::stone());
    const BodyHandle lower = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 2.5f, 0.0f});
    const BodyHandle upper = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 3.3f, 0.0f});
    AGI_EXPECT(settle(world) > 0);
    AGI_EXPECT(world.getBody(lower)->position.y > 2.4f);
    switch (how) {
        case 0: AGI_EXPECT(world.teleportBody(shelf, {50.0f, 2.0f, 0.0f}, Quat::identity())); break;
        case 1: world.getBodyMut(shelf)->position.x = 50.0f; break;
        case 2: AGI_EXPECT(world.removeBody(shelf)); break;
        default: AGI_EXPECT(world.setCollisionFilter(shelf, CollisionFilter{0x2u, 0x2u})); break; // nothing collides with it
    }
    run(world, 300);
    AGI_EXPECT(world.getBody(lower)->position.y < 1.5f && world.getBody(upper)->position.y < 2.3f);
    AGI_EXPECT(settle(world) > 0);
    AGI_EXPECT(touchesSomething(world, lower) && touchesSomething(world, upper));
    AGI_EXPECT(std::min(world.getBody(lower)->position.y, world.getBody(upper)->position.y) < 0.6f);
}

// A kinematic platform that starts to move (slower than any speed threshold)
// takes the sleeping body on it along: down, sideways and up.
void testKinematicPlatformStartsMoving() {
    for (int axis = 0; axis < 3; ++axis) {
        PhysicsWorld world{};
        addFloor(world);
        const BodyHandle platform = addBox(world, BodyType::Kinematic, {1.0f, 0.1f, 1.0f}, {0.0f, 1.0f, 0.0f}, PhysicsMaterial::metal());
        const BodyHandle box      = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 1.5f, 0.0f});
        AGI_EXPECT(settle(world) > 0);
        const Vec3 start    = world.getBody(box)->position;
        const Vec3 velocity = axis == 0 ? Vec3{0.0f, -0.05f, 0.0f} : (axis == 1 ? Vec3{0.05f, 0.0f, 0.0f} : Vec3{0.0f, 0.05f, 0.0f});
        for (int s = 0; s < 240; ++s) { // 2 s: the platform travels 10 cm
            world.getBodyMut(platform)->linearVelocity = velocity;
            world.stepFixed(kDt);
        }
        const Vec3 moved = world.getBody(box)->position - start;
        AGI_EXPECT((moved - velocity * 2.0f).length() < 0.02f);
        // Once it stops, the body on it goes back to sleep.
        world.getBodyMut(platform)->linearVelocity = Vec3::zero();
        AGI_EXPECT(settle(world) > 0);
    }
}

// A kinematic body creeping into a sleeping body pushes it; it does not pass through.
void testSlowPusherMovesSleepingBody() {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle box    = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 0.4f, 0.0f});
    const BodyHandle pusher = addBox(world, BodyType::Kinematic, {0.2f, 0.4f, 0.6f}, {-0.65f, 0.45f, 0.0f}, PhysicsMaterial::metal());
    AGI_EXPECT(settle(world) > 0);
    for (int s = 0; s < 720; ++s) { // 6 s at 5 cm/s: 30 cm, the first 5 cm of it to reach the box
        world.getBodyMut(pusher)->linearVelocity = {0.05f, 0.0f, 0.0f};
        world.stepFixed(kDt);
    }
    const RigidBody* b = world.getBody(box);
    const RigidBody* p = world.getBody(pusher);
    AGI_EXPECT(b->position.x > 0.2f);                                   // pushed about 25 cm
    AGI_EXPECT(b->position.x - 0.4f > p->position.x + 0.2f - 0.02f);    // still ahead of the pusher's face
}

// Gravity is not a constant: changing the world's gravity or one body's
// gravity scale reaches bodies that were asleep.
void testGravityChangeWakes() {
    {
        PhysicsWorld world{};
        addFloor(world);
        const std::vector<BodyHandle> stack = addStack(world, {0.0f, 0.0f, 0.0f}, 3);
        AGI_EXPECT(settle(world) > 0);
        world.config().gravity = {0.0f, 9.81f, 0.0f};
        run(world, 60);
        for (const BodyHandle h : stack) AGI_EXPECT(world.getBody(h)->position.y > 1.0f); // all three left the floor
    }
    {
        PhysicsWorld world{};
        addFloor(world);
        const BodyHandle a = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 0.4f, 0.0f});
        const BodyHandle b = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {3.0f, 0.4f, 0.0f});
        AGI_EXPECT(settle(world) > 0);
        world.getBodyMut(a)->gravityScale = -1.0f; // local gravity inversion
        run(world, 60);
        AGI_EXPECT(world.getBody(a)->position.y > 1.0f);
        AGI_EXPECT(asleep(world, b) && std::fabs(world.getBody(b)->position.y - 0.4f) < 0.01f); // the neighbour is not disturbed
    }
}

// Telekinesis: one body of a sleeping stack is dragged out slowly. The bodies
// above it must not stay hanging where the stack used to be.
void testPullingFromAStack() {
    PhysicsWorld world{};
    addFloor(world);
    const std::vector<BodyHandle> stack = addStack(world, {0.0f, 0.0f, 0.0f}, 4);
    AGI_EXPECT(settle(world) > 0);
    // A force that grows until friction gives and then holds about 10 cm/s:
    // slower than any "struck by a moving body" threshold.
    f32 pull = 0.0f;
    f32 fastest = 0.0f;
    for (int s = 0; s < 4800 && world.getBody(stack[1])->position.x < 1.2f; ++s) {
        RigidBody* b = world.getBodyMut(stack[1]);
        pull = std::clamp(pull + 2.0f * b->mass * (0.1f - b->linearVelocity.x), 0.0f, 8.0f * 9.81f * b->mass);
        b->applyForce({pull, 0.0f, 0.0f});
        world.stepFixed(kDt);
        fastest = std::max(fastest, world.getBody(stack[1])->linearVelocity.length());
    }
    std::cout << "pull from a stack: fastest " << fastest << " m/s\n";
    AGI_EXPECT(world.getBody(stack[1])->position.x > 1.0f);
    AGI_EXPECT(settle(world) > 0);
    for (const BodyHandle h : stack) AGI_EXPECT(touchesSomething(world, h));
    // Nothing is left at the height it had above the body that was pulled away.
    AGI_EXPECT(!(std::fabs(world.getBody(stack[2])->position.x) < 0.3f && world.getBody(stack[2])->position.y > 1.9f));
    AGI_EXPECT(!(std::fabs(world.getBody(stack[3])->position.x) < 0.3f && world.getBody(stack[3])->position.y > 2.7f));
}

// A force or an impulse on one body of a pile wakes the pile, not just the body.
void testForceWakesThePile() {
    PhysicsWorld world{};
    addFloor(world);
    const std::vector<BodyHandle> stack = addStack(world, {0.0f, 0.0f, 0.0f}, 4);
    const std::vector<BodyHandle> far   = addStack(world, {8.0f, 0.0f, 0.0f}, 2);
    AGI_EXPECT(settle(world) > 0);
    world.getBodyMut(stack[0])->applyImpulse({0.0f, 0.0f, 0.5f * world.getBody(stack[0])->mass});
    world.stepFixed(kDt);
    for (const BodyHandle h : stack) AGI_EXPECT(!asleep(world, h));
    for (const BodyHandle h : far) AGI_EXPECT(asleep(world, h)); // another island stays asleep
    AGI_EXPECT(settle(world) > 0);
    for (const BodyHandle h : stack) AGI_EXPECT(touchesSomething(world, h));
}

// Bodies that touch sleep together and wake together: a body landing on a
// sleeping one wakes it, and both end up asleep and in contact.
void testLandingOnSleepingBody() {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle base = addBox(world, BodyType::Dynamic, {0.5f, 0.5f, 0.5f}, {0.0f, 0.5f, 0.0f});
    AGI_EXPECT(settle(world) > 0);
    const BodyHandle top = addBox(world, BodyType::Dynamic, {0.3f, 0.3f, 0.3f}, {0.0f, 1.32f, 0.0f});
    bool baseWoke = false;
    for (int s = 0; s < 60; ++s) {
        world.stepFixed(kDt);
        baseWoke |= !asleep(world, base);
    }
    AGI_EXPECT(baseWoke);
    AGI_EXPECT(settle(world) > 0);
    AGI_EXPECT(std::fabs(world.getBody(top)->position.y - 1.3f) < 0.02f && touchesSomething(world, top));
}

// A static body moved into a sleeping body: the overlap is resolved, not kept.
void testStaticMovedIntoSleepingBody() {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle box  = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 0.4f, 0.0f});
    const BodyHandle wall = addBox(world, BodyType::Static, {0.5f, 1.0f, 1.0f}, {5.0f, 1.0f, 0.0f}, PhysicsMaterial::stone());
    AGI_EXPECT(settle(world) > 0);
    world.teleportBody(wall, {0.75f, 1.0f, 0.0f}, Quat::identity()); // its face at x = 0.25, 15 cm inside the box
    run(world, 120);
    AGI_EXPECT(world.getBody(box)->position.x + 0.4f < 0.25f + 0.01f);
    // The same through body creation.
    addBox(world, BodyType::Static, {0.5f, 1.0f, 1.0f}, {-0.9f + world.getBody(box)->position.x - 0.1f + 0.25f, 1.0f, 3.0f},
           PhysicsMaterial::stone()); // away from the box: nothing to resolve, nothing breaks
    AGI_EXPECT(settle(world) > 0);
}

// CCD and filters keep working with sleeping bodies around.
void testCcdAndFiltersWithSleepingBodies() {
    PhysicsWorld world{};
    addFloor(world);
    PhysicsMaterial heavy = PhysicsMaterial::metal();
    const BodyHandle plate = addBox(world, BodyType::Dynamic, {0.08f, 1.0f, 1.0f}, {5.0f, 1.0f, 0.0f}, heavy);
    AGI_EXPECT(settle(world) > 0);
    // A ghost that collides with nothing (mask 0) overlaps the plate: no wake.
    const BodyHandle ghost = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.3f), PhysicsMaterial::wood(), {5.0f, 1.0f, 0.0f});
    world.setCollisionFilter(ghost, CollisionFilter{0x4u, 0x0u});
    world.getBodyMut(ghost)->gravityScale = 0.0f;
    run(world, 30);
    AGI_EXPECT(asleep(world, plate));
    // A fast bullet (80 m/s, 67 cm per step against a 16 cm plate) still hits it.
    const BodyHandle bullet = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.1f), PhysicsMaterial::metal(), {0.0f, 1.0f, 0.0f});
    world.getBodyMut(bullet)->linearVelocity = {80.0f, 0.0f, 0.0f};
    u32 maxSub = 0;
    bool plateWoke = false;
    for (int s = 0; s < 30; ++s) {
        world.stepFixed(kDt);
        maxSub = std::max(maxSub, world.lastStepStats().ccdSubSteps);
        plateWoke |= !asleep(world, plate);
    }
    AGI_EXPECT(maxSub > 1u);
    AGI_EXPECT(plateWoke);
    AGI_EXPECT(world.getBody(bullet)->position.x < 5.0f); // did not tunnel through
}

// Handles of removed sleeping bodies stay dead and their slots are reused by
// awake bodies; nothing inherits a sleeping state.
void testHandlesAcrossSleepAndRemoval() {
    PhysicsWorld world{};
    addFloor(world);
    std::vector<BodyHandle> stack = addStack(world, {0.0f, 0.0f, 0.0f}, 5);
    AGI_EXPECT(settle(world) > 0);
    const BodyHandle removedA = stack[1];
    const BodyHandle removedB = stack[3];
    AGI_EXPECT(world.removeBody(removedA) && world.removeBody(removedB));
    AGI_EXPECT(!world.removeBody(removedA) && world.getBody(removedA) == nullptr && world.getBodyMut(removedB) == nullptr);
    const BodyHandle fresh = addBox(world, BodyType::Dynamic, {0.3f, 0.3f, 0.3f}, {4.0f, 0.3f, 0.0f});
    AGI_EXPECT(fresh.index == removedB.index || fresh.index == removedA.index);
    AGI_EXPECT(fresh != removedA && fresh != removedB && !asleep(world, fresh));
    AGI_EXPECT(world.getBody(removedA) == nullptr && world.getBody(removedB) == nullptr);
    run(world, 240);
    AGI_EXPECT(world.bodyStore().validateInvariants());
    AGI_EXPECT(settle(world) > 0);
    for (const BodyHandle h : {stack[0], stack[2], stack[4], fresh}) AGI_EXPECT(touchesSomething(world, h));
    world.clear();
    AGI_EXPECT(world.getBody(fresh) == nullptr && world.getBody(stack[0]) == nullptr);
    world.stepFixed(kDt); // empty world: nothing to do, nothing stale is read
}

// The same scripted scene (sleep, wake events, removals) gives the same
// trajectory with the quadratic loop and with the trees.
u64 scriptedSceneHash(BroadphaseMode mode, int crowd, u32& outAwakeAtEnd) {
    PhysicsConfig cfg{};
    cfg.broadphaseMode = mode;
    PhysicsWorld world{cfg};
    addFloor(world);
    // Bystanders: loose crates and short stacks that only rest. With enough
    // of them the world is large (Auto switches to the trees) and mostly
    // asleep, which is when pairs come from the active bodies alone.
    for (int i = 0; i < crowd; ++i) {
        const Vec3 base{-30.0f + 2.5f * static_cast<f32>(i % 24), 0.0f, 14.0f + 2.0f * static_cast<f32>(i / 24)};
        if (i % 5 == 0) {
            addStack(world, base, 3, 0.3f);
        } else {
            addBox(world, BodyType::Dynamic, {0.3f, 0.3f, 0.3f}, {base.x, 0.3f, base.z});
        }
    }
    const BodyHandle shelf = addBox(world, BodyType::Static, {2.0f, 0.1f, 1.0f}, {-6.0f, 1.5f, 0.0f}, PhysicsMaterial::stone());
    const BodyHandle lift  = addBox(world, BodyType::Kinematic, {1.0f, 0.1f, 1.0f}, {6.0f, 0.6f, 0.0f}, PhysicsMaterial::metal());
    std::vector<BodyHandle> all;
    for (int i = 0; i < 4; ++i) {
        for (const BodyHandle h : addStack(world, {-2.0f + 1.6f * static_cast<f32>(i), 0.0f, 0.0f}, 3)) all.push_back(h);
    }
    for (int i = 0; i < 3; ++i) all.push_back(addBox(world, BodyType::Dynamic, {0.3f, 0.3f, 0.3f}, {-7.0f + 1.0f * static_cast<f32>(i), 1.9f, 0.0f}));
    all.push_back(addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {6.0f, 1.1f, 0.0f}));
    all.push_back(world.createBody(BodyType::Dynamic, Collider::makeSphere(0.3f), PhysicsMaterial::rubber(), {3.0f, 4.0f, 2.0f}));

    u64 h = 14695981039346656037ULL;
    auto mix = [&h](const void* p, usize n) {
        const auto* b = static_cast<const u8*>(p);
        for (usize i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ULL;
    };
    for (int s = 0; s < 2400; ++s) {
        if (s == 700) world.removeBody(all[0]);
        if (s == 900) world.teleportBody(shelf, {-6.0f, 1.5f, 9.0f}, Quat::identity());
        if (s == 1100) world.getBodyMut(all[4])->applyImpulse({3.0f * world.getBody(all[4])->mass, 0.0f, 0.0f});
        if (s == 1300) world.config().gravity = {0.0f, -4.0f, 0.0f};
        if (s >= 1500 && s < 1700) world.getBodyMut(lift)->linearVelocity = {0.0f, 0.4f, 0.0f};
        if (s == 1700) world.getBodyMut(lift)->linearVelocity = Vec3::zero();
        world.stepFixed(kDt);
        if (s % 20 == 0 || s == 2399) {
            for (const RigidBody& b : world.bodies()) {
                mix(&b.position, sizeof(b.position));
                mix(&b.rotation, sizeof(b.rotation));
                const u8 sleeping = b.isSleeping ? 1u : 0u;
                mix(&sleeping, 1u);
            }
        }
    }
    outAwakeAtEnd = countAwake(world);
    // At rest again: the step reports nothing to simulate.
    AGI_EXPECT(world.lastStepStats().awakeBodies == outAwakeAtEnd);
    if (outAwakeAtEnd == 0u) {
        AGI_EXPECT(world.lastStepStats().activePairs == 0u && world.lastStepStats().contactPoints == 0u);
        AGI_EXPECT(world.lastStepStats().velocityIterations == 0u && world.lastBroadphaseStats().pairs == 0u);
    }
    return h;
}

void testSleepIsTheSameInEveryBroadphaseMode() {
    for (const int crowd : {0, 300}) { // small world; large world, mostly asleep
        u32 awakeBrute = 0, awakeTree = 0, awakeAuto = 0;
        const u64 brute = scriptedSceneHash(BroadphaseMode::BruteForce, crowd, awakeBrute);
        const u64 tree  = scriptedSceneHash(BroadphaseMode::DynamicTree, crowd, awakeTree);
        const u64 autoM = scriptedSceneHash(BroadphaseMode::Auto, crowd, awakeAuto);
        AGI_EXPECT(brute == tree && brute == autoM);
        AGI_EXPECT(awakeBrute == awakeTree && awakeBrute == awakeAuto);
        AGI_EXPECT(awakeBrute == 0u); // everything came back to rest after the last event
    }
}

// ---------------------------------------------------------------------------
// Solver
// ---------------------------------------------------------------------------

// P1-01: pusher -> crate -> crate -> crate -> wall. Compressed contacts are
// not impacts; nothing leaves much faster than the pusher (2.5 m/s).
void testChainCrushHasNoSpuriousRestitution() {
    PhysicsWorld world{};
    addFloor(world);
    addBox(world, BodyType::Static, {0.5f, 3.0f, 6.0f}, {6.0f, 3.0f, 0.0f}, PhysicsMaterial::stone());
    addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {2.0f, 0.4f, 0.0f});
    addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {3.0f, 0.4f, 0.05f});
    addBox(world, BodyType::Dynamic, {0.25f, 0.25f, 0.25f}, {4.0f, 0.25f, -0.05f});
    const BodyHandle pusher = addBox(world, BodyType::Kinematic, {0.5f, 0.6f, 2.0f}, {0.0f, 0.65f, 0.0f}, PhysicsMaterial::metal());
    f32 maxSpeed = 0.0f;
    for (int s = 0; s < 720; ++s) {
        const RigidBody* p = world.getBody(pusher);
        world.getBodyMut(pusher)->linearVelocity = {p->position.x < 5.6f ? 2.5f : 0.0f, 0.0f, 0.0f};
        world.stepFixed(kDt);
        for (const RigidBody& b : world.bodies()) {
            if (b.type == BodyType::Dynamic) maxSpeed = std::max(maxSpeed, b.linearVelocity.length());
        }
    }
    std::cout << "chain crush: max speed " << maxSpeed << " m/s\n";
    AGI_EXPECT(maxSpeed < 6.0f);
    for (const RigidBody& b : world.bodies()) {
        if (b.type == BodyType::Dynamic) AGI_EXPECT(b.position.x < 5.55f && b.position.y > -0.05f);
    }
}

// P2-02: a kinematic press coming down slower than 2 cm/s on a crate that
// rests on the floor. The press must yield; the crate must not be pushed
// into the floor a little at every step.
void testSlowPressYields(f32 speed, int crates) {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false; // the squeeze itself is under test, not the wake-up
    PhysicsWorld world{cfg};
    addFloor(world);
    std::vector<BodyHandle> pile;
    for (int i = 0; i < crates; ++i) {
        pile.push_back(addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 0.4f + 0.8f * static_cast<f32>(i), 0.0f}));
    }
    run(world, 240);
    const f32 top = 0.8f * static_cast<f32>(crates);
    const BodyHandle press = addBox(world, BodyType::Kinematic, {1.0f, 0.2f, 1.0f}, {0.0f, top + 0.2f + 0.01f, 0.0f}, PhysicsMaterial::metal());
    const int steps = static_cast<int>(0.21f / (speed * kDt)); // 1 cm of approach, 20 cm into the pile
    f32 lowest = 1.0e9f, fastest = 0.0f;
    u32 yieldSteps = 0;
    for (int s = 0; s < steps; ++s) {
        world.getBodyMut(press)->linearVelocity = {0.0f, -speed, 0.0f};
        world.stepFixed(kDt);
        if (g_trace && crates == 2 && (s < 400 ? s % 10 == 0 : s % 100 == 0)) {
            std::cout << "  step " << s << " yields " << world.lastStepStats().kinematicYields;
            for (const BodyHandle h : pile) {
                const RigidBody* b = world.getBody(h);
                std::cout << " | y " << b->position.y << " vy " << b->linearVelocity.y << " w " << b->angularVelocity.length();
            }
            std::cout << " | press y " << world.getBody(press)->position.y << '\n';
            for (const ContactManifold& m : world.activeManifolds()) {
                f32 jn = 0.0f, pen = 0.0f;
                for (u32 p = 0; p < m.pointCount; ++p) { jn += m.points[p].normalImpulse; pen = std::max(pen, m.points[p].penetration); }
                std::cout << "     [" << m.indexA << "-" << m.indexB << "] pts " << m.pointCount << " Jn " << jn << " limit "
                          << m.normalImpulseLimit << " pen " << pen << " n.y " << m.normal.y << '\n';
            }
        }
        yieldSteps += world.lastStepStats().kinematicYields > 0u ? 1u : 0u;
        const RigidBody* bottom = world.getBody(pile[0]);
        lowest = std::min(lowest, bottom->position.y);
        for (const BodyHandle h : pile) fastest = std::max(fastest, world.getBody(h)->linearVelocity.length());
    }
    std::cout << "slow press " << speed * 100.0f << " cm/s x" << crates << ": crate sank " << (0.4f - lowest) * 1000.0f
              << " mm, yield steps " << yieldSteps << "/" << steps << ", max speed " << fastest << " m/s\n";
    AGI_EXPECT(0.4f - lowest < 0.008f); // stays on the floor (slop is 3 mm)
    AGI_EXPECT(yieldSteps > 0u);
    AGI_EXPECT(fastest < 1.0f);
}

// The slow press against a wall, sideways.
void testSlowSidePressYields() {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    PhysicsWorld world{cfg};
    addFloor(world);
    addBox(world, BodyType::Static, {0.5f, 3.0f, 6.0f}, {3.0f, 3.0f, 0.0f}, PhysicsMaterial::stone()); // face at x = 2.5
    const BodyHandle crate  = addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {2.09f, 0.4f, 0.0f});
    const BodyHandle pusher = addBox(world, BodyType::Kinematic, {0.3f, 0.5f, 1.0f}, {1.37f, 0.55f, 0.0f}, PhysicsMaterial::metal());
    run(world, 120);
    f32 deepest = 0.0f;
    for (int s = 0; s < 2400; ++s) { // 20 s at 1 cm/s: 20 cm
        world.getBodyMut(pusher)->linearVelocity = {0.01f, 0.0f, 0.0f};
        world.stepFixed(kDt);
        deepest = std::max(deepest, world.getBody(crate)->position.x + 0.4f - 2.5f);
    }
    std::cout << "slow side press: crate went " << deepest * 1000.0f << " mm into the wall\n";
    AGI_EXPECT(deepest < 0.008f);
}

// Feasible slow contacts never yield: a lift creeping up with a stack on it.
void testSlowLiftCarries() {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    PhysicsWorld world{cfg};
    addFloor(world);
    const BodyHandle lift = addBox(world, BodyType::Kinematic, {1.5f, 0.2f, 1.5f}, {0.0f, 1.0f, 0.0f}, PhysicsMaterial::metal());
    std::vector<BodyHandle> stack;
    for (int i = 0; i < 4; ++i) {
        stack.push_back(addBox(world, BodyType::Dynamic, {0.4f, 0.4f, 0.4f}, {0.0f, 1.2f + 0.4f + 0.8f * static_cast<f32>(i), 0.0f}));
    }
    run(world, 120);
    u32 yields = 0;
    for (int s = 0; s < 2400; ++s) {
        world.getBodyMut(lift)->linearVelocity = {0.0f, 0.01f, 0.0f};
        world.stepFixed(kDt);
        yields += world.lastStepStats().kinematicYields;
    }
    AGI_EXPECT(yields == 0u);
    f32 expectedY = world.getBody(lift)->position.y + 0.2f + 0.4f;
    for (const BodyHandle h : stack) {
        AGI_EXPECT(std::fabs(world.getBody(h)->position.y - expectedY) < 0.02f);
        expectedY += 0.8f;
    }
}

// P1-04: how far a ball rolls before stopping must not depend on how many
// velocity iterations the solver runs.
f32 rollDistance(u32 iterations) {
    PhysicsConfig cfg{};
    cfg.enableSleeping     = false;
    cfg.velocityIterations = iterations;
    PhysicsWorld world{cfg};
    addFloor(world);
    const BodyHandle ball = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.3f), PhysicsMaterial::wood(), {0.0f, 0.3f, 0.0f});
    run(world, 30);
    world.getBodyMut(ball)->linearVelocity = {4.0f, 0.0f, 0.0f};
    for (int s = 0; s < 3600; ++s) {
        world.stepFixed(kDt);
        if (s > 60 && world.getBody(ball)->linearVelocity.length() < 0.02f) break;
    }
    return world.getBody(ball)->position.x;
}

void testRollingResistanceIgnoresIterationCount() {
    const f32 d8  = rollDistance(8);
    const f32 d16 = rollDistance(16);
    const f32 d32 = rollDistance(32);
    std::cout << "ball roll distance: " << d8 << " m (8 it), " << d16 << " m (16 it), " << d32 << " m (32 it)\n";
    AGI_EXPECT(d16 > 0.3f); // it does roll
    AGI_EXPECT(std::fabs(d8 - d16) < 0.15f * d16 && std::fabs(d32 - d16) < 0.15f * d16);
}

// Stacks settle, stay where they were built and fall asleep; a pyramid too.
// (With the single-pass pre-step of v0.5.0 a third of the 11-row pyramid never
// came to rest: its warm-start impulses were cleared every step.)
struct RestReport {
    int   stepsToSleep{-1};
    f32   drift{0.0f};     // largest horizontal displacement from the built pose
    f32   sink{0.0f};      // largest downward displacement
    f32   lateSpeed{0.0f}; // fastest body after the first second
};

RestReport restColumn(int height, bool sleeping = true) {
    PhysicsConfig cfg{};
    cfg.enableSleeping = sleeping;
    PhysicsWorld world{cfg};
    addFloor(world);
    const std::vector<BodyHandle> stack = addStack(world, {0.0f, 0.0f, 0.0f}, height);
    std::vector<Vec3> built;
    for (const BodyHandle h : stack) built.push_back(world.getBody(h)->position);
    RestReport r{};
    for (int s = 0; s < 1800; ++s) {
        world.stepFixed(kDt);
        for (usize i = 0; i < stack.size(); ++i) {
            const RigidBody* b = world.getBody(stack[i]);
            const Vec3 d = b->position - built[i];
            r.drift = std::max(r.drift, std::sqrt(d.x * d.x + d.z * d.z));
            r.sink  = std::max(r.sink, -d.y);
            if (s >= 120) r.lateSpeed = std::max(r.lateSpeed, b->linearVelocity.length());
        }
        if (r.stepsToSleep < 0 && countAwake(world) == 0u) r.stepsToSleep = s + 1;
    }
    return r;
}

RestReport restPyramid(int rows) {
    PhysicsWorld world{};
    addFloor(world);
    std::vector<BodyHandle> boxes;
    std::vector<Vec3> built;
    for (int row = 0; row < rows; ++row) {
        const int count  = rows - row;
        const f32 startX = -0.52f * static_cast<f32>(count - 1);
        for (int i = 0; i < count; ++i) {
            boxes.push_back(addBox(world, BodyType::Dynamic, {0.5f, 0.5f, 0.5f},
                                   {startX + static_cast<f32>(i) * 1.04f, 0.5f + static_cast<f32>(row), 0.0f}));
            built.push_back(world.getBody(boxes.back())->position);
        }
    }
    RestReport r{};
    for (int s = 0; s < 1800; ++s) {
        world.stepFixed(kDt);
        for (usize i = 0; i < boxes.size(); ++i) {
            const RigidBody* b = world.getBody(boxes[i]);
            const Vec3 d = b->position - built[i];
            r.drift = std::max(r.drift, std::sqrt(d.x * d.x + d.z * d.z));
            r.sink  = std::max(r.sink, -d.y);
            if (s >= 120) r.lateSpeed = std::max(r.lateSpeed, b->linearVelocity.length());
        }
        if (r.stepsToSleep < 0 && countAwake(world) == 0u) r.stepsToSleep = s + 1;
    }
    return r;
}

void testStacksRest() {
    auto report = [](const char* name, int n, const RestReport& r) {
        std::cout << name << ' ' << n << ": asleep after " << r.stepsToSleep << " steps, drift " << r.drift * 1000.0f
                  << " mm, sink " << r.sink * 1000.0f << " mm, speed after 1 s " << r.lateSpeed << " m/s\n";
    };
    for (const int height : {4, 8, 12}) {
        const RestReport r = restColumn(height);
        report("column", height, r);
        // Each resting contact keeps up to the penetration slop (3 mm), so
        // the top of a stack of n sits up to n x 3 mm lower than it was built.
        const f32 allowedSink = 0.004f * static_cast<f32>(height);
        AGI_EXPECT(r.stepsToSleep > 0 && r.stepsToSleep <= 360); // within 3 s
        AGI_EXPECT(r.drift < 0.05f && r.sink < allowedSink);
        AGI_EXPECT(r.lateSpeed < 0.1f);
        // Standing is not an effect of falling asleep early: 15 s without sleep.
        const RestReport awake = restColumn(height, false);
        report("column (sleep off)", height, awake);
        AGI_EXPECT(awake.drift < 0.05f && awake.sink < allowedSink && awake.lateSpeed < 0.1f);
    }
    const RestReport p = restPyramid(11);
    report("pyramid", 11, p);
    AGI_EXPECT(p.stepsToSleep > 0 && p.stepsToSleep <= 600);
    AGI_EXPECT(p.drift < 0.05f && p.sink < 0.004f * 11.0f);
}

// ---------------------------------------------------------------------------
// --bench: a resting scene (village props asleep, a few things moving)
// ---------------------------------------------------------------------------
void bench() {
    using Clock = std::chrono::steady_clock;
    for (const bool withActivity : {false, true}) {
        PhysicsWorld world{};
        // 20 x 20 ground tiles and scattered static props.
        for (int i = 0; i < 400; ++i) {
            addBox(world, BodyType::Static, {2.0f, 0.5f, 2.0f},
                   {-38.0f + 4.0f * static_cast<f32>(i % 20), -0.5f, -38.0f + 4.0f * static_cast<f32>(i / 20)}, PhysicsMaterial::stone());
        }
        u64 rng = 0x9E3779B97F4A7C15ULL;
        auto unit = [&rng]() {
            rng ^= rng >> 12u; rng ^= rng << 25u; rng ^= rng >> 27u;
            return static_cast<f32>(((rng * 2685821657736338717ULL) >> 40u) & 0xFFFFFFu) / static_cast<f32>(0x1000000u);
        };
        for (int i = 0; i < 200; ++i) {
            const Vec3 he{0.3f + 0.5f * unit(), 0.3f + 1.0f * unit(), 0.3f + 0.5f * unit()};
            addBox(world, BodyType::Static, he, {(unit() - 0.5f) * 70.0f, he.y, (unit() - 0.5f) * 70.0f}, PhysicsMaterial::stone());
        }
        // 900 props: stacks of three crates and loose barrels (spheres).
        for (int i = 0; i < 200; ++i) {
            addStack(world, {(unit() - 0.5f) * 70.0f, 0.0f, (unit() - 0.5f) * 70.0f}, 3, 0.3f);
        }
        for (int i = 0; i < 300; ++i) {
            world.createBody(BodyType::Dynamic, Collider::makeSphere(0.25f + 0.15f * unit()), PhysicsMaterial::wood(),
                             {(unit() - 0.5f) * 70.0f, 0.6f, (unit() - 0.5f) * 70.0f});
        }
        std::vector<BodyHandle> platforms;
        for (int i = 0; i < 3; ++i) {
            platforms.push_back(addBox(world, BodyType::Kinematic, {1.5f, 0.2f, 1.5f},
                                       {-20.0f + 20.0f * static_cast<f32>(i), 6.0f, 30.0f}, PhysicsMaterial::metal()));
        }
        f32 time = 0.0f;
        auto tick = [&]() {
            time += kDt;
            if (withActivity) {
                for (usize i = 0; i < platforms.size(); ++i) {
                    world.getBodyMut(platforms[i])->linearVelocity = {2.0f * std::cos(0.5f * time + static_cast<f32>(i)), 0.0f, 0.0f};
                }
            }
            world.stepFixed(kDt);
        };
        for (int s = 0; s < 1800; ++s) tick(); // 15 s: everything that can rest is resting
        if (withActivity) { // five crates kept moving on the ground
            for (int i = 0; i < 5; ++i) {
                const BodyHandle h = addBox(world, BodyType::Dynamic, {0.3f, 0.3f, 0.3f}, {30.0f + 1.5f * static_cast<f32>(i), 0.3f, 30.0f});
                world.getBodyMut(h)->canSleep = false;
            }
            for (int s = 0; s < 120; ++s) tick();
        }
        constexpr int kSteps = 1200;
        f64 bestBlock = 1.0e30, total = 0.0;
        u64 pairs = 0, manifolds = 0, points = 0, awake = 0;
        for (int block = 0; block < 6; ++block) {
            const auto t0 = Clock::now();
            for (int s = 0; s < kSteps / 6; ++s) tick();
            const f64 us = std::chrono::duration<f64, std::micro>(Clock::now() - t0).count() / (kSteps / 6);
            bestBlock = std::min(bestBlock, us);
            total += us / 6.0;
        }
        pairs     = world.lastBroadphaseStats().pairs;
        manifolds = world.activeManifolds().size();
        for (const ContactManifold& m : world.activeManifolds()) points += m.pointCount;
        awake = countAwake(world);
        u32 dynamics = 0;
        for (const RigidBody& b : world.bodies()) dynamics += b.type == BodyType::Dynamic ? 1u : 0u;
        std::cout << (withActivity ? "resting scene + activity" : "resting scene (all asleep)") << ": " << world.bodyCount()
                  << " bodies, " << dynamics << " dynamic, awake " << awake << " | step mean " << total << " us, best block "
                  << bestBlock << " us | broadphase pairs " << pairs << " | manifolds in the solver " << manifolds << " ("
                  << points << " points) x " << world.config().velocityIterations << " velocity iterations = "
                  << manifolds * world.config().velocityIterations << " manifold solves per step\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view{argv[1]} == "--bench") {
        bench();
        return 0;
    }
    if (argc > 1 && std::string_view{argv[1]} == "--trace") {
        g_trace = true;
        testSlowPressYields(0.01f, 2);
        return 0;
    }
    testDormantBodiesDoNoContactWork(BroadphaseMode::Auto);
    testDormantBodiesDoNoContactWork(BroadphaseMode::DynamicTree);
    testRemovedSupportWakesTheStack();
    for (int how = 0; how < 4; ++how) testStaticSupportChanges(how);
    testKinematicPlatformStartsMoving();
    testSlowPusherMovesSleepingBody();
    testGravityChangeWakes();
    testPullingFromAStack();
    testForceWakesThePile();
    testLandingOnSleepingBody();
    testStaticMovedIntoSleepingBody();
    testCcdAndFiltersWithSleepingBodies();
    testHandlesAcrossSleepAndRemoval();
    testSleepIsTheSameInEveryBroadphaseMode();

    testStacksRest();
    testChainCrushHasNoSpuriousRestitution();
    testSlowPressYields(0.01f, 1);
    testSlowPressYields(0.002f, 1);
    testSlowPressYields(0.01f, 2);
    testSlowSidePressYields();
    testSlowLiftCarries();
    testRollingResistanceIgnoresIterationCount();

    if (g_failures != 0) {
        std::cerr << g_failures << " sleep/solver test failure(s)\n";
        return 1;
    }
    std::cout << "All sleep and solver tests passed.\n";
    return 0;
}
