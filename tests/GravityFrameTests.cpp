// v0.6.7B Directional gravity: the character's frame follows the gravity it
// feels. The controller on floors, walls and ceilings of a closed room, turns
// in the air and on the ground, changes of gravity during jumps and falls,
// no weight, less and more weight, tilted gravity, a turn with no room for
// it, tick-rate independence, and the camera's frame carried with the
// character's up. Each scene is a small PhysicsWorld; a tick is
// CharacterController::update followed by PhysicsWorld::stepFixed.
// `--report` prints the measurements.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;

int g_failures = 0;
bool g_report  = false;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kDt = 1.0f / 120.0f;
constexpr f32 kG  = 9.81f;

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }
bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool exactlyUp(const Vec3& v) { return v.x == 0.0f && v.y == 1.0f && v.z == 0.0f; }
f32 angleBetween(const Vec3& a, const Vec3& b) {
    return std::atan2(Vec3::cross(a, b).length(), Vec3::dot(a, b));
}

BodyHandle addBox(PhysicsWorld& w, const Vec3& half, const Vec3& pos, const Quat& rot = Quat::identity()) {
    return w.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), pos, rot);
}

// A closed room, floor top at y = 0: inside it is 2*hx by 2*hy by 2*hz.
void addRoom(PhysicsWorld& w, f32 hx = 5.0f, f32 hy = 3.0f, f32 hz = 5.0f) {
    addBox(w, {hx + 1.0f, 0.5f, hz + 1.0f}, {0.0f, -0.5f, 0.0f});
    addBox(w, {hx + 1.0f, 0.5f, hz + 1.0f}, {0.0f, 2.0f * hy + 0.5f, 0.0f});
    addBox(w, {0.5f, hy, hz + 1.0f}, {hx + 0.5f, hy, 0.0f});
    addBox(w, {0.5f, hy, hz + 1.0f}, {-hx - 0.5f, hy, 0.0f});
    addBox(w, {hx + 1.0f, hy, 0.5f}, {0.0f, hy, hz + 0.5f});
    addBox(w, {hx + 1.0f, hy, 0.5f}, {0.0f, hy, -hz - 0.5f});
}

struct Sim {
    PhysicsWorld                         world{};
    std::unique_ptr<CharacterController> character;
    f32                                  dt{kDt};
    u32  landings{0};
    u32  jumps{0};
    u32  airTicks{0};
    u32  blocked{0};
    u32  turning{0};
    bool everCrushed{false};
    bool everBad{false};
    f32  maxPenetration{0.0f};
    f32  lastLandingSpeed{0.0f};

    explicit Sim(const CharacterConfig& config = {}) { character = std::make_unique<CharacterController>(world, config); }

