// v0.6.7D: the dodge of the CharacterController and what the CharacterCamera
// shows of it. Each scene is a small PhysicsWorld; a tick is
// CharacterController::update followed by PhysicsWorld::stepFixed, the order
// the executables use. `--report` prints the measurements.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <string>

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
    if (g_report) std::cout << text << "\n";
}
bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

BodyHandle addBox(PhysicsWorld& w, const Vec3& half, const Vec3& pos, BodyType type = BodyType::Static) {
    return w.createBody(type, Collider::makeBox(half), type == BodyType::Static ? PhysicsMaterial::stone() : PhysicsMaterial::wood(), pos);
}

struct Sim {
    PhysicsWorld                         world{};
    std::unique_ptr<CharacterController> character;
    f32                                  dt{1.0f / 120.0f};
    f32                                  deepest{0.0f};
    bool                                 crushed{false};
    u32                                  airTicks{0};

    explicit Sim(f32 tickRate = 120.0f, const CharacterConfig& config = {}) {
        dt = 1.0f / tickRate;
        world.config().fixedDeltaTime = dt;
        character = std::make_unique<CharacterController>(world, config);
    }
    void floor(f32 half = 40.0f) { addBox(world, {half, 0.5f, half}, {0.0f, -0.5f, 0.0f}); }
    void tick(const CharacterInput& in = {}) {
        character->update(in, dt);
        world.stepFixed(dt);
        crushed |= character->events().crushed;
        airTicks += character->isGrounded() ? 0u : 1u;
        deepest = std::max(deepest, penetration());
    }
    void run(f32 seconds, const CharacterInput& in = {}) {
        const int n = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < n; ++i) tick(in);
    }
    [[nodiscard]] f32 penetration() const {
        const Capsule c = character->capsule();
        f32 d           = 0.0f;
        for (const RigidBody& b : world.bodies()) {
            if (b.type != BodyType::Static) continue;
            const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBody(b, c.pointA, c.pointB);
            d = std::max(d, c.radius - cp.distance);
        }
        return d;
    }
    // Runs the dodge to its end; returns the ticks it took.
    int dodgeThrough(const CharacterInput& in = {}) {
        int ticks = 0;
        do {
            tick(in);
            ++ticks;
        } while (character->isDodging() && ticks < 1000);
        return ticks;
    }
};

CharacterInput moving(const Vec3& d, bool sprint = false) {
    CharacterInput in{};
    in.move   = d;
    in.sprint = sprint;
    return in;
}

// ---------------------------------------------------------------------------
void testProfile() {
    Sim sim;
    const CharacterController& c = *sim.character;
    const CharacterConfig& cfg   = c.config();
    AGI_EXPECT(near(c.dodgeDistanceAt(cfg.dodgeDuration), cfg.dodgeDistance, 1.0e-4f));
    AGI_EXPECT(c.dodgeDistanceAt(0.0f) == 0.0f);
    AGI_EXPECT(near(c.dodgePeakSpeed(), 12.2f, 0.1f));
    // Speed (by difference) is the peak through the burst, never rises, and ends at the exit speed.
    f32 last     = c.dodgePeakSpeed() + 1.0e-3f;
    bool falling = true;
    const f32 h  = 1.0e-4f;
    for (f32 t = h; t < cfg.dodgeDuration - h; t += 0.004f) {
        const f32 v = (c.dodgeDistanceAt(t + h) - c.dodgeDistanceAt(t - h)) / (2.0f * h);
        falling &= v <= last + 0.02f;
        last = v;
    }
    AGI_EXPECT(falling);
    const f32 endSpeed = (c.dodgeDistanceAt(cfg.dodgeDuration) - c.dodgeDistanceAt(cfg.dodgeDuration - h)) / h;
    AGI_EXPECT(near(endSpeed, cfg.dodgeExitSpeed, 0.05f));
    report(std::format("profile: {:.2f} m in {:.2f} s, peak {:.2f} m/s, exit {:.2f} m/s", cfg.dodgeDistance, cfg.dodgeDuration,
                       c.dodgePeakSpeed(), endSpeed));
}

