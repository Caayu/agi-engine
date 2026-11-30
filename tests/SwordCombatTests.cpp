// v0.6 sword combat tests: the SwordFighter state machine and its swept hit
// detection against the real PhysicsWorld.
//
//   timing      light, heavy and arcane attacks: windup, active window,
//               recovery, the same at 30 to 240 Hz
//   hits        only inside the active window, once per body per attack,
//               impulse on what is hit, nothing through walls
//   sweep       a thin target in the middle of the arc is hit at tick lengths
//               where testing the blade only at the end of each tick misses it
//   commands    one press is one attack, the remembered command, chains and
//               cancels, expiry, guard
//   allowed     (v0.6.1) an attack the wielder cannot pay for is refused when
//               it would begin, once; every attack has its own number
//
// `--report` prints the measurements the assertions are made on.

#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <vector>

namespace {

using namespace agi;
using namespace agi::combat;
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

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

constexpr Vec3 kCrateHalf{0.41f, 0.175f, 0.205f};

// A fighter standing at the origin, shoulder at 1.4 m, aiming along +Z.
struct Duel {
    PhysicsWorld world{};
    SwordFighter fighter{};
    SwordFrame   frame{{0.0f, 1.4f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}};
    f32          dt{1.0f / 120.0f};
    f32          time{0.0f};
    f32          strength{1.0f};
    // Totals over the ticks run so far.
    u32               attacksStarted{0};
    u32               attacksEnded{0};
    u32               activeWindows{0};
    u32               expired{0};
    std::vector<MeleeHit> hits;
    std::vector<f32>      hitTimes;
    f32               firstActive{-1.0f};
    f32               lastEnded{-1.0f};

    Duel() {
        world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    }

    // A body hanging where it is put (no gravity), so a blow is all that moves it.
    BodyHandle floating(const Vec3& half, const Vec3& position, BodyType type = BodyType::Dynamic) {
        const BodyHandle h = world.createBody(type, Collider::makeBox(half), PhysicsMaterial::wood(), position);
        if (RigidBody* b = world.getBodyMut(h)) {
            b->gravityScale = 0.0f;
        }
        return h;
    }

    void tick(const SwordInput& input = {}) {
        fighter.update(input, frame, world, QueryFilter{}, strength, dt);
        time += dt;
        const SwordEvents& e = fighter.events();
        attacksStarted += e.attackStarted ? 1u : 0u;
        attacksEnded   += e.attackEnded ? 1u : 0u;
        activeWindows  += e.activeStarted ? 1u : 0u;
        expired        += e.commandExpired ? 1u : 0u;
        if (e.activeStarted && firstActive < 0.0f) firstActive = time;
        if (e.attackEnded) lastEnded = time;
        for (const MeleeHit& hit : fighter.hits()) {
            hits.push_back(hit);
            hitTimes.push_back(time);
        }
        world.stepFixed(dt);
    }
    void run(f32 seconds, const SwordInput& input = {}) {
        const int ticks = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < ticks; ++i) tick(input);
    }
    void press(AttackKind kind) {
        SwordInput in{};
        in.lightPressed  = kind == AttackKind::Light;
        in.heavyPressed  = kind == AttackKind::Heavy;
        in.arcanePressed = kind == AttackKind::Arcane;
        tick(in);
    }
    [[nodiscard]] u32 hitsOn(BodyHandle body) const {
        u32 n = 0;
        for (const MeleeHit& hit : hits) n += (hit.body == body) ? 1u : 0u;
        return n;
    }
};

// ---------------------------------------------------------------------------
void testAttackTiming() {
    report("\n== Attack timing: seconds from the command (windup / active / recovery) ==");
    const f32 rates[] = {30.0f, 60.0f, 120.0f, 240.0f};
    struct Case { AttackKind kind; };
    const Case cases[] = {{AttackKind::Light}, {AttackKind::Heavy}, {AttackKind::Arcane}};
    for (const Case& c : cases) {
        for (const f32 rate : rates) {
            Duel duel;
            duel.dt = 1.0f / rate;
            const AttackConfig& atk = c.kind == AttackKind::Light ? duel.fighter.config().light
                                    : c.kind == AttackKind::Heavy ? duel.fighter.config().heavy : duel.fighter.config().arcane;
            AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle);
            duel.press(c.kind);
            // The command is taken in the tick it arrives: feedback begins at once.
            AGI_EXPECT(duel.fighter.phase() != SwordPhase::Idle && duel.fighter.attack() == c.kind && duel.attacksStarted == 1u);
            duel.run(1.2f);
            const f32 total = atk.windup + atk.active + atk.recovery;
            report(std::format("{:12s} {:3.0f} Hz: active from {:.3f} s ({:.3f}), over at {:.3f} s ({:.3f})",
                               attackKindName(c.kind), rate, duel.firstActive, atk.windup, duel.lastEnded, total));
            AGI_EXPECT(duel.attacksStarted == 1u && duel.activeWindows == 1u && duel.attacksEnded == 1u);
            // Each moment falls in the tick that contains it, whatever the tick length.
            AGI_EXPECT(duel.firstActive >= atk.windup - 1.0e-4f && duel.firstActive < atk.windup + duel.dt + 1.0e-4f);
            AGI_EXPECT(duel.lastEnded >= total - 1.0e-4f && duel.lastEnded < total + duel.dt + 1.0e-4f);
            AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle && duel.fighter.attack() == AttackKind::None);
        }
    }
    // The phases in order, at the reference tick.
    Duel duel;
    duel.press(AttackKind::Light);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Windup);
    duel.run(0.05f);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Windup && duel.fighter.sweeps().empty());
    duel.run(0.10f);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Active && !duel.fighter.sweeps().empty());
    duel.run(0.12f);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Recovery && duel.fighter.sweeps().empty());
    duel.run(0.30f);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle);
    // A heavy attack is slower to land and to recover than a light one.
    const SwordConfig cfg{};
    AGI_EXPECT(cfg.heavy.windup > 2.0f * cfg.light.windup && cfg.heavy.recovery > cfg.light.recovery);
    AGI_EXPECT(cfg.heavy.impulse > 2.0f * cfg.light.impulse);
}

