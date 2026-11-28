// v0.5 Character Controller tests: movement against walls, slopes, steps and
// corners, jumps, crouching, moving ground, dynamic bodies, external
// influences, teleports and lifetime. Each scene is a small PhysicsWorld; a
// tick is CharacterController::update followed by PhysicsWorld::stepFixed,
// the order the playground uses.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace agi;
using math::Vec3;

int g_failures = 0;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kDt = 1.0f / 120.0f;

BodyHandle addBox(PhysicsWorld& w, const Vec3& half, const Vec3& pos, const math::Quat& rot = math::Quat::identity(),
                  BodyType type = BodyType::Static) {
    return w.createBody(type, Collider::makeBox(half), type == BodyType::Static ? PhysicsMaterial::stone() : PhysicsMaterial::wood(), pos, rot);
}

// Floor with its top at y = 0.
void addFloor(PhysicsWorld& w, f32 half = 40.0f) {
    addBox(w, {half, 0.5f, half}, {0.0f, -0.5f, 0.0f});
}

struct Sim {
    PhysicsWorld                         world{};
    std::unique_ptr<CharacterController> character;
    f32                                  dt{kDt};
    // Aggregates over the ticks run so far.
    bool everCrushed{false};
    u32  landings{0};
    u32  jumps{0};
    u32  airTicks{0};
    f32  maxHeight{-1.0e9f};
    f32  maxPenetration{0.0f};

    explicit Sim(const CharacterConfig& config = {}) { character = std::make_unique<CharacterController>(world, config); }

    void tick(const CharacterInput& input) {
        character->update(input, dt);
        world.stepFixed(dt);
        const CharacterEvents& e = character->events();
        everCrushed |= e.crushed;
        landings += e.landed ? 1u : 0u;
        jumps += e.jumped ? 1u : 0u;
        airTicks += character->isGrounded() ? 0u : 1u;
        maxHeight      = std::max(maxHeight, character->position().y);
        maxPenetration = std::max(maxPenetration, staticPenetration());
    }
    void run(const CharacterInput& input, int ticks) {
        for (int i = 0; i < ticks; ++i) tick(input);
    }
    void settle(int ticks = 60) { run(CharacterInput{}, ticks); }

    // Deepest overlap of the capsule with static geometry (brute force).
    [[nodiscard]] f32 staticPenetration() const {
        const Capsule c = character->capsule();
        f32 deepest     = 0.0f;
        for (const RigidBody& b : world.bodies()) {
            if (b.type != BodyType::Static) continue;
            const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBody(b, c.pointA, c.pointB);
            deepest = std::max(deepest, c.radius - cp.distance);
        }
        return deepest;
    }
};

CharacterInput moveInput(const Vec3& direction, bool sprint = false, bool crouch = false) {
    CharacterInput in{};
    in.move   = direction;
    in.sprint = sprint;
    in.crouch = crouch;
    return in;
}

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

// ---------------------------------------------------------------------------
void testStandsStill() {
    Sim sim;
    addFloor(sim.world);
    sim.character->teleport({0.0f, 0.5f, 0.0f});
    sim.settle(120);
    AGI_EXPECT(sim.character->isGrounded());
    AGI_EXPECT(near(sim.character->position().y, 0.0f, 0.002f));
    AGI_EXPECT(sim.landings == 1u);
    // At rest nothing moves: no drift, no jitter, no involuntary jump.
    const Vec3 rest = sim.character->position();
    f32 drift       = 0.0f;
    sim.airTicks    = 0;
    for (int i = 0; i < 600; ++i) {
        sim.tick(CharacterInput{});
        drift = std::max(drift, (sim.character->position() - rest).length());
    }
    AGI_EXPECT(drift < 1.0e-4f);
    AGI_EXPECT(sim.airTicks == 0u);
    AGI_EXPECT(sim.character->moveState() == CharacterMoveState::Idle);
    AGI_EXPECT(sim.character->velocity().length() < 1.0e-4f);
    std::cout << "stand: drift " << drift << " m over 5 s\n";
}

void testWalkSprintCrouchSpeeds() {
    Sim sim;
    addFloor(sim.world);
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    const CharacterConfig& cfg = sim.character->config();
    sim.run(moveInput({0.0f, 0.0f, 1.0f}), 120);
    AGI_EXPECT(near(sim.character->velocity().length(), cfg.walkSpeed, 0.01f));
    AGI_EXPECT(sim.character->moveState() == CharacterMoveState::Walking);
    // Acceleration is configurable and bounded: full speed is reached in
    // walkSpeed / groundAcceleration seconds, not instantly.
    AGI_EXPECT(sim.character->position().z > cfg.walkSpeed * 0.85f && sim.character->position().z < cfg.walkSpeed * 1.0f);
    sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 120);
    AGI_EXPECT(near(sim.character->velocity().length(), cfg.sprintSpeed, 0.01f));
    AGI_EXPECT(sim.character->moveState() == CharacterMoveState::Sprinting);
    sim.run(moveInput({0.0f, 0.0f, 1.0f}, false, true), 120);
    AGI_EXPECT(near(sim.character->velocity().length(), cfg.crouchSpeed, 0.01f));
    AGI_EXPECT(sim.character->isCrouching() && near(sim.character->height(), cfg.crouchingHeight, 1.0e-5f));
    // Analog input scales the speed.
    sim.run(moveInput({0.0f, 0.0f, 0.5f}), 120);
    AGI_EXPECT(near(sim.character->velocity().length(), 0.5f * cfg.walkSpeed, 0.01f));
    // Released: stops within walkSpeed / groundDeceleration seconds.
    sim.run(moveInput({0.0f, 0.0f, 1.0f}), 60);
    const f32 zBefore = sim.character->position().z;
    sim.run(CharacterInput{}, 30);
    AGI_EXPECT(sim.character->velocity().length() < 1.0e-4f);
    const f32 stopDistance = sim.character->position().z - zBefore;
    AGI_EXPECT(stopDistance > 0.1f && stopDistance < 0.5f * cfg.walkSpeed * cfg.walkSpeed / cfg.groundDeceleration + 0.05f);
    AGI_EXPECT(sim.airTicks == 0u);
}

void testWallsAndSliding() {
    Sim sim;
    addFloor(sim.world);
    addBox(sim.world, {0.5f, 2.0f, 10.0f}, {3.0f, 2.0f, 0.0f}); // wall face at x = 2.5
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    const f32 r = sim.character->radius();
    // Straight into the wall: stops against it and stays there.
    sim.run(moveInput({1.0f, 0.0f, 0.0f}, true), 240);
    AGI_EXPECT(near(sim.character->position().x, 2.5f - r, 0.002f));
    AGI_EXPECT(sim.character->velocity().length() < 0.01f);
    AGI_EXPECT(sim.maxPenetration < 0.002f);
    // Diagonally: slides along it at the tangential part of the speed.
    const f32 z0 = sim.character->position().z;
    sim.run(moveInput(Vec3{1.0f, 0.0f, 1.0f}.normalized()), 240);
    const CharacterConfig& cfg = sim.character->config();
    AGI_EXPECT(near(sim.character->position().x, 2.5f - r, 0.002f));
    AGI_EXPECT(near(sim.character->velocity().z, cfg.walkSpeed * 0.7071f, 0.05f));
    AGI_EXPECT(sim.character->position().z - z0 > 5.0f);
    AGI_EXPECT(sim.maxPenetration < 0.002f);
    AGI_EXPECT(sim.airTicks == 0u && sim.jumps == 0u);
}

