// v0.6.6A Gravity & Stability: what the physics promises under a gravity that
// is not the world's -Y, and how a body comes to rest where a gravity field
// meets the gravity outside it.
//
//   levitation   a crate under an inverted field, a crate over a repelling
//                one and the character: they come to rest at the field's edge
//                instead of bouncing across it for ever; lateral motion is not
//                braked; a field that does not oppose the gravity outside it
//                brakes nothing
//   ending       ending a field takes away its gravity, not what the gravity
//                already did (pose and velocity are continuous)
//   sleeping     a body the forces on it would move does not fall asleep in
//                mid-air; a weightless one and a supported one do
//   support      isGrounded()/isSupported() follow the body's own gravity; the
//                seam guard of the box narrowphase follows it too
//
// `--report` prints the measurements the assertions are made on.

#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace agi;
using namespace agi::arcana;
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

constexpr f32      kDt     = 1.0f / 120.0f;
constexpr CasterId kPlayer = 1u;
constexpr Vec3     kCrateHalf{0.41f, 0.175f, 0.205f};

struct Lab {
    PhysicsWorld                         world{};
    ArcanaWorld                          arcana{world};
    std::unique_ptr<CharacterController> character;
    CharacterLink                        link{};

    explicit Lab(bool floor = true) {
        world.config().fixedDeltaTime = kDt;
        if (floor) {
            world.createBody(BodyType::Static, Collider::makeBox({60.0f, 0.5f, 60.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
        }
    }
    BodyHandle box(const Vec3& half, const Vec3& position, BodyType type = BodyType::Dynamic,
                   const PhysicsMaterial& material = PhysicsMaterial::wood()) {
        return world.createBody(type, Collider::makeBox(half), material, position);
    }
    void addCharacter(const Vec3& feet) {
        character = std::make_unique<CharacterController>(world);
        character->teleport(feet);
        link.controller = character.get();
        link.caster     = kPlayer;
    }
    void tick(const CharacterInput& input = {}) {
        arcana.update(kDt, link);
        if (character) {
            character->update(input, kDt);
        }
        world.stepFixed(kDt);
    }
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) tick();
    }
    [[nodiscard]] const RigidBody& body(BodyHandle handle) const { return *world.getBody(handle); }
};

GravityFieldDesc directional(const Vec3& center, f32 radius, f32 scale) {
    GravityFieldDesc desc{};
    desc.mode   = GravityFieldMode::Directional;
    desc.center = center;
    desc.radius = radius;
    desc.scale  = scale;
    return desc;
}

// Lowest and highest value of a coordinate over a window of ticks.
struct Range {
    f32 lo{1.0e30f};
    f32 hi{-1.0e30f};
    void add(f32 v) noexcept {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    [[nodiscard]] f32 span() const noexcept { return hi - lo; }
};

// ---------------------------------------------------------------------------
// Levitation at the edge of a field
// ---------------------------------------------------------------------------
void testInvertedFieldSettles() {
    // The case seen in the village: a crate on the ground inside an inverted
    // field falls upwards, leaves the field through its top, falls back in...
    // With a hard edge that is a bounce without loss (v0.6.0 to v0.6.5: the
    // crate travelled between the ground and about twice the field's height
    // until the field ended). Now the gravity fades across the edge and the
    // edge brakes what crosses it against the two gravities: the crate ends
    // up at rest where they cancel.
    {
        // The reproduction, kept: the hard edge of v0.6.0 to v0.6.5.
        Lab hard;
        hard.arcana.config().fieldEdgeFraction = 0.0f;
        hard.arcana.config().fieldEdgeMin      = 0.0f;
        const BodyHandle crate = hard.box(kCrateHalf, {0.3f, kCrateHalf.y + 0.002f, 0.0f});
        hard.run(120);
        AGI_EXPECT(!hard.arcana.castGravityField(kPlayer, directional({0.0f, 1.0f, 0.0f}, 4.0f, -1.0f)).isNull());
        Range late{};
        f32 peak = 0.0f;
        int crossings = 0;
        bool above = false;
        for (int i = 0; i < 30 * 120; ++i) {
            hard.tick();
            const f32 y = hard.body(crate).position.y;
            peak = std::max(peak, y);
            if (i >= 25 * 120) late.add(y);
            if ((y > 5.0f) != above) {
                above = !above;
                ++crossings;
            }
        }
        report(std::format("\n== Hard edge (v0.6.5 behaviour): peak {:.2f} m, last 5 s still spans {:.2f} m, {} crossings of the"
                           " edge in 30 s, asleep {} ==", peak, late.span(), crossings, hard.body(crate).isSleeping));
        AGI_EXPECT(late.span() > 1.0f); // still bouncing after 25 s
        AGI_EXPECT(!hard.body(crate).isSleeping);
    }
    Lab lab;
    const BodyHandle crate = lab.box(kCrateHalf, {0.3f, kCrateHalf.y + 0.002f, 0.0f});
    lab.run(120);
    const ManifestationHandle field = lab.arcana.castGravityField(kPlayer, directional({0.0f, 1.0f, 0.0f}, 4.0f, -1.0f));
    AGI_EXPECT(!field.isNull());

    Range early{}, late{};
    f32 peak = 0.0f;
    int firstAsleep = -1;
    const int total = 30 * 120;
    for (int i = 0; i < total; ++i) {
        lab.tick();
        const RigidBody& b = lab.body(crate);
        peak = std::max(peak, b.position.y);
        if (i < 10 * 120) early.add(b.position.y);
        if (i >= 25 * 120) late.add(b.position.y);
        if (firstAsleep < 0 && b.isSleeping) firstAsleep = i;
    }
    const RigidBody& b = lab.body(crate);
    report(std::format("\n== Inverted field (centre 1 m, radius 4 m, edge 0.6 m): peak {:.2f} m, first 10 s span {:.2f} m, last 5 s span {:.4f} m,"
                       " rests at {:.3f} m, speed {:.4f} m/s, asleep {} (first at {:.2f} s) ==",
                       peak, early.span(), late.span(), b.position.y, b.linearVelocity.length(), b.isSleeping,
                       firstAsleep < 0 ? -1.0f : static_cast<f32>(firstAsleep) * kDt));
    AGI_EXPECT(peak > 4.4f);               // it did fall upwards, all the way to the edge
    AGI_EXPECT(late.span() < 0.01f);       // and stays there
    AGI_EXPECT(b.position.y > 4.4f && b.position.y < 5.0f); // inside the edge of the field (its top is at 5 m)
    AGI_EXPECT(b.isSleeping);              // at rest for the solver too
    AGI_EXPECT(b.hasGravityOverride);
    // Asleep in mid-air it costs nothing, and the field ending wakes it.
    lab.arcana.end(field, EndReason::Released);
    lab.run(240);
    AGI_EXPECT(lab.body(crate).position.y < 0.5f);
    AGI_EXPECT(!lab.body(crate).hasGravityOverride);
}

void testRepelFieldSettles() {
    // The same edge over a repelling field: inside it pushes up harder than
    // the world pulls down, outside only the world acts.
    Lab lab;
    const BodyHandle crate = lab.box(kCrateHalf, {0.0f, 1.2f, 0.0f});
    GravityFieldDesc desc{};
    desc.mode     = GravityFieldMode::Repel;
    desc.center   = {0.0f, 0.0f, 0.0f};
    desc.radius   = 4.0f;
    desc.strength = 14.0f;
    AGI_EXPECT(!lab.arcana.castGravityField(kPlayer, desc).isNull());
    Range late{};
    f32 peak = 0.0f;
    for (int i = 0; i < 30 * 120; ++i) {
        lab.tick();
        const RigidBody& b = lab.body(crate);
        peak = std::max(peak, b.position.y);
        if (i >= 25 * 120) late.add(b.position.y);
    }
    const RigidBody& b = lab.body(crate);
    report(std::format("== Repel field (radius 4 m, 14 m/s^2): peak {:.2f} m, last 5 s span {:.4f} m, rests at {:.3f} m, asleep {} ==",
                       peak, late.span(), b.position.y, b.isSleeping));
    AGI_EXPECT(late.span() < 0.01f);
    AGI_EXPECT(b.position.y > 3.0f && b.position.y < 4.05f);
    AGI_EXPECT(b.isSleeping);
}

void testCharacterSettlesInInvertedField() {
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    lab.run(60);
    AGI_EXPECT(!lab.arcana.castGravityField(kPlayer, directional({0.0f, 1.0f, 0.0f}, 4.0f, -1.0f)).isNull());
    Range late{};
    f32 peak = 0.0f;
    for (int i = 0; i < 20 * 120; ++i) {
        lab.tick();
        const f32 y = lab.character->center().y;
        peak = std::max(peak, y);
        if (i >= 15 * 120) late.add(y);
    }
    report(std::format("== Character in the inverted field: peak {:.2f} m, last 5 s span {:.4f} m, centre at {:.3f} m, speed {:.4f} m/s ==",
                       peak, late.span(), lab.character->center().y, lab.character->velocity().length()));
    AGI_EXPECT(peak > 4.4f);
    AGI_EXPECT(late.span() < 0.02f);
    AGI_EXPECT(lab.character->center().y > 4.4f && lab.character->center().y < 5.0f);
    AGI_EXPECT(lab.character->velocity().length() < 0.05f);
}

void testEdgeBrakesOnlyTheOpposition() {
    // What crosses the edge sideways keeps its sideways speed, and a field
    // that does not oppose the gravity outside it (weightless, lighter,
    // heavier) brakes nothing at all.
    {
        Lab lab(false);
        // No floor: the ball arcs through the top of the field and out again.
        const BodyHandle ball = lab.world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::metal(), {-6.0f, 4.7f, 0.0f});
        lab.world.getBodyMut(ball)->linearVelocity = {6.0f, 0.0f, 0.0f};
        lab.world.getBodyMut(ball)->material.linearDamping = 0.0f;
        AGI_EXPECT(!lab.arcana.castGravityField(kPlayer, directional({0.0f, 1.0f, 0.0f}, 4.0f, -1.0f)).isNull());
        // The edge brakes along the two gravities (vertical here), never across.
        bool inEdge = false;
        for (int i = 0; i < 240; ++i) {
            lab.tick();
            inEdge |= lab.body(ball).hasGravityOverride;
        }
        const f32 vx = lab.body(ball).linearVelocity.x;
        report(std::format("== Skimming the inverted field's top at 6 m/s: sideways speed after {:.4f} m/s (was inside: {}) ==", vx, inEdge));
        AGI_EXPECT(inEdge);
        AGI_EXPECT(std::fabs(vx - 6.0f) < 0.01f);
    }
    {
        Lab lab;
        const BodyHandle ball = lab.world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::metal(), {0.0f, 12.0f, 0.0f});
        lab.world.getBodyMut(ball)->material.linearDamping = 0.0f;
        AGI_EXPECT(!lab.arcana.castGravityField(kPlayer, directional({0.0f, 6.0f, 0.0f}, 2.0f, 0.0f)).isNull());
        // Energy through a weightless field: what the fading gravity gives on
        // the way in and out is what gravity gives over those stretches, and
        // nothing is taken: at 3 m it has fallen 9 m less the weightless part.
        f32 speedAt3 = 0.0f;
        for (int i = 0; i < 600 && speedAt3 == 0.0f; ++i) {
            lab.tick();
            if (lab.body(ball).position.y <= 3.0f) speedAt3 = -lab.body(ball).linearVelocity.y;
        }
        // Free fall over 9 m would be 13.29 m/s; the field removes between
        // its inner part (4 m less its two edges) and its whole diameter.
        const f32 edge     = lab.arcana.fieldEdgeWidth(2.0f);
        const f32 fastest  = std::sqrt(2.0f * 9.81f * (9.0f - (4.0f - 2.0f * edge)));
        const f32 slowest  = std::sqrt(2.0f * 9.81f * (9.0f - 4.0f));
        report(std::format("== Through a weightless field (edge {:.2f} m): {:.3f} m/s at 3 m (no braking: between {:.3f} and {:.3f}) ==",
                           edge, speedAt3, slowest, fastest));
        AGI_EXPECT(speedAt3 > slowest - 0.1f && speedAt3 < fastest + 0.1f);
    }
}