    void tick(const CharacterInput& input) {
        character->update(input, dt);
        world.stepFixed(dt);
        const CharacterEvents& e = character->events();
        everCrushed |= e.crushed;
        landings += e.landed ? 1u : 0u;
        jumps += e.jumped ? 1u : 0u;
        blocked += e.reorientBlocked ? 1u : 0u;
        turning += e.reoriented ? 1u : 0u;
        airTicks += character->isGrounded() ? 0u : 1u;
        if (e.landed) lastLandingSpeed = e.landingSpeed;
        everBad |= !finite(character->position()) || !finite(character->velocity()) || !finite(character->up()) ||
                   !near(character->up().length(), 1.0f, 1.0e-4f);
        maxPenetration = std::max(maxPenetration, staticPenetration());
    }
    void run(const CharacterInput& input, int ticks) {
        for (int i = 0; i < ticks; ++i) tick(input);
    }
    // Runs until the character stands, aligned, or `maxTicks` pass. Returns the ticks it took.
    int runUntilStanding(const CharacterInput& input, int maxTicks) {
        for (int i = 0; i < maxTicks; ++i) {
            tick(input);
            if (character->isGrounded() && character->isAlignedToGravity()) return i + 1;
        }
        return maxTicks;
    }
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

CharacterInput moveInput(const Vec3& direction, bool sprint = false) {
    CharacterInput in{};
    in.move   = direction;
    in.sprint = sprint;
    return in;
}

// ---------------------------------------------------------------------------
// Floor, wall, ceiling and back, under the character's own gravity.
void testFloorWallCeiling() {
    Sim sim;
    addRoom(sim.world);
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 60);
    AGI_EXPECT(sim.character->isGrounded() && sim.character->isAlignedToGravity());
    AGI_EXPECT(exactlyUp(sim.character->up()));
    const f32 worldSpeedOnFloor = [&] {
        sim.run(moveInput({0.0f, 0.0f, 1.0f}), 120);
        return sim.character->velocity().length();
    }();
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);

    // To the wall at +x.
    sim.landings = 0;
    sim.character->setPersonalGravity({kG, 0.0f, 0.0f});
    sim.tick({});
    AGI_EXPECT(!sim.character->isGrounded()); // the floor carries no weight any more: it falls at once
    const int toWall = sim.runUntilStanding({}, 600);
    AGI_EXPECT(toWall < 240);
    AGI_EXPECT(sim.landings == 1u);
    AGI_EXPECT(near(sim.character->position().x, 5.0f, 0.005f));
    AGI_EXPECT(angleBetween(sim.character->up(), {-1.0f, 0.0f, 0.0f}) < 1.0e-5f);
    // Arrived with the speed of a fall of 4.1 m (centre at 0, feet reach 5) under 1.5 g.
    const f32 expected = std::sqrt(2.0f * kG * 1.5f * 4.1f);
    AGI_EXPECT(near(sim.lastLandingSpeed, expected, 0.08f * expected));
    if (g_report) {
        const Vec3 p = sim.character->position();
        std::cout << "floor -> wall: standing after " << toWall << " ticks, landing at " << sim.lastLandingSpeed << " m/s (free fall of 4.1 m: "
                  << expected << "), feet at (" << p.x << ", " << p.y << ", " << p.z << ")\n";
    }
    // It fell sideways and nothing else: the middle of the capsule is as high over the floor as it was.
    AGI_EXPECT(near(sim.character->center().y, 0.9f, 0.06f) && near(sim.character->center().z, 0.0f, 0.01f));

    // It walks, runs and jumps there as on a floor: "up the wall" is forward.
    sim.airTicks      = 0;
    const Vec3 before = sim.character->position();
    sim.run(moveInput({0.0f, 1.0f, 0.0f}), 120);
    AGI_EXPECT(sim.airTicks == 0u);
    AGI_EXPECT(near(sim.character->velocity().length(), worldSpeedOnFloor, 1.0e-3f));
    AGI_EXPECT(sim.character->position().y - before.y > 3.5f && near(sim.character->position().x, 5.0f, 0.003f));
    sim.run(moveInput({0.0f, -1.0f, 0.0f}, true), 60);
    AGI_EXPECT(sim.character->moveState() == CharacterMoveState::Sprinting);
    AGI_EXPECT(near(sim.character->velocity().length(), sim.character->config().sprintSpeed, 0.05f));
    sim.run({}, 60);
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    sim.tick(jump);
    AGI_EXPECT(sim.character->events().jumped);
    f32 apex = 0.0f;
    CharacterInput held{};
    held.jumpHeld = true;
    for (int i = 0; i < 240; ++i) {
        sim.tick(held);
        apex = std::max(apex, 5.0f - sim.character->position().x);
    }
    AGI_EXPECT(near(apex, sim.character->config().jumpHeight, 0.02f)); // the same jump, away from the wall
    AGI_EXPECT(sim.character->isGrounded());

    // To the ceiling, to the opposite wall, to the floor.
    sim.character->setPersonalGravity({0.0f, kG, 0.0f});
    const int toCeiling = sim.runUntilStanding({}, 600);
    AGI_EXPECT(toCeiling < 300 && near(sim.character->position().y, 6.0f, 0.005f));
    AGI_EXPECT(angleBetween(sim.character->up(), {0.0f, -1.0f, 0.0f}) < 1.0e-5f);
    sim.airTicks      = 0;
    const Vec3 onCeil = sim.character->position();
    sim.run(moveInput({0.0f, 0.0f, 1.0f}), 60);
    AGI_EXPECT(sim.airTicks == 0u && sim.character->position().z - onCeil.z > 1.5f);
    sim.character->setPersonalGravity({-kG, 0.0f, 0.0f});
    AGI_EXPECT(sim.runUntilStanding({}, 900) < 400 && near(sim.character->position().x, -5.0f, 0.005f));
    sim.character->clearPersonalGravity();
    AGI_EXPECT(sim.runUntilStanding({}, 900) < 400 && near(sim.character->position().y, 0.0f, 0.005f));
    AGI_EXPECT(exactlyUp(sim.character->up())); // upright again, to the last bit: the frame is the world's
    AGI_EXPECT(!sim.everBad && !sim.everCrushed && sim.blocked == 0u);
    AGI_EXPECT(sim.maxPenetration < 0.005f);
    if (g_report) std::cout << "wall -> ceiling: " << toCeiling << " ticks; deepest overlap of the whole round: " << sim.maxPenetration * 1000.0f << " mm\n";
}

// When gravity reverses exactly, the turn is made about where the character faces.
void testReversalKeepsFacing() {
    for (const Vec3 facing : {Vec3{0.0f, 0.0f, 1.0f}, Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.6f, 0.3f, -0.74f}}) {
        Sim sim;
        addRoom(sim.world);
        sim.character->teleport({0.0f, 0.02f, 0.0f});
        sim.run({}, 30);
        sim.character->setPersonalGravity({0.0f, kG, 0.0f});
        CharacterInput in{};
        in.facing     = facing;
        const Vec3 f  = (facing - Vec3{0.0f, facing.y, 0.0f}).normalized();
        f32 offPlane  = 0.0f;
        f32 largest   = 0.0f;
        Vec3 previous = sim.character->up();
        for (int i = 0; i < 400; ++i) {
            sim.tick(in);
            offPlane = std::max(offPlane, std::fabs(Vec3::dot(sim.character->up(), f)));
            largest  = std::max(largest, angleBetween(previous, sim.character->up()));
            previous = sim.character->up();
        }
        AGI_EXPECT(offPlane < 1.0e-4f); // up never leaned towards or away from what it faces
        AGI_EXPECT(largest <= sim.character->config().reorientMaxRate * kDt + 1.0e-4f);
        AGI_EXPECT(sim.character->isGrounded() && near(sim.character->position().y, 6.0f, 0.005f));
        AGI_EXPECT(!sim.everBad && sim.maxPenetration < 0.005f);
    }
    // With nothing to go by (no facing, no motion) it still turns, and arrives.
    Sim sim;
    addRoom(sim.world);
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);
    sim.character->setPersonalGravity({0.0f, kG, 0.0f});
    AGI_EXPECT(sim.runUntilStanding({}, 600) < 400 && !sim.everBad);
}

