// v0.6 Arcana tests: manifestations acting on the real PhysicsWorld and the
// real CharacterController, in the order the playable executable uses per
// fixed tick (ArcanaWorld::update, CharacterController::update,
// PhysicsWorld::stepFixed).
//
//   telekinesis   target validation, lift, approach and retreat, mass
//                 response, collision while held, release, throw, removed
//                 target, tick-rate stability, rotation
//   gravity       entering and leaving a field, overlapping fields, ending
//                 and restoring, sleeping bodies, the character, no residue
//   energy slash  travel and expiry, bodies, barriers, the character, guard,
//                 thin walls at long ticks
//   enhancement   scaling without touching the tuning, no stacking, expiry
//   artifacts     nullify (and what it must not undo), reflect (identity,
//                 attribution, no duplication, no endless bouncing), absorb
//                 (within and beyond the room left)
//   lifecycle     clear, world reset, repeated casting, allocations per tick
//   results       (v0.6.1) slash contacts and the guard's outcome, exact with
//                 the event list saturated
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
constexpr CasterId kOther  = 2u;

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }
bool near(const Vec3& a, const Vec3& b, f32 eps) { return (a - b).length() <= eps; }

// The props of the village, as boxes: a wooden crate (76.5 kg), a small one
// (16.5 kg), a barrel (318 kg) and a stone block nobody lifts (1229 kg).
constexpr Vec3 kCrateHalf{0.41f, 0.175f, 0.205f};
constexpr Vec3 kSmallHalf{0.246f, 0.105f, 0.123f};
constexpr Vec3 kBarrelHalf{0.37f, 0.435f, 0.38f};
constexpr Vec3 kBlockHalf{0.40f, 0.40f, 0.40f};

struct Lab {
    PhysicsWorld                         world{};
    ArcanaWorld                          arcana{world};
    std::unique_ptr<CharacterController> character;
    CharacterLink                        link{};
    f32                                  dt{kDt};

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
    // A box resting on the floor at (x, z).
    BodyHandle resting(const Vec3& half, f32 x, f32 z, const PhysicsMaterial& material = PhysicsMaterial::wood()) {
        return box(half, {x, half.y + 0.002f, z}, BodyType::Dynamic, material);
    }

    void addCharacter(const Vec3& feet) {
        character = std::make_unique<CharacterController>(world);
        character->teleport(feet);
        link.controller = character.get();
        link.caster     = kPlayer;
    }

    void tick(const CharacterInput& input = {}) {
        arcana.update(dt, link);
        if (character) {
            character->update(input, dt);
        }
        world.stepFixed(dt);
    }
    void run(int ticks, const CharacterInput& input = {}) {
        for (int i = 0; i < ticks; ++i) tick(input);
    }
    void runSeconds(f32 seconds) { run(static_cast<int>(std::lround(seconds / dt))); }

    [[nodiscard]] const RigidBody& body(BodyHandle handle) const { return *world.getBody(handle); }
    [[nodiscard]] u32 countEvents(EventType type) const {
        u32 n = 0;
        for (const ArcanaEvent& e : arcana.events()) n += (e.type == type) ? 1u : 0u;
        return n;
    }
    [[nodiscard]] const ArcanaEvent* lastEvent(EventType type) const {
        const ArcanaEvent* found = nullptr;
        for (const ArcanaEvent& e : arcana.events()) {
            if (e.type == type) found = &e;
        }
        return found;
    }
};

ManifestationHandle hold(Lab& lab, BodyHandle target, const Vec3& anchor, const Vec3& point, CasterId caster = kPlayer) {
    TelekinesisDesc desc{};
    desc.target    = target;
    desc.anchor    = anchor;
    desc.holdPoint = point;
    return lab.arcana.castTelekinesis(caster, desc);
}

// ---------------------------------------------------------------------------
// Telekinesis
// ---------------------------------------------------------------------------
void testTelekinesisTargets() {
    Lab lab;
    const BodyHandle wall  = lab.box({1.0f, 1.0f, 0.2f}, {0.0f, 1.0f, 5.0f}, BodyType::Static, PhysicsMaterial::stone());
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 3.0f);
    const BodyHandle far   = lab.resting(kCrateHalf, 0.0f, 30.0f);
    const Vec3 eye{0.0f, 1.6f, 0.0f};

    AGI_EXPECT(hold(lab, wall, eye, {0.0f, 2.0f, 3.0f}).isNull());          // static: not eligible
    AGI_EXPECT(hold(lab, BodyHandle{}, eye, {0.0f, 2.0f, 3.0f}).isNull());   // null handle
    AGI_EXPECT(hold(lab, far, eye, {0.0f, 2.0f, 3.0f}).isNull());            // beyond the range
    const BodyHandle gone = lab.resting(kCrateHalf, 3.0f, 3.0f);
    AGI_EXPECT(lab.world.removeBody(gone));
    AGI_EXPECT(hold(lab, gone, eye, {0.0f, 2.0f, 3.0f}).isNull());           // stale handle
    AGI_EXPECT(hold(lab, crate, eye, {std::nanf(""), 2.0f, 3.0f}).isNull()); // not a number
    AGI_EXPECT(lab.arcana.count() == 0u && lab.arcana.events().empty());

    const ManifestationHandle link = hold(lab, crate, eye, {0.0f, 2.0f, 3.0f});
    AGI_EXPECT(!link.isNull() && lab.arcana.isActive(link));
    AGI_EXPECT(lab.arcana.stats().active[static_cast<usize>(ManifestationKind::Telekinesis)] == 1u);
    const Manifestation* m = lab.arcana.get(link);
    AGI_EXPECT(m != nullptr && m->target == crate && m->source == kPlayer && m->owner == kPlayer && m->serial != 0u);
    AGI_EXPECT((m->eligibility & kNullifiable) != 0u && (m->eligibility & kReflectable) == 0u);

    // One hold per caster, one hold per body: the newest takes over.
    const BodyHandle second = lab.resting(kCrateHalf, 1.5f, 3.0f);
    const ManifestationHandle link2 = hold(lab, second, eye, {1.5f, 2.0f, 3.0f});
    AGI_EXPECT(!lab.arcana.isActive(link) && lab.arcana.isActive(link2) && lab.arcana.count() == 1u);
    const ManifestationHandle taken = hold(lab, second, eye, {1.5f, 2.0f, 3.0f}, kOther);
    AGI_EXPECT(!lab.arcana.isActive(link2) && lab.arcana.isActive(taken) && lab.arcana.count() == 1u);
    AGI_EXPECT(lab.arcana.get(link) == nullptr); // a stale handle resolves to nothing
}

struct HoldRun {
    f32 settleTime{-1.0f}; // first time within 3 cm of the hold point and slower than 5 cm/s, staying so
    f32 overshoot{0.0f};   // farthest beyond the hold point along the move
    f32 maxSpeed{0.0f};
    f32 finalError{0.0f};
    f32 finalSpeed{0.0f};
    f32 maxLoad{0.0f};
};

// Lifts a resting box to `target` and watches it for `seconds`.
HoldRun runHold(Lab& lab, BodyHandle body, const Vec3& target, f32 seconds) {
    const Vec3 start = lab.body(body).position;
    const Vec3 eye{start.x, 1.6f, start.z - 3.0f};
    const ManifestationHandle link = hold(lab, body, eye, target);
    AGI_EXPECT(!link.isNull());
    const Vec3 along = (target - start).normalized();
    HoldRun out{};
    const int ticks = static_cast<int>(std::lround(seconds / lab.dt));
    for (int i = 0; i < ticks; ++i) {
        lab.tick();
        const RigidBody& b = lab.body(body);
        const f32 error    = (b.position - target).length();
        const f32 speed    = b.linearVelocity.length();
        out.overshoot      = std::max(out.overshoot, Vec3::dot(b.position - target, along));
        out.maxSpeed       = std::max(out.maxSpeed, speed);
        if (const Manifestation* m = lab.arcana.get(link)) {
            out.maxLoad = std::max(out.maxLoad, m->load);
        }
        const bool settled = error < 0.03f && speed < 0.05f;
        if (settled && out.settleTime < 0.0f) {
            out.settleTime = static_cast<f32>(i + 1) * lab.dt;
        } else if (!settled) {
            out.settleTime = -1.0f;
        }
        out.finalError = error;
        out.finalSpeed = speed;
    }
    return out;
}

void testTelekinesisLiftAndMass() {
    report("\n== Telekinesis: lifting 2 m, by mass (settle = within 3 cm and under 5 cm/s) ==");
    struct Case { const char* name; Vec3 half; PhysicsMaterial material; };
    const Case cases[] = {
        {"small crate", kSmallHalf, PhysicsMaterial::wood()},
        {"crate", kCrateHalf, PhysicsMaterial::wood()},
        {"barrel", kBarrelHalf, PhysicsMaterial::wood()},
    };
    f32 settle[3]{};
    for (usize i = 0; i < 3; ++i) {
        Lab lab;
        const BodyHandle body = lab.resting(cases[i].half, 0.0f, 3.0f, cases[i].material);
        lab.run(30);
        const f32 mass   = lab.body(body).mass;
        const Vec3 target{0.0f, lab.body(body).position.y + 2.0f, 3.0f};
        const HoldRun r  = runHold(lab, body, target, 6.0f);
        settle[i]        = r.settleTime;
        report(std::format("{:12s} {:6.1f} kg: settles in {:.2f} s, overshoot {:.3f} m, top speed {:.2f} m/s, final error {:.4f} m",
                           cases[i].name, mass, r.settleTime, r.overshoot, r.maxSpeed, r.finalError));
        AGI_EXPECT(r.settleTime > 0.0f);                    // it gets there and stays
        AGI_EXPECT(r.finalError < 0.01f && r.finalSpeed < 0.01f); // held, not hunting
        AGI_EXPECT(r.overshoot < 0.03f);                    // critically damped: it does not swing past
        AGI_EXPECT(r.maxSpeed <= lab.arcana.config().telekinesisMaxCarrySpeed + 0.2f);
    }
    // The same force budget on more mass: the heavy body answers more slowly.
    AGI_EXPECT(settle[0] < 1.0f && settle[1] < 1.2f);
    AGI_EXPECT(settle[2] > 2.0f * settle[1]);

    // Too heavy for the force: it does not leave the ground, the hold reports
    // that it is at its limit, and nothing blows up.
    Lab lab;
    const BodyHandle block = lab.resting(kBlockHalf, 0.0f, 3.0f, PhysicsMaterial::stone());
    lab.run(30);
    const f32 y0        = lab.body(block).position.y;
    const HoldRun heavy = runHold(lab, block, {0.0f, y0 + 2.0f, 3.0f}, 3.0f);
    report(std::format("stone block  {:6.1f} kg: rose {:.4f} m, load {:.2f}", lab.body(block).mass, lab.body(block).position.y - y0, heavy.maxLoad));
    AGI_EXPECT(lab.body(block).position.y - y0 < 0.01f);
    AGI_EXPECT(heavy.maxLoad > 1.0f);
    AGI_EXPECT(heavy.maxSpeed < 0.5f);
}

void testTelekinesisMoveCloserAndFarther() {
    Lab lab;
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    lab.run(30);
    const Vec3 eye{0.0f, 1.6f, 0.0f};
    const ManifestationHandle link = hold(lab, crate, eye, {0.0f, 1.6f, 4.0f});
    lab.runSeconds(1.5f);
    AGI_EXPECT(near(lab.body(crate).position, {0.0f, 1.6f, 4.0f}, 0.02f));
    // Farther, closer, sideways: the hold point is all the caster moves.
    const Vec3 points[] = {{0.0f, 1.6f, 9.0f}, {0.0f, 1.6f, 2.0f}, {3.0f, 2.4f, 2.0f}};
    for (const Vec3& p : points) {
        AGI_EXPECT(lab.arcana.setTelekinesisHold(link, eye, p, Quat::identity()));
        f32 beyond = 0.0f;
        const Vec3 from  = lab.body(crate).position;
        const Vec3 along = (p - from).normalized();
        for (int i = 0; i < 300; ++i) {
            lab.tick();
            beyond = std::max(beyond, Vec3::dot(lab.body(crate).position - p, along));
        }
        AGI_EXPECT(near(lab.body(crate).position, p, 0.02f));
        AGI_EXPECT(lab.body(crate).linearVelocity.length() < 0.02f);
        AGI_EXPECT(beyond < 0.05f);
    }
    // A hold point that moves with the caster is followed without lagging
    // behind once the velocity is given (4 m/s sideways for 2 s).
    Vec3 p = points[2];
    for (int i = 0; i < 240; ++i) {
        p.x += 4.0f * kDt;
        lab.arcana.setTelekinesisHold(link, eye + Vec3{p.x - 3.0f, 0.0f, 0.0f}, p, Quat::identity(), {4.0f, 0.0f, 0.0f});
        lab.tick();
    }
    AGI_EXPECT((lab.body(crate).position - p).length() < 0.10f);
    AGI_EXPECT(near(lab.body(crate).linearVelocity.x, 4.0f, 0.1f));
    // Stale handle, wrong numbers: refused, nothing changes.
    AGI_EXPECT(!lab.arcana.setTelekinesisHold(ManifestationHandle{}, eye, p, Quat::identity()));
    AGI_EXPECT(!lab.arcana.setTelekinesisHold(link, eye, {std::nanf(""), 0.0f, 0.0f}, Quat::identity()));
    AGI_EXPECT(near(lab.arcana.get(link)->holdPoint, p, 1.0e-4f));
}