// ---------------------------------------------------------------------------
// Ending a field
// ---------------------------------------------------------------------------
void testEndingKeepsConsequences() {
    Lab lab;
    const BodyHandle crate = lab.box(kCrateHalf, {0.0f, kCrateHalf.y + 0.002f, 0.0f});
    lab.run(60);
    const ManifestationHandle field = lab.arcana.castGravityField(kPlayer, directional({0.0f, 1.0f, 0.0f}, 4.0f, -1.0f));
    lab.run(60); // half a second of falling upwards: about 1.2 m up at 4.9 m/s
    const RigidBody before = lab.body(crate);
    AGI_EXPECT(before.linearVelocity.y > 4.0f && before.position.y > 1.0f);
    AGI_EXPECT(lab.arcana.end(field, EndReason::Nullified));
    lab.tick();
    const RigidBody& after = lab.body(crate);
    report(std::format("\n== Field nullified in flight: y {:.4f} -> {:.4f} m, vy {:.4f} -> {:.4f} m/s ==",
                       before.position.y, after.position.y, before.linearVelocity.y, after.linearVelocity.y));
    // One tick of the world's gravity on what it had: nothing is taken back.
    AGI_EXPECT(!after.hasGravityOverride);
    AGI_EXPECT(std::fabs(after.linearVelocity.y - (before.linearVelocity.y - 9.81f * kDt)) < 0.02f);
    AGI_EXPECT(std::fabs(after.position.y - (before.position.y + after.linearVelocity.y * kDt)) < 0.002f);
    // It goes on up on what it had, then comes down.
    f32 peak = after.position.y;
    for (int i = 0; i < 360; ++i) {
        lab.tick();
        peak = std::max(peak, lab.body(crate).position.y);
    }
    AGI_EXPECT(peak > before.position.y + 0.9f); // v^2 / 2g = 1.2 m more
    AGI_EXPECT(lab.body(crate).position.y < 0.5f);
}