void testCornersAndCorridor() {
    Sim sim;
    addFloor(sim.world);
    // Inside corner at (+x, +z).
    addBox(sim.world, {0.5f, 2.0f, 6.0f}, {3.0f, 2.0f, 0.0f});
    addBox(sim.world, {6.0f, 2.0f, 0.5f}, {0.0f, 2.0f, 3.0f});
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    const f32 r = sim.character->radius();
    sim.run(moveInput(Vec3{1.0f, 0.0f, 0.6f}.normalized(), true), 240);
    AGI_EXPECT(near(sim.character->position().x, 2.5f - r, 0.003f));
    AGI_EXPECT(near(sim.character->position().z, 2.5f - r, 0.003f));
    // Held in the corner: no vibration, no climbing, no jump.
    const Vec3 rest = sim.character->position();
    f32 wobble      = 0.0f;
    for (int i = 0; i < 360; ++i) {
        sim.tick(moveInput(Vec3{1.0f, 0.0f, 0.6f}.normalized(), true));
        wobble = std::max(wobble, (sim.character->position() - rest).length());
    }
    AGI_EXPECT(wobble < 5.0e-4f);
    AGI_EXPECT(sim.airTicks == 0u && sim.maxPenetration < 0.003f);
    std::cout << "corner: wobble " << wobble << " m, max penetration " << sim.maxPenetration << " m\n";

    // Outside corner: walks around the end of a wall without snagging.
    Sim around;
    addFloor(around.world);
    addBox(around.world, {2.0f, 2.0f, 0.5f}, {-2.0f, 2.0f, 3.0f}); // ends at x = 0
    around.character->teleport({0.2f, 0.0f, 0.0f}); // the axis passes 20 cm outside the end: 15 cm of the capsule clip the corner
    around.settle();
    around.run(moveInput({0.0f, 0.0f, 1.0f}), 360);
    AGI_EXPECT(around.character->position().z > 6.0f); // deflected past the corner
    AGI_EXPECT(around.maxPenetration < 0.003f && around.airTicks == 0u);

    // Corridor 6 cm wider than the capsule, entered slightly off-axis.
    Sim hall;
    addFloor(hall.world);
    const f32 halfGap = hall.character->radius() + 0.03f;
    addBox(hall.world, {1.0f, 2.0f, 6.0f}, {-(halfGap + 1.0f), 2.0f, 8.0f});
    addBox(hall.world, {1.0f, 2.0f, 6.0f}, {+(halfGap + 1.0f), 2.0f, 8.0f});
    hall.character->teleport({0.02f, 0.0f, 0.0f});
    hall.settle();
    f32 widest = 0.0f;
    for (int i = 0; i < 600 && hall.character->position().z < 13.5f; ++i) {
        hall.tick(moveInput(Vec3{0.05f, 0.0f, 1.0f}.normalized()));
        if (hall.character->position().z > 2.5f) widest = std::max(widest, std::fabs(hall.character->position().x));
    }
    AGI_EXPECT(hall.character->position().z >= 13.5f); // made it through
    AGI_EXPECT(widest < 0.03f + 0.003f);              // between the walls all the way
    AGI_EXPECT(hall.maxPenetration < 0.003f);
}

// A ramp that rises along +z from (z = start, y = 0).
void addRamp(PhysicsWorld& w, f32 angleDeg, f32 zStart, f32 length, f32 halfWidth = 2.0f) {
    const f32 a = math::radians(angleDeg);
    const math::Quat rot = math::Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, -a); // tilts +z upwards
    const f32 thick = 0.25f;
    // Top surface passes through (zStart, 0) and rises with slope tan(a).
    const Vec3 along{0.0f, std::sin(a), std::cos(a)};
    const Vec3 normal{0.0f, std::cos(a), -std::sin(a)};
    const Vec3 center = Vec3{0.0f, 0.0f, zStart} + along * (0.5f * length) - normal * thick;
    addBox(w, {halfWidth, thick, 0.5f * length}, center, rot);
}

void testSlopes() {
    const CharacterConfig defaults{};
    for (const f32 angle : {15.0f, 30.0f, 45.0f}) {
        Sim sim;
        addFloor(sim.world);
        addRamp(sim.world, angle, 2.0f, 18.0f);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        sim.run(moveInput({0.0f, 0.0f, 1.0f}), 300);
        const Vec3 p = sim.character->position();
        // On the ramp, at the height of its surface, at full horizontal speed.
        // The cap touches the ramp beside the axis, so the feet (on the axis)
        // stand r * (1 / cos(a) - 1) above the surface under them.
        const f32 a = math::radians(angle);
        const f32 expectedY = (p.z - 2.0f) * std::tan(a) + sim.character->radius() * (1.0f / std::cos(a) - 1.0f);
        AGI_EXPECT(p.z > 6.0f);
        AGI_EXPECT(sim.character->isGrounded());
        AGI_EXPECT(std::fabs(p.y - expectedY) < 0.01f);
        AGI_EXPECT(near(sim.character->relativeVelocity().length(), defaults.walkSpeed, 0.05f));
        AGI_EXPECT(sim.airTicks <= 2u);
        // Standing on a walkable slope does not slide.
        const Vec3 rest = sim.character->position();
        sim.settle(40);
        const Vec3 held = sim.character->position();
        sim.settle(240);
        AGI_EXPECT((sim.character->position() - held).length() < 1.0e-3f);
        (void)rest;
        // Back down: stays on the ground all the way (no hopping).
        sim.airTicks = 0;
        sim.run(moveInput({0.0f, 0.0f, -1.0f}), 300);
        AGI_EXPECT(sim.airTicks <= 2u);
        AGI_EXPECT(sim.character->position().z < 1.0f && near(sim.character->position().y, 0.0f, 0.01f));
        std::cout << "slope " << angle << " deg: ok\n";
    }
    for (const f32 angle : {58.0f, 75.0f}) {
        // Steeper than maxSlopeAngle (50 deg): not climbed, even running.
        Sim sim;
        addFloor(sim.world);
        addRamp(sim.world, angle, 2.0f, 18.0f);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 480);
        AGI_EXPECT(sim.maxHeight < 0.45f);
        AGI_EXPECT(sim.character->position().z < 2.6f);
        // Dropped onto it, the character slides down instead of standing.
        Sim drop;
        addFloor(drop.world);
        addRamp(drop.world, angle, 2.0f, 18.0f);
        drop.character->teleport({0.0f, 2.0f * std::tan(math::radians(angle)) + 1.0f, 4.0f}); // 1 m above the surface
        drop.run(CharacterInput{}, 480);
        AGI_EXPECT(drop.character->isGrounded() && near(drop.character->position().y, 0.0f, 0.02f));
        AGI_EXPECT(drop.character->position().z < 2.6f);
    }
}

// Flight of `count` steps rising along +z, the first riser at z = start.
void addStairs(PhysicsWorld& w, f32 rise, f32 run, int count, f32 zStart, f32 halfWidth = 1.5f) {
    for (int i = 0; i < count; ++i) {
        const f32 top = rise * static_cast<f32>(i + 1);
        addBox(w, {halfWidth, 0.5f * top, 0.5f * run}, {0.0f, 0.5f * top, zStart + run * (static_cast<f32>(i) + 0.5f)});
    }
    // Landing at the top.
    const f32 top = rise * static_cast<f32>(count);
    addBox(w, {halfWidth, 0.5f * top, 10.0f}, {0.0f, 0.5f * top, zStart + run * static_cast<f32>(count) + 10.0f});
}

