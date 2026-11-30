// v0.6.7C Gravity shift: the caster's own gravity as a manifestation of
// ArcanaWorld, against a CharacterController in a closed room. Casting and
// what is refused, one per caster, its time, every way it ends (released,
// expired, replaced, nullified and absorbed by a guard, cleared), what the
// character keeps when it ends (place and motion), regional fields under and
// after it, another caster's shift, somebody else's gravity left alone, a
// world without gravity, and 60, 120 and 240 ticks per second.
// A tick is ArcanaWorld::update, CharacterController::update,
// PhysicsWorld::stepFixed: the order the game uses. `--report` prints.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <memory>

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
    if (g_report) std::cout << text << "\n";
}

constexpr f32      kG      = 9.81f;
constexpr CasterId kCaster = 7u;

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }
bool exactlyUp(const Vec3& v) { return v.x == 0.0f && v.y == 1.0f && v.z == 0.0f; }
f32 angleBetween(const Vec3& a, const Vec3& b) { return std::atan2(Vec3::cross(a, b).length(), Vec3::dot(a, b)); }

// A closed room, 10 x 6 x 10 m inside, floor top at y = 0, a character and an ArcanaWorld.
struct Lab {
    PhysicsWorld                         world{};
    ArcanaWorld                          arcana{world};
    std::unique_ptr<CharacterController> character;
    f32                                  dt{1.0f / 120.0f};
    Guard                                guard{};
    CasterId                             linkCaster{kCaster};
    u32  landings{0};
    bool bad{false};
    f32  deepest{0.0f};
    f32  largestStep{0.0f}; // of the character in one tick, metres

    explicit Lab(f32 tick = 1.0f / 120.0f) : dt(tick) {
        world.config().fixedDeltaTime = tick;
        const auto box = [&](const Vec3& half, const Vec3& at) {
            world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), at);
        };
        box({6.0f, 0.5f, 6.0f}, {0.0f, -0.5f, 0.0f});
        box({6.0f, 0.5f, 6.0f}, {0.0f, 6.5f, 0.0f});
        box({0.5f, 3.0f, 6.0f}, {5.5f, 3.0f, 0.0f});
        box({0.5f, 3.0f, 6.0f}, {-5.5f, 3.0f, 0.0f});
        box({6.0f, 3.0f, 0.5f}, {0.0f, 3.0f, 5.5f});
        box({6.0f, 3.0f, 0.5f}, {0.0f, 3.0f, -5.5f});
        character = std::make_unique<CharacterController>(world);
        character->teleport({0.0f, 0.02f, 0.0f});
        run(40);
        landings = 0;
    }
    void tick(const CharacterInput& input = {}) {
        CharacterLink link{};
        link.controller = character.get();
        link.caster     = linkCaster;
        link.guard      = guard;
        arcana.update(dt, link);
        const Vec3 before = character->position();
        character->update(input, dt);
        world.stepFixed(dt);
        landings += character->events().landed ? 1u : 0u;
        largestStep = std::max(largestStep, (character->position() - before).length());
        const Vec3 p = character->position();
        bad |= !std::isfinite(p.x + p.y + p.z) || !near(character->up().length(), 1.0f, 1.0e-4f);
        const Capsule c = character->capsule();
        for (const RigidBody& b : world.bodies()) {
            if (b.type != BodyType::Static) continue;
            deepest = std::max(deepest, c.radius - SpatialQuery::closestSegmentBody(b, c.pointA, c.pointB).distance);
        }
    }
    void run(int ticks, const CharacterInput& input = {}) {
        for (int i = 0; i < ticks; ++i) tick(input);
    }
    int runUntilStanding(int maxTicks) {
        for (int i = 0; i < maxTicks; ++i) {
            tick();
            if (character->isGrounded() && character->isAlignedToGravity()) return i + 1;
        }
        return maxTicks;
    }
    ManifestationHandle shift(const Vec3& direction, f32 duration = 0.0f, CasterId caster = kCaster) {
        GravityShiftDesc desc{};
        desc.direction = direction;
        desc.duration  = duration;
        return arcana.castGravityShift(caster, desc);
    }
    [[nodiscard]] u32 shifts() const { return arcana.stats().active[static_cast<usize>(ManifestationKind::GravityShift)]; }
};