// ---------------------------------------------------------------------------
// Sleeping and forces
// ---------------------------------------------------------------------------
void testSleepNeedsSupport() {
    PhysicsWorld world{};
    world.createBody(BodyType::Static, Collider::makeBox({20.0f, 0.5f, 20.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    // Weak gravity in mid-air (v0.5.1 to v0.6.5: asleep after 0.6 s, backlog P17).
    const BodyHandle slow = world.createBody(BodyType::Dynamic, Collider::makeBox({0.2f, 0.2f, 0.2f}), PhysicsMaterial::wood(), {0.0f, 8.0f, 0.0f});
    world.getBodyMut(slow)->gravityScale = 0.005f; // 0.049 m/s^2
    world.getBodyMut(slow)->material.linearDamping = 0.0f;
    // Weightless at rest: nothing would move it, it may sleep where it is.
    const BodyHandle still = world.createBody(BodyType::Dynamic, Collider::makeBox({0.2f, 0.2f, 0.2f}), PhysicsMaterial::wood(), {3.0f, 8.0f, 0.0f});
    world.getBodyMut(still)->gravityScale = 0.0f;
    // Weak gravity on the floor: supported, sleeps.
    const BodyHandle resting = world.createBody(BodyType::Dynamic, Collider::makeBox({0.2f, 0.2f, 0.2f}), PhysicsMaterial::wood(), {6.0f, 0.201f, 0.0f});
    world.getBodyMut(resting)->gravityScale = 0.005f;
    // On a slope held by friction: the support is not along the normal alone.
    const Quat tilt = Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(20.0f));
    world.createBody(BodyType::Static, Collider::makeBox({2.0f, 0.2f, 2.0f}), PhysicsMaterial::stone(), {-8.0f, 1.0f, 0.0f}, tilt);
    const Vec3 slopeUp   = tilt.rotate({0.0f, 1.0f, 0.0f});
    const BodyHandle onSlope = world.createBody(BodyType::Dynamic, Collider::makeBox({0.2f, 0.2f, 0.2f}), PhysicsMaterial::wood(),
                                                Vec3{-8.0f, 1.0f, 0.0f} + slopeUp * 0.402f, tilt);

    for (int i = 0; i < 10 * 120; ++i) {
        world.stepFixed(kDt);
    }
    const f32 fallen = 8.0f - world.getBody(slow)->position.y;
    report(std::format("\n== 10 s: weak gravity in mid-air fell {:.3f} m (free fall: {:.3f}), asleep {}; weightless asleep {};"
                       " weak on the floor asleep {}; on a 20 deg slope asleep {} ==",
                       fallen, 0.5f * 0.005f * 9.81f * 100.0f, world.getBody(slow)->isSleeping, world.getBody(still)->isSleeping,
                       world.getBody(resting)->isSleeping, world.getBody(onSlope)->isSleeping));
    AGI_EXPECT(!world.getBody(slow)->isSleeping);
    AGI_EXPECT(std::fabs(fallen - 2.4525f) < 0.05f); // 0.5 * 0.049 * 10^2: still falling, as free fall says
    AGI_EXPECT(world.getBody(still)->isSleeping);
    AGI_EXPECT(std::fabs(world.getBody(still)->position.y - 8.0f) < 1.0e-4f);
    AGI_EXPECT(world.getBody(resting)->isSleeping);
    AGI_EXPECT(world.getBody(onSlope)->isSleeping);
    // It lands after 17.6 s (7.6 m) and then sleeps like anything else.
    for (int i = 0; i < 15 * 120; ++i) {
        world.stepFixed(kDt);
    }
    AGI_EXPECT(world.getBody(slow)->isSleeping && world.getBody(slow)->position.y < 0.25f);
}

// ---------------------------------------------------------------------------
// Support under a gravity that is not -Y
// ---------------------------------------------------------------------------
void testGroundedFollowsGravity() {
    PhysicsWorld world{};
    world.createBody(BodyType::Static, Collider::makeBox({10.0f, 0.5f, 10.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    world.createBody(BodyType::Static, Collider::makeBox({10.0f, 0.5f, 10.0f}), PhysicsMaterial::stone(), {0.0f, 4.5f, 0.0f}); // ceiling at 4 m
    world.createBody(BodyType::Static, Collider::makeBox({0.5f, 4.0f, 10.0f}), PhysicsMaterial::stone(), {5.5f, 2.0f, 0.0f}); // wall at x = 5
    const Collider cube = Collider::makeBox({0.25f, 0.25f, 0.25f});
    const BodyHandle onFloor   = world.createBody(BodyType::Dynamic, cube, PhysicsMaterial::wood(), {0.0f, 0.251f, 0.0f});
    const BodyHandle onCeiling = world.createBody(BodyType::Dynamic, cube, PhysicsMaterial::wood(), {0.0f, 3.749f, 3.0f});
    const BodyHandle onWall    = world.createBody(BodyType::Dynamic, cube, PhysicsMaterial::wood(), {4.749f, 2.0f, -3.0f});
    const BodyHandle floating  = world.createBody(BodyType::Dynamic, cube, PhysicsMaterial::wood(), {-3.0f, 2.0f, 0.0f});
    for (const BodyHandle h : {onFloor, onCeiling, onWall, floating}) {
        world.getBodyMut(h)->canSleep = false; // a sleeping body has no contacts to read
    }
    {
        RigidBody* b          = world.getBodyMut(onCeiling);
        b->hasGravityOverride = true;
        b->gravityOverride    = {0.0f, 9.81f, 0.0f};
        b                     = world.getBodyMut(onWall);
        b->hasGravityOverride = true;
        b->gravityOverride    = {9.81f, 0.0f, 0.0f};
        world.getBodyMut(floating)->gravityScale = 0.0f;
    }
    for (int i = 0; i < 120; ++i) {
        world.stepFixed(kDt);
    }
    report(std::format("\n== Grounded: floor {}, ceiling (gravity up) {}, wall (gravity +X) {}, weightless {} ==",
                       world.isGrounded(onFloor), world.isGrounded(onCeiling), world.isGrounded(onWall), world.isGrounded(floating)));
    AGI_EXPECT(world.isGrounded(onFloor));
    AGI_EXPECT(world.isGrounded(onCeiling));  // v0.6.5: false, the ceiling's normal points down
    AGI_EXPECT(world.isGrounded(onWall));     // v0.6.5: false
    AGI_EXPECT(!world.isGrounded(floating));  // no gravity, no ground
    AGI_EXPECT(std::fabs(world.getBody(onCeiling)->position.y - 3.75f) < 0.01f);
    AGI_EXPECT(std::fabs(world.getBody(onWall)->position.x - 4.75f) < 0.01f);
    // Support along a direction the caller chooses: what wall and ceiling
    // locomotion asks (v0.6.7).
    AGI_EXPECT(world.isSupported(onWall, {-1.0f, 0.0f, 0.0f}));
    AGI_EXPECT(!world.isSupported(onWall, {0.0f, 1.0f, 0.0f}));
    AGI_EXPECT(world.isSupported(onCeiling, {0.0f, -1.0f, 0.0f}));
    AGI_EXPECT(!world.isSupported(onFloor, {0.0f, 0.0f, 0.0f})); // no direction, no answer
    AGI_EXPECT(!world.isGrounded(BodyHandle{}));
}

// A box sliding along +Z over two flush static tiles that are its ground
// under a gravity along +X (the tiles' -X faces). `ownGravity` gives the box
// that gravity as its own; without it the same push comes as a force and the
// box has no gravity at all, so the seam guard has no direction to prefer:
// what the narrowphase did under any gravity other than -Y until v0.6.5.
struct SeamRun {
    f32 lowestSpeed{0.0f}; // along the slide
    f32 bounce{0.0f};      // highest speed away from the ground
    f32 turned{0.0f};      // highest angular speed
};

SeamRun slideAcrossSeam(bool seam, bool ownGravity, f32 offset) {
    PhysicsWorld world{};
    world.config().gravity = {0.0f, 0.0f, 0.0f};
    const PhysicsMaterial ice = PhysicsMaterial::ice();
    if (seam) {
        world.createBody(BodyType::Static, Collider::makeBox({0.5f, 4.0f, 2.0f}), ice, {0.5f, 0.0f, -2.0f});
        world.createBody(BodyType::Static, Collider::makeBox({0.5f, 4.0f, 2.0f}), ice, {0.5f, 0.0f, 2.0f});
    } else {
        world.createBody(BodyType::Static, Collider::makeBox({0.5f, 4.0f, 4.0f}), ice, {0.5f, 0.0f, 0.0f});
    }
    const Vec3 gravity{9.81f, 0.0f, 0.0f};
    // `offset` shifts the start along the slide: which step first overlaps the
    // second tile, and by how little, depends on it.
    const BodyHandle box = world.createBody(BodyType::Dynamic, Collider::makeBox({0.25f, 0.25f, 0.25f}), ice, {-0.25f, 0.0f, -0.5f - offset});
    {
        RigidBody* b          = world.getBodyMut(box);
        b->hasGravityOverride = ownGravity;
        b->gravityOverride    = ownGravity ? gravity : Vec3::zero();
        b->linearVelocity     = {0.0f, 0.0f, 1.0f};
        b->canSleep           = false;
    }
    SeamRun run{};
    run.lowestSpeed = 1.0f;
    for (int i = 0; i < 120; ++i) {
        if (!ownGravity) {
            RigidBody* b = world.getBodyMut(box);
            b->applyForce(gravity * b->mass);
        }
        world.stepFixed(kDt);
        const RigidBody& b = *world.getBody(box);
        run.lowestSpeed = std::min(run.lowestSpeed, b.linearVelocity.z);
        run.bounce      = std::max(run.bounce, -b.linearVelocity.x);
        run.turned      = std::max(run.turned, b.angularVelocity.length());
    }
    return run;
}

void testSeamGuardFollowsGravity() {
    f32 worstGuarded = 1.0f, worstBlind = 1.0f, worstWhole = 1.0f;
    f32 bounceGuarded = 0.0f, bounceBlind = 0.0f;
    for (int k = 0; k < 24; ++k) {
        const f32 offset      = 0.0007f * static_cast<f32>(k);
        const SeamRun whole   = slideAcrossSeam(false, true, offset);
        const SeamRun guarded = slideAcrossSeam(true, true, offset);
        const SeamRun blind   = slideAcrossSeam(true, false, offset);
        report(std::format("  offset {:.1f} mm: one tile {:.3f} m/s | seam, own gravity {:.3f} m/s (bounce {:.3f}, turn {:.3f})"
                           " | seam, no direction {:.3f} m/s (bounce {:.3f}, turn {:.3f})",
                           offset * 1000.0f, whole.lowestSpeed, guarded.lowestSpeed, guarded.bounce, guarded.turned,
                           blind.lowestSpeed, blind.bounce, blind.turned));
        worstGuarded = std::min(worstGuarded, guarded.lowestSpeed);
        worstBlind   = std::min(worstBlind, blind.lowestSpeed);
        worstWhole   = std::min(worstWhole, whole.lowestSpeed);
        bounceGuarded = std::max(bounceGuarded, guarded.bounce);
        bounceBlind   = std::max(bounceBlind, blind.bounce);
    }
    report(std::format("\n== Sliding 1 m/s over a wall that is the ground (gravity +X): lowest speed {:.3f} m/s on one tile,"
                       " {:.3f} m/s across a seam with the guard following the gravity (bounce {:.3f}), {:.3f} m/s without a direction (bounce {:.3f}) ==",
                       worstWhole, worstGuarded, bounceGuarded, worstBlind, bounceBlind));
    AGI_EXPECT(worstWhole > 0.8f);                 // ice: 0.85 m/s left after a second
    AGI_EXPECT(worstGuarded > worstWhole - 0.02f); // the seam is not felt
    AGI_EXPECT(worstBlind < worstGuarded - 0.05f);  // and without the direction it is: the case is a real one
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testInvertedFieldSettles();
    testRepelFieldSettles();
    testCharacterSettlesInInvertedField();
    testEdgeBrakesOnlyTheOpposition();
    testEndingKeepsConsequences();
    testSleepNeedsSupport();
    testGroundedFollowsGravity();
    testSeamGuardFollowsGravity();

    if (g_failures != 0) {
        std::cerr << g_failures << " gravity stability check(s) failed\n";
        return 1;
    }
    std::cout << "Gravity stability tests passed\n";
    return 0;
}