// Gravity changed during a jump, during a fall and many times in a row.
void testChangesInTheAir() {
    Sim sim;
    addRoom(sim.world);
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    sim.tick(jump);
    CharacterInput held{};
    held.jumpHeld = true;
    sim.run(held, 30); // on the way up
    AGI_EXPECT(!sim.character->isGrounded() && sim.character->velocity().y > 0.5f);
    const f32 rising = sim.character->velocity().y;
    sim.character->setPersonalGravity({0.0f, 0.0f, kG});
    sim.tick(held);
    // The velocity it had is kept: a change of gravity is a change of acceleration, nothing else.
    AGI_EXPECT(near(sim.character->velocity().y, rising, 0.3f) && sim.character->velocity().z > 0.0f);
    AGI_EXPECT(sim.runUntilStanding({}, 600) < 300);
    AGI_EXPECT(near(sim.character->position().z, 5.0f, 0.005f));

    // Half way through the fall to the opposite wall, gravity goes to the ceiling.
    sim.character->setPersonalGravity({0.0f, 0.0f, -kG});
    sim.run({}, 50);
    AGI_EXPECT(!sim.character->isGrounded());
    sim.character->setPersonalGravity({0.0f, kG, 0.0f});
    AGI_EXPECT(sim.runUntilStanding({}, 900) < 500);
    AGI_EXPECT(near(sim.character->position().y, 6.0f, 0.005f));

    // A different direction every 0.15 s for 12 s, some of them oblique,
    // while the character runs and jumps. It never leaves the room, never
    // sinks into it and is never left with a broken frame.
    const Vec3 directions[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {0, -1, 0}, {0, 0, -1},
                               {1, 1, 0}, {0, -1, 1}, {-1, 0.3f, 1}, {0.2f, -1, -0.1f}};
    u32 seed = 0x6B7Bu;
    for (int i = 0; i < 1440; ++i) {
        if (i % 18 == 0) {
            seed = seed * 1664525u + 1013904223u;
            sim.character->setPersonalGravity(directions[(seed >> 16) % 10u].normalized() * kG);
        }
        CharacterInput in = moveInput(directions[(i / 40) % 6], (i / 90) % 2 == 0);
        in.jumpPressed    = i % 33 == 0;
        in.jumpHeld       = true;
        sim.tick(in);
        const Vec3 c = sim.character->center();
        AGI_EXPECT(std::fabs(c.x) < 5.0f && c.y > 0.0f && c.y < 6.0f && std::fabs(c.z) < 5.0f);
    }
    AGI_EXPECT(!sim.everBad);
    AGI_EXPECT(sim.maxPenetration < 0.035f); // never past the depth that counts as crushed
    sim.character->clearPersonalGravity();
    AGI_EXPECT(sim.runUntilStanding({}, 900) < 600 && exactlyUp(sim.character->up()));
    if (g_report) std::cout << "80 changes of gravity in 12 s: deepest overlap " << sim.maxPenetration * 1000.0f << " mm, turns refused " << sim.blocked << "\n";
}

// No weight: no ground, the frame kept, the velocity kept, a push-off from
// what the feet touch and nothing to push off in the middle of the room.
void testWeightless() {
    Sim sim;
    addRoom(sim.world);
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);
    sim.run(moveInput({1.0f, 0.0f, 0.0f}), 60); // walking when the weight goes
    const Vec3 walking = sim.character->velocity();
    sim.character->setPersonalGravity(Vec3::zero());
    sim.tick({});
    AGI_EXPECT(sim.character->isWeightless() && !sim.character->isGrounded() && !sim.character->isAlignedToGravity());
    const Vec3 start = sim.character->position();
    sim.run({}, 60);
    AGI_EXPECT(exactlyUp(sim.character->up()));
    AGI_EXPECT((sim.character->velocity() - walking).length() < 1.0e-3f); // it drifts on as it was going: nothing brakes it
    AGI_EXPECT(near((sim.character->position() - start).length(), walking.length() * 0.5f, 0.02f));
    // Steering is the air's: it can stop itself and go the other way, no faster than a walk.
    sim.run(moveInput({-1.0f, 0.0f, 0.0f}), 240);
    AGI_EXPECT(sim.character->velocity().x < -4.0f && sim.character->velocity().length() <= sim.character->config().walkSpeed + 1.0e-3f);
    sim.character->setVelocity(Vec3::zero());
    sim.run({}, 30);
    AGI_EXPECT(sim.character->velocity().length() < 1.0e-4f);
    // Feet on the floor: a jump is a push-off, and it goes on for ever.
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    sim.jumps        = 0;
    sim.tick(jump);
    AGI_EXPECT(sim.jumps == 1u);
    const f32 takeOff = sim.character->velocity().y;
    AGI_EXPECT(takeOff > 5.0f);
    sim.run({}, 30);
    AGI_EXPECT(near(sim.character->velocity().y, takeOff, 1.0e-3f));
    // In the middle of the room there is nothing to push against, however long it floats still.
    sim.character->setVelocity(Vec3::zero());
    sim.run({}, 120);
    const f32 height = sim.character->position().y;
    AGI_EXPECT(height > 0.5f && height < 4.0f);
    sim.jumps = 0;
    for (int i = 0; i < 120; ++i) sim.tick(jump);
    AGI_EXPECT(sim.jumps == 0u && near(sim.character->position().y, height, 1.0e-3f));
    // Weight back: it falls and stands.
    sim.character->clearPersonalGravity();
    AGI_EXPECT(sim.runUntilStanding({}, 600) < 300 && near(sim.character->position().y, 0.0f, 0.005f));
    AGI_EXPECT(!sim.everBad && sim.maxPenetration < 0.005f);
}