// ---------------------------------------------------------------------------
void testCastAndRefusals() {
    Lab lab;
    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    const f32 inf = std::numeric_limits<f32>::infinity();
    GravityShiftDesc bad{};
    AGI_EXPECT(lab.arcana.castGravityShift(kNoCaster, bad).isNull());
    bad.direction = Vec3::zero();
    AGI_EXPECT(lab.arcana.castGravityShift(kCaster, bad).isNull());
    bad.direction = {nan, 0.0f, 0.0f};
    AGI_EXPECT(lab.arcana.castGravityShift(kCaster, bad).isNull());
    bad.direction = {inf, 0.0f, 0.0f};
    AGI_EXPECT(lab.arcana.castGravityShift(kCaster, bad).isNull());
    bad = {};
    for (const f32 scale : {-0.1f, nan, inf, lab.arcana.config().maxShiftScale + 0.01f}) {
        bad.scale = scale;
        AGI_EXPECT(lab.arcana.castGravityShift(kCaster, bad).isNull());
    }
    bad          = {};
    bad.duration = nan;
    AGI_EXPECT(lab.arcana.castGravityShift(kCaster, bad).isNull());
    bad           = {};
    bad.intensity = 0.0f;
    AGI_EXPECT(lab.arcana.castGravityShift(kCaster, bad).isNull());
    AGI_EXPECT(lab.arcana.count() == 0u && lab.shifts() == 0u);
    lab.run(5);
    AGI_EXPECT(!lab.character->hasPersonalGravity() && lab.character->isGrounded()); // a refused cast did nothing

    // A good one: any length of direction, the anchor kept, one event.
    GravityShiftDesc good{};
    good.direction = {25.0f, 0.0f, 0.0f};
    good.anchor    = {5.0f, 1.6f, 0.0f};
    const ManifestationHandle h = lab.arcana.castGravityShift(kCaster, good);
    AGI_EXPECT(!h.isNull() && lab.shifts() == 1u);
    const Manifestation* m = lab.arcana.get(h);
    AGI_EXPECT(m != nullptr && m->kind == ManifestationKind::GravityShift && near(m->direction.x, 1.0f, 1.0e-6f) && m->origin.x == 5.0f);
    AGI_EXPECT(m->owner == kCaster && m->energy == lab.arcana.config().shiftEnergy);
    AGI_EXPECT(lab.arcana.find(kCaster, ManifestationKind::GravityShift) == h);
    // Nothing is felt before the update that receives the character.
    AGI_EXPECT(!lab.character->hasPersonalGravity());
    lab.tick();
    AGI_EXPECT(lab.character->hasPersonalGravity() && near(lab.character->personalGravity().x, kG, 1.0e-4f));
    AGI_EXPECT(!lab.character->isGrounded()); // the floor carries no weight any more
    const int ticks = lab.runUntilStanding(600);
    AGI_EXPECT(ticks < 300 && near(lab.character->position().x, 5.0f, 0.005f));
    AGI_EXPECT(angleBetween(lab.character->up(), {-1.0f, 0.0f, 0.0f}) < 1.0e-4f);
    report(std::format("cast towards the wall: standing on it after {} ticks", ticks));
}

// One per caster, its time, and what the character keeps when it ends.
void testLifeAndEnding() {
    Lab lab;
    const ManifestationHandle first = lab.shift({1.0f, 0.0f, 0.0f});
    lab.runUntilStanding(600);
    // Cast again: the first ends (replaced), there is one, and "down" is the new one.
    const ManifestationHandle second = lab.shift({0.0f, 1.0f, 0.0f});
    AGI_EXPECT(!lab.arcana.isActive(first) && lab.arcana.isActive(second) && lab.shifts() == 1u);
    AGI_EXPECT(lab.runUntilStanding(900) < 400 && near(lab.character->position().y, 6.0f, 0.005f));

    // Ended on the ceiling while walking: one tick later the character is
    // where its own motion and the first degrees of its turn took it, with
    // the velocity it had. Nothing is put anywhere.
    CharacterInput walk{};
    walk.move = {0.0f, 0.0f, 1.0f};
    lab.run(60, walk);
    const Vec3 at       = lab.character->position();
    const Vec3 velocity = lab.character->velocity();
    AGI_EXPECT(velocity.length() > 4.0f);
    AGI_EXPECT(lab.arcana.end(second, EndReason::Released, kCaster));
    AGI_EXPECT(lab.character->hasPersonalGravity()); // until the update that takes it back
    lab.tick(walk);
    AGI_EXPECT(!lab.character->hasPersonalGravity());
    AGI_EXPECT((lab.character->position() - at).length() < velocity.length() * lab.dt + 0.09f);
    AGI_EXPECT((lab.character->velocity() - velocity).length() < kG * 1.5f * lab.dt + 0.3f);
    AGI_EXPECT(!lab.character->isGrounded());
    AGI_EXPECT(lab.runUntilStanding(900) < 400 && exactlyUp(lab.character->up()) && near(lab.character->position().y, 0.0f, 0.005f));

    // Its time: a second, to the tick. On a wall when it runs out.
    lab.shift({-1.0f, 0.0f, 0.0f}, 1.0f);
    int lived = 0;
    for (; lived < 400 && lab.shifts() == 1u; ++lived) lab.tick();
    AGI_EXPECT(near(static_cast<f32>(lived) * lab.dt, 1.0f, 2.0f * lab.dt));
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && exactlyUp(lab.character->up()));

    // Cleared (a reset of the game): the next update gives the gravity back.
    lab.shift({0.0f, 0.0f, 1.0f});
    lab.run(3);
    lab.arcana.clear();
    AGI_EXPECT(lab.arcana.count() == 0u);
    lab.tick();
    AGI_EXPECT(!lab.character->hasPersonalGravity());
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && exactlyUp(lab.character->up()));
    AGI_EXPECT(!lab.bad && lab.deepest < 0.005f);
    // No tick moved the character more than a fall and a turn can: nothing teleported.
    AGI_EXPECT(lab.largestStep < 0.30f);
    report(std::format("life and ending: largest move of the character in one tick {:.3f} m, deepest overlap {:.2f} mm", lab.largestStep, lab.deepest * 1000.0f));
}