// Standing still, a dodge to +x: at full speed in its first tick, the same
// distance at 60, 120 and 240 ticks a second, on the ground throughout.
void testFlatDodgeAtAnyRate() {
    f32 rest[3]      = {};
    const f32 rates[3] = {60.0f, 120.0f, 240.0f};
    for (int r = 0; r < 3; ++r) {
        Sim sim(rates[r]);
        sim.floor();
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.run(0.5f);
        AGI_EXPECT(sim.character->canDodge());
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        AGI_EXPECT(!sim.character->dodge({1.0f, 0.0f, 0.0f})); // one asked for already
        sim.airTicks = 0;
        sim.tick();
        const CharacterEvents first = sim.character->events();
        AGI_EXPECT(first.dodged && sim.character->isDodging());
        AGI_EXPECT(sim.character->moveState() == CharacterMoveState::Dodging);
        // Not eased in: at the peak in the tick it is asked.
        AGI_EXPECT(sim.character->velocity().x > 0.95f * sim.character->dodgePeakSpeed());
        AGI_EXPECT(sim.character->position().x > 0.9f * sim.character->dodgePeakSpeed() * sim.dt);
        const int ticks = 1 + sim.dodgeThrough();
        const CharacterEvents last = sim.character->events();
        AGI_EXPECT(last.dodgeEnded && !last.dodgeInterrupted);
        const CharacterConfig& cfg = sim.character->config();
        AGI_EXPECT(std::abs(static_cast<f32>(ticks) * sim.dt - cfg.dodgeDuration) <= sim.dt + 1.0e-4f);
        const f32 covered = sim.character->position().x;
        AGI_EXPECT(covered >= cfg.dodgeDistance - 2.0e-3f && covered <= cfg.dodgeDistance + cfg.dodgeExitSpeed * sim.dt + 2.0e-3f);
        AGI_EXPECT(near(sim.character->position().z, 0.0f, 1.0e-4f) && near(sim.character->position().y, 0.0f, 1.0e-3f));
        AGI_EXPECT(sim.character->velocity().length() <= cfg.dodgeExitSpeed + 1.0e-3f);
        AGI_EXPECT(sim.airTicks == 0u);
        sim.run(1.0f); // no input: it brakes as walking does
        AGI_EXPECT(sim.character->velocity().length() < 1.0e-4f);
        rest[r] = sim.character->position().x;
        report(std::format("flat at {:.0f} Hz: {} ticks, {:.4f} m in the dodge, rests at {:.4f} m", rates[r], ticks, covered, rest[r]));
    }
    AGI_EXPECT(near(rest[0], rest[1], 0.03f) && near(rest[1], rest[2], 0.03f));
}

// Walking forward and dodging forward with the key still held: the speed
// never drops under the exit speed, and walking goes on from there.
void testHandsOverToWalking() {
    Sim sim;
    sim.floor();
    sim.character->teleport({0.0f, 0.0f, -20.0f});
    sim.run(0.3f);
    const CharacterInput forward = moving({0.0f, 0.0f, 1.0f});
    sim.run(1.0f, forward);
    AGI_EXPECT(sim.character->dodge({0.0f, 0.0f, 1.0f}));
    f32 slowest     = 1.0e9f;
    f32 largestDrop = 0.0f;
    f32 previous    = sim.character->velocity().length();
    for (int i = 0; i < 120; ++i) {
        sim.tick(forward);
        const f32 v = sim.character->velocity().length();
        slowest     = std::min(slowest, v);
        largestDrop = std::max(largestDrop, previous - v);
        previous    = v;
    }
    const CharacterConfig& cfg = sim.character->config();
    AGI_EXPECT(slowest >= cfg.dodgeExitSpeed - 1.0e-3f);
    AGI_EXPECT(near(sim.character->velocity().length(), cfg.walkSpeed, 1.0e-3f));
    // The fall of the profile is smooth: no tick loses more than the burst's end would at 1/120 s.
    AGI_EXPECT(largestDrop < 1.0f);
    report(std::format("hand-over: slowest {:.2f} m/s, largest drop in a tick {:.3f} m/s", slowest, largestDrop));
}