void testHitsOnlyInTheActiveWindow() {
    Duel duel;
    const BodyHandle target = duel.floating(kCrateHalf, {0.0f, 1.4f, 1.3f}); // straight ahead, inside the reach
    // Idle and guarding: the blade is not a weapon.
    duel.run(0.3f);
    SwordInput guard{};
    guard.guardHeld = true;
    duel.run(0.3f, guard);
    AGI_EXPECT(duel.hits.empty());
    duel.run(0.1f);

    const f32 t0 = duel.time;
    duel.press(AttackKind::Light);
    duel.run(1.0f);
    const AttackConfig& atk = duel.fighter.config().light;
    AGI_EXPECT(duel.hits.size() == 1u && duel.hits[0].body == target);
    const f32 at = duel.hitTimes.empty() ? -1.0f : duel.hitTimes[0] - t0;
    report(std::format("\n== Light attack on a crate straight ahead: hit {:.3f} s after the command (active window {:.3f} to {:.3f}) ==",
                       at, atk.windup, atk.windup + atk.active));
    AGI_EXPECT(at >= atk.windup - 1.0e-4f && at <= atk.windup + atk.active + duel.dt + 1.0e-4f);

    // Something that enters the arc during the recovery is not hit.
    Duel late;
    late.press(AttackKind::Light);
    late.run(late.fighter.config().light.windup + late.fighter.config().light.active + 0.02f);
    AGI_EXPECT(late.fighter.phase() == SwordPhase::Recovery);
    const BodyHandle intruder = late.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
    late.run(1.0f);
    AGI_EXPECT(late.hits.empty() && late.world.getBody(intruder)->linearVelocity.length() == 0.0f);
    // And in the windup neither.
    Duel early;
    const BodyHandle waiting = early.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
    early.press(AttackKind::Heavy);
    early.run(early.fighter.config().heavy.windup - 0.03f);
    AGI_EXPECT(early.fighter.phase() == SwordPhase::Windup && early.hits.empty());
    AGI_EXPECT(early.world.getBody(waiting)->linearVelocity.length() == 0.0f);
}