// The antimagic artifacts, by the contracts they already have: a blade raised
// in guard by the bearer strips what is cast on it (as with an enhancement).
void testArtifacts() {
    const f32 energy = ArcanaConfig{}.shiftEnergy;
    struct Case {
        ArtifactKind artifact;
        bool         guarding;
        f32          room;
        u8           eligibility;
        bool         ends;
        const char*  name;
    };
    const Case cases[] = {
        {ArtifactKind::Nullifier, true, 0.0f, kNullifiable | kAbsorbable, true, "nullifier in guard"},
        {ArtifactKind::Nullifier, false, 0.0f, kNullifiable | kAbsorbable, false, "nullifier not raised"},
        {ArtifactKind::Nullifier, true, 0.0f, kAbsorbable, false, "nullifier, not nullifiable"},
        {ArtifactKind::Absorber, true, energy, kNullifiable | kAbsorbable, true, "absorber with room"},
        {ArtifactKind::Absorber, true, energy - 1.0f, kNullifiable | kAbsorbable, false, "absorber without room"},
        {ArtifactKind::Absorber, true, energy, kNullifiable, false, "absorber, not absorbable"},
        {ArtifactKind::Reflector, true, 0.0f, kEligibleAll, false, "reflector: nothing travels"},
        {ArtifactKind::None, true, 0.0f, kEligibleAll, false, "a plain blade"},
    };
    for (const Case& c : cases) {
        Lab lab;
        GravityShiftDesc desc{};
        desc.direction   = {1.0f, 0.0f, 0.0f};
        desc.eligibility = c.eligibility;
        const ManifestationHandle h = lab.arcana.castGravityShift(kCaster, desc);
        lab.runUntilStanding(600);
        AGI_EXPECT(lab.character->isGrounded() && lab.arcana.isActive(h));
        lab.guard.active     = c.guarding;
        lab.guard.artifact   = c.artifact;
        lab.guard.absorbRoom = c.room;
        lab.tick();
        const ArtifactOutcome out = lab.arcana.guardOutcome();
        check(lab.arcana.isActive(h) == !c.ends, c.name, __FILE__, __LINE__);
        check(lab.character->hasPersonalGravity() == !c.ends, c.name, __FILE__, __LINE__); // stripped in a tick, not felt in it
        if (c.artifact == ArtifactKind::Nullifier) check(out.nullified == (c.ends ? 1u : 0u), c.name, __FILE__, __LINE__);
        if (c.artifact == ArtifactKind::Absorber) {
            check(out.absorbed == (c.ends ? 1u : 0u) && near(out.energyAbsorbed, c.ends ? energy : 0.0f, 1.0e-4f), c.name, __FILE__, __LINE__);
            if (!c.ends && c.guarding && (c.eligibility & kAbsorbable) != 0u) check(out.refused == 1u, c.name, __FILE__, __LINE__);
        }
        check(out.reflected == 0u && out.foreign == 0u, c.name, __FILE__, __LINE__); // its own, and never sent anywhere
        lab.guard = {};
        if (c.ends) {
            check(lab.runUntilStanding(900) < 500 && exactlyUp(lab.character->up()), c.name, __FILE__, __LINE__);
        } else {
            lab.run(60);
            check(lab.character->isGrounded() && near(lab.character->position().x, 5.0f, 0.005f), c.name, __FILE__, __LINE__);
        }
        check(!lab.bad && lab.deepest < 0.005f, c.name, __FILE__, __LINE__);
    }
    // A blade swept through where the bearer stands reaches nothing: the shift
    // is carried by a character, as an enhancement is.
    Lab lab;
    const ManifestationHandle h = lab.shift({1.0f, 0.0f, 0.0f});
    lab.run(10);
    ArtifactSweep sweep{};
    sweep.artifact = ArtifactKind::Nullifier;
    sweep.wielder  = 99u;
    sweep.blade    = Capsule{lab.character->center() - Vec3{0.5f, 0.0f, 0.0f}, lab.character->center() + Vec3{0.5f, 0.0f, 0.0f}, 0.2f};
    AGI_EXPECT(lab.arcana.sweepArtifact(sweep).nullified == 0u && lab.arcana.isActive(h));
}