// Less and more weight, straight down: the same legs, another fall.
void testStrength() {
    const f32 scales[]  = {0.3f, 1.0f, 2.5f};
    const f32 heights[] = {1.15f / 0.3f, 1.15f, 1.15f / 2.5f};
    for (int k = 0; k < 3; ++k) {
        Sim sim;
        addRoom(sim.world, 5.0f, 6.0f, 5.0f);
        sim.character->teleport({0.0f, 0.02f, 0.0f});
        sim.run({}, 30);
        sim.character->setPersonalGravity({0.0f, -kG * scales[k], 0.0f});
        sim.run({}, 30);
        AGI_EXPECT(sim.character->isGrounded() && sim.character->isAlignedToGravity() && exactlyUp(sim.character->up()));
        sim.run(moveInput({0.0f, 0.0f, 1.0f}), 90);
        AGI_EXPECT(near(sim.character->velocity().length(), sim.character->config().walkSpeed, 1.0e-3f)); // walking is not falling
        sim.run({}, 60);
        CharacterInput jump{};
        jump.jumpPressed = true;
        jump.jumpHeld    = true;
        sim.tick(jump);
        f32 apex = 0.0f;
        CharacterInput held{};
        held.jumpHeld = true;
        for (int i = 0; i < 1200 && !(i > 5 && sim.character->isGrounded()); ++i) {
            sim.tick(held);
            apex = std::max(apex, sim.character->position().y);
        }
        AGI_EXPECT(near(apex, heights[k], 0.02f * heights[k] + 0.01f));
        if (g_report) std::cout << "gravity x" << scales[k] << ": jump apex " << apex << " m (expected " << heights[k] << ")\n";
    }
}

// Gravity tilted less than the steepest slope leaves the character standing
// where it was, leaning; tilted more, the floor is a slope too steep and it
// slides to what gravity presses it on.
void testTilt() {
    Sim sim;
    addRoom(sim.world);
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);
    const f32 a = math::radians(30.0f);
    sim.airTicks = 0;
    sim.character->setPersonalGravity(Vec3{std::sin(a), -std::cos(a), 0.0f} * kG);
    sim.run({}, 120);
    AGI_EXPECT(sim.airTicks == 0u && sim.character->isAlignedToGravity());
    AGI_EXPECT(angleBetween(sim.character->up(), {-std::sin(a), std::cos(a), 0.0f}) < 1.0e-5f);
    // The cap it stands on did not move: only the capsule leaned over it.
    const Vec3 cap = sim.character->position() + sim.character->up() * sim.character->radius();
    AGI_EXPECT(near(cap.x, 0.0f, 0.003f) && near(cap.y, sim.character->radius(), 0.003f));
    const Vec3 rest = sim.character->position();
    sim.run({}, 240);
    AGI_EXPECT((sim.character->position() - rest).length() < 1.0e-4f); // and it does not creep
    // Walks across the tilt and against it, on the floor all the way.
    sim.run(moveInput({-1.0f, 0.0f, 0.0f}), 120);
    AGI_EXPECT(sim.airTicks == 0u && sim.character->position().x < -3.0f);

    const f32 b = math::radians(65.0f);
    sim.character->setPersonalGravity(Vec3{std::sin(b), -std::cos(b), 0.0f} * kG);
    sim.run({}, 600);
    // Down the floor to the wall at +x, which is ground at 25 degrees for this gravity.
    AGI_EXPECT(sim.character->isGrounded() && sim.character->isAlignedToGravity());
    AGI_EXPECT(sim.character->position().x > 4.0f);
    AGI_EXPECT(!sim.everBad && sim.maxPenetration < 0.005f);
}

// A turn there is no room for is not made: nothing is crossed, the character
// keeps the frame it had and turns as soon as it fits.
void testTurnWithoutRoom() {
    Sim sim;
    addBox(sim.world, {20.0f, 0.5f, 20.0f}, {0.0f, -0.5f, 0.0f});
    // A slot 1.3 m wide between two walls 5 cm thick: the capsule (0.70 across,
    // 1.80 long) stands in it, and cannot lie across it. Crouched (1.10) it can.
    addBox(sim.world, {0.025f, 3.0f, 4.0f}, {0.675f, 3.0f, 0.0f});
    addBox(sim.world, {0.025f, 3.0f, 4.0f}, {-0.675f, 3.0f, 0.0f});
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);
    sim.character->setPersonalGravity({kG, 0.0f, 0.0f});
    f32 farthest = 0.0f;
    for (int i = 0; i < 360; ++i) {
        sim.tick({});
        farthest = std::max(farthest, std::fabs(sim.character->center().x));
        const Capsule c = sim.character->capsule();
        AGI_EXPECT(std::fabs(c.pointA.x) < 0.65f && std::fabs(c.pointB.x) < 0.65f); // the axis never reaches a wall's face
    }
    AGI_EXPECT(sim.blocked > 100u);
    AGI_EXPECT(!sim.character->isAlignedToGravity());
    AGI_EXPECT(sim.maxPenetration < 0.035f && !sim.everBad);
    if (g_report) std::cout << "slot of 1.3 m: " << sim.blocked << " turns refused in 360 ticks, deepest overlap " << sim.maxPenetration * 1000.0f << " mm, centre at most " << farthest << " m off the middle\n";
    CharacterInput crouch{};
    crouch.crouch = true;
    const int ticks = sim.runUntilStanding(crouch, 600);
    AGI_EXPECT(ticks < 300 && sim.character->isCrouching());
    AGI_EXPECT(near(sim.character->position().x, 0.65f, 0.005f)); // feet on the wall gravity presses it on
    AGI_EXPECT(sim.maxPenetration < 0.035f && !sim.everBad);
}