void testStairs() {
    for (const f32 rise : {0.12f, 0.20f, 0.28f}) {
        for (const f32 speedScale : {1.0f, 0.15f}) { // walking and creeping: both must climb
            Sim sim;
            addFloor(sim.world);
            addStairs(sim.world, rise, 0.35f, 8, 2.0f);
            sim.character->teleport({0.0f, 0.0f, 0.0f});
            sim.settle();
            const f32 top = rise * 8.0f;
            sim.run(moveInput({0.0f, 0.0f, speedScale}), speedScale < 0.5f ? 1800 : 400);
            AGI_EXPECT(near(sim.character->position().y, top, 0.01f));
            AGI_EXPECT(sim.character->position().z > 2.0f + 0.35f * 8.0f);
            AGI_EXPECT(sim.character->isGrounded());
            AGI_EXPECT(sim.maxHeight < top + 0.05f); // climbs, does not hop
            AGI_EXPECT(sim.maxPenetration < 0.004f);
            if (speedScale == 1.0f) {
                // Down again: stays on the steps.
                sim.airTicks = 0;
                sim.run(moveInput({0.0f, 0.0f, -1.0f}), 400);
                AGI_EXPECT(near(sim.character->position().y, 0.0f, 0.01f));
                AGI_EXPECT(sim.airTicks <= 6u);
                std::cout << "stairs rise " << rise << ": air ticks going down " << sim.airTicks << '\n';
            }
        }
    }
    // A riser taller than stepHeight (0.30) is a wall.
    Sim tall;
    addFloor(tall.world);
    addStairs(tall.world, 0.45f, 0.5f, 3, 2.0f);
    tall.character->teleport({0.0f, 0.0f, 0.0f});
    tall.settle();
    tall.run(moveInput({0.0f, 0.0f, 1.0f}, true), 360);
    AGI_EXPECT(tall.maxHeight < 0.2f);
    AGI_EXPECT(tall.character->position().z < 2.0f);
    // ... but it can be jumped onto.
    CharacterInput jump = moveInput({0.0f, 0.0f, 1.0f});
    jump.jumpPressed    = true;
    jump.jumpHeld       = true;
    tall.tick(jump);
    jump.jumpPressed = false;
    tall.run(jump, 120);
    AGI_EXPECT(tall.character->position().y > 0.44f && tall.character->isGrounded());
}

void testJump() {
    Sim sim;
    addFloor(sim.world);
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    const CharacterConfig& cfg = sim.character->config();
    CharacterInput in{};
    in.jumpPressed = true;
    in.jumpHeld    = true;
    sim.maxHeight  = 0.0f;
    sim.landings   = 0;
    sim.tick(in);
    AGI_EXPECT(sim.character->events().jumped && !sim.character->isGrounded());
    AGI_EXPECT(sim.character->moveState() == CharacterMoveState::Jumping);
    in.jumpPressed = false;
    int ticks = 1;
    while (!sim.character->isGrounded() && ticks < 600) {
        sim.tick(in);
        ++ticks;
    }
    // The apex is the configured height and the flight time is 2 * sqrt(2h / g).
    const f32 g = sim.world.config().gravity.length() * cfg.gravityScale;
    AGI_EXPECT(near(sim.maxHeight, cfg.jumpHeight, 0.02f));
    AGI_EXPECT(near(static_cast<f32>(ticks) * kDt, 2.0f * std::sqrt(2.0f * cfg.jumpHeight / g), 0.03f));
    AGI_EXPECT(sim.landings == 1u && sim.character->events().landed);
    AGI_EXPECT(near(sim.character->events().landingSpeed, std::sqrt(2.0f * g * cfg.jumpHeight), 0.25f));
    AGI_EXPECT(near(sim.character->position().y, 0.0f, 0.002f));
    std::cout << "jump: apex " << sim.maxHeight << " m in " << ticks << " ticks\n";

    // Released early: a lower jump.
    sim.settle(10);
    sim.maxHeight = 0.0f;
    in.jumpPressed = true;
    sim.tick(in);
    in.jumpPressed = false;
    in.jumpHeld    = false;
    sim.run(in, 200);
    AGI_EXPECT(sim.maxHeight < 0.75f * cfg.jumpHeight && sim.maxHeight > 0.2f);

    // Buffered: pressed shortly before landing, it jumps on touchdown.
    sim.settle(10);
    in.jumpPressed = true;
    in.jumpHeld    = true;
    sim.tick(in);
    in.jumpPressed = false;
    sim.jumps = 0;
    bool pressed = false;
    for (int i = 0; i < 300; ++i) {
        const bool falling = sim.character->velocity().y < 0.0f && sim.character->position().y < 0.12f;
        CharacterInput step = in;
        if (falling && !pressed) {
            step.jumpPressed = true; // about 3 ticks before the ground
            pressed          = true;
        }
        sim.tick(step);
        if (sim.jumps > 0u) break;
    }
    AGI_EXPECT(pressed && sim.jumps == 1u);

    // Held jump does not repeat: one press, one jump.
    sim.run(in, 400);
    AGI_EXPECT(sim.jumps == 1u);

    // Ceiling: the head stops at it and the character comes back down.
    Sim low;
    addFloor(low.world);
    addBox(low.world, {3.0f, 0.25f, 3.0f}, {0.0f, 2.3f + 0.25f, 0.0f}); // underside at 2.3: 0.5 above the head
    low.character->teleport({0.0f, 0.0f, 0.0f});
    low.settle();
    CharacterInput up{};
    up.jumpPressed = true;
    up.jumpHeld    = true;
    low.tick(up);
    up.jumpPressed = false;
    low.run(up, 200);
    AGI_EXPECT(low.maxHeight < 0.5f + 0.005f && low.maxHeight > 0.45f);
    AGI_EXPECT(low.character->isGrounded() && low.maxPenetration < 0.003f);
}

void testCoyoteAndLedge() {
    Sim sim;
    addBox(sim.world, {5.0f, 0.5f, 5.0f}, {0.0f, 4.5f, 0.0f}); // platform top at y = 5, edge at z = 5
    addFloor(sim.world);
    sim.character->teleport({0.0f, 5.0f, 3.0f});
    sim.settle();
    AGI_EXPECT(near(sim.character->position().y, 5.0f, 0.002f));
    // Walks off the edge: leaves the ground without being pulled around the rim.
    bool left = false;
    int ticksAfter = 0;
    f32 yAtLeave = 0.0f;
    for (int i = 0; i < 240 && ticksAfter < 3; ++i) {
        sim.tick(moveInput({0.0f, 0.0f, 1.0f}));
        if (!left && sim.character->events().leftGround) {
            left     = true;
            yAtLeave = sim.character->position().y;
        }
        if (left) ++ticksAfter;
    }
    AGI_EXPECT(left);
    AGI_EXPECT(yAtLeave > 5.0f - 0.03f); // still at ledge height when it lets go
    // Coyote time: a jump just after leaving still works.
    CharacterInput in = moveInput({0.0f, 0.0f, 1.0f});
    in.jumpPressed    = true;
    in.jumpHeld       = true;
    sim.tick(in);
    AGI_EXPECT(sim.character->events().jumped);
    in.jumpPressed = false;
    sim.maxHeight  = 0.0f;
    sim.run(in, 60);
    AGI_EXPECT(sim.maxHeight > 5.0f + 0.8f);
    // Later it does not: no jumping in mid-air.
    sim.jumps = 0;
    in.jumpPressed = true;
    sim.tick(in);
    AGI_EXPECT(sim.jumps == 0u);
    in.jumpPressed = false;
    sim.run(in, 400);
    AGI_EXPECT(sim.character->isGrounded() && near(sim.character->position().y, 0.0f, 0.002f));
}