// Regional fields under, beside and after a shift.
void testWithFields() {
    Lab lab;
    const BodyHandle crate = lab.world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {2.0f, 0.31f, 2.0f});
    lab.run(60);
    // An inverted field over the whole room, cast by somebody else.
    GravityFieldDesc field{};
    field.center = {0.0f, 3.0f, 0.0f};
    field.radius = 12.0f;
    field.scale  = -1.0f;
    const ManifestationHandle region = lab.arcana.castGravityField(31u, field);
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().y, 6.0f, 0.005f));
    // The shift on top of it: the bearer's own gravity has the last word for the bearer...
    const ManifestationHandle own = lab.shift({1.0f, 0.0f, 0.0f});
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().x, 5.0f, 0.005f));
    AGI_EXPECT(near(lab.character->gravity().x, kG * 1.5f, 1.0e-3f));
    AGI_EXPECT(near(lab.character->ambientGravity().y, kG * 1.5f, 1.0e-3f)); // ...and the field is still what is under it
    // ...and for nobody else: the crate is on the ceiling, where the field sent it.
    const RigidBody* body = lab.world.getBody(crate);
    AGI_EXPECT(body->hasGravityOverride && body->gravityOverride.y > 9.0f && body->position.y > 5.0f);
    // The shift ends: the gravity that is left is the field's, not the world's.
    AGI_EXPECT(lab.arcana.end(own, EndReason::Nullified, 99u));
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().y, 6.0f, 0.005f));
    AGI_EXPECT(lab.character->up().y < -0.999f);
    // The field ends: the world's.
    AGI_EXPECT(lab.arcana.end(region, EndReason::Expired));
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && exactlyUp(lab.character->up()));
    // A field cast while the shift lives changes nothing for the bearer, and is felt when the shift ends.
    const ManifestationHandle again = lab.shift({-1.0f, 0.0f, 0.0f});
    lab.runUntilStanding(900);
    field.scale     = 1.0f;
    field.direction = {0.0f, 0.0f, 1.0f};
    lab.arcana.castGravityField(31u, field);
    lab.run(120);
    AGI_EXPECT(lab.character->isGrounded() && near(lab.character->position().x, -5.0f, 0.005f));
    lab.arcana.end(again, EndReason::Released, kCaster);
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().z, 5.0f, 0.005f));
    AGI_EXPECT(!lab.bad && lab.deepest < 0.005f);
}