// The same turn and the same fall at 60, 120 and 240 ticks per second.
void testTickRate() {
    f32 landed[3]{};
    f32 turned[3]{};
    Vec3 where[3]{};
    const f32 rates[] = {60.0f, 120.0f, 240.0f};
    for (int k = 0; k < 3; ++k) {
        Sim sim;
        sim.dt = 1.0f / rates[k];
        addRoom(sim.world);
        sim.character->teleport({0.0f, 0.02f, 0.0f});
        sim.run({}, 60);
        sim.character->setPersonalGravity({kG, 0.0f, 0.0f});
        for (int i = 0; i < 2000; ++i) {
            sim.tick({});
            const f32 t = static_cast<f32>(i + 1) * sim.dt;
            if (turned[k] == 0.0f && sim.character->isAlignedToGravity()) turned[k] = t;
            if (sim.character->isGrounded()) {
                landed[k] = t;
                break;
            }
        }
        where[k] = sim.character->position();
        AGI_EXPECT(sim.maxPenetration < 0.005f && !sim.everBad);
    }
    AGI_EXPECT(near(turned[0], turned[1], 0.03f) && near(turned[2], turned[1], 0.03f));
    AGI_EXPECT(near(landed[0], landed[1], 0.02f) && near(landed[2], landed[1], 0.02f));
    AGI_EXPECT((where[0] - where[1]).length() < 0.02f && (where[2] - where[1]).length() < 0.02f);
    if (g_report) {
        std::cout << "quarter turn: " << turned[0] << " / " << turned[1] << " / " << turned[2] << " s at 60 / 120 / 240 Hz; landing at "
                  << landed[0] << " / " << landed[1] << " / " << landed[2] << " s\n";
    }
}

// No press is lost to a change of gravity: a jump asked for just before
// landing on a wall is made on landing, one asked for while the capsule is
// still turning on the ground is made at once, along the up it has then, and
// each press is one jump.
void testJumpsAreNotLost() {
    Sim sim;
    addRoom(sim.world);
    sim.character->teleport({0.0f, 0.02f, 0.0f});
    sim.run({}, 30);
    sim.character->setPersonalGravity({kG, 0.0f, 0.0f});
    // Find the tick it lands on, then replay with the press 0.08 s (10 ticks) before it.
    sim.landings    = 0;
    int landingTick = 0;
    for (int i = 0; i < 600 && sim.landings == 0u; ++i) {
        sim.tick({});
        landingTick = i;
    }
    AGI_EXPECT(sim.landings == 1u && landingTick > 20);
    Sim again;
    addRoom(again.world);
    again.character->teleport({0.0f, 0.02f, 0.0f});
    again.run({}, 30);
    again.character->setPersonalGravity({kG, 0.0f, 0.0f});
    again.jumps = 0;
    for (int i = 0; i < landingTick + 3; ++i) {
        CharacterInput in{};
        in.jumpPressed = i == landingTick - 10;
        in.jumpHeld    = true;
        again.tick(in);
    }
    AGI_EXPECT(again.jumps == 1u);                                  // buffered through the fall and the turn
    AGI_EXPECT(Vec3::dot(again.character->velocity(), {-1.0f, 0.0f, 0.0f}) > 3.0f); // off the wall, along its normal
    CharacterInput held{};
    held.jumpHeld = true;
    again.run(held, 300);
    AGI_EXPECT(again.jumps == 1u && again.character->isGrounded());

    // Standing, gravity tilts by 30 degrees: a jump pressed two ticks into the turn.
    Sim tilt;
    addRoom(tilt.world);
    tilt.character->teleport({0.0f, 0.02f, 0.0f});
    tilt.run({}, 30);
    const f32 a = math::radians(30.0f);
    tilt.character->setPersonalGravity(Vec3{std::sin(a), -std::cos(a), 0.0f} * kG);
    tilt.run({}, 2);
    AGI_EXPECT(!tilt.character->isAlignedToGravity() && tilt.character->isGrounded());
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    tilt.jumps       = 0;
    const Vec3 up    = tilt.character->up();
    tilt.tick(jump);
    AGI_EXPECT(tilt.jumps == 1u);
    AGI_EXPECT(Vec3::dot(tilt.character->velocity().normalized(), up) > 0.99f);
    tilt.run(held, 400);
    AGI_EXPECT(tilt.jumps == 1u && tilt.character->isGrounded() && tilt.character->isAlignedToGravity());
}