void testTelekinesisCollisions() {
    // A wall between the crate and where the caster wants it: the crate is
    // pressed against the wall with a bounded force and stays on its side.
    Lab lab;
    lab.box({3.0f, 2.0f, 0.15f}, {0.0f, 2.0f, 6.0f}, BodyType::Static, PhysicsMaterial::stone()); // faces z = 5.85 and 6.15
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    lab.run(30);
    const Vec3 eye{0.0f, 1.6f, 0.0f};
    const ManifestationHandle link = hold(lab, crate, eye, {0.0f, 1.5f, 9.0f}); // behind the wall
    f32 maxSpeed = 0.0f, maxZ = 0.0f, lateSpeed = 0.0f;
    for (int i = 0; i < 480; ++i) {
        lab.tick();
        const RigidBody& b = lab.body(crate);
        maxSpeed = std::max(maxSpeed, b.linearVelocity.length());
        maxZ     = std::max(maxZ, b.position.z);
        if (i >= 360) lateSpeed = std::max(lateSpeed, b.linearVelocity.length());
    }
    report(std::format("\n== Telekinesis against a wall: farthest z {:.3f} (wall face 5.85), top speed {:.2f} m/s, speed while pressed {:.3f} m/s ==",
                       maxZ, maxSpeed, lateSpeed));
    AGI_EXPECT(maxZ < 5.85f);                         // the centre never reaches the face, let alone crosses
    AGI_EXPECT(maxSpeed < lab.arcana.config().telekinesisMaxCarrySpeed + 0.5f);
    AGI_EXPECT(lateSpeed < 0.25f);                    // pressed, not bouncing
    AGI_EXPECT(lab.arcana.get(link)->load > 1.0f);    // and the hold knows it is at its limit
    // Brought back, it comes back.
    lab.arcana.setTelekinesisHold(link, eye, {0.0f, 1.5f, 3.0f}, Quat::identity());
    lab.runSeconds(2.0f);
    AGI_EXPECT(near(lab.body(crate).position, {0.0f, 1.5f, 3.0f}, 0.03f));

    // A held crate is still a body: swept through a stack, it knocks it over.
    Lab yard;
    const BodyHandle held = yard.resting(kCrateHalf, -3.0f, 4.0f);
    BodyHandle stack[3];
    for (int i = 0; i < 3; ++i) {
        stack[i] = yard.box(kCrateHalf, {0.0f, kCrateHalf.y + 0.002f + static_cast<f32>(i) * (2.0f * kCrateHalf.y + 0.002f), 4.0f});
    }
    yard.run(240);
    const Vec3 top0 = yard.body(stack[2]).position;
    const ManifestationHandle sweep = hold(yard, held, {-3.0f, 1.6f, 0.0f}, {-3.0f, top0.y, 4.0f});
    yard.runSeconds(1.0f);
    yard.arcana.setTelekinesisHold(sweep, {-3.0f, 1.6f, 0.0f}, {3.0f, top0.y, 4.0f}, Quat::identity());
    yard.runSeconds(2.0f);
    AGI_EXPECT((yard.body(stack[2]).position - top0).length() > 0.3f); // the top crate was pushed off
    AGI_EXPECT(yard.arcana.isActive(sweep));
    bool finite = true;
    for (const RigidBody& b : yard.world.bodies()) {
        finite &= std::isfinite(b.position.x + b.position.y + b.position.z) && b.linearVelocity.length() < 30.0f;
    }
    AGI_EXPECT(finite);
}

void testTelekinesisReleaseAndThrow() {
    Lab lab;
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    lab.run(30);
    const Vec3 eye{0.0f, 1.6f, 0.0f};
    const ManifestationHandle link = hold(lab, crate, eye, {0.0f, 3.0f, 4.0f});
    lab.runSeconds(1.5f);
    lab.arcana.clearEvents();

    // Released: the manifestation is gone at once and the crate is just a
    // crate again, falling under gravity alone.
    AGI_EXPECT(lab.arcana.end(link, EndReason::Released, kPlayer));
    AGI_EXPECT(!lab.arcana.isActive(link) && lab.arcana.count() == 0u);
    AGI_EXPECT(!lab.arcana.end(link, EndReason::Released)); // already ended
    const ArcanaEvent* ended = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(ended != nullptr && ended->reason == EndReason::Released && ended->body == crate);
    const f32 y0 = lab.body(crate).position.y;
    lab.run(36); // 0.3 s
    const f32 fallen   = y0 - lab.body(crate).position.y;
    const f32 freeFall = 0.5f * 9.81f * 0.3f * 0.3f;
    AGI_EXPECT(near(fallen, freeFall, 0.02f));
    AGI_EXPECT(near(lab.body(crate).linearVelocity.y, -9.81f * 0.3f, 0.08f));
    lab.runSeconds(4.0f);
    AGI_EXPECT(lab.body(crate).isSleeping); // back to ordinary rest
    AGI_EXPECT(!lab.body(crate).hasGravityOverride);

    // Thrown: light bodies leave at the throw speed, heavy ones as fast as
    // the impulse allows, and the flight is theirs to keep.
    report("\n== Telekinesis: throw ==");
    struct Case { Vec3 half; };
    const Case cases[] = {{kSmallHalf}, {kCrateHalf}, {kBarrelHalf}};
    f32 speeds[3]{};
    for (usize i = 0; i < 3; ++i) {
        Lab yard;
        const BodyHandle body = yard.resting(cases[i].half, 0.0f, 4.0f);
        yard.run(30);
        const ManifestationHandle h = hold(yard, body, eye, {0.0f, 2.0f, 4.0f});
        yard.runSeconds(4.0f);
        yard.arcana.clearEvents();
        AGI_EXPECT(yard.arcana.throwTelekinesis(h, {1.0f, 0.0f, 0.0f}));
        AGI_EXPECT(!yard.arcana.isActive(h));
        const ArcanaEvent* e = yard.lastEvent(EventType::Ended);
        AGI_EXPECT(e != nullptr && e->reason == EndReason::Thrown);
        speeds[i]      = yard.body(body).linearVelocity.x;
        const f32 mass = yard.body(body).mass;
        const ArcanaConfig& cfg = yard.arcana.config();
        const f32 expected      = std::min(cfg.telekinesisThrowSpeed, cfg.telekinesisThrowImpulse / mass);
        report(std::format("{:6.1f} kg leaves at {:.2f} m/s (expected {:.2f})", mass, speeds[i], expected));
        AGI_EXPECT(near(speeds[i], expected, 0.05f * expected + 0.05f));
        const f32 x0 = yard.body(body).position.x;
        yard.run(24); // 0.2 s later it is still flying: nothing took the throw back
        AGI_EXPECT(yard.body(body).position.x - x0 > 0.15f * expected);
        AGI_EXPECT(yard.arcana.count() == 0u);
    }
    AGI_EXPECT(speeds[0] > speeds[2] + 4.0f);
    AGI_EXPECT(!lab.arcana.throwTelekinesis(link, {1.0f, 0.0f, 0.0f})); // stale handle: nothing
}

void testTelekinesisLostTarget() {
    Lab lab;
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    const BodyHandle other = lab.resting(kCrateHalf, 2.0f, 4.0f);
    lab.run(30);
    const Vec3 eye{0.0f, 1.6f, 0.0f};
    ManifestationHandle link = hold(lab, crate, eye, {0.0f, 2.0f, 4.0f});
    lab.runSeconds(0.5f);
    lab.arcana.clearEvents();
    // The body is removed while held: the hold ends by itself in the next tick.
    AGI_EXPECT(lab.world.removeBody(crate));
    lab.tick();
    AGI_EXPECT(!lab.arcana.isActive(link) && lab.arcana.count() == 0u);
    const ArcanaEvent* e = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(e != nullptr && e->reason == EndReason::TargetLost);
    // The slot is reused by a new body: the old hold must not act on it.
    const BodyHandle reborn = lab.resting(kCrateHalf, 0.0f, 4.0f);
    AGI_EXPECT(reborn.index == crate.index && reborn.generation != crate.generation);
    lab.runSeconds(1.0f);
    AGI_EXPECT(lab.body(reborn).position.y < 0.25f);

    // The body stops being dynamic: no longer something to hold.
    link = hold(lab, other, eye, {2.0f, 2.0f, 4.0f});
    lab.runSeconds(0.3f);
    if (RigidBody* b = lab.world.getBodyMut(other)) {
        b->type = BodyType::Static;
        b->recalculateMassProperties();
    }
    lab.tick();
    AGI_EXPECT(!lab.arcana.isActive(link));

    // Carried too far from its anchor: the link breaks.
    const BodyHandle third = lab.resting(kCrateHalf, -2.0f, 4.0f);
    lab.run(30);
    link = hold(lab, third, eye, {-2.0f, 2.0f, 4.0f});
    lab.runSeconds(0.5f);
    lab.arcana.clearEvents();
    lab.arcana.setTelekinesisHold(link, {0.0f, 1.6f, -40.0f}, {-2.0f, 2.0f, 4.0f}, Quat::identity());
    lab.tick();
    AGI_EXPECT(!lab.arcana.isActive(link));
    e = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(e != nullptr && e->reason == EndReason::OutOfRange);

    // The whole physics world is reset under an active hold.
    Lab reset;
    const BodyHandle body = reset.resting(kCrateHalf, 0.0f, 4.0f);
    const ManifestationHandle h = hold(reset, body, eye, {0.0f, 2.0f, 4.0f});
    reset.runSeconds(0.2f);
    reset.world.clear();
    reset.tick();
    AGI_EXPECT(!reset.arcana.isActive(h) && reset.arcana.count() == 0u);
}

void testTelekinesisTickRatesAndStiffness() {
    report("\n== Telekinesis: the same lift at different tick rates and stiffness ==");
    const f32 rates[] = {60.0f, 120.0f, 240.0f};
    f32 settle[3]{};
    for (usize i = 0; i < 3; ++i) {
        Lab lab;
        lab.dt = 1.0f / rates[i];
        const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 3.0f);
        lab.runSeconds(0.3f);
        const Vec3 target{2.0f, 2.0f, 3.0f};
        const HoldRun r = runHold(lab, crate, target, 3.0f);
        settle[i]       = r.settleTime;
        report(std::format("{:3.0f} Hz: settles in {:.3f} s, overshoot {:.4f} m, top speed {:.2f} m/s, final error {:.5f} m",
                           rates[i], r.settleTime, r.overshoot, r.maxSpeed, r.finalError));
        AGI_EXPECT(r.settleTime > 0.0f && r.finalError < 0.01f && r.overshoot < 0.03f);
    }
    // Same motion whatever the tick: the settle times agree within 0.1 s.
    AGI_EXPECT(std::fabs(settle[0] - settle[2]) < 0.10f && std::fabs(settle[1] - settle[2]) < 0.10f);

    // A spring ten times stiffer than a tick can resolve explicitly
    // (w * dt = 3.1) is still stable: the gains are those of the implicit step.
    Lab stiff;
    stiff.dt = 1.0f / 60.0f;
    stiff.arcana.config().telekinesisFrequency        = 30.0f;
    stiff.arcana.config().telekinesisAngularFrequency = 30.0f;
    const BodyHandle crate = stiff.resting(kSmallHalf, 0.0f, 3.0f);
    stiff.runSeconds(0.3f);
    const HoldRun r = runHold(stiff, crate, {0.0f, 2.0f, 3.0f}, 3.0f);
    report(std::format("30 Hz spring at a 60 Hz tick: final error {:.5f} m, final speed {:.4f} m/s, top speed {:.2f} m/s", r.finalError, r.finalSpeed, r.maxSpeed));
    AGI_EXPECT(r.finalError < 0.01f && r.finalSpeed < 0.02f && r.maxSpeed < 10.0f);
}

void testTelekinesisRotation() {
    Lab lab;
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    lab.run(30);
    const Vec3 eye{0.0f, 1.6f, 0.0f};
    const Vec3 point{0.0f, 2.0f, 4.0f};
    const ManifestationHandle link = hold(lab, crate, eye, point);
    lab.runSeconds(1.0f);
    auto angleTo = [&](const Quat& wanted) {
        const Quat q = wanted * lab.body(crate).rotation.conjugate();
        return 2.0f * std::atan2(Vec3{q.x, q.y, q.z}.length(), std::fabs(q.w));
    };
    const Quat turns[] = {Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, math::radians(90.0f)),
                          Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, math::radians(-70.0f)),
                          Quat::fromAxisAngle(Vec3{1.0f, 1.0f, 0.3f}.normalized(), math::radians(170.0f))};
    for (const Quat& turn : turns) {
        lab.arcana.setTelekinesisHold(link, eye, point, turn);
        f32 maxSpin = 0.0f;
        for (int i = 0; i < 300; ++i) {
            lab.tick();
            maxSpin = std::max(maxSpin, lab.body(crate).angularVelocity.length());
        }
        AGI_EXPECT(angleTo(turn) < math::radians(1.5f));
        AGI_EXPECT(lab.body(crate).angularVelocity.length() < 0.03f);
        AGI_EXPECT(maxSpin < 25.0f);
        AGI_EXPECT(near(lab.body(crate).position, point, 0.03f)); // turning does not let go of it
    }
}