// A direction given a moment after the dodge began still aims it; one given later does not.
void testSteeringWindow() {
    Sim sim;
    sim.floor();
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.run(0.3f);
    AGI_EXPECT(sim.character->dodge({-1.0f, 0.0f, 0.0f})); // asked as a step back (no key held yet)
    sim.tick(moving({0.0f, 0.0f, 1.0f}));                  // the key arrives with the first tick
    sim.dodgeThrough(moving({0.0f, 0.0f, 1.0f}));
    AGI_EXPECT(sim.character->position().z > 2.8f && std::fabs(sim.character->position().x) < 0.05f);

    Sim late;
    late.floor();
    late.character->teleport({0.0f, 0.0f, 0.0f});
    late.run(0.3f);
    AGI_EXPECT(late.character->dodge({1.0f, 0.0f, 0.0f}));
    late.run(0.1f);
    late.dodgeThrough(moving({0.0f, 0.0f, 1.0f})); // 0.1 s in: too late to aim it
    AGI_EXPECT(late.character->position().x > 2.6f && late.character->position().z < 0.5f);
}

// Into a wall head on, and along it at an angle: it stops or slides, never goes in.
void testWalls() {
    {
        Sim sim;
        sim.floor();
        addBox(sim.world, {0.5f, 2.0f, 5.0f}, {2.0f, 2.0f, 0.0f}); // face at x = 1.5
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.run(0.3f);
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        sim.dodgeThrough();
        sim.run(0.3f);
        AGI_EXPECT(sim.deepest < 2.0e-3f && !sim.crushed);
        AGI_EXPECT(near(sim.character->position().x, 1.5f - sim.character->radius(), 0.02f));
        AGI_EXPECT(sim.character->isGrounded());
        report(std::format("wall head on: stops at x {:.4f} (face 1.5), deepest {:.5f} m", sim.character->position().x, sim.deepest));
    }
    {
        Sim sim;
        sim.floor();
        addBox(sim.world, {0.5f, 2.0f, 8.0f}, {2.0f, 2.0f, 0.0f});
        sim.character->teleport({0.6f, 0.0f, 0.0f});
        sim.run(0.3f);
        AGI_EXPECT(sim.character->dodge(Vec3{1.0f, 0.0f, 1.0f}.normalized()));
        sim.dodgeThrough();
        AGI_EXPECT(sim.deepest < 2.0e-3f && !sim.crushed);
        AGI_EXPECT(sim.character->position().z > 1.2f); // slid along it
        report(std::format("wall at 45 deg: slid {:.3f} m along it, deepest {:.5f} m", sim.character->position().z, sim.deepest));
    }
    {
        // Into a corner: no way out, no way in.
        Sim sim;
        sim.floor();
        addBox(sim.world, {0.5f, 2.0f, 3.0f}, {1.5f, 2.0f, 0.0f});
        addBox(sim.world, {3.0f, 2.0f, 0.5f}, {0.0f, 2.0f, 1.5f});
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.run(0.3f);
        AGI_EXPECT(sim.character->dodge(Vec3{1.0f, 0.0f, 1.0f}.normalized()));
        sim.dodgeThrough();
        AGI_EXPECT(sim.deepest < 2.0e-3f && !sim.crushed);
    }
}