// v0.6.7A: the sword is solid. A cut ends at the first thing its steel meets,
// says so, and the recovery starts from there.
void testCutEndsAtWhatItMeets() {
    report("\n== The solid sword: a cut ends at what it meets ==");
    const SwordConfig cfg{};
    for (const BodyType type : {BodyType::Dynamic, BodyType::Static}) {
        // Three crates across the arc. The light cut comes from the right.
        Duel duel;
        const BodyHandle left   = duel.floating(kCrateHalf, {-1.0f, 1.4f, 1.0f});
        const BodyHandle middle = duel.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
        const BodyHandle right  = duel.floating(kCrateHalf, {1.0f, 1.4f, 1.0f}, type);
        u32 stops = 0;
        f32 stoppedAt = -1.0f, yawAfter = 0.0f;
        BladeContact contact{};
        duel.press(AttackKind::Light);
        for (int i = 0; i < 150; ++i) {
            duel.tick();
            if (duel.fighter.events().bladeStopped) {
                ++stops;
                contact   = duel.fighter.events().bladeContact;
                stoppedAt = duel.time;
                yawAfter  = duel.fighter.pose().yaw;
                AGI_EXPECT(duel.fighter.phase() == SwordPhase::Recovery && duel.fighter.attack() == AttackKind::Light);
            }
        }
        report(std::format("  the first crate is {}: struck {} / {} / {} (right, middle, left), cut ended {:.3f} s after the command at {:.2f} m along"
                           " the blade, closing at {:.1f} m/s; the recovery starts at yaw {:.0f} deg (the arc ends at {:.0f})",
                           type == BodyType::Static ? "static " : "dynamic", duel.hitsOn(right), duel.hitsOn(middle), duel.hitsOn(left), stoppedAt,
                           contact.along, -Vec3::dot(contact.closing, contact.normal), math::degrees(yawAfter), math::degrees(cfg.light.yawEnd)));
        // Ended once, on the right-hand crate, which is struck once; the others were never reached.
        AGI_EXPECT(stops == 1u);
        AGI_EXPECT(duel.hitsOn(right) == 1u && duel.hitsOn(middle) == 0u && duel.hitsOn(left) == 0u && duel.hits.size() == 1u);
        AGI_EXPECT(contact.touching && contact.body == right && contact.bodyType == type && contact.section == 0u);
        AGI_EXPECT(contact.along > 0.0f && contact.along <= cfg.reach - cfg.gripDistance + 1.0e-3f);
        AGI_EXPECT(near(contact.normal.length(), 1.0f, 1.0e-3f));
        AGI_EXPECT(Vec3::dot(contact.closing, contact.normal) < -1.0f); // it was coming at the crate, and fast
        // Inside the active window, and the recovery starts from the pose of
        // contact: well to the right still, not at the end of the arc.
        AGI_EXPECT(stoppedAt > cfg.light.windup && stoppedAt < cfg.light.windup + cfg.light.active);
        AGI_EXPECT(yawAfter > math::radians(20.0f));
        // The attack is over a recovery later, sooner than a whole one would be.
        AGI_EXPECT(duel.attacksEnded == 1u && near(duel.lastEnded, stoppedAt + cfg.light.recovery, 2.0f * duel.dt));
        AGI_EXPECT(duel.lastEnded < cfg.light.windup + cfg.light.active + cfg.light.recovery - 0.02f);
        AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle);
        // What it struck: the dynamic crate took the blow, the static one reports it and takes nothing.
        AGI_EXPECT(near(duel.hits[0].impulse, type == BodyType::Dynamic ? cfg.light.impulse : 0.0f, 1.0e-3f));
        // The sword kept its length through all of it.
        const Capsule blade = duel.fighter.blade(duel.frame);
        AGI_EXPECT(near((blade.pointB - blade.pointA).length(), cfg.reach - cfg.gripDistance, 1.0e-4f));
    }

    // A pebble alone in the arc: the cut ends on it too, and it is pushed at most at maxHitSpeed.
    {
        Duel duel;
        const BodyHandle pebble = duel.floating({0.08f, 0.08f, 0.08f}, {0.0f, 1.4f, 1.3f});
        u32 stops = 0;
        duel.press(AttackKind::Light);
        for (int i = 0; i < 144; ++i) {
            duel.tick();
            stops += duel.fighter.events().bladeStopped ? 1u : 0u;
        }
        AGI_EXPECT(stops == 1u && duel.hitsOn(pebble) == 1u && duel.hits.size() == 1u);
        AGI_EXPECT(!duel.hits.empty() && near(duel.hits[0].impulse, duel.world.getBody(pebble)->mass * cfg.maxHitSpeed, 1.0e-3f));
        AGI_EXPECT(duel.world.getBody(pebble)->linearVelocity.length() <= cfg.maxHitSpeed + 0.01f);
    }

    // A wall so close that the cut has no room at all (0.8 m ahead: the blade
    // is 1.35 m long): the sword is held back from before the cut begins, the
    // wall is struck once per attack by the sword pressed against it, and no
    // cut "ends" because none was under way.
    Duel cramped;
    const BodyHandle wall = cramped.floating({1.5f, 1.0f, 0.03f}, {0.0f, 1.4f, 0.8f}, BodyType::Static);
    u32 stops = 0;
    f32 nearest = 1.0f;
    cramped.press(AttackKind::Light);
    for (int i = 0; i < 150; ++i) {
        cramped.tick();
        stops += cramped.fighter.events().bladeStopped ? 1u : 0u;
        // The steel is never nearer the wall than the skin, anywhere along it.
        const Capsule blade = cramped.fighter.blade(cramped.frame);
        nearest = std::min(nearest, SpatialQuery::closestSegmentBody(*cramped.world.getBody(wall), blade.pointA, blade.pointB).distance -
                                        cfg.bladeShape().bladeRadius());
        AGI_EXPECT(near((blade.pointB - blade.pointA).length(), cfg.reach - cfg.gripDistance, 1.0e-4f));
    }
    report(std::format("  a wall 0.8 m ahead: struck {} time(s), {} cut(s) ended; the steel never nearer the wall than {:.1f} mm",
                       cramped.hitsOn(wall), stops, nearest * 1000.0f));
    AGI_EXPECT(cramped.hitsOn(wall) == 1u && stops == 0u);
    AGI_EXPECT(nearest > cfg.solid.skin - 1.0e-3f);
    AGI_EXPECT(cramped.attacksEnded == 1u && cramped.fighter.phase() == SwordPhase::Idle);

    // Nothing near: the sword is where the clock says, exactly, in every phase.
    Duel open;
    for (int i = 0; i < 260; ++i) {
        SwordInput in{};
        in.lightPressed = (i == 3);
        in.heavyPressed = (i == 90);
        in.guardHeld    = (i > 230);
        open.tick(in);
        const SwordPose asked = open.fighter.pose();
        const Capsule wanted  = open.fighter.bladeAt(open.frame, asked.yaw, asked.pitch, asked.extend);
        const Capsule kept    = open.fighter.blade(open.frame);
        AGI_EXPECT((wanted.pointA - kept.pointA).length() < 1.0e-5f && (wanted.pointB - kept.pointB).length() < 1.0e-5f);
        AGI_EXPECT(open.fighter.solid().status() == BladeStatus::Free && !open.fighter.events().bladeStopped);
    }
}