// Rims are where a capsule misbehaves: hanging on an edge, creeping up it
// while pushed, or being pulled around it. Every case must end at rest on a
// real surface.
void testLedgesAndRims() {
    const CharacterConfig defaults{};
    for (const f32 ledge : {0.5f, 0.8f, 1.0f, 1.3f, 1.6f, 2.2f}) {
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {3.0f, 0.5f * ledge, 12.0f}, {0.0f, 0.5f * ledge, 15.0f}); // top at `ledge`, front face at z = 3
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        // Pushing into it without jumping never climbs it.
        sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 240);
        AGI_EXPECT(sim.maxHeight < 0.02f && sim.airTicks == 0u);
        AGI_EXPECT(near(sim.character->position().z, 3.0f - sim.character->radius(), 0.003f));
        // Run-up and jump at it, holding forward the whole time.
        sim.run(moveInput({0.0f, 0.0f, -1.0f}), 90);
        bool jumped = false;
        for (int i = 0; i < 360; ++i) {
            CharacterInput in = moveInput({0.0f, 0.0f, 1.0f});
            in.jumpHeld = true;
            if (!jumped && sim.character->position().z > 1.9f) {
                in.jumpPressed = true;
                jumped         = true;
            }
            sim.tick(in);
        }
        // Then let go: it must be standing somewhere, still, in two seconds.
        sim.run(CharacterInput{}, 120);
        const Vec3 rest = sim.character->position();
        f32 drift       = 0.0f;
        for (int i = 0; i < 120; ++i) {
            sim.tick(CharacterInput{});
            drift = std::max(drift, (sim.character->position() - rest).length());
        }
        const bool onTop = near(rest.y, ledge, 0.01f);
        AGI_EXPECT(jumped && sim.character->isGrounded() && drift < 1.0e-3f);
        AGI_EXPECT(onTop || near(rest.y, 0.0f, 0.01f)); // on the ledge or on the floor, nothing in between
        // The jump clears 1.15 m: lower ledges are reached, taller ones are not.
        if (ledge <= defaults.jumpHeight - 0.1f) AGI_EXPECT(onTop);
        if (ledge >= defaults.jumpHeight + 0.4f) AGI_EXPECT(!onTop);
        AGI_EXPECT(sim.maxPenetration < 0.004f);
        std::cout << "ledge " << ledge << " m: ends " << (onTop ? "on top" : "on the floor") << '\n';
    }
    // Placed with the axis beyond a tall edge: slides off and lands below.
    {
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {3.0f, 1.5f, 3.0f}, {0.0f, 1.5f, 0.0f}); // top at 3, edge at z = 3
        sim.character->teleport({0.0f, 3.0f, 3.0f + 0.2f});
        sim.run(CharacterInput{}, 360);
        AGI_EXPECT(sim.character->isGrounded() && near(sim.character->position().y, 0.0f, 0.005f));
        AGI_EXPECT(sim.character->position().z > 3.0f + sim.character->radius() - 0.01f);
        // With the axis over the surface it stands, however close to the edge.
        Sim on;
        addFloor(on.world);
        addBox(on.world, {3.0f, 1.5f, 3.0f}, {0.0f, 1.5f, 0.0f});
        on.character->teleport({0.0f, 3.0f, 3.0f - 0.03f});
        on.run(CharacterInput{}, 360);
        AGI_EXPECT(on.character->isGrounded() && near(on.character->position().y, 3.0f, 0.005f));
    }
    // A beam narrower than the capsule: walked along its whole length.
    {
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {0.12f, 1.0f, 6.0f}, {0.0f, 1.0f, 6.0f}); // 24 cm wide, top at y = 2
        sim.character->teleport({0.0f, 2.0f, 0.5f});
        sim.settle();
        sim.airTicks = 0;
        sim.run(moveInput({0.0f, 0.0f, 1.0f}), 240);
        AGI_EXPECT(sim.airTicks == 0u && near(sim.character->position().y, 2.0f, 0.005f));
        AGI_EXPECT(sim.character->position().z > 8.0f);
    }
    // A low curb (10 cm) and a thin low wall are walked over, not jumped.
    {
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {2.0f, 0.05f, 1.0f}, {0.0f, 0.05f, 3.0f});
        addBox(sim.world, {2.0f, 0.12f, 0.05f}, {0.0f, 0.12f, 6.0f});
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        sim.airTicks = 0;
        sim.run(moveInput({0.0f, 0.0f, 1.0f}), 240);
        AGI_EXPECT(sim.character->position().z > 8.0f && near(sim.character->position().y, 0.0f, 0.005f));
        AGI_EXPECT(sim.maxHeight < 0.26f && sim.airTicks <= 4u);
    }
}