// Up a step on the way, and on over an edge: the same distance across.
void testStepAndEdge() {
    {
        Sim sim;
        sim.floor();
        addBox(sim.world, {3.0f, 0.1f, 3.0f}, {4.0f, 0.1f, 0.0f}); // a step 0.2 m high from x = 1
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.run(0.3f);
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        sim.dodgeThrough();
        AGI_EXPECT(near(sim.character->position().y, 0.2f, 0.01f) && sim.character->position().x > 2.5f);
        AGI_EXPECT(sim.deepest < 2.0e-3f);
    }
    {
        Sim sim;
        addBox(sim.world, {1.0f, 0.5f, 3.0f}, {0.0f, 1.5f, 0.0f});   // a ledge 2 m high, edge at x = 1
        addBox(sim.world, {20.0f, 0.5f, 20.0f}, {0.0f, -0.5f, 0.0f}); // the ground below
        sim.character->teleport({0.0f, 2.0f, 0.0f});
        sim.run(0.3f);
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        sim.airTicks = 0;
        sim.dodgeThrough();
        const CharacterConfig& cfg = sim.character->config();
        AGI_EXPECT(sim.airTicks > 0u);                       // it went over
        AGI_EXPECT(sim.character->events().dodgeEnded && !sim.character->events().dodgeInterrupted);
        AGI_EXPECT(near(sim.character->position().x, cfg.dodgeDistance, cfg.dodgeExitSpeed * sim.dt + 0.01f)); // the same across
        AGI_EXPECT(sim.character->velocity().x <= cfg.dodgeExitSpeed + 1.0e-3f); // not launched
        sim.run(1.5f);
        AGI_EXPECT(sim.character->isGrounded() && near(sim.character->position().y, 0.0f, 0.01f));
        report(std::format("over an edge: {:.3f} m across in the dodge, lands at x {:.3f}", cfg.dodgeDistance, sim.character->position().x));
    }
}

// When a dodge is refused, and how one is cut short.
void testRefusalsAndInterruptions() {
    Sim sim;
    sim.floor();
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.run(0.3f);
    AGI_EXPECT(!sim.character->dodge({0.0f, 1.0f, 0.0f})); // straight up: no direction across up
    AGI_EXPECT(!sim.character->dodge({0.0f, 0.0f, 0.0f}));
    // In the air, past coyote time: refused.
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    sim.tick(jump);
    sim.run(0.2f);
    AGI_EXPECT(!sim.character->isGrounded() && !sim.character->canDodge() && !sim.character->dodge({1.0f, 0.0f, 0.0f}));
    sim.run(1.0f);
    // Chained only from dodgeChainTime on.
    AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
    sim.run(0.1f);
    AGI_EXPECT(sim.character->isDodging() && !sim.character->dodge({0.0f, 0.0f, 1.0f}));
    sim.run(sim.character->config().dodgeChainTime - 0.1f + sim.dt);
    AGI_EXPECT(sim.character->isDodging() && sim.character->dodge({0.0f, 0.0f, 1.0f}));
    sim.tick();
    AGI_EXPECT(sim.character->events().dodged && sim.character->dodgeTime() <= sim.dt + 1.0e-6f);
    sim.dodgeThrough();
    sim.run(0.5f);

    // A jump cuts it short, and leaves at no more than a running jump's speed.
    AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
    sim.run(3.0f * sim.dt);
    sim.tick(jump);
    AGI_EXPECT(sim.character->events().jumped && sim.character->events().dodgeInterrupted && !sim.character->isDodging());
    const Vec3 v = sim.character->velocity();
    AGI_EXPECT(std::sqrt(v.x * v.x + v.z * v.z) <= sim.character->config().sprintSpeed + 1.0e-3f);
    sim.run(1.5f);

    // Jump pressed with the dodge: the dodge first, the jump in the next tick.
    AGI_EXPECT(sim.character->dodge({-1.0f, 0.0f, 0.0f}));
    sim.tick(jump);
    AGI_EXPECT(sim.character->events().dodged && !sim.character->events().jumped);
    sim.tick(jump);
    AGI_EXPECT(sim.character->events().jumped && sim.character->events().dodgeInterrupted);
    sim.run(1.5f);

    // A blow ends it; wind does not.
    AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
    sim.tick();
    sim.character->addForce({200.0f, 0.0f, 0.0f}); // a breeze: 0.02 m/s in a tick
    sim.tick();
    AGI_EXPECT(sim.character->isDodging());
    sim.character->addImpulse({0.0f, 0.0f, 400.0f}); // 5 m/s across
    sim.tick();
    AGI_EXPECT(sim.character->events().dodgeInterrupted && !sim.character->isDodging() && sim.character->velocity().z > 4.0f);
    sim.run(1.5f);

    // A teleport ends it, told by the next update.
    AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
    sim.tick();
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    AGI_EXPECT(!sim.character->isDodging());
    sim.tick();
    AGI_EXPECT(sim.character->events().dodgeEnded && sim.character->events().dodgeInterrupted);
    sim.run(0.5f);

    // Without weight there is nothing to push off: refused.
    sim.character->setPersonalGravity({0.0f, 0.0f, 0.0f});
    sim.tick();
    AGI_EXPECT(sim.character->isWeightless() && !sim.character->canDodge() && !sim.character->dodge({1.0f, 0.0f, 0.0f}));
    sim.character->clearPersonalGravity();
    AGI_EXPECT(sim.deepest < 2.0e-3f && !sim.crushed);
}