void testOneHitPerBodyPerAttack() {
    // Three bodies across the arc and one out of reach. On the volume that
    // strikes alone (SwordConfig::solidBlade off): with the solid sword of
    // v0.6.7A the cut ends on the first of them (testCutEndsAtWhatItMeets).
    Duel duel;
    duel.fighter.config().solidBlade = false;
    const BodyHandle left   = duel.floating(kCrateHalf, {-1.0f, 1.4f, 1.0f});
    const BodyHandle middle = duel.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
    const BodyHandle right  = duel.floating(kCrateHalf, {1.0f, 1.4f, 1.0f});
    const BodyHandle away   = duel.floating(kCrateHalf, {0.0f, 1.4f, 3.5f});
    // A big static block the blade stays inside for the whole window.
    const BodyHandle block  = duel.floating({0.3f, 0.6f, 0.3f}, {0.6f, 1.4f, 1.2f}, BodyType::Static);
    duel.press(AttackKind::Light);
    duel.run(1.0f);
    AGI_EXPECT(duel.hitsOn(left) == 1u && duel.hitsOn(middle) == 1u && duel.hitsOn(right) == 1u && duel.hitsOn(block) == 1u);
    AGI_EXPECT(duel.hitsOn(away) == 0u);
    AGI_EXPECT(duel.hits.size() == 4u);
    // Right to left: the right-hand one is reached first.
    f32 tRight = 0.0f, tLeft = 0.0f;
    for (usize i = 0; i < duel.hits.size(); ++i) {
        if (duel.hits[i].body == right) tRight = duel.hitTimes[i];
        if (duel.hits[i].body == left) tLeft = duel.hitTimes[i];
    }
    AGI_EXPECT(tRight < tLeft);
    // The next attack may hit them again, once (the block has not moved: it is hit for sure).
    const usize before = duel.hits.size();
    duel.press(AttackKind::Light);
    duel.run(1.5f);
    AGI_EXPECT(duel.hitsOn(block) == 2u);
    AGI_EXPECT(duel.hits.size() > before && duel.hits.size() <= before + 4u);
    for (const BodyHandle h : {left, middle, right, block}) {
        AGI_EXPECT(duel.hitsOn(h) <= 2u);
    }
}

void testImpact() {
    report("\n== Impact ==");
    struct Case { AttackKind kind; f32 strength; };
    const Case cases[] = {{AttackKind::Light, 1.0f}, {AttackKind::Heavy, 1.0f}, {AttackKind::Light, 1.8f}};
    for (const Case& c : cases) {
        Duel duel;
        duel.strength = c.strength;
        const BodyHandle crate = duel.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
        duel.press(c.kind);
        f32 speedAfterHit = -1.0f;
        for (int i = 0; i < 180; ++i) {
            const usize had = duel.hits.size();
            duel.tick();
            if (duel.hits.size() > had && speedAfterHit < 0.0f) {
                speedAfterHit = duel.world.getBody(crate)->linearVelocity.length();
            }
        }
        const AttackConfig& atk = c.kind == AttackKind::Light ? duel.fighter.config().light : duel.fighter.config().heavy;
        const f32 mass          = duel.world.getBody(crate)->mass;
        const f32 expected      = atk.impulse * c.strength / mass;
        report(std::format("{:12s} x{:.1f} on {:.1f} kg: {:.2f} m/s (impulse / mass = {:.2f}), blow along ({:.2f}, {:.2f}, {:.2f})",
                           attackKindName(c.kind), c.strength, mass, speedAfterHit, expected,
                           duel.hits.empty() ? 0.0f : duel.hits[0].direction.x, duel.hits.empty() ? 0.0f : duel.hits[0].direction.y,
                           duel.hits.empty() ? 0.0f : duel.hits[0].direction.z));
        AGI_EXPECT(duel.hits.size() == 1u);
        AGI_EXPECT(near(speedAfterHit, expected, 0.03f * expected + 0.01f)); // air drag over one tick only
        AGI_EXPECT(!duel.hits.empty() && near(duel.hits[0].impulse, atk.impulse * c.strength, 1.0e-3f));
        AGI_EXPECT(!duel.hits.empty() && duel.hits[0].direction.z > 0.3f); // carried forwards, away from the wielder
        AGI_EXPECT(!duel.hits.empty() && near(duel.hits[0].direction.length(), 1.0f, 1.0e-4f));
    }
    // A light body is pushed at most at maxHitSpeed; a static one reports the
    // hit and takes nothing. Both in one cut: the volume that strikes alone
    // (with the solid sword of v0.6.7A the cut ends on the post, which comes
    // first; testCutEndsAtWhatItMeets has each of the two on its own).
    Duel duel;
    duel.fighter.config().solidBlade = false;
    const BodyHandle pebble = duel.floating({0.08f, 0.08f, 0.08f}, {0.0f, 1.4f, 1.3f});
    const BodyHandle post   = duel.floating({0.1f, 0.7f, 0.1f}, {0.7f, 1.4f, 1.1f}, BodyType::Static);
    duel.press(AttackKind::Light);
    duel.run(1.2f);
    AGI_EXPECT(duel.hitsOn(pebble) == 1u && duel.hitsOn(post) == 1u);
    for (const MeleeHit& hit : duel.hits) {
        if (hit.body == post) {
            AGI_EXPECT(hit.impulse == 0.0f && hit.bodyType == BodyType::Static);
        }
        if (hit.body == pebble) {
            AGI_EXPECT(near(hit.impulse, duel.world.getBody(pebble)->mass * duel.fighter.config().maxHitSpeed, 1.0e-3f));
        }
    }
    AGI_EXPECT(duel.world.getBody(pebble)->linearVelocity.length() <= duel.fighter.config().maxHitSpeed + 0.01f);
}