// v0.5.3: an obstacle about as tall as the capsule radius (a low crate) is
// touched by the side of the lower cap when the character leans on it. The
// ground probe met that rim before the floor and, the rim being too tall to
// step on, reported no ground at all: the character stood on the floor "in
// the air" (no jump, air control) until it walked away from the obstacle.
void testLeaningOnLowObstacleStaysGrounded() {
    for (const f32 height : {0.34f, 0.37f, 0.40f, 0.44f, 0.50f}) { // taller than a step (0.30 m)
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {0.45f, 0.5f * height, 0.20f}, {0.0f, 0.5f * height, 2.0f}); // across the way north
        sim.character->teleport({0.0f, 0.02f, 0.0f});
        sim.settle();
        sim.airTicks = 0;
        sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 240); // run into it and keep pushing
        sim.settle(120);                                   // then just stand there
        AGI_EXPECT(sim.airTicks == 0u);
        AGI_EXPECT(sim.character->isGrounded() && near(sim.character->position().y, 0.0f, 0.002f));
        AGI_EXPECT(sim.character->position().z < 2.0f - 0.20f - sim.character->radius() + 0.01f); // taller than a step: still in the way
        CharacterInput jump{};
        jump.jumpPressed = true;
        jump.jumpHeld    = true;
        sim.jumps        = 0;
        sim.tick(jump);
        AGI_EXPECT(sim.jumps == 1u); // the ground is there to jump from
        AGI_EXPECT(!sim.everCrushed && sim.maxPenetration < 0.005f);
    }

    // Wedged between two low obstacles that meet at an angle.
    Sim sim;
    addFloor(sim.world);
    addBox(sim.world, {1.0f, 0.185f, 0.20f}, {-0.9f, 0.185f, 2.0f}, math::Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, math::radians(35.0f)));
    addBox(sim.world, {1.0f, 0.185f, 0.20f}, {0.9f, 0.185f, 2.0f}, math::Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, math::radians(-35.0f)));
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.settle();
    sim.airTicks = 0;
    sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 240);
    sim.settle(120);
    AGI_EXPECT(sim.airTicks == 0u);
    AGI_EXPECT(sim.character->isGrounded() && near(sim.character->position().y, 0.0f, 0.002f));

    // What must not change: the rim of a ledge over a drop is still not ground.
    Sim ledge;
    addBox(ledge.world, {2.0f, 0.5f, 2.0f}, {0.0f, 1.5f, 0.0f}); // a block with its top at y = 2
    addBox(ledge.world, {40.0f, 0.5f, 40.0f}, {0.0f, -0.5f, 0.0f});
    ledge.character->teleport({0.0f, 2.02f, 2.0f + 0.30f}); // the axis 0.30 m outside the edge: hanging on the rim
    ledge.run(CharacterInput{}, 240);
    AGI_EXPECT(ledge.character->isGrounded() && near(ledge.character->position().y, 0.0f, 0.01f)); // slid off and fell to the floor
}
void testCrouchUnderObstacle() {
    Sim sim;
    addFloor(sim.world);
    // A beam whose underside is 1.3 m above the floor, from z = 2 to z = 5.
    addBox(sim.world, {2.0f, 0.5f, 1.5f}, {0.0f, 1.3f + 0.5f, 3.5f});
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    // Standing (1.8 m): blocked.
    sim.run(moveInput({0.0f, 0.0f, 1.0f}), 240);
    AGI_EXPECT(sim.character->position().z < 2.0f);
    // Crouched (1.1 m): passes under.
    sim.run(moveInput({0.0f, 0.0f, 1.0f}, false, true), 120);
    AGI_EXPECT(sim.character->position().z > 2.5f && sim.character->position().z < 5.0f);
    AGI_EXPECT(sim.character->isCrouching());
    // Crouch released under the beam: stays crouched, nothing is pushed through.
    sim.run(CharacterInput{}, 60);
    AGI_EXPECT(sim.character->isCrouching());
    AGI_EXPECT(near(sim.character->height(), sim.character->config().crouchingHeight, 1.0e-5f));
    // Out the other side: stands up by itself.
    sim.run(moveInput({0.0f, 0.0f, 1.0f}), 300);
    AGI_EXPECT(sim.character->position().z > 5.5f);
    AGI_EXPECT(!sim.character->isCrouching());
    AGI_EXPECT(sim.maxPenetration < 0.003f && !sim.everCrushed);
}

void testMovingPlatforms() {
    // Horizontal shuttle.
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle plat = addBox(sim.world, {2.0f, 0.25f, 2.0f}, {0.0f, 0.75f, 0.0f}, math::Quat::identity(), BodyType::Kinematic);
        sim.character->teleport({0.5f, 1.0f, -0.3f});
        f32 time = 0.0f;
        f32 worstOffset = 0.0f;
        Vec3 reference{}; // offset once the landing slide has stopped
        for (int i = 0; i < 1200; ++i) {
            time += kDt;
            sim.world.getBodyMut(plat)->linearVelocity = {3.0f * std::cos(0.9f * time), 0.0f, 1.5f * std::sin(0.7f * time)};
            sim.tick(CharacterInput{});
            const Vec3 rel = sim.character->position() - sim.world.getBody(plat)->position;
            if (i == 60) reference = rel;
            if (i > 60) worstOffset = std::max(worstOffset, (rel - reference).length());
        }
        AGI_EXPECT(sim.character->isGrounded() && sim.character->groundBody() == plat);
        AGI_EXPECT(worstOffset < 0.005f); // carried without sliding
        AGI_EXPECT(sim.character->relativeVelocity().length() < 1.0e-3f);
        std::cout << "shuttle: worst offset " << worstOffset << " m over 10 s\n";
        // Jumping keeps the platform's momentum: it lands back on it.
        CharacterInput in{};
        in.jumpPressed = true;
        in.jumpHeld    = true;
        sim.world.getBodyMut(plat)->linearVelocity = {2.5f, 0.0f, 0.0f};
        sim.tick(in);
        in.jumpPressed = false;
        for (int i = 0; i < 200; ++i) {
            sim.world.getBodyMut(plat)->linearVelocity = {2.5f, 0.0f, 0.0f};
            sim.tick(in);
        }
        AGI_EXPECT(sim.character->isGrounded() && sim.character->groundBody() == plat);
    }
    // Standing on the rim of a low moving platform (axis just outside it,
    // floor one step below): carried the same way, without rolling off.
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle plat = addBox(sim.world, {2.0f, 0.125f, 2.0f}, {0.0f, 0.125f, 0.0f}, math::Quat::identity(), BodyType::Kinematic);
        sim.character->teleport({-2.0f - 0.15f, 0.3f, 0.0f}); // 15 cm outside the -x edge
        sim.settle(60);
        AGI_EXPECT(sim.character->isGrounded() && sim.character->groundBody() == plat);
        const Vec3 offset = sim.character->position() - sim.world.getBody(plat)->position;
        f32 time = 0.0f, worst = 0.0f;
        sim.airTicks = 0;
        for (int i = 0; i < 960; ++i) {
            time += kDt;
            sim.world.getBodyMut(plat)->linearVelocity = {3.0f * std::sin(1.3f * time), 0.0f, 0.0f};
            sim.tick(CharacterInput{});
            worst = std::max(worst, ((sim.character->position() - sim.world.getBody(plat)->position) - offset).length());
        }
        AGI_EXPECT(worst < 0.005f && sim.airTicks == 0u);
        std::cout << "rim of a moving platform: worst slip " << worst << " m\n";
    }
    // Elevator: up and down faster than gravity would let a body follow.
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle lift = addBox(sim.world, {2.0f, 0.25f, 2.0f}, {0.0f, 0.75f, 0.0f}, math::Quat::identity(), BodyType::Kinematic);
        sim.character->teleport({0.0f, 1.0f, 0.0f});
        sim.settle();
        f32 time = 0.0f;
        f32 worstGap = 0.0f;
        sim.airTicks = 0;
        for (int i = 0; i < 1200; ++i) {
            time += kDt;
            sim.world.getBodyMut(lift)->linearVelocity = {0.0f, 4.0f * std::sin(1.6f * time), 0.0f};
            sim.tick(moveInput(Vec3{std::sin(time), 0.0f, std::cos(time)} * 0.2f)); // a 0.9 m circle on the 4 m lift
            const f32 top = sim.world.getBody(lift)->position.y + 0.25f;
            worstGap = std::max(worstGap, std::fabs(sim.character->position().y - top));
        }
        AGI_EXPECT(sim.airTicks == 0u);
        AGI_EXPECT(worstGap < 0.004f);
        std::cout << "elevator: worst gap " << worstGap << " m\n";
    }
    // Turntable: the character turns with it and does not drift outwards.
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle disk = addBox(sim.world, {4.0f, 0.25f, 4.0f}, {0.0f, 0.75f, 0.0f}, math::Quat::identity(), BodyType::Kinematic);
        sim.character->teleport({2.5f, 1.0f, 0.0f});
        sim.settle();
        f32 yaw = 0.0f;
        for (int i = 0; i < 1200; ++i) {
            sim.world.getBodyMut(disk)->angularVelocity = {0.0f, 1.2f, 0.0f};
            sim.tick(CharacterInput{});
            yaw += sim.character->groundYawDelta();
        }
        const Vec3 p = sim.character->position();
        AGI_EXPECT(near(std::sqrt(p.x * p.x + p.z * p.z), 2.5f, 0.01f)); // same radius after 12 rad
        AGI_EXPECT(near(yaw, 1.2f * 10.0f, 0.02f));
        AGI_EXPECT(sim.character->isGrounded());
    }
    // A kinematic pusher shoves the character sideways; pinned against a
    // wall it reports the crush and nothing explodes.
    {
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {0.5f, 2.0f, 4.0f}, {4.0f, 2.0f, 0.0f}); // wall at x = 3.5
        const BodyHandle pusher = addBox(sim.world, {0.5f, 1.0f, 2.0f}, {-3.0f, 1.05f, 0.0f}, math::Quat::identity(), BodyType::Kinematic);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        bool pushed = false;
        for (int i = 0; i < 600; ++i) {
            const f32 x = sim.world.getBody(pusher)->position.x;
            sim.world.getBodyMut(pusher)->linearVelocity = {x < 3.2f ? 2.0f : 0.0f, 0.0f, 0.0f};
            sim.tick(CharacterInput{});
            if (i == 200) pushed = sim.character->position().x > 0.5f;
        }
        AGI_EXPECT(pushed);
        AGI_EXPECT(sim.everCrushed);
        const Vec3 p = sim.character->position();
        AGI_EXPECT(std::isfinite(p.x + p.y + p.z) && std::fabs(p.x) < 6.0f && p.y > -0.5f && p.y < 3.0f);
    }
}