// Whose it is: another caster's shift is not this character's; somebody
// else's own gravity is not taken away; a world without gravity.
void testOwnership() {
    Lab lab;
    const ManifestationHandle other = lab.shift({1.0f, 0.0f, 0.0f}, 0.0f, 55u);
    lab.run(60);
    AGI_EXPECT(lab.arcana.isActive(other) && !lab.character->hasPersonalGravity() && lab.character->isGrounded());
    AGI_EXPECT(lab.shifts() == 1u);
    const ManifestationHandle mine = lab.shift({0.0f, 0.0f, 1.0f});
    AGI_EXPECT(lab.shifts() == 2u); // one each
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().z, 5.0f, 0.005f));
    // The link is given another caster: this character is that caster's body now.
    lab.arcana.end(mine, EndReason::Released, kCaster);
    lab.linkCaster = 55u;
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().x, 5.0f, 0.005f));
    lab.arcana.end(other, EndReason::Released, 55u);
    lab.linkCaster = kCaster;
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && exactlyUp(lab.character->up()));

    // Somebody else writes the character's own gravity after the shift ended
    // and before the next update: it is theirs, and stays.
    const ManifestationHandle h = lab.shift({1.0f, 0.0f, 0.0f});
    lab.run(5);
    lab.arcana.end(h, EndReason::Released, kCaster);
    lab.character->setPersonalGravity({0.0f, 0.0f, -kG});
    lab.tick();
    AGI_EXPECT(lab.character->hasPersonalGravity() && lab.character->personalGravity().z == -kG);
    lab.character->clearPersonalGravity();
    lab.runUntilStanding(900);

    // No gravity in the world: the shift still gives one.
    Lab space;
    space.world.config().gravity = Vec3::zero();
    space.run(5);
    AGI_EXPECT(space.character->isWeightless());
    space.shift({0.0f, 0.0f, -1.0f});
    space.tick();
    AGI_EXPECT(near(space.character->personalGravity().z, -space.arcana.config().shiftReferenceGravity, 1.0e-4f));
    AGI_EXPECT(space.runUntilStanding(900) < 500 && near(space.character->position().z, -5.0f, 0.005f));
}

// Cast while running, at the top of a jump and many times over: the motion it
// had goes on, and the same things happen at 60, 120 and 240 ticks a second.
void testMotionAndTickRates() {
    Lab lab;
    CharacterInput run{};
    run.move   = {0.0f, 0.0f, 1.0f};
    run.sprint = true;
    lab.run(60, run);
    const Vec3 running = lab.character->velocity();
    lab.shift({1.0f, 0.0f, 0.0f});
    lab.tick(run);
    AGI_EXPECT((lab.character->velocity() - running).length() < 1.0f); // one tick of the new gravity, nothing else
    AGI_EXPECT(lab.character->velocity().z > 7.0f);
    lab.arcana.clear();
    lab.runUntilStanding(900);

    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    lab.tick(jump);
    CharacterInput held{};
    held.jumpHeld = true;
    lab.run(25, held);
    const f32 rising = lab.character->velocity().y;
    AGI_EXPECT(rising > 1.0f);
    lab.shift({0.0f, 0.0f, -1.0f});
    lab.tick(held);
    AGI_EXPECT(near(lab.character->velocity().y, rising, 0.3f));
    AGI_EXPECT(lab.runUntilStanding(900) < 500 && near(lab.character->position().z, -5.0f, 0.005f));
    AGI_EXPECT(!lab.bad && lab.deepest < 0.005f);

    f32 stood[3]{};
    f32 lived[3]{};
    const f32 rates[] = {60.0f, 120.0f, 240.0f};
    for (int k = 0; k < 3; ++k) {
        Lab at(1.0f / rates[k]);
        at.shift({1.0f, 0.0f, 0.0f}, 2.0f);
        for (int i = 0; i < 4000; ++i) {
            at.tick();
            const f32 t = static_cast<f32>(i + 1) * at.dt;
            if (stood[k] == 0.0f && at.character->isGrounded() && at.character->isAlignedToGravity()) stood[k] = t;
            if (lived[k] == 0.0f && at.shifts() == 0u) {
                lived[k] = t;
                break;
            }
        }
        AGI_EXPECT(at.runUntilStanding(4000) < 2000 && exactlyUp(at.character->up()));
        AGI_EXPECT(!at.bad && at.deepest < 0.005f);
    }
    AGI_EXPECT(near(stood[0], stood[1], 0.03f) && near(stood[2], stood[1], 0.03f));
    AGI_EXPECT(near(lived[0], 2.0f, 0.02f) && near(lived[1], 2.0f, 0.02f) && near(lived[2], 2.0f, 0.02f));
    report(std::format("60 / 120 / 240 Hz: standing on the wall at {:.3f} / {:.3f} / {:.3f} s, a shift of 2 s ends at {:.3f} / {:.3f} / {:.3f} s",
                       stood[0], stood[1], stood[2], lived[0], lived[1], lived[2]));
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) g_report |= std::strcmp(argv[i], "--report") == 0;
    testCastAndRefusals();
    testLifeAndEnding();
    testArtifacts();
    testWithFields();
    testOwnership();
    testMotionAndTickRates();
    if (g_failures != 0) {
        std::cerr << g_failures << " gravity shift check(s) failed\n";
        return 1;
    }
    std::cout << "agi_gravity_shift_tests: all checks passed\n";
    return 0;
}