// ---------------------------------------------------------------------------
// Gravity fields
// ---------------------------------------------------------------------------
[[nodiscard]] GravityFieldDesc fieldAt(const Vec3& center, f32 radius, f32 scale) {
    GravityFieldDesc d{};
    d.center = center;
    d.radius = radius;
    d.scale  = scale;
    return d;
}

void testFieldEntryAndExit() {
    // A weightless sphere in mid-air and a ball dropped through it: inside it
    // keeps the speed it came in with, outside it falls again.
    Lab lab;
    const BodyHandle ball = lab.world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::metal(), {0.0f, 12.0f, 0.0f});
    const ManifestationHandle field = lab.arcana.castGravityField(kPlayer, fieldAt({0.0f, 6.0f, 0.0f}, 2.0f, 0.0f));
    AGI_EXPECT(!field.isNull());
    bool wasInside = false, leftAgain = false;
    f32 speedIn = 0.0f, speedOut = 0.0f, gainOutside = 0.0f;
    for (int i = 0; i < 600; ++i) {
        const f32 before = lab.body(ball).linearVelocity.y;
        lab.tick();
        const RigidBody& b = lab.body(ball);
        const bool inside  = (b.position - Vec3{0.0f, 6.0f, 0.0f}).length() <= 2.0f;
        if (b.hasGravityOverride && !wasInside) {
            wasInside = true;
            speedIn   = b.linearVelocity.y;
        }
        if (wasInside && !leftAgain && !b.hasGravityOverride) {
            leftAgain = true;
            speedOut  = before;
        }
        if (leftAgain && b.position.y > 1.0f) {
            gainOutside = b.linearVelocity.y - speedOut;
        }
        // The override follows the centre of the body, tick by tick.
        if (b.position.y > 0.5f && i > 2) {
            AGI_EXPECT(b.hasGravityOverride == inside || std::fabs((b.position - Vec3{0.0f, 6.0f, 0.0f}).length() - 2.0f) < 0.15f);
        }
    }
    report(std::format("\n== Weightless field: enters at {:.3f} m/s, leaves at {:.3f} m/s, then gains {:.2f} m/s ==", speedIn, speedOut, gainOutside));
    AGI_EXPECT(wasInside && leftAgain);
    AGI_EXPECT(speedIn < -8.0f);
    AGI_EXPECT(std::fabs(speedOut - speedIn) < 0.15f); // only air drag inside (metal: 0.02 /s)
    // Below the field it falls again: 3 m from 8.75 m/s is sqrt(v^2 + 2 g h) - v = 2.9 m/s more.
    AGI_EXPECT(gainOutside < -2.5f && gainOutside > -3.2f);
    AGI_EXPECT(!lab.body(ball).hasGravityOverride);
    AGI_EXPECT(lab.arcana.stats().bodiesUnderFields == 0u);
}

void testOverlappingFields() {
    Lab lab(false);
    const Vec3 g = lab.world.config().gravity;
    const Vec3 p{0.0f, 0.0f, 0.0f};
    Vec3 out{};
    AGI_EXPECT(!lab.arcana.fieldGravityAt(p, g, out) && near(out, g, 0.0f)); // no field: the world's gravity

    lab.arcana.config().maxFieldsPerCaster = 8;
    const ManifestationHandle light = lab.arcana.castGravityField(kPlayer, fieldAt({0.0f, 0.0f, 0.0f}, 5.0f, 0.2f));
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out) && near(out, g * 0.2f, 1.0e-6f));
    AGI_EXPECT(!lab.arcana.fieldGravityAt({0.0f, 5.5f, 0.0f}, g, out)); // outside the sphere
    AGI_EXPECT(lab.arcana.fieldGravityAt({0.0f, 5.0f, 0.0f}, g, out));  // the boundary is inside

    // A newer Directional field over it wins where they overlap; the older one
    // still rules where only it reaches.
    lab.arcana.castGravityField(kPlayer, fieldAt({3.0f, 0.0f, 0.0f}, 5.0f, -1.0f));
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out) && near(out, g * -1.0f, 1.0e-6f));
    AGI_EXPECT(lab.arcana.fieldGravityAt({-3.0f, 0.0f, 0.0f}, g, out) && near(out, g * 0.2f, 1.0e-6f));

    // Redirected gravity keeps the world's magnitude along the new direction.
    GravityFieldDesc side = fieldAt({0.0f, 0.0f, 0.0f}, 2.0f, 1.0f);
    side.direction        = {3.0f, 0.0f, 0.0f}; // normalized on cast
    const ManifestationHandle sideways = lab.arcana.castGravityField(kOther, side);
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out) && near(out, Vec3{g.length(), 0.0f, 0.0f}, 1.0e-4f));

    // Attract and Repel add to whatever Directional field rules the point.
    GravityFieldDesc pull = fieldAt({0.0f, 4.0f, 0.0f}, 6.0f, 1.0f);
    pull.mode             = GravityFieldMode::Attract;
    pull.strength         = 10.0f;
    lab.arcana.castGravityField(kOther, pull);
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out) && near(out, Vec3{g.length(), 10.0f, 0.0f}, 1.0e-3f));
    GravityFieldDesc push = fieldAt({-1.0f, 0.0f, 0.0f}, 6.0f, 1.0f);
    push.mode             = GravityFieldMode::Repel;
    push.strength         = 4.0f;
    lab.arcana.castGravityField(kOther, push);
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out) && near(out, Vec3{g.length() + 4.0f, 10.0f, 0.0f}, 1.0e-3f));
    // The radial sum is bounded.
    lab.arcana.config().maxRadialAcceleration = 5.0f;
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out));
    AGI_EXPECT(near((out - Vec3{g.length(), 0.0f, 0.0f}).length(), 5.0f, 1.0e-3f));
    lab.arcana.config().maxRadialAcceleration = 60.0f;

    // A pull fades to nothing at its own centre (no singularity there).
    {
        Lab lone(false);
        lone.arcana.castGravityField(kPlayer, pull);
        Vec3 centre{};
        AGI_EXPECT(lone.arcana.fieldGravityAt({0.0f, 4.0f, 0.0f}, g, centre) && near(centre, g, 0.0f));
        AGI_EXPECT(lone.arcana.fieldGravityAt({0.0f, 4.5f, 0.0f}, g, centre) && near(centre, g + Vec3{0.0f, -5.0f, 0.0f}, 1.0e-4f));
        AGI_EXPECT(lone.arcana.fieldGravityAt({0.0f, 7.0f, 0.0f}, g, centre) && near(centre, g + Vec3{0.0f, -10.0f, 0.0f}, 1.0e-4f));
    }
    // Ending the newest Directional field hands the point back to the one before.
    AGI_EXPECT(lab.arcana.end(sideways, EndReason::Released));
    AGI_EXPECT(lab.arcana.fieldGravityAt(p, g, out) && near(out, g * -1.0f + Vec3{4.0f, 10.0f, 0.0f}, 1.0e-3f));

    // The rule follows casting order, not where the records happen to sit:
    // the same fields reached through a different history of removals give
    // the same gravity, bit for bit.
    Lab a(false), b(false);
    a.arcana.config().maxFieldsPerCaster = 8;
    b.arcana.config().maxFieldsPerCaster = 8;
    GravityFieldDesc f1 = fieldAt({0.0f, 0.0f, 0.0f}, 6.0f, 0.3f);
    GravityFieldDesc f2 = pull;
    GravityFieldDesc f3 = push;
    GravityFieldDesc f4 = fieldAt({1.0f, 0.0f, 0.0f}, 6.0f, 2.5f);
    a.arcana.castGravityField(kPlayer, f1);
    a.arcana.castGravityField(kPlayer, f2);
    a.arcana.castGravityField(kPlayer, f3);
    a.arcana.castGravityField(kPlayer, f4);
    const ManifestationHandle extra1 = b.arcana.castGravityField(kPlayer, fieldAt({0.0f, 0.0f, 0.0f}, 9.0f, 7.0f));
    b.arcana.castGravityField(kPlayer, f1);
    const ManifestationHandle extra2 = b.arcana.castGravityField(kPlayer, pull);
    b.arcana.castGravityField(kPlayer, f2);
    b.arcana.castGravityField(kPlayer, f3);
    b.arcana.castGravityField(kPlayer, f4);
    b.arcana.end(extra1, EndReason::Released); // swap-and-pop reorders the store
    b.arcana.end(extra2, EndReason::Released);
    Vec3 ga{}, gb{};
    const Vec3 probes[] = {{0.0f, 0.0f, 0.0f}, {0.7f, 1.3f, -2.1f}, {-2.0f, 3.0f, 0.5f}};
    for (const Vec3& probe : probes) {
        AGI_EXPECT(a.arcana.fieldGravityAt(probe, g, ga) && b.arcana.fieldGravityAt(probe, g, gb));
        AGI_EXPECT(ga.x == gb.x && ga.y == gb.y && ga.z == gb.z);
    }

    // The per-caster limit ends the oldest field instead of piling them up.
    Lab limit(false);
    ManifestationHandle fields[5];
    for (int i = 0; i < 5; ++i) {
        fields[i] = limit.arcana.castGravityField(kPlayer, fieldAt({static_cast<f32>(i) * 20.0f, 0.0f, 0.0f}, 2.0f, 0.5f));
    }
    AGI_EXPECT(limit.arcana.count() == 3u);
    AGI_EXPECT(!limit.arcana.isActive(fields[0]) && !limit.arcana.isActive(fields[1]) && limit.arcana.isActive(fields[2]));
    const ArcanaEvent* replaced = nullptr;
    for (const ArcanaEvent& e : limit.arcana.events()) {
        if (e.type == EventType::Ended) replaced = &e;
    }
    AGI_EXPECT(replaced != nullptr && replaced->reason == EndReason::Replaced);
    // Refused: bad numbers create nothing.
    AGI_EXPECT(limit.arcana.castGravityField(kPlayer, fieldAt({0.0f, 0.0f, 0.0f}, -1.0f, 1.0f)).isNull());
    AGI_EXPECT(limit.arcana.castGravityField(kPlayer, fieldAt({std::nanf(""), 0.0f, 0.0f}, 1.0f, 1.0f)).isNull());
    AGI_EXPECT(limit.arcana.count() == 3u);
    AGI_EXPECT(light.index != 0xFFFFFFFFu);
}

void testFieldEndingRestores() {
    // Crates asleep on the floor; one group inside an inverted field, one far away.
    Lab lab;
    BodyHandle inside[3], outside[3];
    for (int i = 0; i < 3; ++i) {
        inside[i]  = lab.resting(kCrateHalf, static_cast<f32>(i) * 1.2f - 1.2f, 0.0f);
        outside[i] = lab.resting(kCrateHalf, static_cast<f32>(i) * 1.2f + 30.0f, 0.0f);
    }
    lab.runSeconds(2.0f);
    for (int i = 0; i < 3; ++i) {
        AGI_EXPECT(lab.body(inside[i]).isSleeping && lab.body(outside[i]).isSleeping);
    }
    const ManifestationHandle field = lab.arcana.castGravityField(kPlayer, fieldAt({0.0f, 0.5f, 0.0f}, 3.0f, -1.0f));
    lab.runSeconds(0.5f);
    f32 rise[3]{};
    for (int i = 0; i < 3; ++i) {
        const RigidBody& b = lab.body(inside[i]);
        AGI_EXPECT(!b.isSleeping && b.hasGravityOverride); // the field woke what it changed
        AGI_EXPECT(b.linearVelocity.y > 1.0f || b.position.y > 1.0f);
        AGI_EXPECT(lab.body(outside[i]).isSleeping);        // and only that
        AGI_EXPECT(!lab.body(outside[i]).hasGravityOverride);
        rise[i] = b.position.y;
    }
    AGI_EXPECT(lab.arcana.stats().bodiesUnderFields >= 1u);

    // Ended (as an artifact would end it): every body has the world's gravity
    // back before the next step, and what the field already did stays done:
    // the crates are where they rose to, moving as they were.
    const Vec3 velocity = lab.body(inside[1]).linearVelocity;
    AGI_EXPECT(lab.arcana.end(field, EndReason::Nullified, kOther));
    for (int i = 0; i < 3; ++i) {
        AGI_EXPECT(!lab.body(inside[i]).hasGravityOverride);
        AGI_EXPECT(lab.body(inside[i]).position.y == rise[i]);
    }
    AGI_EXPECT(near(lab.body(inside[1]).linearVelocity, velocity, 0.0f));
    AGI_EXPECT(lab.arcana.stats().bodiesUnderFields == 0u);
    lab.runSeconds(6.0f);
    for (int i = 0; i < 3; ++i) {
        AGI_EXPECT(lab.body(inside[i]).position.y < 1.0f && lab.body(inside[i]).isSleeping); // fell back and rest
        AGI_EXPECT(lab.body(outside[i]).isSleeping);
    }

    // A field with a duration ends by itself, with the same restoration.
    GravityFieldDesc brief = fieldAt({0.0f, 0.5f, 0.0f}, 3.0f, 0.0f);
    brief.duration         = 0.5f;
    const ManifestationHandle timed = lab.arcana.castGravityField(kPlayer, brief);
    lab.arcana.clearEvents();
    lab.runSeconds(0.25f);
    AGI_EXPECT(lab.arcana.isActive(timed) && lab.body(inside[0]).hasGravityOverride);
    lab.runSeconds(0.5f);
    AGI_EXPECT(!lab.arcana.isActive(timed) && !lab.body(inside[0]).hasGravityOverride);
    const ArcanaEvent* e = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(e != nullptr && e->reason == EndReason::Expired);
}