void testDynamicBodies() {
    // A light crate is pushed along; a heavy one holds the character back.
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle light = addBox(sim.world, {0.2f, 0.2f, 0.2f}, {0.0f, 0.2f, 1.5f}, math::Quat::identity(), BodyType::Dynamic);  // 42 kg
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        sim.run(moveInput({0.0f, 0.0f, 1.0f}), 360);
        const RigidBody* crate = sim.world.getBody(light);
        AGI_EXPECT(crate->position.z > 6.0f);                                // moved a long way
        AGI_EXPECT(sim.character->position().z > 5.0f);                      // and the character with it
        AGI_EXPECT(crate->position.z > sim.character->position().z);         // never walked through
        AGI_EXPECT(crate->linearVelocity.length() < 12.0f);
    }
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle heavy = addBox(sim.world, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 2.5f}, math::Quat::identity(), BodyType::Dynamic); // 5.2 t
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 360);
        const RigidBody* crate = sim.world.getBody(heavy);
        AGI_EXPECT(crate->position.z < 2.6f);                                 // friction beats the push
        AGI_EXPECT(sim.character->position().z < 1.5f - sim.character->radius() + 0.03f);
        AGI_EXPECT(crate->linearVelocity.length() < 1.0f);
    }
    // Standing and walking on a crate, then jumping off it.
    {
        Sim sim;
        addFloor(sim.world);
        const BodyHandle crate = addBox(sim.world, {1.0f, 0.4f, 1.0f}, {0.0f, 0.4f, 0.0f}, math::Quat::identity(), BodyType::Dynamic);
        sim.character->teleport({0.0f, 0.85f, 0.0f});
        sim.settle(120);
        AGI_EXPECT(sim.character->isGrounded() && sim.character->groundBody() == crate);
        AGI_EXPECT(near(sim.character->position().y, 0.8f, 0.01f));
        sim.airTicks = 0;
        sim.run(moveInput({0.0f, 0.0f, 0.4f}), 60);
        AGI_EXPECT(sim.airTicks == 0u);
        AGI_EXPECT(sim.world.getBody(crate)->position.y > 0.39f); // the weight does not sink it
        CharacterInput in{};
        in.jumpPressed = true;
        in.jumpHeld    = true;
        sim.tick(in);
        in.jumpPressed = false;
        sim.run(in, 200);
        AGI_EXPECT(sim.character->isGrounded());
        AGI_EXPECT(sim.world.getBody(crate)->linearVelocity.length() < 5.0f);
    }
    // Things thrown at or dropped on the character do not pass through it.
    {
        Sim sim;
        addFloor(sim.world);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        const BodyHandle ball = sim.world.createBody(BodyType::Dynamic, Collider::makeSphere(0.25f), PhysicsMaterial::wood(), {0.0f, 1.0f, 4.0f});
        sim.world.getBodyMut(ball)->linearVelocity = {0.0f, 1.5f, -12.0f};
        const BodyHandle crate = addBox(sim.world, {0.3f, 0.3f, 0.3f}, {0.05f, 4.0f, 0.02f}, math::Quat::identity(), BodyType::Dynamic);
        f32 deepest = 0.0f;
        bool ballPassed = false;
        for (int i = 0; i < 480; ++i) {
            sim.tick(CharacterInput{});
            const Capsule c = sim.character->capsule();
            for (const BodyHandle h : {ball, crate}) {
                const RigidBody* b = sim.world.getBody(h);
                deepest = std::max(deepest, c.radius - SpatialQuery::closestSegmentBody(*b, c.pointA, c.pointB).distance);
            }
            if (i < 60) ballPassed |= sim.world.getBody(ball)->position.z < -0.5f;
        }
        AGI_EXPECT(!ballPassed);       // bounced off instead of flying through
        AGI_EXPECT(deepest < 0.12f);   // never deep inside the capsule
        AGI_EXPECT(sim.character->position().length() < 0.05f); // the character is not knocked about
        std::cout << "dynamic vs character: deepest overlap " << deepest << " m\n";
    }
    // A crate squeezed between the walking character and a wall stays calm.
    {
        Sim sim;
        addFloor(sim.world);
        addBox(sim.world, {4.0f, 2.0f, 0.5f}, {0.0f, 2.0f, 3.0f}); // wall at z = 2.5
        const BodyHandle crate = addBox(sim.world, {0.3f, 0.3f, 0.3f}, {0.0f, 0.3f, 1.2f}, math::Quat::identity(), BodyType::Dynamic);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle();
        f32 fastest = 0.0f;
        for (int i = 0; i < 600; ++i) {
            sim.tick(moveInput({0.0f, 0.0f, 1.0f}, true));
            fastest = std::max(fastest, sim.world.getBody(crate)->linearVelocity.length());
        }
        AGI_EXPECT(fastest < 12.0f);
        AGI_EXPECT(sim.world.getBody(crate)->position.z < 2.5f);
        AGI_EXPECT(sim.character->position().z < 2.5f - 0.6f - sim.character->radius() + 0.08f);
        AGI_EXPECT(sim.maxPenetration < 0.003f);
    }
}