void testNothingThroughWalls() {
    // A thin wall between the wielder and a crate, both inside the reach: the
    // wall is struck, the crate behind it is not.
    Duel duel;
    const BodyHandle wall  = duel.floating({1.5f, 1.0f, 0.03f}, {0.0f, 1.4f, 0.8f}, BodyType::Static);
    const BodyHandle crate = duel.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
    duel.press(AttackKind::Light);
    duel.run(1.0f);
    duel.press(AttackKind::Heavy);
    duel.run(1.5f);
    AGI_EXPECT(duel.hitsOn(wall) == 2u && duel.hitsOn(crate) == 0u);
    AGI_EXPECT(duel.world.getBody(crate)->linearVelocity.length() == 0.0f);
    // Without the wall the same crate is hit: it was the wall that saved it.
    AGI_EXPECT(duel.world.removeBody(wall));
    duel.press(AttackKind::Light);
    duel.run(1.0f);
    AGI_EXPECT(duel.hitsOn(crate) == 1u);
}

// A post 6 cm wide in the arc, 25 degrees to the left at 1.58 m. The tip of a
// light attack crosses 3.9 m in 0.12 s: at a 30 Hz tick that is over a metre
// per tick, and the blade is at -7 and -41 degrees when two of those ticks end.
void testSweepCoversTheArc() {
    report("\n== Swept blade: a 6 cm post in the middle of the arc ==");
    const f32 rates[] = {20.0f, 30.0f, 60.0f, 120.0f, 240.0f};
    f32 hitTime[5]{};
    u32 missedBySampling = 0;
    for (usize i = 0; i < 5; ++i) {
        Duel duel;
        duel.dt = 1.0f / rates[i];
        const BodyHandle post = duel.floating({0.03f, 0.5f, 0.03f}, {-0.668f, 1.4f, 1.432f}, BodyType::Static);
        // The control: the blade tested only where it is at the end of each
        // tick, the instantaneous check this code does not rely on.
        bool endOfTickTouches = false;
        std::vector<BodyHandle> scratch;
        duel.press(AttackKind::Light);
        for (int k = 0; k < static_cast<int>(rates[i]); ++k) {
            duel.tick();
            if (duel.fighter.phase() == SwordPhase::Active) {
                duel.world.overlapCapsule(duel.fighter.blade(duel.frame), scratch);
                endOfTickTouches |= std::find(scratch.begin(), scratch.end(), post) != scratch.end();
            }
        }
        hitTime[i] = duel.hitTimes.empty() ? -1.0f : duel.hitTimes[0];
        missedBySampling += endOfTickTouches ? 0u : 1u;
        report(std::format("{:3.0f} Hz: hit {} at {:.3f} s; the blade at the end of the ticks {} it", rates[i],
                           duel.hitsOn(post), hitTime[i], endOfTickTouches ? "touches" : "never touches"));
        AGI_EXPECT(duel.hitsOn(post) == 1u);
    }
    // The control fails where it should: at the long ticks, looking only at
    // the ends of the ticks misses a post the sweep hits.
    AGI_EXPECT(missedBySampling >= 2u);
    // And the moment of the hit is the same up to one tick.
    for (usize i = 0; i < 5; ++i) {
        AGI_EXPECT(std::fabs(hitTime[i] - hitTime[4]) <= 1.0f / rates[i] + 1.0f / rates[4] + 1.0e-4f);
    }
}