// Crouched it stays crouched; slowed, it goes shorter; into a crate it pushes within pushForce.
void testCrouchScaleAndBodies() {
    {
        Sim sim;
        sim.floor();
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        CharacterInput crouch{};
        crouch.crouch = true;
        sim.run(0.5f, crouch);
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        sim.dodgeThrough(crouch);
        AGI_EXPECT(sim.character->isCrouching() && near(sim.character->position().x, 3.0f, 0.05f));
    }
    {
        Sim sim;
        sim.floor();
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        CharacterModifiers slow{};
        slow.speedScale = 0.5f;
        sim.character->setModifiers(slow);
        sim.run(0.3f);
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        sim.dodgeThrough();
        AGI_EXPECT(near(sim.character->position().x, 1.5f, 0.03f));
    }
    {
        Sim sim;
        sim.floor();
        const BodyHandle crate = addBox(sim.world, {0.2f, 0.2f, 0.2f}, {1.4f, 0.2f, 0.0f}, BodyType::Dynamic); // 42 kg of wood
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.run(0.5f);
        AGI_EXPECT(sim.character->dodge({1.0f, 0.0f, 0.0f}));
        sim.dodgeThrough();
        sim.run(0.5f);
        const RigidBody* body = sim.world.getBody(crate);
        AGI_EXPECT(body != nullptr && body->position.x > 1.45f);      // pushed
        AGI_EXPECT(sim.character->position().x < body->position.x);   // not through it
        AGI_EXPECT(sim.deepest < 2.0e-3f);
        report(std::format("crate of 42 kg: moved to x {:.3f}, character at {:.3f}", body->position.x, sim.character->position().x));
    }
}

void testDeterminism() {
    auto runOnce = [](Vec3& where) {
        Sim sim;
        sim.floor();
        addBox(sim.world, {0.5f, 2.0f, 4.0f}, {2.5f, 2.0f, 1.0f});
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.run(0.3f);
        sim.character->dodge(Vec3{1.0f, 0.0f, 0.4f}.normalized());
        sim.dodgeThrough(moving({0.0f, 0.0f, 1.0f}));
        sim.run(0.5f, moving({0.0f, 0.0f, 1.0f}));
        where = sim.character->position();
    };
    Vec3 a{};
    Vec3 b{};
    runOnce(a);
    runOnce(b);
    AGI_EXPECT(std::memcmp(&a, &b, sizeof(Vec3)) == 0);
}