void testExternalInfluences() {
    Sim sim;
    addFloor(sim.world);
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    const f32 mass = sim.character->config().mass;
    // Impulse: lifts off with impulse / mass.
    sim.character->addImpulse({0.0f, 6.0f * mass, 0.0f});
    sim.tick(CharacterInput{});
    AGI_EXPECT(!sim.character->isGrounded());
    AGI_EXPECT(near(sim.character->velocity().y, 6.0f, 0.2f));
    sim.run(CharacterInput{}, 300);
    AGI_EXPECT(sim.character->isGrounded());
    // A horizontal shove on the ground moves it and ground friction stops it.
    sim.character->addVelocity({5.0f, 0.0f, 0.0f});
    sim.tick(CharacterInput{});
    AGI_EXPECT(sim.character->isGrounded() && sim.character->velocity().x > 4.0f);
    sim.run(CharacterInput{}, 60);
    AGI_EXPECT(sim.character->velocity().length() < 1.0e-3f && sim.character->position().x > 0.1f);
    // A force weaker than the weight does not lift; a stronger one does.
    const f32 weight = mass * sim.character->gravity().length();
    for (int i = 0; i < 60; ++i) {
        sim.character->addForce({0.0f, 0.8f * weight, 0.0f});
        sim.tick(CharacterInput{});
    }
    AGI_EXPECT(sim.character->isGrounded());
    for (int i = 0; i < 60; ++i) {
        sim.character->addForce({0.0f, 1.5f * weight, 0.0f});
        sim.tick(CharacterInput{});
    }
    AGI_EXPECT(!sim.character->isGrounded() && sim.character->position().y > 0.3f);
    // Levitation: no gravity, the velocity is kept.
    sim.character->setGravityOverride({0.0f, 0.0f, 0.0f});
    sim.character->setVelocity({0.0f, 0.5f, 0.0f});
    const f32 y0 = sim.character->position().y;
    sim.run(CharacterInput{}, 120);
    AGI_EXPECT(near(sim.character->position().y - y0, 0.5f, 0.02f));
    AGI_EXPECT(near(sim.character->velocity().y, 0.5f, 1.0e-3f));
    // A sideways field accelerates it sideways while it falls.
    sim.character->setGravityOverride({3.0f, -9.81f, 0.0f});
    sim.character->setVelocity({0.0f, 0.0f, 0.0f});
    sim.run(CharacterInput{}, 30);
    AGI_EXPECT(sim.character->velocity().x > 0.5f && sim.character->velocity().y < -1.0f);
    sim.character->clearGravityOverride();
    sim.run(CharacterInput{}, 600);
    AGI_EXPECT(sim.character->isGrounded());

    // Reversed gravity with the up direction reversed: it stands on the ceiling.
    Sim flip;
    addBox(flip.world, {10.0f, 0.5f, 10.0f}, {0.0f, 6.5f, 0.0f}); // underside at y = 6
    addFloor(flip.world);
    flip.character->teleport({0.0f, 3.0f, 0.0f});
    flip.character->setGravityOverride({0.0f, 9.81f, 0.0f});
    flip.character->setUpDirection({0.0f, -1.0f, 0.0f});
    flip.run(CharacterInput{}, 480);
    AGI_EXPECT(flip.character->isGrounded());
    AGI_EXPECT(near(flip.character->position().y, 6.0f, 0.005f)); // feet on the underside
    flip.run(moveInput({1.0f, 0.0f, 0.0f}), 120);
    AGI_EXPECT(flip.character->isGrounded() && flip.character->position().x > 3.0f);
    AGI_EXPECT(flip.maxPenetration < 0.003f);
}

void testTeleportAndRecovery() {
    Sim sim;
    addFloor(sim.world);
    addBox(sim.world, {2.0f, 2.0f, 2.0f}, {8.0f, 2.0f, 0.0f});
    sim.character->teleport({0.0f, 0.0f, 0.0f});
    sim.settle();
    sim.run(moveInput({0.0f, 0.0f, 1.0f}, true), 60);
    // Respawn in the air while running: velocity cleared, lands under the point.
    sim.character->teleport({-5.0f, 3.0f, -5.0f});
    sim.tick(CharacterInput{});
    AGI_EXPECT(sim.character->events().teleported);
    AGI_EXPECT(std::fabs(sim.character->velocity().x) + std::fabs(sim.character->velocity().z) < 1.0e-4f);
    sim.run(CharacterInput{}, 300);
    AGI_EXPECT(sim.character->isGrounded());
    AGI_EXPECT(near(sim.character->position().x, -5.0f, 1.0e-3f) && near(sim.character->position().z, -5.0f, 1.0e-3f));
    AGI_EXPECT(near(sim.character->position().y, 0.0f, 0.002f));
    // Teleported into a wall and into the floor: pushed out, not stuck, not launched.
    sim.character->teleport({6.1f, 0.5f, 0.0f}); // 10 cm inside the block's side
    sim.run(CharacterInput{}, 120);
    AGI_EXPECT(sim.staticPenetration() < 0.002f);
    AGI_EXPECT(sim.character->isGrounded() && sim.character->velocity().length() < 0.01f);
    sim.character->teleport({0.0f, -0.2f, 0.0f}); // feet under the floor
    sim.run(CharacterInput{}, 120);
    AGI_EXPECT(sim.staticPenetration() < 0.002f && sim.character->isGrounded());
    AGI_EXPECT(near(sim.character->position().y, 0.0f, 0.005f));
    sim.character->teleport({8.0f, 1.5f, 0.0f}); // axis inside the block
    sim.run(CharacterInput{}, 240);
    AGI_EXPECT(sim.staticPenetration() < 0.002f && sim.character->isGrounded());
    // Moves normally afterwards.
    const Vec3 before = sim.character->position();
    sim.run(moveInput({0.0f, 0.0f, 1.0f}), 60);
    AGI_EXPECT((sim.character->position() - before).length() > 1.0f);

    // Fast motion does not tunnel through a thin wall.
    Sim fast;
    addFloor(fast.world);
    addBox(fast.world, {5.0f, 3.0f, 0.03f}, {0.0f, 3.0f, 4.0f}); // 6 cm thick
    fast.character->teleport({0.0f, 0.0f, 0.0f});
    fast.settle();
    fast.character->setVelocity({0.0f, 0.5f, 90.0f});
    fast.run(CharacterInput{}, 120);
    AGI_EXPECT(fast.character->position().z < 4.0f);
    AGI_EXPECT(fast.maxPenetration < 0.003f);
}

void testDeterminismAndTickRate() {
    // The same inputs give the same state, bit for bit.
    auto script = [](Sim& sim) {
        addFloor(sim.world);
        addStairs(sim.world, 0.2f, 0.35f, 5, 3.0f);
        addBox(sim.world, {0.3f, 0.3f, 0.3f}, {1.0f, 0.3f, 1.5f}, math::Quat::identity(), BodyType::Dynamic);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        const f32 seconds = 6.0f;
        const int ticks   = static_cast<int>(std::lround(seconds / sim.dt));
        for (int i = 0; i < ticks; ++i) {
            const f32 t = static_cast<f32>(i) * sim.dt;
            CharacterInput in = moveInput(Vec3{std::sin(0.7f * t), 0.0f, 1.0f}.normalized(), t > 2.0f && t < 3.0f, t > 4.0f && t < 4.5f);
            const int period  = static_cast<int>(std::lround(1.5f / sim.dt));
            in.jumpPressed    = (i % period) == period / 2;
            in.jumpHeld       = true;
            sim.tick(in);
        }
    };
    Sim a, b;
    script(a);
    script(b);
    const Vec3 pa = a.character->position(), pb = b.character->position();
    AGI_EXPECT(std::memcmp(&pa, &pb, sizeof(Vec3)) == 0);
    const Vec3 va = a.character->velocity(), vb = b.character->velocity();
    AGI_EXPECT(std::memcmp(&va, &vb, sizeof(Vec3)) == 0);

    // The simulation always runs on the fixed tick, so the render rate cannot
    // change it. Changing the tick itself barely changes the motion either:
    // jump height and walked distance at 60, 120 and 240 Hz agree.
    f32 apex[3]{}, walked[3]{};
    const f32 rates[3] = {60.0f, 120.0f, 240.0f};
    for (int k = 0; k < 3; ++k) {
        Sim sim;
        sim.dt = 1.0f / rates[k];
        sim.world.config().fixedDeltaTime = sim.dt;
        addFloor(sim.world);
        sim.character->teleport({0.0f, 0.0f, 0.0f});
        sim.settle(static_cast<int>(rates[k]));
        CharacterInput in = moveInput({0.0f, 0.0f, 1.0f});
        in.jumpPressed    = true;
        in.jumpHeld       = true;
        sim.maxHeight     = 0.0f;
        sim.tick(in);
        in.jumpPressed = false;
        sim.run(in, static_cast<int>(2.0f * rates[k]) - 1);
        apex[k]   = sim.maxHeight;
        walked[k] = sim.character->position().z;
    }
    std::cout << "tick rate: apex " << apex[0] << " / " << apex[1] << " / " << apex[2] << " m, walked " << walked[0] << " / "
              << walked[1] << " / " << walked[2] << " m\n";
    AGI_EXPECT(near(apex[0], apex[1], 0.02f) && near(apex[2], apex[1], 0.02f));
    AGI_EXPECT(near(walked[0], walked[1], 0.12f) && near(walked[2], walked[1], 0.12f));
}