void testCommands() {
    // One press, one attack, at every tick rate (the press is an edge the
    // game consumes once; the fighter never repeats it).
    for (const f32 rate : {30.0f, 60.0f, 120.0f, 240.0f}) {
        Duel duel;
        duel.dt = 1.0f / rate;
        duel.press(AttackKind::Light);
        duel.run(2.0f);
        AGI_EXPECT(duel.attacksStarted == 1u && duel.activeWindows == 1u);
    }

    // Pressed during an attack, the next one is remembered and starts as soon
    // as the recovery allows: nothing is lost, nothing waits longer than the rule.
    Duel chain;
    const SwordConfig& cfg = chain.fighter.config();
    chain.press(AttackKind::Light);
    chain.run(0.04f);
    chain.press(AttackKind::Light); // in the windup of the first
    AGI_EXPECT(chain.fighter.bufferedCommand() == AttackKind::Light && chain.attacksStarted == 1u);
    f32 secondStart = -1.0f;
    for (int i = 0; i < 120; ++i) {
        chain.tick();
        if (chain.attacksStarted == 2u && secondStart < 0.0f) secondStart = chain.time;
    }
    const f32 earliest = cfg.light.windup + cfg.light.active + cfg.light.attackCancel;
    report(std::format("\n== Chained light attack: second one starts at {:.3f} s (rule: {:.3f}), not at the end of the recovery ({:.3f}) ==",
                       secondStart, earliest, cfg.light.windup + cfg.light.active + cfg.light.recovery));
    AGI_EXPECT(chain.attacksStarted == 2u && chain.expired == 0u);
    AGI_EXPECT(secondStart >= earliest - 1.0e-4f && secondStart < earliest + 2.0f * chain.dt);
    AGI_EXPECT(chain.fighter.bufferedCommand() == AttackKind::None);

    // The chained light attack comes back the other way.
    Duel mirror;
    mirror.press(AttackKind::Light);
    f32 firstSide = 0.0f, secondSide = 0.0f;
    for (int i = 0; i < 200; ++i) {
        SwordInput in{};
        in.lightPressed = (i == 10);
        mirror.tick(in);
        if (mirror.fighter.events().activeStarted && !mirror.fighter.sweeps().empty()) {
            (mirror.activeWindows == 1u ? firstSide : secondSide) = mirror.fighter.sweeps()[0].pointB.x;
        }
    }
    AGI_EXPECT(mirror.activeWindows == 2u && firstSide > 0.5f && secondSide < -0.5f);

    // The newest command replaces the remembered one.
    Duel replace;
    replace.press(AttackKind::Light);
    replace.run(0.03f);
    replace.press(AttackKind::Light);
    replace.run(0.03f);
    replace.press(AttackKind::Heavy);
    AGI_EXPECT(replace.fighter.bufferedCommand() == AttackKind::Heavy);
    replace.run(2.5f);
    AGI_EXPECT(replace.attacksStarted == 2u && replace.activeWindows == 2u);

    // A command given at the very start of a heavy attack is older than the
    // buffer allows by the time the sword is free: it is dropped, and said so.
    Duel drop;
    drop.press(AttackKind::Heavy);
    drop.press(AttackKind::Light);
    drop.run(2.5f);
    AGI_EXPECT(drop.attacksStarted == 1u && drop.expired == 1u);
    // Given late enough, it is kept.
    Duel keep;
    keep.press(AttackKind::Heavy);
    keep.run(keep.fighter.config().heavy.windup + keep.fighter.config().heavy.active);
    keep.press(AttackKind::Light);
    keep.run(2.5f);
    AGI_EXPECT(keep.attacksStarted == 2u && keep.expired == 0u);

    // Reset in the middle of everything: idle, nothing remembered.
    Duel reset;
    reset.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
    reset.press(AttackKind::Heavy);
    reset.press(AttackKind::Light);
    reset.run(0.1f);
    reset.fighter.reset();
    AGI_EXPECT(reset.fighter.phase() == SwordPhase::Idle && reset.fighter.bufferedCommand() == AttackKind::None);
    reset.run(2.0f);
    AGI_EXPECT(reset.attacksStarted == 1u && reset.hits.empty());

    // Bad time steps and nonsense strength do nothing harmful.
    Duel bad;
    bad.fighter.update(SwordInput{}, bad.frame, bad.world, QueryFilter{}, 1.0f, 0.0f);
    bad.fighter.update(SwordInput{}, bad.frame, bad.world, QueryFilter{}, 1.0f, std::nanf(""));
    AGI_EXPECT(bad.fighter.phase() == SwordPhase::Idle);
    const BodyHandle crate = bad.floating(kCrateHalf, {0.0f, 1.4f, 1.3f});
    bad.strength = std::nanf("");
    bad.press(AttackKind::Light);
    bad.run(1.0f);
    AGI_EXPECT(bad.hits.size() == 1u && std::isfinite(bad.world.getBody(crate)->linearVelocity.length()));
}