void testFieldsAndSleeping() {
    // Bodies inside a field that does not change may sleep there: the field
    // writes a body only when its gravity changes.
    Lab lab;
    BodyHandle crates[4];
    for (int i = 0; i < 4; ++i) {
        crates[i] = lab.resting(kCrateHalf, static_cast<f32>(i) * 1.1f - 1.6f, 0.0f);
    }
    // A sleeping pile far from any field, as the rest of a village would be.
    std::vector<BodyHandle> village;
    for (int i = 0; i < 40; ++i) {
        village.push_back(lab.resting(kCrateHalf, 25.0f + static_cast<f32>(i % 8) * 1.2f, 25.0f + static_cast<f32>(i / 8) * 1.2f));
    }
    lab.runSeconds(2.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u);

    lab.arcana.castGravityField(kPlayer, fieldAt({0.0f, 0.5f, 0.0f}, 4.0f, 2.5f)); // heavier, still downwards
    lab.tick();
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 4u); // woken once by the change, and nobody else
    lab.runSeconds(2.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u); // asleep again under the field
    for (const BodyHandle h : crates) {
        AGI_EXPECT(lab.body(h).isSleeping && lab.body(h).hasGravityOverride);
        AGI_EXPECT(near(lab.body(h).gravityOverride, lab.world.config().gravity * 2.5f, 1.0e-6f));
    }
    for (const BodyHandle h : village) {
        AGI_EXPECT(lab.body(h).isSleeping && !lab.body(h).hasGravityOverride);
    }
    AGI_EXPECT(lab.arcana.stats().bodiesUnderFields == 4u);
    // A pull towards a point is a function of position: at rest it is
    // constant, so even there the bodies may sleep.
    GravityFieldDesc pull = fieldAt({0.0f, 0.2f, 0.0f}, 4.0f, 1.0f);
    pull.mode             = GravityFieldMode::Attract;
    pull.strength         = 4.0f; // weaker than friction can hold at 2.5 g
    lab.arcana.castGravityField(kPlayer, pull);
    lab.runSeconds(4.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u);
    for (const BodyHandle h : village) {
        AGI_EXPECT(lab.body(h).isSleeping);
    }
    // Everything ends: everything inside wakes to the world's gravity once, then rests.
    lab.arcana.clear();
    lab.tick();
    for (const BodyHandle h : crates) {
        AGI_EXPECT(!lab.body(h).hasGravityOverride);
    }
    lab.runSeconds(2.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u);
}

void testFieldsAndTheCharacter() {
    report("\n== Gravity fields and the character ==");
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    CharacterInput holdJump{};
    holdJump.jumpHeld = true;

    auto apex = [&](f32 scale, bool withField) {
        Lab lab;
        lab.addCharacter({0.0f, 0.0f, 0.0f});
        lab.run(60);
        if (withField) {
            lab.arcana.castGravityField(kOther, fieldAt({0.0f, 2.0f, 0.0f}, 12.0f, scale));
            lab.run(2);
        }
        lab.tick(jump);
        f32 top = 0.0f;
        for (int i = 0; i < 1200 && (i < 10 || !lab.character->isGrounded()); ++i) {
            lab.tick(holdJump);
            top = std::max(top, lab.character->position().y);
        }
        AGI_EXPECT(lab.character->isGrounded());
        return top;
    };
    const f32 plain = apex(1.0f, false);
    const f32 light = apex(0.5f, true);
    const f32 heavy = apex(2.0f, true);
    report(std::format("jump apex: {:.3f} m with no field, {:.3f} m at half gravity, {:.3f} m at double gravity", plain, light, heavy));
    // The legs give the same take-off speed; the field decides how far it carries.
    AGI_EXPECT(near(plain, 1.15f, 0.02f));
    AGI_EXPECT(near(light, 2.0f * plain, 0.06f));
    AGI_EXPECT(near(heavy, 0.5f * plain, 0.03f));

    // Inverted gravity lifts the character off the ground while it lasts; when
    // the field ends the character comes down and stands again.
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    lab.run(60);
    const Vec3 worldGravity = lab.character->gravity();
    GravityFieldDesc up     = fieldAt({0.0f, 1.0f, 0.0f}, 5.0f, -1.0f);
    up.duration             = 1.5f;
    const ManifestationHandle field = lab.arcana.castGravityField(kOther, up);
    bool crushed = false, finite = true, leftGround = false;
    f32 highest  = 0.0f;
    for (int i = 0; i < 1200; ++i) {
        lab.tick();
        const Vec3 p = lab.character->position();
        crushed     |= lab.character->events().crushed;
        finite      &= std::isfinite(p.x + p.y + p.z);
        leftGround  |= !lab.character->isGrounded();
        highest      = std::max(highest, p.y);
    }
    report(std::format("inverted field for 1.5 s: rose to {:.2f} m, back at y = {:.3f}", highest, lab.character->position().y));
    AGI_EXPECT(leftGround && highest > 2.0f);
    AGI_EXPECT(!lab.arcana.isActive(field));
    AGI_EXPECT(finite && !crushed);
    AGI_EXPECT(lab.character->isGrounded() && near(lab.character->position().y, 0.0f, 0.01f));
    AGI_EXPECT(near(lab.character->gravity(), worldGravity, 0.0f)); // nothing of the field is left on it

    // Walking out of a field is leaving it; ending every field while inside too.
    Lab walk;
    walk.addCharacter({0.0f, 0.0f, 0.0f});
    walk.run(30);
    walk.arcana.castGravityField(kOther, fieldAt({0.0f, 1.0f, 0.0f}, 3.0f, 0.25f));
    walk.run(5);
    AGI_EXPECT(near(walk.character->gravity(), worldGravity * 0.25f, 1.0e-5f));
    CharacterInput forward{};
    forward.move = {1.0f, 0.0f, 0.0f};
    walk.run(240, forward); // 2 s at 4.6 m/s: far outside
    AGI_EXPECT(walk.character->position().x > 6.0f);
    AGI_EXPECT(near(walk.character->gravity(), worldGravity, 0.0f));
    walk.character->teleport({0.0f, 0.0f, 0.0f});
    walk.run(5);
    AGI_EXPECT(near(walk.character->gravity(), worldGravity * 0.25f, 1.0e-5f));
    walk.arcana.clear();
    walk.run(1);
    AGI_EXPECT(near(walk.character->gravity(), worldGravity, 0.0f));
}

void testNoGravityResidue() {
    // Fields cast, moved over bodies, overlapped and ended a few hundred
    // times: at the end no body and no character keeps anything of them.
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    std::vector<BodyHandle> crates;
    for (int i = 0; i < 16; ++i) {
        crates.push_back(lab.resting(i % 2 == 0 ? kCrateHalf : kSmallHalf, static_cast<f32>(i % 4) * 1.5f - 2.0f, static_cast<f32>(i / 4) * 1.5f + 2.0f));
    }
    lab.run(60);
    u32 seed = 12345u;
    auto next = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<f32>((seed >> 8u) & 0xFFFFu) / 65535.0f;
    };
    std::vector<ManifestationHandle> live;
    for (int cycle = 0; cycle < 300; ++cycle) {
        GravityFieldDesc d = fieldAt({next() * 8.0f - 4.0f, next() * 2.0f, next() * 8.0f}, 1.0f + next() * 4.0f, next() * 3.0f - 1.0f);
        const f32 kind     = next();
        d.mode             = kind < 0.6f ? GravityFieldMode::Directional : (kind < 0.8f ? GravityFieldMode::Attract : GravityFieldMode::Repel);
        d.strength         = 4.0f + next() * 12.0f;
        d.duration         = next() < 0.3f ? 0.05f + next() * 0.2f : 0.0f;
        live.push_back(lab.arcana.castGravityField(1u + static_cast<CasterId>(cycle % 3), d));
        lab.run(1 + static_cast<int>(next() * 6.0f));
        if (next() < 0.5f && !live.empty()) {
            const usize pick = static_cast<usize>(next() * static_cast<f32>(live.size() - 1u));
            lab.arcana.end(live[pick], EndReason::Released);
        }
        lab.arcana.clearEvents();
    }
    AGI_EXPECT(lab.arcana.count() <= 9u); // three casters, three fields each at most
    for (const ManifestationHandle h : live) {
        lab.arcana.end(h, EndReason::Released);
    }
    AGI_EXPECT(lab.arcana.count() == 0u && lab.arcana.stats().bodiesUnderFields == 0u);
    for (const RigidBody& b : lab.world.bodies()) {
        AGI_EXPECT(!b.hasGravityOverride && near(b.gravityOverride, Vec3::zero(), 0.0f));
        AGI_EXPECT(std::isfinite(b.position.x + b.position.y + b.position.z));
    }
    lab.tick();
    AGI_EXPECT(near(lab.character->gravity(), lab.world.config().gravity * lab.character->config().gravityScale, 0.0f));
    AGI_EXPECT(lab.character->modifiers() == CharacterModifiers{});
    lab.runSeconds(8.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u); // and the world comes to rest as before
}

// ---------------------------------------------------------------------------
// Energy slash
// ---------------------------------------------------------------------------
[[nodiscard]] EnergySlashDesc slashFrom(const Vec3& origin, const Vec3& direction) {
    EnergySlashDesc d{};
    d.origin    = origin;
    d.direction = direction;
    return d;
}