// With the world's gravity and nothing else, the controller is the one of
// v0.6.7A: the new code never runs. A walk with alignment on and off is the
// same walk, bit for bit.
void testUprightIsUntouched() {
    Vec3 end[2]{};
    Vec3 velocity[2]{};
    for (int k = 0; k < 2; ++k) {
        CharacterConfig config{};
        config.alignToGravity = k == 0;
        Sim sim(config);
        addRoom(sim.world);
        addBox(sim.world, {1.0f, 0.15f, 1.0f}, {2.0f, 0.15f, 2.0f}); // a step
        addBox(sim.world, {1.5f, 0.1f, 1.5f}, {-2.5f, 0.6f, 1.0f}, Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(22.0f)));
        sim.character->teleport({0.0f, 0.02f, 0.0f});
        for (int i = 0; i < 1500; ++i) {
            const f32 t      = static_cast<f32>(i) * kDt;
            CharacterInput in = moveInput({std::sin(t * 0.9f), 0.0f, std::cos(t * 0.7f)}, (i / 200) % 2 == 1);
            in.jumpPressed    = i % 171 == 0;
            in.jumpHeld       = true;
            in.crouch         = (i / 300) % 4 == 3;
            sim.tick(in);
            AGI_EXPECT(sim.turning == 0u);
        }
        end[k]      = sim.character->position();
        velocity[k] = sim.character->velocity();
    }
    AGI_EXPECT(std::memcmp(&end[0], &end[1], sizeof(Vec3)) == 0);
    AGI_EXPECT(std::memcmp(&velocity[0], &velocity[1], sizeof(Vec3)) == 0);
}

// ---------------------------------------------------------------------------
// The camera's frame is carried with the character's up.
struct ViewSim {
    Sim             sim;
    CharacterCamera camera;
    Camera          scene;
    Vec3            previousUp{0.0f, 1.0f, 0.0f};
    f32             largestStep{0.0f}; // of the look direction between two frames, radians
    f32             worstBasis{0.0f};  // how far from orthonormal and right-handed the movement basis got
    f32             worstLag{0.0f};    // radians between the view's up and the body's (v0.6.7C-R2: the view follows at its own pace)
    bool            bad{false};

    // One tick and one frame, the frame drawn with the tick's up (alpha 1).
    void step(const CharacterInput& input, f32 yawDelta = 0.0f, f32 pitchDelta = 0.0f) {
        const Vec3 before = camera.lookDirection();
        sim.tick(input);
        camera.addLook(yawDelta, pitchDelta);
        CharacterCameraTarget target{};
        target.feetPosition = sim.character->position();
        target.up           = sim.character->up();
        target.velocity     = sim.character->relativeVelocity();
        target.grounded     = sim.character->isGrounded();
        camera.update(target, sim.world, sim.character->queryFilter(kQueryStatic | kQueryKinematic), sim.dt);
        camera.apply(scene);
        const Vec3 look = camera.lookDirection();
        const Vec3 fwd  = camera.moveForward();
        const Vec3 rgt  = camera.moveRight();
        const Vec3 up   = camera.up();
        bad |= !finite(look) || !finite(fwd) || !finite(rgt) || !finite(camera.pose().position);
        if (yawDelta == 0.0f && pitchDelta == 0.0f) {
            largestStep = std::max(largestStep, angleBetween(before, look));
        }
        worstBasis = std::max({worstBasis, std::fabs(Vec3::dot(fwd, up)), std::fabs(Vec3::dot(rgt, up)), std::fabs(Vec3::dot(fwd, rgt)),
                               std::fabs(fwd.length() - 1.0f), std::fabs(rgt.length() - 1.0f),
                               (Vec3::cross(up, fwd) - rgt).length()}); // right is to the right of forward, seen from above the feet
        worstLag = std::max(worstLag, angleBetween(up, sim.character->up()));
        // The Camera the renderer reads agrees with the view.
        worstBasis = std::max(worstBasis, angleBetween(scene.forward(), look));
        worstBasis = std::max(worstBasis, std::fabs(Vec3::dot(scene.right(), up)));
        previousUp = sim.character->up();
    }
};