void testGuard() {
    Duel duel;
    const SwordConfig& cfg = duel.fighter.config();
    SwordInput guard{};
    guard.guardHeld = true;
    duel.tick(guard);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Guard && !duel.fighter.isGuarding()); // raised, not holding yet
    bool raisedEvent = false;
    f32 holdsAt      = -1.0f;
    for (int i = 0; i < 30; ++i) {
        duel.tick(guard);
        raisedEvent |= duel.fighter.events().guardRaised;
        if (duel.fighter.isGuarding() && holdsAt < 0.0f) holdsAt = duel.time;
    }
    report(std::format("\n== Guard: holds {:.3f} s after the command (guardRaise {:.3f}) ==", holdsAt, cfg.guardRaise));
    AGI_EXPECT(raisedEvent && holdsAt >= cfg.guardRaise - 1.0e-4f && holdsAt <= cfg.guardRaise + 2.0f * duel.dt);
    duel.tick(); // let go
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle && !duel.fighter.isGuarding());

    // Attacking from guard lowers it for the attack; still held, it comes
    // back as soon as the recovery allows (at once for a light attack).
    duel.run(0.2f, guard);
    SwordInput both = guard;
    both.lightPressed = true;
    duel.tick(both);
    AGI_EXPECT(duel.fighter.phase() == SwordPhase::Windup && !duel.fighter.isGuarding());
    f32 guardBack = -1.0f;
    const f32 t0  = duel.time - duel.dt;
    for (int i = 0; i < 120; ++i) {
        duel.tick(guard);
        if (duel.fighter.phase() == SwordPhase::Guard && guardBack < 0.0f) guardBack = duel.time - t0;
    }
    const f32 lightSwing = cfg.light.windup + cfg.light.active + cfg.light.guardCancel;
    AGI_EXPECT(guardBack >= lightSwing - 1.0e-4f && guardBack < lightSwing + 2.0f * duel.dt);

    // A heavy attack commits for longer: guard only after guardCancel of its recovery.
    Duel heavy;
    heavy.press(AttackKind::Heavy);
    f32 back = -1.0f;
    for (int i = 0; i < 240; ++i) {
        heavy.tick(guard);
        AGI_EXPECT(!(heavy.fighter.phase() == SwordPhase::Guard && heavy.time < cfg.heavy.windup + cfg.heavy.active));
        if (heavy.fighter.phase() == SwordPhase::Guard && back < 0.0f) back = heavy.time;
    }
    const f32 heavySwing = cfg.heavy.windup + cfg.heavy.active + cfg.heavy.guardCancel;
    report(std::format("guard after a heavy attack: {:.3f} s (rule: {:.3f}; full recovery would be {:.3f})", back, heavySwing,
                       cfg.heavy.windup + cfg.heavy.active + cfg.heavy.recovery));
    AGI_EXPECT(back >= heavySwing - 1.0e-4f && back < heavySwing + 2.0f * heavy.dt);
    AGI_EXPECT(heavy.activeWindows == 1u); // holding guard did not cut the blow short

    // The blade is where the pose says in every phase, and never degenerate.
    Duel pose;
    for (int i = 0; i < 200; ++i) {
        SwordInput in{};
        in.heavyPressed = (i == 5);
        in.guardHeld    = (i > 150);
        pose.tick(in);
        const Capsule blade = pose.fighter.blade(pose.frame);
        const f32 length    = (blade.pointB - blade.pointA).length();
        AGI_EXPECT(std::isfinite(length) && length > 0.5f && length < 1.5f);
        AGI_EXPECT((blade.pointB - pose.frame.origin).length() <= cfg.reach + 1.0e-3f);
    }
    // Aiming straight up or down keeps a usable blade (no cross product of parallel vectors).
    pose.frame.forward = {0.0f, 1.0f, 0.0f};
    const Capsule up = pose.fighter.bladeAt(pose.frame, 0.3f, 0.2f);
    AGI_EXPECT(std::isfinite(up.pointB.x + up.pointB.y + up.pointB.z) && (up.pointB - up.pointA).length() > 1.0f);
}