// What the camera shows of a dodge: the eyes dip and the view widens as a
// sine (nothing steps), the look is untouched, the third-person body keeps its
// facing, and the rig trails the dash by a bounded amount and catches up.
void testCamera() {
    PhysicsWorld world{};
    world.createBody(BodyType::Static, Collider::makeBox({60.0f, 0.5f, 60.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    QueryFilter filter{};
    filter.bodyTypes = kQueryStatic | kQueryKinematic;
    CharacterCameraConfig cfg{};
    cfg.headBob = false;
    CharacterCamera cam{cfg};
    cam.setLook(0.3f, 0.1f);
    CharacterCameraTarget target{};
    for (int i = 0; i < 30; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    const Vec3 still   = cam.pose().position;
    const f32 stillFov = cam.pose().fovY;
    target.dodging     = true;
    target.dodge       = 0.5f;
    cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(near(still.y - cam.pose().position.y, cfg.dodgeEyeDip, 1.0e-4f));
    AGI_EXPECT(near(cam.pose().fovY - stillFov, cfg.dodgeFovKick, 1.0e-5f));
    AGI_EXPECT(near(cam.yaw(), 0.3f, 1.0e-6f) && near(cam.pitch(), 0.1f, 1.0e-6f));
    target.dodge = 0.0f;
    cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT((cam.pose().position - still).length() < 1.0e-5f && near(cam.pose().fovY, stillFov, 1.0e-6f));
    target.dodging = false;

    // Third person: a dash of 3 m in 0.32 s to the left of the view.
    cam.toggleView();
    for (int i = 0; i < 120; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    const f32 facing      = cam.pose().bodyYaw;
    const Vec3 offset     = cam.pose().position - target.feetPosition;
    CharacterController probe{world};
    const f32 duration    = probe.config().dodgeDuration;
    const Vec3 left       = cam.moveRight() * -1.0f;
    f32 largestTrail      = 0.0f;
    const f32 frame       = 1.0f / 144.0f;
    for (f32 t = 0.0f; t < duration; t += frame) {
        target.dodging      = true;
        target.dodge        = t / duration;
        target.feetPosition = left * probe.dodgeDistanceAt(t);
        target.velocity     = left * 10.0f;
        cam.update(target, world, filter, frame);
        largestTrail = std::max(largestTrail, ((cam.pose().position - target.feetPosition) - offset).length());
        AGI_EXPECT(near(cam.pose().bodyYaw, facing, 1.0e-6f)); // a step aside is not a turn
    }
    target.dodging  = false;
    target.dodge    = 0.0f;
    target.velocity = {};
    for (int i = 0; i < 90; ++i) cam.update(target, world, filter, 1.0f / 144.0f);
    const f32 left0 = ((cam.pose().position - target.feetPosition) - offset).length();
    AGI_EXPECT(largestTrail > 0.05f && largestTrail < 0.5f);
    AGI_EXPECT(left0 < 2.0e-3f); // caught up within 0.62 s
    report(std::format("camera: dip {:.3f} m, fov +{:.2f} deg, third-person trail at most {:.3f} m, {:.4f} m 0.6 s later",
                       cfg.dodgeEyeDip, math::degrees(cfg.dodgeFovKick), largestTrail, left0));
    // Out of a dodge the rig is rigid: it moves with the body, to the bit.
    const Vec3 before = cam.pose().position;
    target.feetPosition += Vec3{0.3f, 0.0f, 0.2f};
    target.velocity = {4.0f, 0.0f, 0.0f};
    cam.update(target, world, filter, 1.0f / 144.0f);
    AGI_EXPECT(((cam.pose().position - before) - Vec3{0.3f, 0.0f, 0.2f}).length() < 1.0e-5f);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) g_report = true;
    }
    testProfile();
    testFlatDodgeAtAnyRate();
    testHandsOverToWalking();
    testSteeringWindow();
    testWalls();
    testStepAndEdge();
    testRefusalsAndInterruptions();
    testCrouchScaleAndBodies();
    testDeterminism();
    testCamera();
    if (g_failures == 0) {
        std::cout << "agi_dodge_tests: all passed\n";
        return 0;
    }
    std::cerr << "agi_dodge_tests: " << g_failures << " failure(s)\n";
    return 1;
}