void testCameraFrame() {
    ViewSim v;
    addRoom(v.sim.world);
    v.sim.character->teleport({0.0f, 0.02f, 0.0f});
    v.camera.setLook(math::radians(35.0f), math::radians(12.0f));
    for (int i = 0; i < 60; ++i) v.step({});
    // Upright: the frame is the identity and the view is the one of v0.5.
    AGI_EXPECT(v.camera.frame().w == 1.0f && v.camera.frame().x == 0.0f);
    const f32 yaw0   = v.camera.yaw();
    const f32 pitch0 = v.camera.pitch();
    const Vec3 look0 = v.camera.lookDirection();
    AGI_EXPECT(near(look0.x, std::sin(yaw0) * std::cos(pitch0), 1.0e-6f) && near(look0.y, -std::sin(pitch0), 1.0e-6f));

    // Floor to wall: the angles are not touched, the view turns with the body and no faster.
    v.sim.character->setPersonalGravity({kG, 0.0f, 0.0f});
    for (int i = 0; i < 400; ++i) {
        CharacterInput in{};
        in.facing = v.camera.lookDirection();
        v.step(in);
    }
    AGI_EXPECT(v.sim.character->isGrounded() && v.sim.character->isAlignedToGravity());
    AGI_EXPECT(v.camera.yaw() == yaw0 && v.camera.pitch() == pitch0);
    AGI_EXPECT(v.largestStep <= v.sim.character->config().reorientMaxRate * kDt + 1.0e-4f);
    AGI_EXPECT(angleBetween(v.camera.up(), {-1.0f, 0.0f, 0.0f}) < 1.0e-4f);
    // The look kept its angle to the character's up: what was 12 degrees below the horizon still is.
    AGI_EXPECT(near(Vec3::dot(v.camera.lookDirection(), v.camera.up()), -std::sin(pitch0), 1.0e-4f));

    // On the wall, the mouse turns the view about the wall's normal: to the
    // right is to the right of whoever stands there.
    const Vec3 rightBefore = v.camera.moveRight();
    const Vec3 lookBefore  = v.camera.lookDirection();
    v.step({}, math::radians(10.0f), 0.0f);
    const Vec3 turned = v.camera.lookDirection() - lookBefore;
    AGI_EXPECT(Vec3::dot(turned, rightBefore) > 0.0f);                 // towards the right
    AGI_EXPECT(std::fabs(Vec3::dot(turned, v.camera.up())) < 1.0e-4f); // and about up, not across it
    v.step({}, 0.0f, math::radians(-200.0f));                           // look up as far as it goes
    AGI_EXPECT(v.camera.pitch() == v.camera.config().minPitch);
    AGI_EXPECT(Vec3::dot(v.camera.lookDirection(), v.camera.up()) < 0.9975f); // short of the pole, as on a floor
    v.step({}, 0.0f, math::radians(200.0f));
    v.step({}, math::radians(-10.0f), math::radians(-85.0f + 12.0f));

    // W, A, S, D on the wall go where the view says.
    for (const Vec3 keys : {Vec3{0, 0, 1}, Vec3{1, 0, 0}, Vec3{0, 0, -1}, Vec3{-1, 0, 0}}) {
        for (int i = 0; i < 40; ++i) v.step({});
        const Vec3 wish  = v.camera.moveRight() * keys.x + v.camera.moveForward() * keys.z;
        const Vec3 start = v.sim.character->position();
        for (int i = 0; i < 60; ++i) v.step(moveInput(wish));
        const Vec3 moved = v.sim.character->position() - start;
        AGI_EXPECT(moved.length() > 1.2f && Vec3::dot(moved.normalized(), wish) > 0.999f);
    }

    // Wall to ceiling to the other wall to the floor: a loop. Back upright the
    // frame is the identity again, and the view did not jump when it became so.
    v.largestStep = 0.0f;
    for (const Vec3 g : {Vec3{0, kG, 0}, Vec3{0, 0, kG}, Vec3{0, -kG, 0}}) {
        v.sim.character->setPersonalGravity(g);
        for (int i = 0; i < 500; ++i) {
            CharacterInput in{};
            in.facing = v.camera.lookDirection();
            v.step(in);
        }
        AGI_EXPECT(v.sim.character->isGrounded() && v.sim.character->isAlignedToGravity());
        // The view is where the body is, once it has had the time (v0.6.7C-R2).
        AGI_EXPECT(angleBetween(v.camera.up(), v.sim.character->up()) < 1.0e-4f);
    }
    v.sim.character->clearPersonalGravity();
    for (int i = 0; i < 60; ++i) v.step({});
    AGI_EXPECT(exactlyUp(v.sim.character->up()));
    AGI_EXPECT(v.camera.frame().w == 1.0f && v.camera.frame().x == 0.0f && v.camera.frame().y == 0.0f && v.camera.frame().z == 0.0f);
    AGI_EXPECT(v.largestStep <= v.sim.character->config().reorientMaxRate * kDt + 1.0e-3f);
    AGI_EXPECT(near(v.camera.pitch(), pitch0, 1.0e-5f));
    AGI_EXPECT(!v.bad && v.worstBasis < 2.0e-3f);
    // On its way the view's up is behind the body's: by less than a quarter
    // turn, and by nothing when the view is told to be rigid (below).
    AGI_EXPECT(v.worstLag < math::radians(60.0f));
    {
        ViewSim rigid;
        addRoom(rigid.sim.world);
        rigid.camera.config().viewTurnMaxRate = 0.0f; // as it was until v0.6.7C-R1: the view's up IS the body's
        rigid.sim.character->teleport({0.0f, 0.02f, 0.0f});
        rigid.camera.setLook(math::radians(35.0f), math::radians(12.0f));
        for (int i = 0; i < 30; ++i) rigid.step({});
        for (const Vec3 g : {Vec3{kG, 0, 0}, Vec3{0, kG, 0}, Vec3{0, -kG, 0}}) {
            rigid.sim.character->setPersonalGravity(g);
            for (int i = 0; i < 400; ++i) {
                CharacterInput in{};
                in.facing = rigid.camera.lookDirection();
                rigid.step(in);
            }
        }
        AGI_EXPECT(!rigid.bad && rigid.worstBasis < 2.0e-3f && rigid.worstLag < 2.0e-3f);
    }
    if (g_report) {
        std::cout << "camera: the view's up was at most " << math::degrees(v.worstLag) << " deg behind the body's\n";
        std::cout << "camera: largest turn of the view in one frame " << math::degrees(v.largestStep) << " deg (limit "
                  << math::degrees(v.sim.character->config().reorientMaxRate * kDt) << "), worst basis error " << v.worstBasis
                  << ", yaw " << math::degrees(yaw0) << " -> " << math::degrees(v.camera.yaw()) << " deg after the loop\n";
    }
}