// ---------------------------------------------------------------------------
// v0.6.1: an attack begins only if the wielder is allowed to begin it (the game
// answers from what the attack costs). The answer is the one of the moment the
// attack would begin, and it is given once.
void testAllowedAttacks() {
    // Not allowed with the sword at rest: refused in the tick of the press,
    // nothing begins and nothing is kept to try again.
    for (const f32 rate : {30.0f, 60.0f, 120.0f, 240.0f}) {
        Duel duel;
        duel.dt = 1.0f / rate;
        SwordInput in{};
        in.heavyPressed = true;
        in.heavyAllowed = false;
        duel.tick(in);
        const SwordEvents first = duel.fighter.events();
        AGI_EXPECT(first.commandRefused && first.refused == AttackKind::Heavy && !first.attackStarted);
        AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle && duel.fighter.bufferedCommand() == AttackKind::None &&
                   duel.fighter.attackSerial() == 0u);
        SwordInput broke{};
        broke.heavyAllowed = false;
        u32 refusals = 0;
        for (int i = 0; i < 120; ++i) {
            duel.tick(broke);
            refusals += duel.fighter.events().commandRefused ? 1u : 0u;
        }
        AGI_EXPECT(refusals == 0u && duel.attacksStarted == 0u && duel.expired == 0u); // one press, one answer
        // What is refused is that attack, not the sword: a light one begins at once.
        SwordInput light{};
        light.lightPressed = true;
        light.heavyAllowed = false;
        duel.tick(light);
        AGI_EXPECT(duel.fighter.events().attackStarted && !duel.fighter.events().commandRefused && duel.fighter.attackSerial() == 1u);
    }

    // Remembered while the sword was busy and no longer allowed when its turn
    // comes: dropped at that moment, and the recovery runs to its end.
    {
        Duel duel;
        const SwordConfig& cfg = duel.fighter.config();
        duel.press(AttackKind::Light);
        duel.run(0.04f);
        duel.press(AttackKind::Light); // in the windup of the first: remembered, not judged yet
        AGI_EXPECT(duel.fighter.bufferedCommand() == AttackKind::Light && !duel.fighter.events().commandRefused);
        SwordInput broke{};
        broke.lightAllowed = false;
        u32 refusals  = 0;
        f32 refusedAt = -1.0f;
        for (int i = 0; i < 240; ++i) {
            duel.tick(broke);
            if (duel.fighter.events().commandRefused) {
                ++refusals;
                refusedAt = refusedAt < 0.0f ? duel.time : refusedAt;
                AGI_EXPECT(duel.fighter.events().refused == AttackKind::Light);
            }
        }
        const f32 turn = cfg.light.windup + cfg.light.active + cfg.light.attackCancel;
        report(std::format("\n== Remembered attack refused at {:.3f} s, the moment it would have begun ({:.3f}) ==", refusedAt, turn));
        AGI_EXPECT(refusals == 1u && duel.attacksStarted == 1u && duel.expired == 0u);
        AGI_EXPECT(refusedAt >= turn - 1.0e-4f && refusedAt < turn + 2.0f * duel.dt);
        AGI_EXPECT(duel.fighter.phase() == SwordPhase::Idle && duel.attacksEnded == 1u && duel.fighter.attackSerial() == 1u);
    }
    // The other way round: not allowed when pressed, allowed when its turn
    // comes (what it costs came back in between). It begins.
    {
        Duel duel;
        duel.press(AttackKind::Light);
        duel.run(0.04f);
        SwordInput in{};
        in.lightPressed = true;
        in.lightAllowed = false;
        duel.tick(in);
        AGI_EXPECT(!duel.fighter.events().commandRefused && duel.fighter.bufferedCommand() == AttackKind::Light);
        duel.run(1.0f);
        AGI_EXPECT(duel.attacksStarted == 2u);
    }
    // A refused command does not hold the guard back.
    {
        Duel duel;
        SwordInput in{};
        in.lightPressed = true;
        in.lightAllowed = false;
        in.guardHeld    = true;
        duel.tick(in);
        AGI_EXPECT(duel.fighter.events().commandRefused && duel.fighter.phase() == SwordPhase::Guard);
    }

    // Every attack has its own number, the same at every tick rate, and each
    // hit says which attack it belongs to.
    for (const f32 rate : {30.0f, 60.0f, 120.0f, 240.0f}) {
        Duel duel;
        duel.dt = 1.0f / rate;
        const BodyHandle block = duel.floating({0.3f, 0.6f, 0.3f}, {0.6f, 1.4f, 1.2f}, BodyType::Static);
        duel.press(AttackKind::Light);
        duel.run(1.0f);
        duel.press(AttackKind::Light);
        duel.run(1.0f);
        u32 ofFirst = 0, ofSecond = 0;
        for (const MeleeHit& hit : duel.hits) {
            ofFirst  += (hit.body == block && hit.attackSerial == 1u) ? 1u : 0u;
            ofSecond += (hit.body == block && hit.attackSerial == 2u) ? 1u : 0u;
        }
        AGI_EXPECT(duel.fighter.attackSerial() == 2u && ofFirst == 1u && ofSecond == 1u && duel.hits.size() == 2u);
        // A respawn rests the sword but does not rewind the count: a blow of
        // before is never mistaken for one of after.
        duel.fighter.reset();
        duel.press(AttackKind::Light);
        AGI_EXPECT(duel.fighter.attackSerial() == 3u);
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
    }
    testAttackTiming();
    testHitsOnlyInTheActiveWindow();
    testOneHitPerBodyPerAttack();
    testCutEndsAtWhatItMeets();
    testImpact();
    testNothingThroughWalls();
    testSweepCoversTheArc();
    testCommands();
    testGuard();
    testAllowedAttacks();
    if (g_failures != 0) {
        std::cerr << g_failures << " sword combat test failure(s)\n";
        return 1;
    }
    std::cout << "All sword combat tests passed.\n";
    return 0;
}