void testSlashTravel() {
    report("\n== Energy slash: travel ==");
    const f32 rates[] = {30.0f, 60.0f, 120.0f, 240.0f};
    f32 life[4]{};
    for (usize i = 0; i < 4; ++i) {
        Lab lab;
        lab.dt = 1.0f / rates[i];
        EnergySlashDesc d = slashFrom({0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 2.0f}); // direction is normalized on cast
        const ManifestationHandle slash = lab.arcana.castEnergySlash(kPlayer, d);
        AGI_EXPECT(!slash.isNull());
        const Manifestation* m = lab.arcana.get(slash);
        AGI_EXPECT(near(m->direction, {0.0f, 0.0f, 1.0f}, 1.0e-6f) && near(std::fabs(m->lateral.x), 1.0f, 1.0e-5f));
        f32 last = 0.0f;
        int ticks = 0;
        while (lab.arcana.isActive(slash) && ticks < 2000) {
            lab.tick();
            ++ticks;
            if (const Manifestation* now = lab.arcana.get(slash)) {
                AGI_EXPECT(now->position.z > last); // always forwards
                last = now->position.z;
            }
        }
        life[i] = static_cast<f32>(ticks) * lab.dt;
        const ArcanaEvent* e = lab.lastEvent(EventType::Ended);
        AGI_EXPECT(e != nullptr && e->reason == EndReason::Expired);
        AGI_EXPECT(near(e->position.z, d.range, 0.01f)); // it ends where its range ends, at any tick
        report(std::format("{:3.0f} Hz: lives {:.3f} s, ends at z = {:.3f} m", rates[i], life[i], e->position.z));
    }
    for (usize i = 0; i < 4; ++i) {
        AGI_EXPECT(near(life[i], 28.0f / 24.0f, 1.0f / rates[i] + 1.0e-3f));
    }
    Lab lab;
    AGI_EXPECT(lab.arcana.castEnergySlash(kPlayer, slashFrom({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f})).isNull()); // no direction
    EnergySlashDesc bad = slashFrom({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    bad.speed           = 0.0f;
    AGI_EXPECT(lab.arcana.castEnergySlash(kPlayer, bad).isNull());
    AGI_EXPECT(lab.arcana.count() == 0u);
}

void testSlashHitsBodiesAndBarriers() {
    report("\n== Energy slash: bodies and barriers ==");
    // The same crate, hit at four tick lengths: the same impulse every time.
    const f32 rates[] = {30.0f, 60.0f, 120.0f, 240.0f};
    for (const f32 rate : rates) {
        Lab lab;
        lab.dt = 1.0f / rate;
        const BodyHandle crate = lab.box(kCrateHalf, {0.0f, 1.5f, 9.37f}); // not on a multiple of any tick's travel
        if (RigidBody* b = lab.world.getBodyMut(crate)) {
            b->gravityScale = 0.0f; // hangs in the path
        }
        const ManifestationHandle slash = lab.arcana.castEnergySlash(kPlayer, slashFrom({0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 1.0f}));
        int ticks = 0;
        while (lab.arcana.isActive(slash) && ticks < 1000) {
            lab.tick();
            ++ticks;
        }
        const ArcanaEvent* hit = lab.lastEvent(EventType::SlashHitBody);
        AGI_EXPECT(hit != nullptr && hit->body == crate);
        const ArcanaEvent* end = lab.lastEvent(EventType::Ended);
        AGI_EXPECT(end != nullptr && end->reason == EndReason::Impact);
        const f32 expected = lab.arcana.config().slashBodyImpulse / lab.body(crate).mass;
        report(std::format("{:3.0f} Hz: crate hit at z = {:.3f} m after {:.3f} s, leaves at {:.2f} m/s (expected {:.2f})",
                           rate, hit != nullptr ? hit->position.z : 0.0f, static_cast<f32>(ticks) * lab.dt,
                           lab.body(crate).linearVelocity.z, expected));
        AGI_EXPECT(hit != nullptr && near(hit->position.z, 9.37f - kCrateHalf.z, 0.02f)); // on its near face
        AGI_EXPECT(near(lab.body(crate).linearVelocity.z, expected, 0.1f));
    }

    // A wall 4 cm thick and a slash that crosses 2 m per tick: stopped, and
    // what stands behind the wall is not touched.
    Lab lab;
    lab.dt = 1.0f / 30.0f;
    const BodyHandle wall   = lab.box({2.0f, 2.0f, 0.02f}, {0.0f, 2.0f, 7.31f}, BodyType::Static, PhysicsMaterial::stone());
    const BodyHandle behind = lab.resting(kCrateHalf, 0.0f, 9.0f);
    lab.run(30);
    EnergySlashDesc fast = slashFrom({0.0f, 0.3f, 0.0f}, {0.0f, 0.0f, 1.0f});
    fast.speed           = 60.0f;
    const ManifestationHandle slash = lab.arcana.castEnergySlash(kPlayer, fast);
    lab.run(30);
    AGI_EXPECT(!lab.arcana.isActive(slash));
    const ArcanaEvent* hit = lab.lastEvent(EventType::SlashHitBody);
    AGI_EXPECT(hit != nullptr && hit->body == wall && hit->magnitude == 0.0f);
    AGI_EXPECT(hit != nullptr && hit->position.z < 7.30f);
    AGI_EXPECT(lab.body(behind).linearVelocity.length() < 1.0e-3f && lab.body(behind).isSleeping == lab.body(behind).isSleeping);
    AGI_EXPECT(near(lab.body(behind).position.z, 9.0f, 1.0e-3f));

    // A light body is pushed, not fired away.
    Lab cap;
    const BodyHandle tiny = cap.box({0.1f, 0.1f, 0.1f}, {0.0f, 1.5f, 5.0f});
    if (RigidBody* b = cap.world.getBodyMut(tiny)) b->gravityScale = 0.0f;
    cap.arcana.castEnergySlash(kPlayer, slashFrom({0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 1.0f}));
    cap.run(60);
    AGI_EXPECT(cap.body(tiny).linearVelocity.length() <= cap.arcana.config().slashMaxBodySpeed + 0.01f);
    AGI_EXPECT(cap.body(tiny).linearVelocity.z > 5.0f);
}

void testSlashAndTheCharacter() {
    report("\n== Energy slash: the character and the guard ==");
    auto fire = [](Lab& lab, CasterId caster) {
        return lab.arcana.castEnergySlash(caster, slashFrom({0.0f, 1.0f, 12.0f}, {0.0f, 0.0f, -1.0f}));
    };
    // Unguarded: knocked back by impulse / mass.
    {
        Lab lab;
        lab.addCharacter({0.0f, 0.0f, 0.0f});
        lab.run(60);
        const ManifestationHandle slash = fire(lab, kOther);
        f32 peak = 0.0f;
        for (int i = 0; i < 240; ++i) {
            lab.tick();
            peak = std::max(peak, -lab.character->velocity().z);
        }
        AGI_EXPECT(!lab.arcana.isActive(slash));
        const ArcanaEvent* hit = lab.lastEvent(EventType::SlashHitCharacter);
        AGI_EXPECT(hit != nullptr && hit->actor == kPlayer && hit->source == kOther);
        const f32 expected = lab.arcana.config().slashCharacterImpulse / lab.character->config().mass;
        report(std::format("unguarded: knocked back at {:.2f} m/s (impulse / mass = {:.2f}), ends at z = {:.2f}", peak, expected, lab.character->position().z));
        AGI_EXPECT(peak > 0.85f * expected && peak < 1.05f * expected);
        AGI_EXPECT(lab.character->position().z < -0.3f);
        AGI_EXPECT(lab.lastEvent(EventType::Ended)->reason == EndReason::Impact);
    }
    // A caster's own slash goes through its caster.
    {
        Lab lab;
        lab.addCharacter({0.0f, 0.0f, 0.0f});
        lab.run(60);
        const ManifestationHandle slash = fire(lab, kPlayer);
        lab.runSeconds(0.8f);
        AGI_EXPECT(lab.arcana.isActive(slash) && lab.arcana.get(slash)->position.z < -5.0f);
        AGI_EXPECT(lab.countEvents(EventType::SlashHitCharacter) == 0u);
        AGI_EXPECT(lab.character->velocity().length() < 1.0e-3f);
    }
    // Guarding towards it with plain steel: stopped, a quarter of the push.
    {
        Lab lab;
        lab.addCharacter({0.0f, 0.0f, 0.0f});
        lab.run(60);
        lab.link.guard.active    = true;
        lab.link.guard.direction = {0.0f, 0.0f, 1.0f};
        const ManifestationHandle slash = fire(lab, kOther);
        f32 peak = 0.0f;
        for (int i = 0; i < 240; ++i) {
            lab.tick();
            peak = std::max(peak, -lab.character->velocity().z);
        }
        const f32 full = lab.arcana.config().slashCharacterImpulse / lab.character->config().mass;
        report(std::format("guarded: pushed at {:.2f} m/s ({:.0f}% of {:.2f})", peak, 100.0f * peak / full, full));
        AGI_EXPECT(!lab.arcana.isActive(slash));
        AGI_EXPECT(lab.countEvents(EventType::SlashBlocked) == 1u && lab.countEvents(EventType::SlashHitCharacter) == 0u);
        AGI_EXPECT(lab.lastEvent(EventType::Ended)->reason == EndReason::Blocked);
        AGI_EXPECT(peak < 0.30f * full && peak > 0.15f * full);
    }
    // Guarding the wrong way is not guarding.
    {
        Lab lab;
        lab.addCharacter({0.0f, 0.0f, 0.0f});
        lab.run(60);
        lab.link.guard.active    = true;
        lab.link.guard.direction = {0.0f, 0.0f, -1.0f};
        fire(lab, kOther);
        lab.runSeconds(1.0f);
        AGI_EXPECT(lab.countEvents(EventType::SlashHitCharacter) == 1u && lab.countEvents(EventType::SlashBlocked) == 0u);
    }
}

// ---------------------------------------------------------------------------
// Enhancement
// ---------------------------------------------------------------------------
void testEnhancement() {
    report("\n== Enhancement ==");
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    lab.run(60);
    const CharacterConfig tuning = lab.character->config();
    CharacterInput forward{};
    forward.move = {1.0f, 0.0f, 0.0f};
    lab.run(120, forward);
    const f32 baseSpeed = lab.character->velocity().length();
    AGI_EXPECT(near(baseSpeed, tuning.walkSpeed, 0.01f));

    EnhancementDesc desc{};
    desc.duration = 2.0f;
    const ManifestationHandle boost = lab.arcana.castEnhancement(kPlayer, desc);
    AGI_EXPECT(!boost.isNull());
    lab.run(120, forward);
    const f32 boosted = lab.character->velocity().length();
    report(std::format("walk {:.2f} m/s, enhanced {:.2f} m/s (x{:.2f})", baseSpeed, boosted, boosted / baseSpeed));
    AGI_EXPECT(near(boosted, tuning.walkSpeed * desc.speedScale, 0.02f));
    AGI_EXPECT(lab.character->modifiers().speedScale == desc.speedScale);
    // The tuning itself is never touched: nothing to restore, nothing to get wrong.
    AGI_EXPECT(lab.character->config().walkSpeed == tuning.walkSpeed && lab.character->config().jumpHeight == tuning.jumpHeight &&
               lab.character->config().sprintSpeed == tuning.sprintSpeed);

    // Cast again and again: it is replaced, never stacked.
    for (int i = 0; i < 6; ++i) {
        lab.arcana.castEnhancement(kPlayer, desc);
        lab.run(3, forward);
    }
    AGI_EXPECT(lab.arcana.count() == 1u);
    AGI_EXPECT(lab.character->modifiers().speedScale == desc.speedScale);
    lab.run(60, forward);
    AGI_EXPECT(near(lab.character->velocity().length(), tuning.walkSpeed * desc.speedScale, 0.02f));

    // It runs out: the character is exactly what it was.
    lab.runSeconds(2.2f);
    AGI_EXPECT(lab.arcana.count() == 0u);
    AGI_EXPECT(lab.character->modifiers() == CharacterModifiers{});
    lab.run(120, forward);
    AGI_EXPECT(near(lab.character->velocity().length(), baseSpeed, 0.005f));
    const ArcanaEvent* ended = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(ended != nullptr && ended->reason == EndReason::Expired && ended->kind == ManifestationKind::Enhancement);

    // The jump goes higher by the scale, and returns to normal with it.
    auto apex = [](bool enhanced) {
        Lab yard;
        yard.addCharacter({0.0f, 0.0f, 0.0f});
        yard.run(60);
        if (enhanced) {
            yard.arcana.castEnhancement(kPlayer, EnhancementDesc{});
            yard.run(1);
        }
        CharacterInput jump{};
        jump.jumpPressed = jump.jumpHeld = true;
        yard.tick(jump);
        jump.jumpPressed = false;
        f32 top = 0.0f;
        for (int i = 0; i < 600; ++i) {
            yard.tick(jump);
            top = std::max(top, yard.character->position().y);
        }
        return top;
    };
    const f32 plain = apex(false);
    const f32 high  = apex(true);
    report(std::format("jump {:.3f} m, enhanced {:.3f} m", plain, high));
    AGI_EXPECT(near(high, plain * EnhancementDesc{}.jumpScale, 0.04f));

    // Reset while active, and a character created afresh: nothing carried over.
    lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
    lab.run(2);
    AGI_EXPECT(!(lab.character->modifiers() == CharacterModifiers{}));
    lab.arcana.clear();
    lab.run(1);
    AGI_EXPECT(lab.character->modifiers() == CharacterModifiers{});
    lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
    lab.run(2);
    lab.addCharacter({0.0f, 0.0f, 0.0f}); // the scene was reloaded
    lab.arcana.clear();
    lab.run(2);
    AGI_EXPECT(lab.character->modifiers() == CharacterModifiers{});
    // Sanitized at the controller: nonsense scales read as none.
    CharacterModifiers nonsense{};
    nonsense.speedScale      = std::nanf("");
    nonsense.jumpHeightScale = -3.0f;
    lab.character->setModifiers(nonsense);
    AGI_EXPECT(lab.character->modifiers() == CharacterModifiers{});
    AGI_EXPECT(lab.arcana.castEnhancement(kNoCaster, EnhancementDesc{}).isNull());
}

// ---------------------------------------------------------------------------
// Artifacts
// ---------------------------------------------------------------------------
[[nodiscard]] ArtifactSweep bladeAt(ArtifactKind artifact, const Vec3& a, const Vec3& b, CasterId wielder = kPlayer, f32 room = 100.0f) {
    ArtifactSweep s{};
    s.artifact   = artifact;
    s.wielder    = wielder;
    s.blade      = Capsule{a, b, 0.11f};
    s.redirect   = {0.0f, 0.0f, 1.0f};
    s.absorbRoom = room;
    return s;
}

void testNullifier() {
    // Telekinesis: touching the held body ends the hold. The body keeps the
    // motion it had: the artifact ends magic, it does not rewind physics.
    Lab lab;
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    lab.run(30);
    const Vec3 eye{0.0f, 1.6f, 0.0f};
    const ManifestationHandle link = hold(lab, crate, eye, {0.0f, 2.5f, 4.0f}, kOther);
    lab.runSeconds(1.5f);
    lab.arcana.setTelekinesisHold(link, eye, {4.0f, 2.5f, 4.0f}, Quat::identity());
    lab.runSeconds(0.25f); // on its way sideways
    const Vec3 velocity = lab.body(crate).linearVelocity;
    const Vec3 position = lab.body(crate).position;
    AGI_EXPECT(velocity.x > 1.0f);
    lab.arcana.clearEvents();

    // A blade that misses does nothing.
    ArtifactOutcome miss = lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, position + Vec3{0.0f, 2.0f, 0.0f}, position + Vec3{0.0f, 3.0f, 0.0f}));
    AGI_EXPECT(miss.nullified == 0u && lab.arcana.isActive(link));
    // Plain steel is not an artifact.
    AGI_EXPECT(lab.arcana.sweepArtifact(bladeAt(ArtifactKind::None, position, position + Vec3{0.0f, 0.5f, 0.0f})).nullified == 0u);
    AGI_EXPECT(lab.arcana.isActive(link));

    const ArtifactOutcome cut = lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, position + Vec3{0.0f, 0.1f, -0.6f}, position + Vec3{0.0f, 0.1f, 0.0f}));
    AGI_EXPECT(cut.nullified == 1u && !lab.arcana.isActive(link) && lab.arcana.count() == 0u);
    const ArcanaEvent* e = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(e != nullptr && e->reason == EndReason::Nullified && e->actor == kPlayer && e->source == kOther && e->body == crate);
    AGI_EXPECT(near(lab.body(crate).linearVelocity, velocity, 0.0f) && near(lab.body(crate).position, position, 0.0f));
    // It now falls, still drifting the way it was going: no support, no rewind.
    lab.runSeconds(0.2f);
    AGI_EXPECT(lab.body(crate).position.x > position.x + 0.15f && lab.body(crate).linearVelocity.y < -1.5f);
    lab.runSeconds(4.0f);
    AGI_EXPECT(lab.body(crate).position.y < 0.5f && lab.body(crate).position.x > position.x + 0.3f); // where it fell, not where it began

    // A body already thrown is not magic any more: there is nothing to nullify.
    const BodyHandle stone = lab.resting(kSmallHalf, -3.0f, 4.0f);
    lab.run(30);
    const ManifestationHandle held = hold(lab, stone, eye, {-3.0f, 2.0f, 4.0f}, kOther);
    lab.runSeconds(1.0f);
    AGI_EXPECT(lab.arcana.throwTelekinesis(held, {0.0f, 0.2f, 1.0f}));
    const Vec3 flying = lab.body(stone).linearVelocity;
    const Vec3 at     = lab.body(stone).position;
    AGI_EXPECT(lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, at - Vec3{0.3f, 0.0f, 0.0f}, at + Vec3{0.3f, 0.0f, 0.0f})).nullified == 0u);
    AGI_EXPECT(near(lab.body(stone).linearVelocity, flying, 0.0f));

    // Gravity field: the blade has to reach the core, not just be inside.
    const ManifestationHandle field = lab.arcana.castGravityField(kOther, fieldAt({10.0f, 1.0f, 0.0f}, 4.0f, 0.0f));
    const f32 core = lab.arcana.get(field)->coreRadius;
    AGI_EXPECT(core >= 0.45f && core < 1.0f);
    AGI_EXPECT(lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, {12.0f, 1.0f, 0.0f}, {13.0f, 1.0f, 0.0f})).nullified == 0u);
    AGI_EXPECT(lab.arcana.isActive(field));
    AGI_EXPECT(lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, {10.4f, 1.0f, 0.0f}, {11.5f, 1.0f, 0.0f})).nullified == 1u);
    AGI_EXPECT(!lab.arcana.isActive(field));

    // Energy slash: cut out of the air. A wielder's own slash is left alone.
    const ManifestationHandle theirs = lab.arcana.castEnergySlash(kOther, slashFrom({20.0f, 1.2f, 0.0f}, {0.0f, 0.0f, 1.0f}));
    const ManifestationHandle mine   = lab.arcana.castEnergySlash(kPlayer, slashFrom({20.0f, 1.2f, 0.0f}, {0.0f, 0.0f, 1.0f}));
    const ArtifactOutcome both = lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, {19.8f, 1.2f, -0.2f}, {19.8f, 1.2f, 0.4f}));
    AGI_EXPECT(both.nullified == 1u && !lab.arcana.isActive(theirs) && lab.arcana.isActive(mine));

    // Not eligible: untouched.
    EnergySlashDesc sealed = slashFrom({30.0f, 1.2f, 0.0f}, {0.0f, 0.0f, 1.0f});
    sealed.eligibility     = kReflectable;
    const ManifestationHandle immune = lab.arcana.castEnergySlash(kOther, sealed);
    AGI_EXPECT(lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Nullifier, {29.8f, 1.2f, -0.2f}, {29.8f, 1.2f, 0.4f})).nullified == 0u);
    AGI_EXPECT(lab.arcana.isActive(immune));

    // Enhancement: raising the nullifier in guard strips it from its wielder.
    Lab self;
    self.addCharacter({0.0f, 0.0f, 0.0f});
    self.run(30);
    const ManifestationHandle boost = self.arcana.castEnhancement(kPlayer, EnhancementDesc{});
    self.run(5);
    AGI_EXPECT(!(self.character->modifiers() == CharacterModifiers{}));
    self.link.guard.active   = true;
    self.link.guard.artifact = ArtifactKind::Reflector; // not this one
    self.run(2);
    AGI_EXPECT(self.arcana.isActive(boost));
    self.link.guard.artifact = ArtifactKind::Nullifier;
    self.arcana.clearEvents();
    self.run(1);
    AGI_EXPECT(!self.arcana.isActive(boost));
    AGI_EXPECT(self.character->modifiers() == CharacterModifiers{});
    AGI_EXPECT(self.lastEvent(EventType::Ended)->reason == EndReason::Nullified);
}