// Frames that do not line up with ticks, a view interpolated between two ups,
// third person: nothing jumps and nothing is singular.
void testCameraBetweenTicks() {
    for (const bool third : {false, true}) {
        Sim sim;
        addRoom(sim.world);
        sim.character->teleport({0.0f, 0.02f, 0.0f});
        sim.run({}, 30);
        CharacterCamera camera;
        camera.setView(third ? CameraView::ThirdPerson : CameraView::FirstPerson);
        camera.setLook(math::radians(-120.0f), math::radians(5.0f));
        const f32 frames[] = {1.0f / 144.0f, 1.0f / 37.0f, 1.0f / 61.0f, 1.0f / 240.0f};
        f32 accumulator    = 0.0f;
        Vec3 previousUp    = sim.character->up();
        Vec3 previousFeet  = sim.character->position();
        Vec3 lastLook      = camera.lookDirection();
        Vec3 lastEye{};
        bool first         = true;
        f32 largestTurn    = 0.0f; // radians per second of the view
        f32 largestSlide   = 0.0f; // metres per second of the eye
        f32 lastBoom       = 0.0f;
        bool bad           = false;
        const Vec3 gravities[] = {{kG, 0, 0}, {0, kG, 0}, {0, 0, -kG}, {-kG, 0, 0}, {0, -kG, 0}};
        for (int f = 0; f < 2400; ++f) {
            const f32 frameDt = frames[f % 4];
            if (f % 480 == 240) sim.character->setPersonalGravity(gravities[(f / 480) % 5]);
            accumulator += frameDt;
            while (accumulator >= kDt) {
                previousUp   = sim.character->up();
                previousFeet = sim.character->position();
                CharacterInput in{};
                in.facing = camera.lookDirection();
                sim.tick(in);
                accumulator -= kDt;
            }
            const f32 alpha = accumulator / kDt;
            CharacterCameraTarget target{};
            target.feetPosition = previousFeet + (sim.character->position() - previousFeet) * alpha;
            const Vec3 nowUp    = sim.character->up();
            target.up           = (std::memcmp(&previousUp, &nowUp, sizeof(Vec3)) == 0) ? nowUp : (previousUp + (nowUp - previousUp) * alpha).normalized();
            target.velocity     = sim.character->relativeVelocity();
            target.grounded     = sim.character->isGrounded();
            const CharacterCameraPose& pose = camera.update(target, sim.world, sim.character->queryFilter(kQueryStatic | kQueryKinematic), frameDt);
            const Vec3 look = camera.lookDirection();
            bad |= !finite(look) || !finite(pose.position) || !near(look.length(), 1.0f, 1.0e-3f);
            if (!first) {
                largestTurn  = std::max(largestTurn, angleBetween(lastLook, look) / frameDt);
                // (What the boom itself came in by before a wall is apart: it comes in at once, by rule.)
                largestSlide = std::max(largestSlide, ((pose.position - lastEye).length() - std::fabs(pose.boomDistance - lastBoom)) / frameDt);
            }
            first    = false;
            lastLook = look;
            lastEye  = pose.position;
            lastBoom = pose.boomDistance;
        }
        // The view turns no faster than the capsule does (the longest frame
        // holds 3.24 ticks), and the eye moves no faster than the fall plus
        // the swing about the capsule's middle of what carries it: the head
        // (0.74 m) in first person, the boom as well (3.6 m) in third.
        const f32 rate = sim.character->config().reorientMaxRate;
        const f32 arm  = third ? camera.config().distance + 1.0f : 0.8f;
        AGI_EXPECT(!bad && !sim.everBad);
        AGI_EXPECT(largestTurn < rate * 1.35f);
        AGI_EXPECT(largestSlide < 14.0f + arm * rate);
        if (g_report) {
            std::cout << (third ? "third" : "first") << " person, uneven frames: view turns at most " << math::degrees(largestTurn)
                      << " deg/s (capsule: " << math::degrees(rate) << "), eye at most " << largestSlide << " m/s\n";
        }
    }
}

// The Camera's own frame: the identity is the world, any other is consistent.
void testSceneCamera() {
    Camera a;
    Camera b;
    a.setPosition({1.0f, 2.0f, 3.0f});
    b.setPosition({1.0f, 2.0f, 3.0f});
    a.setOrientation(0.3f, -1.1f);
    b.setOrientation(0.3f, -1.1f);
    b.setFrame(Quat::identity());
    const math::Mat4 va = a.viewMatrix();
    const math::Mat4 vb = b.viewMatrix();
    AGI_EXPECT(std::memcmp(&va, &vb, sizeof(math::Mat4)) == 0);
    // A frame lying on its side: right, up and forward stay orthonormal, and
    // lookAt gives angles of the frame.
    const Quat side = Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(90.0f)); // +Y goes to -X
    b.setFrame(side);
    AGI_EXPECT(angleBetween(b.referenceUp(), {-1.0f, 0.0f, 0.0f}) < 1.0e-5f);
    AGI_EXPECT(std::fabs(Vec3::dot(b.forward(), b.right())) < 1.0e-5f && std::fabs(Vec3::dot(b.forward(), b.up())) < 1.0e-5f);
    AGI_EXPECT((Vec3::cross(b.up(), b.forward()) - b.right()).length() < 1.0e-5f);
    AGI_EXPECT(angleBetween(b.forward(), side.rotate(a.forward())) < 1.0e-5f);
    const Vec3 target = b.position() + Vec3{0.4f, -2.0f, 1.5f};
    b.lookAt(target);
    AGI_EXPECT(angleBetween(b.forward(), (target - b.position()).normalized()) < 1.0e-4f);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testFloorWallCeiling();
    testReversalKeepsFacing();
    testChangesInTheAir();
    testWeightless();
    testStrength();
    testTilt();
    testTurnWithoutRoom();
    testTickRate();
    testJumpsAreNotLost();
    testUprightIsUntouched();
    testCameraFrame();
    testCameraBetweenTicks();
    testSceneCamera();
    if (g_failures != 0) {
        std::cerr << g_failures << " gravity frame check(s) failed\n";
        return 1;
    }
    std::cout << "agi_gravity_frame_tests: all checks passed\n";
    return 0;
}