void testLifetime() {
    // The world is cleared, bodies under the feet vanish and the controller
    // is destroyed before or after its proxies: stale handles everywhere.
    PhysicsWorld world{};
    addFloor(world);
    const usize baseBodies = world.bodyCount();
    {
        CharacterController c{world};
        c.teleport({0.0f, 0.0f, 0.0f});
        for (int i = 0; i < 30; ++i) { c.update(CharacterInput{}, kDt); world.stepFixed(kDt); }
        AGI_EXPECT(world.bodyCount() == baseBodies + 4u); // the proxy spheres
        // No query of the character ever reports its own proxies.
        std::vector<BodyHandle> hits;
        world.overlapCapsule(c.capsule(), hits, c.queryFilter());
        for (const BodyHandle h : hits) AGI_EXPECT(world.getBody(h)->filter.categoryBits != kCharacterCollisionCategory);
    }
    AGI_EXPECT(world.bodyCount() == baseBodies); // removed with the controller

    CharacterController c{world};
    c.teleport({0.0f, 0.0f, 0.0f});
    for (int i = 0; i < 30; ++i) { c.update(CharacterInput{}, kDt); world.stepFixed(kDt); }
    world.clear(); // every handle the controller holds is now stale
    for (int i = 0; i < 30; ++i) { c.update(moveInput({1.0f, 0.0f, 0.0f}), kDt); world.stepFixed(kDt); }
    AGI_EXPECT(!c.isGrounded());              // nothing to stand on
    AGI_EXPECT(world.bodyCount() == 4u);      // proxies recreated in the empty world
    AGI_EXPECT(std::isfinite(c.position().y));

    // v0.5.1: the world is reset again and other bodies take the slots the
    // proxies had. The controller's stale handles must not reach them: they
    // are neither moved as proxies nor removed when the proxies are rebuilt.
    world.clear();
    std::vector<BodyHandle> strangers;
    for (int i = 0; i < 4; ++i) {
        strangers.push_back(addBox(world, {0.2f, 0.2f, 0.2f}, {20.0f + static_cast<f32>(i), 0.2f, 20.0f},
                                   math::Quat::identity(), BodyType::Static));
    }
    for (int i = 0; i < 30; ++i) { c.update(moveInput({1.0f, 0.0f, 0.0f}), kDt); world.stepFixed(kDt); }
    AGI_EXPECT(world.bodyCount() == 8u); // four strangers, four new proxies
    for (usize i = 0; i < strangers.size(); ++i) {
        const RigidBody* b = world.getBody(strangers[i]);
        AGI_EXPECT(b != nullptr && b->type == BodyType::Static && b->position.x == 20.0f + static_cast<f32>(i));
        AGI_EXPECT(b != nullptr && b->filter.categoryBits != kCharacterCollisionCategory && b->collider.type == ColliderType::Box);
    }
    world.clear();
    for (int i = 0; i < 30; ++i) { c.update(moveInput({1.0f, 0.0f, 0.0f}), kDt); world.stepFixed(kDt); }
    AGI_EXPECT(world.bodyCount() == 4u);

    // Ground removed under the feet, and slots reused by other bodies.
    addFloor(world);
    const BodyHandle crate = addBox(world, {1.0f, 0.5f, 1.0f}, {0.0f, 0.5f, 0.0f}, math::Quat::identity(), BodyType::Dynamic);
    c.teleport({0.0f, 1.05f, 0.0f});
    for (int i = 0; i < 60; ++i) { c.update(CharacterInput{}, kDt); world.stepFixed(kDt); }
    AGI_EXPECT(c.isGrounded() && c.groundBody() == crate);
    world.removeBody(crate);
    for (int i = 0; i < 8; ++i) addBox(world, {0.2f, 0.2f, 0.2f}, {5.0f + static_cast<f32>(i), 0.2f, 5.0f}, math::Quat::identity(), BodyType::Dynamic);
    for (int i = 0; i < 120; ++i) { c.update(CharacterInput{}, kDt); world.stepFixed(kDt); }
    AGI_EXPECT(c.isGrounded() && std::fabs(c.position().y) < 0.005f);

    // Without proxies nothing is added to the world.
    PhysicsWorld bare{};
    addFloor(bare);
    CharacterConfig cfg{};
    cfg.collisionProxy = false;
    CharacterController plain{bare, cfg};
    plain.teleport({0.0f, 0.0f, 0.0f});
    for (int i = 0; i < 30; ++i) { plain.update(CharacterInput{}, kDt); bare.stepFixed(kDt); }
    AGI_EXPECT(bare.bodyCount() == 1u && plain.isGrounded());

    // Invalid input is ignored instead of poisoning the state.
    const Vec3 before = plain.position();
    plain.update(CharacterInput{}, std::numeric_limits<f32>::quiet_NaN());
    plain.update(CharacterInput{}, -1.0f);
    plain.teleport({std::numeric_limits<f32>::infinity(), 0.0f, 0.0f});
    plain.addVelocity({std::numeric_limits<f32>::quiet_NaN(), 0.0f, 0.0f});
    CharacterInput bad{};
    bad.move = {std::numeric_limits<f32>::quiet_NaN(), 0.0f, 1.0f};
    for (int i = 0; i < 10; ++i) { plain.update(bad, kDt); bare.stepFixed(kDt); }
    AGI_EXPECT(std::isfinite(plain.position().x + plain.position().y + plain.position().z));
    AGI_EXPECT((plain.position() - before).length() < 1.0f);
}

} // namespace

int main() {
    testStandsStill();
    testWalkSprintCrouchSpeeds();
    testWallsAndSliding();
    testCornersAndCorridor();
    testSlopes();
    testStairs();
    testJump();
    testCoyoteAndLedge();
    testLedgesAndRims();
    testLeaningOnLowObstacleStaysGrounded();
    testCrouchUnderObstacle();
    testMovingPlatforms();
    testDynamicBodies();
    testExternalInfluences();
    testTeleportAndRecovery();
    testDeterminismAndTickRate();
    testLifetime();
    if (g_failures != 0) {
        std::cerr << g_failures << " character controller test failure(s)\n";
        return 1;
    }
    std::cout << "All character controller tests passed.\n";
    return 0;
}