void testReflector() {
    report("\n== Reflector ==");
    // A slash fired at a character guarding with the reflecting sword comes
    // back along the guard direction: the same manifestation, now answered
    // for by the one who turned it, and it does not hit that one again.
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    const BodyHandle emitter = lab.box({0.3f, 1.0f, 0.3f}, {0.0f, 1.0f, 14.0f}, BodyType::Static, PhysicsMaterial::stone());
    lab.run(60);
    lab.link.guard.active    = true;
    lab.link.guard.artifact  = ArtifactKind::Reflector;
    lab.link.guard.direction = Vec3{0.05f, 0.0f, 1.0f}.normalized(); // back at the emitter, slightly off
    const ManifestationHandle slash = lab.arcana.castEnergySlash(kOther, slashFrom({0.0f, 1.0f, 12.0f}, {0.0f, 0.0f, -1.0f}));
    const u32 serial = lab.arcana.get(slash)->serial;
    bool reflected   = false;
    usize maxCount   = 0;
    for (int i = 0; i < 400 && lab.arcana.isActive(slash); ++i) {
        lab.tick();
        maxCount = std::max(maxCount, lab.arcana.count());
        if (const Manifestation* m = lab.arcana.get(slash); m != nullptr && m->reflections == 1u && !reflected) {
            reflected = true;
            AGI_EXPECT(m->serial == serial);                        // identity kept
            AGI_EXPECT(m->source == kOther && m->owner == kPlayer); // attribution: cast by one, answered for by the other
            AGI_EXPECT(near(m->direction, lab.link.guard.direction, 1.0e-5f));
            AGI_EXPECT(near(m->intensity, lab.arcana.config().reflectRetention, 1.0e-5f) && m->intensity <= m->castIntensity);
            AGI_EXPECT(m->travelled == 0.0f);
        }
    }
    AGI_EXPECT(reflected);
    AGI_EXPECT(maxCount == 1u);                                    // never duplicated
    AGI_EXPECT(lab.countEvents(EventType::Reflected) == 1u);
    AGI_EXPECT(lab.countEvents(EventType::SlashHitCharacter) == 0u && lab.countEvents(EventType::SlashBlocked) == 0u);
    AGI_EXPECT(lab.character->velocity().length() < 1.0e-3f);      // the reflector took nothing
    const ArcanaEvent* hit = lab.lastEvent(EventType::SlashHitBody);
    AGI_EXPECT(hit != nullptr && hit->body == emitter && hit->owner == kPlayer && hit->source == kOther);
    report(std::format("reflected once, returned to the emitter at ({:.2f}, {:.2f}, {:.2f})", hit != nullptr ? hit->position.x : 0.0f,
                       hit != nullptr ? hit->position.y : 0.0f, hit != nullptr ? hit->position.z : 0.0f));

    // Two reflecting blades facing each other: the slash is turned at most
    // maxReflections times, loses intensity each time and then stops being
    // reflectable, so it cannot bounce for ever.
    Lab duel(false);
    const ManifestationHandle ball = duel.arcana.castEnergySlash(3u, slashFrom({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}));
    f32 intensity = duel.arcana.get(ball)->intensity;
    u32 turns     = 0;
    for (int i = 0; i < 20; ++i) {
        const Manifestation* m = duel.arcana.get(ball);
        if (m == nullptr) break;
        const CasterId wielder = (i % 2 == 0) ? kPlayer : kOther;
        ArtifactSweep s        = bladeAt(ArtifactKind::Reflector, m->position - Vec3{0.3f, 0.0f, 0.0f}, m->position + Vec3{0.3f, 0.0f, 0.0f}, wielder);
        s.redirect             = (i % 2 == 0) ? Vec3{0.0f, 0.0f, -1.0f} : Vec3{0.0f, 0.0f, 1.0f};
        const ArtifactOutcome o = duel.arcana.sweepArtifact(s);
        turns += o.reflected;
        m      = duel.arcana.get(ball);
        AGI_EXPECT(m != nullptr && m->intensity <= intensity + 1.0e-6f); // energy never grows
        intensity = m->intensity;
        // The same blade again in the same instant: it is its owner's now.
        AGI_EXPECT(duel.arcana.sweepArtifact(s).reflected == 0u);
        duel.run(3);
    }
    report(std::format("two reflectors: turned {} times, intensity {:.3f} of 1, still reflectable: {}", turns, intensity,
                       duel.arcana.get(ball) != nullptr && (duel.arcana.get(ball)->eligibility & kReflectable) != 0u ? "yes" : "no"));
    AGI_EXPECT(turns == duel.arcana.config().maxReflections);
    AGI_EXPECT(duel.arcana.count() == 1u && duel.arcana.get(ball)->reflections == duel.arcana.config().maxReflections);
    AGI_EXPECT((duel.arcana.get(ball)->eligibility & kReflectable) == 0u);
    AGI_EXPECT(near(intensity, std::pow(duel.arcana.config().reflectRetention, 3.0f), 1.0e-4f));
    duel.runSeconds(2.0f);
    AGI_EXPECT(duel.arcana.count() == 0u); // and it still ends when its range does

    // Against a guard, a slash that can no longer be reflected is parried like any other.
    Lab last;
    last.addCharacter({0.0f, 0.0f, 0.0f});
    last.run(60);
    last.link.guard.active    = true;
    last.link.guard.artifact  = ArtifactKind::Reflector;
    last.link.guard.direction = {0.0f, 0.0f, 1.0f};
    EnergySlashDesc spent     = slashFrom({0.0f, 1.0f, 8.0f}, {0.0f, 0.0f, -1.0f});
    spent.eligibility         = kNullifiable | kAbsorbable;
    last.arcana.castEnergySlash(kOther, spent);
    last.runSeconds(1.0f);
    AGI_EXPECT(last.countEvents(EventType::Reflected) == 0u && last.countEvents(EventType::SlashBlocked) == 1u);

    // What is not a travelling manifestation is not reflected: a field, a
    // hold, and a crate that telekinesis threw (plain physics by then).
    Lab other;
    const BodyHandle crate = other.resting(kCrateHalf, 0.0f, 4.0f);
    other.run(30);
    const ManifestationHandle field = other.arcana.castGravityField(kOther, fieldAt({5.0f, 1.0f, 0.0f}, 3.0f, 0.5f));
    const ManifestationHandle link  = hold(other, crate, {0.0f, 1.6f, 0.0f}, {0.0f, 2.0f, 4.0f}, kOther);
    other.runSeconds(1.0f);
    const Vec3 at = other.body(crate).position;
    AGI_EXPECT(other.arcana.sweepArtifact(bladeAt(ArtifactKind::Reflector, {5.0f, 1.0f, -0.5f}, {5.0f, 1.0f, 0.5f})).reflected == 0u);
    AGI_EXPECT(other.arcana.sweepArtifact(bladeAt(ArtifactKind::Reflector, at - Vec3{0.5f, 0.0f, 0.0f}, at + Vec3{0.5f, 0.0f, 0.0f})).reflected == 0u);
    AGI_EXPECT(other.arcana.isActive(field) && other.arcana.isActive(link));
    AGI_EXPECT(other.arcana.throwTelekinesis(link, {0.0f, 0.0f, 1.0f}));
    const Vec3 flying = other.body(crate).linearVelocity;
    const Vec3 now    = other.body(crate).position;
    AGI_EXPECT(other.arcana.sweepArtifact(bladeAt(ArtifactKind::Reflector, now - Vec3{0.5f, 0.0f, 0.0f}, now + Vec3{0.5f, 0.0f, 0.0f})).reflected == 0u);
    AGI_EXPECT(near(other.body(crate).linearVelocity, flying, 0.0f));
}

void testAbsorber() {
    Lab lab;
    const BodyHandle crate = lab.resting(kCrateHalf, 0.0f, 4.0f);
    lab.run(30);
    const ArcanaConfig& cfg = lab.arcana.config();

    // Within the room left: the manifestation ends and its energy is reported.
    const ManifestationHandle field = lab.arcana.castGravityField(kOther, fieldAt({5.0f, 1.0f, 0.0f}, 3.0f, 0.0f));
    lab.arcana.clearEvents();
    f32 room = 100.0f;
    ArtifactOutcome o = lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Absorber, {5.0f, 1.0f, -0.5f}, {5.0f, 1.0f, 0.5f}, kPlayer, room));
    AGI_EXPECT(o.absorbed == 1u && o.refused == 0u && near(o.energyAbsorbed, cfg.fieldEnergy, 1.0e-5f));
    AGI_EXPECT(!lab.arcana.isActive(field));
    const ArcanaEvent* e = lab.lastEvent(EventType::Ended);
    AGI_EXPECT(e != nullptr && e->reason == EndReason::Absorbed && e->actor == kPlayer && near(e->magnitude, cfg.fieldEnergy, 1.0e-5f));
    room -= o.energyAbsorbed;

    const ManifestationHandle link = hold(lab, crate, {0.0f, 1.6f, 0.0f}, {0.0f, 2.0f, 4.0f}, kOther);
    lab.runSeconds(1.0f);
    const Vec3 at = lab.body(crate).position;
    o = lab.arcana.sweepArtifact(bladeAt(ArtifactKind::Absorber, at - Vec3{0.5f, 0.0f, 0.0f}, at + Vec3{0.5f, 0.0f, 0.0f}, kPlayer, room));
    AGI_EXPECT(o.absorbed == 1u && near(o.energyAbsorbed, cfg.telekinesisEnergy, 1.0e-5f) && !lab.arcana.isActive(link));
    room -= o.energyAbsorbed;
    AGI_EXPECT(near(room, 100.0f - cfg.fieldEnergy - cfg.telekinesisEnergy, 1.0e-4f));

    // One sweep, two slashes, room for one: the first is taken, the second is
    // refused and goes on exactly as it was.
    const ManifestationHandle s1 = lab.arcana.castEnergySlash(kOther, slashFrom({20.0f, 1.2f, 0.0f}, {0.0f, 0.0f, 1.0f}));
    const ManifestationHandle s2 = lab.arcana.castEnergySlash(kOther, slashFrom({20.0f, 1.2f, 0.1f}, {0.0f, 0.0f, 1.0f}));
    const Manifestation before = *lab.arcana.get(s2);
    lab.arcana.clearEvents();
    const f32 tight = cfg.slashEnergy + 5.0f;
    ArtifactSweep sweep = bladeAt(ArtifactKind::Absorber, {19.8f, 1.2f, -0.2f}, {19.8f, 1.2f, 0.4f}, kPlayer, tight);
    o = lab.arcana.sweepArtifact(sweep);
    AGI_EXPECT(o.absorbed == 1u && o.refused == 1u && near(o.energyAbsorbed, cfg.slashEnergy, 1.0e-5f));
    AGI_EXPECT(lab.arcana.isActive(s1) != lab.arcana.isActive(s2)); // exactly one of them is left
    const ManifestationHandle left = lab.arcana.isActive(s1) ? s1 : s2;
    const Manifestation* after     = lab.arcana.get(left);
    AGI_EXPECT(near(after->direction, before.direction, 0.0f) && after->intensity == before.intensity && after->owner == kOther &&
               after->eligibility == before.eligibility);
    AGI_EXPECT(lab.countEvents(EventType::AbsorbRefused) == 1u);
    // Full: nothing is absorbed however often the blade passes, and the
    // refusal is reported once, not once per sample of the swing.
    sweep.absorbRoom = 0.0f;
    for (int i = 0; i < 10; ++i) {
        o = lab.arcana.sweepArtifact(sweep);
        AGI_EXPECT(o.absorbed == 0u && o.refused == 1u && o.energyAbsorbed == 0.0f);
    }
    AGI_EXPECT(lab.arcana.isActive(left));
    AGI_EXPECT(lab.countEvents(EventType::AbsorbRefused) == 1u);
    AGI_EXPECT(lab.lastEvent(EventType::AbsorbRefused)->magnitude == cfg.slashEnergy);

    // In guard: an absorber with room takes the slash; a full one only parries.
    for (const f32 guardRoom : {100.0f, 5.0f}) {
        Lab duel;
        duel.addCharacter({0.0f, 0.0f, 0.0f});
        duel.run(60);
        duel.link.guard.active     = true;
        duel.link.guard.artifact   = ArtifactKind::Absorber;
        duel.link.guard.direction  = {0.0f, 0.0f, 1.0f};
        duel.link.guard.absorbRoom = guardRoom;
        duel.arcana.castEnergySlash(kOther, slashFrom({0.0f, 1.0f, 8.0f}, {0.0f, 0.0f, -1.0f}));
        f32 pushed = 0.0f;
        for (int i = 0; i < 120; ++i) {
            duel.tick();
            pushed = std::max(pushed, duel.character->velocity().length());
        }
        AGI_EXPECT(duel.arcana.count() == 0u);
        const ArcanaEvent* end = duel.lastEvent(EventType::Ended);
        if (guardRoom > 50.0f) {
            AGI_EXPECT(end != nullptr && end->reason == EndReason::Absorbed && end->actor == kPlayer && near(end->magnitude, cfg.slashEnergy, 1.0e-5f));
            AGI_EXPECT(pushed < 1.0e-3f && duel.countEvents(EventType::SlashBlocked) == 0u);
        } else {
            AGI_EXPECT(end != nullptr && end->reason == EndReason::Blocked);
            AGI_EXPECT(duel.countEvents(EventType::AbsorbRefused) == 1u && duel.countEvents(EventType::SlashBlocked) == 1u);
            AGI_EXPECT(pushed > 0.5f);
        }
    }

    // The absorber in guard takes its wielder's enhancement; not absorbable: left alone.
    Lab self;
    self.addCharacter({0.0f, 0.0f, 0.0f});
    self.run(30);
    EnhancementDesc immune{};
    immune.eligibility = kNullifiable;
    const ManifestationHandle boost = self.arcana.castEnhancement(kPlayer, immune);
    self.link.guard.active     = true;
    self.link.guard.artifact   = ArtifactKind::Absorber;
    self.link.guard.absorbRoom = 100.0f;
    self.run(3);
    AGI_EXPECT(self.arcana.isActive(boost));
    const ManifestationHandle normal = self.arcana.castEnhancement(kPlayer, EnhancementDesc{});
    self.arcana.clearEvents();
    self.run(1);
    AGI_EXPECT(!self.arcana.isActive(normal));
    const ArcanaEvent* end = self.lastEvent(EventType::Ended);
    AGI_EXPECT(end != nullptr && end->reason == EndReason::Absorbed && near(end->magnitude, self.arcana.config().enhancementEnergy, 1.0e-5f));
    AGI_EXPECT(self.character->modifiers() == CharacterModifiers{});
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------
void testClearAndReset() {
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    BodyHandle crates[4];
    for (int i = 0; i < 4; ++i) {
        crates[i] = lab.resting(kCrateHalf, static_cast<f32>(i) * 1.5f - 2.0f, 4.0f);
    }
    lab.run(60);
    const ManifestationHandle link  = hold(lab, crates[0], {0.0f, 1.6f, 0.0f}, {-2.0f, 2.5f, 4.0f});
    const ManifestationHandle field = lab.arcana.castGravityField(kPlayer, fieldAt({1.0f, 0.5f, 4.0f}, 3.0f, -0.5f));
    const ManifestationHandle slash = lab.arcana.castEnergySlash(kOther, slashFrom({0.0f, 1.0f, -20.0f}, {1.0f, 0.0f, 0.0f}));
    const ManifestationHandle boost = lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
    lab.runSeconds(0.5f);
    AGI_EXPECT(lab.arcana.count() == 4u);

    lab.arcana.clear();
    AGI_EXPECT(lab.arcana.count() == 0u && lab.arcana.events().empty());
    AGI_EXPECT(!lab.arcana.isActive(link) && !lab.arcana.isActive(field) && !lab.arcana.isActive(slash) && !lab.arcana.isActive(boost));
    for (usize k = 0; k < kManifestationKindCount; ++k) {
        AGI_EXPECT(lab.arcana.stats().active[k] == 0u);
    }
    for (const BodyHandle h : crates) {
        AGI_EXPECT(!lab.body(h).hasGravityOverride);
    }
    // After the reset the only acceleration left is gravity.
    const f32 vy = lab.body(crates[0]).linearVelocity.y;
    lab.tick();
    AGI_EXPECT(near(lab.body(crates[0]).linearVelocity.y - vy, -9.81f * kDt, 0.01f));
    AGI_EXPECT(lab.character->modifiers() == CharacterModifiers{});
    AGI_EXPECT(near(lab.character->gravity(), lab.world.config().gravity * lab.character->config().gravityScale, 0.0f));
    // Stale handles do nothing anywhere.
    AGI_EXPECT(!lab.arcana.end(link, EndReason::Released) && !lab.arcana.throwTelekinesis(link, {1.0f, 0.0f, 0.0f}));
    AGI_EXPECT(lab.arcana.endAll(kPlayer, ManifestationKind::GravityField, EndReason::Released) == 0u);
    lab.runSeconds(6.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u);

    // The physics world is cleared under active manifestations (a scene
    // reload) in either order with Arcana: no stale body is written.
    for (int order = 0; order < 2; ++order) {
        Lab reload;
        reload.addCharacter({0.0f, 0.0f, 0.0f});
        const BodyHandle a = reload.resting(kCrateHalf, 0.0f, 4.0f);
        reload.run(30);
        hold(reload, a, {0.0f, 1.6f, 0.0f}, {0.0f, 2.0f, 4.0f});
        reload.arcana.castGravityField(kPlayer, fieldAt({0.0f, 1.0f, 4.0f}, 3.0f, 0.0f));
        reload.arcana.castEnhancement(kPlayer, EnhancementDesc{});
        reload.runSeconds(0.3f);
        reload.character.reset(); // its proxies go with the old world
        reload.link.controller = nullptr;
        if (order == 0) {
            reload.arcana.clear();
            reload.world.clear();
        } else {
            reload.world.clear();
            reload.arcana.clear();
        }
        AGI_EXPECT(reload.arcana.count() == 0u);
        // A new scene in the same world: bodies reuse the slots of the old ones.
        reload.world.createBody(BodyType::Static, Collider::makeBox({60.0f, 0.5f, 60.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
        const BodyHandle fresh = reload.resting(kCrateHalf, 0.0f, 4.0f);
        reload.addCharacter({0.0f, 0.0f, 0.0f});
        reload.runSeconds(1.0f);
        AGI_EXPECT(!reload.body(fresh).hasGravityOverride && reload.body(fresh).position.y < 0.25f);
        AGI_EXPECT(reload.character->modifiers() == CharacterModifiers{});
        AGI_EXPECT(near(reload.character->gravity(), reload.world.config().gravity * reload.character->config().gravityScale, 0.0f));
    }
}

void testRepeatedCasting() {
    report("\n== Repeated casting ==");
    Lab lab;
    lab.addCharacter({0.0f, 0.0f, 0.0f});
    std::vector<BodyHandle> crates;
    for (int i = 0; i < 8; ++i) {
        crates.push_back(lab.resting(kCrateHalf, static_cast<f32>(i) * 1.5f - 5.0f, 5.0f));
    }
    lab.run(60);
    const Vec3 eye{0.0f, 1.6f, 0.0f};

    // Warm up every path once, then count: a tick with manifestations active
    // allocates nothing.
    auto volley = [&](int cycle) {
        // The crate goes back to its place first: thrown ones would soon be out of reach.
        const usize which     = static_cast<usize>(cycle) % crates.size();
        const BodyHandle body = crates[which];
        lab.world.teleportBody(body, {static_cast<f32>(which) * 1.5f - 5.0f, kCrateHalf.y + 0.01f, 5.0f}, Quat::identity());
        if (RigidBody* b = lab.world.getBodyMut(body)) {
            b->linearVelocity  = Vec3::zero();
            b->angularVelocity = Vec3::zero();
        }
        const ManifestationHandle link = hold(lab, body, eye, {0.0f, 2.0f, 5.0f});
        AGI_EXPECT(!link.isNull());
        lab.arcana.castGravityField(kPlayer, fieldAt({static_cast<f32>(cycle % 5) - 2.0f, 1.0f, 5.0f}, 3.0f, 0.3f));
        lab.arcana.castEnergySlash(kPlayer, slashFrom({0.0f, 1.2f, 0.5f}, {0.0f, 0.0f, 1.0f}));
        lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
        lab.run(6);
        if (cycle % 2 == 0) {
            lab.arcana.throwTelekinesis(link, {0.0f, 0.3f, 1.0f});
        } else {
            lab.arcana.end(link, EndReason::Released);
        }
        lab.arcana.clearEvents();
    };
    for (int cycle = 0; cycle < 40; ++cycle) volley(cycle);
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int cycle = 40; cycle < 2040; ++cycle) volley(cycle);
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("2000 volleys of four casts over {} ticks: {} manifestations cast in total, {} active at the end, {} allocations{}",
                       2000 * 6, lab.arcana.stats().castTotal, lab.arcana.count(), delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter disabled in this configuration)"));
    // Bounded by the per-caster limits whatever the number of casts.
    AGI_EXPECT(lab.arcana.count() <= 1u + lab.arcana.config().maxFieldsPerCaster + lab.arcana.config().maxSlashesPerCaster + 1u);
    AGI_EXPECT(lab.arcana.stats().castTotal == 2040u * 4u);
    AGI_EXPECT(lab.arcana.stats().castTotal - lab.arcana.stats().endedTotal == lab.arcana.count());
    AGI_EXPECT(lab.arcana.stats().eventsDropped == 0u);
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
    // Events nobody reads stay bounded too.
    for (int i = 0; i < 2000; ++i) {
        lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
    }
    AGI_EXPECT(lab.arcana.events().size() <= ArcanaWorld::kMaxEvents && lab.arcana.stats().eventsDropped > 0u);
    lab.arcana.clear();
    // Crates thrown and then pushed by slashes for 100 s are scattered, some
    // past the edge of the floor: back to their places, as a yard reset does.
    for (usize i = 0; i < crates.size(); ++i) {
        lab.world.teleportBody(crates[i], {static_cast<f32>(i) * 1.5f - 5.0f, kCrateHalf.y + 0.01f, 5.0f}, Quat::identity());
        if (RigidBody* b = lab.world.getBodyMut(crates[i])) {
            b->linearVelocity  = Vec3::zero();
            b->angularVelocity = Vec3::zero();
        }
    }
    lab.runSeconds(8.0f);
    AGI_EXPECT(lab.world.lastStepStats().awakeBodies == 0u);
    for (const RigidBody& b : lab.world.bodies()) {
        AGI_EXPECT(!b.hasGravityOverride && std::isfinite(b.position.x + b.position.y + b.position.z));
        if (b.type == BodyType::Dynamic && !b.isSleeping) {
            report(std::format("still awake: at ({:.2f}, {:.2f}, {:.2f}) moving at {:.3f} m/s, turning at {:.3f} rad/s", b.position.x,
                               b.position.y, b.position.z, b.linearVelocity.length(), b.angularVelocity.length()));
        }
    }

    // The store itself is full: the cast is refused, not grown without limit.
    Lab full(false);
    full.arcana.config().maxSlashesPerCaster = 100000u;
    usize made = 0;
    for (int i = 0; i < 400; ++i) {
        made += full.arcana.castEnergySlash(kPlayer, slashFrom({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f})).isNull() ? 0u : 1u;
        full.arcana.clearEvents();
    }
    AGI_EXPECT(made == ArcanaWorld::kMaxManifestations && full.arcana.count() == ArcanaWorld::kMaxManifestations);
}

// ---------------------------------------------------------------------------
// v0.6.1: results gameplay acts on
// ---------------------------------------------------------------------------
// What an update() did that a rule depends on (a slash reaching something,
// energy taken by the guard) is in slashContacts() and guardOutcome(), and
// stays exact when the presentation events no longer fit in their list.
struct Seen {
    u32             body{0};
    u32             character{0};
    u32             parried{0};
    SlashContact    last{};
    ArtifactOutcome guard{};
};

void runAndSee(Lab& lab, int ticks, Seen& seen) {
    for (int i = 0; i < ticks; ++i) {
        lab.tick();
        for (const SlashContact& c : lab.arcana.slashContacts()) {
            seen.body      += c.kind == SlashContactKind::Body ? 1u : 0u;
            seen.character += c.kind == SlashContactKind::Character ? 1u : 0u;
            seen.parried   += c.kind == SlashContactKind::Parried ? 1u : 0u;
            seen.last       = c;
        }
        const ArtifactOutcome& g = lab.arcana.guardOutcome();
        seen.guard.nullified      += g.nullified;
        seen.guard.reflected      += g.reflected;
        seen.guard.absorbed       += g.absorbed;
        seen.guard.refused        += g.refused;
        seen.guard.energyAbsorbed += g.energyAbsorbed;
    }
}

// Fills the event list and leaves it full: from here on every event is dropped.
void saturateEvents(Lab& lab) {
    for (usize i = 0; i < ArcanaWorld::kMaxEvents; ++i) {
        lab.arcana.castEnhancement(900u, EnhancementDesc{}); // each one replaces the last: two events
    }
    lab.arcana.endAll(900u, ManifestationKind::Enhancement, EndReason::Released);
}

void testAuthoritativeResults() {
    report("\n== Results of update(): slash contacts and the guard's outcome ==");
    for (const bool saturated : {false, true}) {
        const ArcanaConfig defaults{};
        auto fire = [](Lab& lab, CasterId caster) {
            return lab.arcana.castEnergySlash(caster, slashFrom({0.0f, 1.0f, 12.0f}, {0.0f, 0.0f, -1.0f}));
        };
        auto prepare = [saturated](Lab& lab) {
            lab.run(60);
            if (saturated) {
                saturateEvents(lab);
            } else {
                lab.arcana.clearEvents();
            }
        };
        auto droppedAsExpected = [saturated](const Lab& lab, u32 before) {
            return saturated ? (lab.arcana.events().size() == ArcanaWorld::kMaxEvents && lab.arcana.stats().eventsDropped > before)
                             : lab.arcana.stats().eventsDropped == 0u;
        };

        // A body: one contact for the slash, naming the body, with what it carried.
        {
            Lab lab;
            const BodyHandle crate = lab.box({0.4f, 0.8f, 0.3f}, {0.0f, 0.802f, 2.0f}); // tall enough to be in the way
            prepare(lab);
            const u32 dropped              = lab.arcana.stats().eventsDropped;
            const ManifestationHandle slash = fire(lab, kOther);
            const u32 serial                = lab.arcana.get(slash)->serial;
            Seen seen;
            runAndSee(lab, 120, seen);
            AGI_EXPECT(seen.body == 1u && seen.character == 0u && seen.parried == 0u);
            AGI_EXPECT(seen.last.body == crate && seen.last.serial == serial && seen.last.source == kOther && seen.last.owner == kOther);
            AGI_EXPECT(seen.last.reflections == 0u && seen.last.intensity == 1.0f && seen.last.impulse > 0.0f);
            AGI_EXPECT(near(seen.last.direction, Vec3{0.0f, 0.0f, -1.0f}, 1.0e-5f));
            AGI_EXPECT(lab.arcana.slashContacts().empty()); // the list is of one update only
            AGI_EXPECT(droppedAsExpected(lab, dropped));
        }
        // The character, unguarded, then behind a plain blade.
        {
            Lab lab;
            lab.addCharacter({0.0f, 0.0f, 0.0f});
            prepare(lab);
            const u32 dropped = lab.arcana.stats().eventsDropped;
            fire(lab, kOther);
            Seen seen;
            runAndSee(lab, 120, seen);
            AGI_EXPECT(seen.character == 1u && seen.body == 0u && seen.parried == 0u);
            AGI_EXPECT(seen.last.character == kPlayer && seen.last.owner == kOther && near(seen.last.impulse, defaults.slashCharacterImpulse, 1.0e-3f));
            lab.link.guard.active    = true;
            lab.link.guard.direction = {0.0f, 0.0f, 1.0f};
            lab.character->teleport({0.0f, 0.0f, 0.0f});
            lab.run(30);
            fire(lab, kOther);
            runAndSee(lab, 120, seen);
            AGI_EXPECT(seen.parried == 1u && seen.character == 1u);
            AGI_EXPECT(near(seen.last.impulse, defaults.slashCharacterImpulse * defaults.parryKnockback, 1.0e-3f));
            AGI_EXPECT(seen.guard.absorbed == 0u && seen.guard.reflected == 0u && seen.guard.nullified == 0u);
            AGI_EXPECT(droppedAsExpected(lab, dropped));
        }
        // Reflected: the turn itself reaches nothing; what it then hits is
        // answered for by the reflector and still names who cast it.
        {
            Lab lab;
            lab.addCharacter({0.0f, 0.0f, 0.0f});
            const BodyHandle emitter = lab.box({1.0f, 1.5f, 0.3f}, {0.0f, 1.5f, 14.0f}, BodyType::Static, PhysicsMaterial::stone());
            prepare(lab);
            const u32 dropped = lab.arcana.stats().eventsDropped;
            lab.link.guard.active    = true;
            lab.link.guard.artifact  = ArtifactKind::Reflector;
            lab.link.guard.direction = {0.0f, 0.0f, 1.0f};
            fire(lab, kOther);
            Seen seen;
            runAndSee(lab, 240, seen);
            AGI_EXPECT(seen.guard.reflected == 1u && seen.parried == 0u && seen.character == 0u && seen.body == 1u);
            AGI_EXPECT(seen.last.body == emitter && seen.last.source == kOther && seen.last.owner == kPlayer && seen.last.reflections == 1u);
            AGI_EXPECT(near(seen.last.intensity, defaults.reflectRetention, 1.0e-5f));
            AGI_EXPECT(droppedAsExpected(lab, dropped));
        }
        // Absorbed by the guard: no contact, and the energy is in the outcome,
        // to the last unit, whether or not there was room to tell anybody.
        {
            Lab lab;
            lab.addCharacter({0.0f, 0.0f, 0.0f});
            prepare(lab);
            const u32 dropped = lab.arcana.stats().eventsDropped;
            lab.link.guard.active     = true;
            lab.link.guard.artifact   = ArtifactKind::Absorber;
            lab.link.guard.direction  = {0.0f, 0.0f, 1.0f};
            lab.link.guard.absorbRoom = 2.5f * defaults.slashEnergy; // room for two of the three
            Seen seen;
            for (int shot = 0; shot < 3; ++shot) {
                fire(lab, kOther);
                const f32 before = seen.guard.energyAbsorbed;
                runAndSee(lab, 120, seen);
                lab.link.guard.absorbRoom -= seen.guard.energyAbsorbed - before; // the game's own bookkeeping
            }
            AGI_EXPECT(seen.guard.absorbed == 2u && seen.guard.refused >= 1u);
            AGI_EXPECT(near(seen.guard.energyAbsorbed, 2.0f * defaults.slashEnergy, 1.0e-4f));
            AGI_EXPECT(seen.parried == 1u && seen.character == 0u); // the third did not fit: steel still parried it
            // An antimagic guard also strips its wielder's enhancement, and says so.
            lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
            lab.link.guard.artifact = ArtifactKind::Nullifier;
            Seen stripped;
            runAndSee(lab, 2, stripped);
            AGI_EXPECT(stripped.guard.nullified == 1u && lab.arcana.find(kPlayer, ManifestationKind::Enhancement).isNull());
            AGI_EXPECT(droppedAsExpected(lab, dropped));
        }
        report(std::format("{}: one contact per slash, guard outcome exact", saturated ? "event list saturated" : "event list read"));
    }

    // The enhancement's scales with somebody else owning the character's modifiers.
    {
        Lab lab;
        lab.arcana.config().driveCharacterModifiers = false;
        lab.addCharacter({0.0f, 0.0f, 0.0f});
        const CharacterModifiers theirs{1.2f, 1.1f};
        lab.character->setModifiers(theirs);
        const ManifestationHandle boost = lab.arcana.castEnhancement(kPlayer, EnhancementDesc{});
        lab.run(30);
        AGI_EXPECT(lab.arcana.isActive(boost) && lab.character->modifiers() == theirs); // the record lives, the writing is not ours
        lab.arcana.end(boost, EndReason::Exhausted, kPlayer);
        lab.run(2);
        AGI_EXPECT(lab.character->modifiers() == theirs);
        const ArcanaEvent* ended = lab.lastEvent(EventType::Ended);
        AGI_EXPECT(ended != nullptr && ended->reason == EndReason::Exhausted && endReasonName(EndReason::Exhausted) == "esgotada");
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
    }
    testTelekinesisTargets();
    testTelekinesisLiftAndMass();
    testTelekinesisMoveCloserAndFarther();
    testTelekinesisCollisions();
    testTelekinesisReleaseAndThrow();
    testTelekinesisLostTarget();
    testTelekinesisTickRatesAndStiffness();
    testTelekinesisRotation();
    testFieldEntryAndExit();
    testOverlappingFields();
    testFieldEndingRestores();
    testFieldsAndSleeping();
    testFieldsAndTheCharacter();
    testNoGravityResidue();
    testSlashTravel();
    testSlashHitsBodiesAndBarriers();
    testSlashAndTheCharacter();
    testEnhancement();
    testNullifier();
    testReflector();
    testAbsorber();
    testClearAndReset();
    testRepeatedCasting();
    testAuthoritativeResults();
    if (g_failures != 0) {
        std::cerr << g_failures << " arcana test failure(s)\n";
        return 1;
    }
    std::cout << "All arcana tests passed.\n";
    return 0;
}
