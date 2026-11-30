// The blade and what is solid: regression cases of a gate of v0.6.7 (Motion
// Advanced), written at the closing of v0.6.6. docs/V0_6_7_BLADE_COLLISION.md
// has the requirement, the proposal, the tolerances and the limits.
//
// The requirement: a sword must not pass through solid obstacles to the eye,
// not only spare what is behind them. Until v0.6.6 the second is true and the
// first is not: the blade runs its whole arc by the clock and what is drawn
// is that same pose (ArcanaVisuals::drawSword), so it goes through walls,
// doors and corners, and stands inside a wall when the wielder is near one.
//
// What is measured. The drawn blade is the segment from the grip to the tip,
// 7.2 cm wide. Its clipping at a pose is how much of that segment lies past
// the first solid surface met along it from the shoulder (static geometry and
// barrier bodies: CollisionFilter kBarrierCollisionCategory), or, when it only
// grazes something, how far its side is in. One pose is drawn per tick.
//
//   open      nothing in the way: no clipping, and the target in front is hit
//   wall      a wall of 6 cm a metre away, light and heavy attack
//   door      a locked door (a leaf on a hinge with no travel), the same
//   corner    a wall in front and one to the right, where the light cut begins
//   fast      the light attack at 30 Hz, and a cut three times as fast
//   close     attacks begun 55 and 30 cm from a wall
//   moving    the wielder walks and runs into the wall while cutting
//
// Default run (CTest): what holds today is asserted (nothing behind an
// obstacle is struck; the measure reads zero in the open; a reference resolver
// built only on the queries the physics has stays inside the tolerance in
// every case), and the clipping of the engine's blade is reported.
// `--gate` asserts the contract of v0.6.7 on the engine's blade and fails
// until the engine keeps it. `--report` prints every measurement.

#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::combat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;
bool g_gate     = false;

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

// The blade as ArcanaVisuals::drawSword draws it: a box of 7.2 x 1.6 cm from
// the grip to the tip.
constexpr f32 kDrawnHalfWidth = 0.036f;
// The gate: at no drawn pose may more of the blade than this be inside or
// past something solid. It is the solver's slop (3 mm) plus the distance
// between two poses the resolver tries (1 cm) plus rounding.
constexpr f32 kGateTolerance = 0.015f;

const Vec3 kShoulder{0.0f, 1.4f, 0.0f};
const Vec3 kAhead{0.0f, 0.0f, 1.0f};

[[nodiscard]] bool isSolid(const RigidBody& body) noexcept {
    return body.type == BodyType::Static || (body.filter.categoryBits & kBarrierCollisionCategory) != 0u;
}

// Distance along a ray to the first solid thing: static geometry, then barriers.
[[nodiscard]] f32 firstSolid(const PhysicsWorld& world, const Vec3& from, const Vec3& dir, f32 length) {
    QueryFilter statics{};
    statics.bodyTypes = kQueryStatic;
    QueryFilter barriers{};
    barriers.bodyTypes = static_cast<u8>(kQueryKinematic | kQueryDynamic);
    barriers.maskBits  = kBarrierCollisionCategory;
    f32 first = length;
    if (const RaycastHit hit = world.raycast(from, dir, length, statics); hit.hit) first = std::min(first, hit.distance);
    if (const RaycastHit hit = world.raycast(from, dir, length, barriers); hit.hit) first = std::min(first, hit.distance);
    return first;
}

// How much of the drawn blade is inside or past something solid at this pose, m.
[[nodiscard]] f32 clipping(const PhysicsWorld& world, const Vec3& shoulder, const Capsule& blade, std::vector<BodyHandle>& scratch) {
    const Vec3 toTip = blade.pointB - shoulder;
    const f32 length = toTip.length();
    if (!(length > 1.0e-4f)) {
        return 0.0f;
    }
    const Vec3 dir   = toTip / length;
    const f32 grip   = (blade.pointA - shoulder).length();
    const f32 first  = firstSolid(world, shoulder, dir, length);
    const f32 beyond = std::max(0.0f, length - std::max(first, grip)); // the arm is not drawn: only the blade counts
    f32 side = 0.0f;
    world.overlapCapsule(Capsule{blade.pointA, blade.pointB, kDrawnHalfWidth}, scratch);
    for (const BodyHandle h : scratch) {
        const RigidBody* body = world.getBody(h);
        if (body != nullptr && isSolid(*body)) {
            const f32 d = SpatialQuery::closestSegmentBody(*body, blade.pointA, blade.pointB).distance;
            side        = std::max(side, kDrawnHalfWidth - std::max(d, 0.0f));
        }
    }
    return std::max(beyond, side);
}

// ---------------------------------------------------------------------------
// A reference for the proposal of v0.6.7, on the queries the physics has
// today (overlapCapsule, sphereCast). Not the implementation: it samples the
// path of the blade instead of advancing it conservatively, it knows nothing
// of impulses, damage or animation, and holding the blade shorter (extend) is
// the only way it has to stay out of a wall. What it shows is that a blade
// that stops where it meets something is within reach of those queries, and
// what tolerance such a blade keeps.
// ---------------------------------------------------------------------------
struct ReferenceBlade {
    static constexpr f32 kStep     = 0.010f; // m the tip moves between two poses tried
    static constexpr f32 kMargin   = 0.004f; // m kept between the drawn blade and what it meets
    static constexpr f32 kShortest = 0.05f;  // extend below which the blade is not held out at all

    SwordPose pose{};
    bool      started{false};
    bool      stopped{false};     // met something in this attack's active window: stays there
    bool      everStopped{false};
    f32       shortest{1.0f};     // the least the blade was ever held out (SwordPose::extend)
    u32       queries{0};
    u32       mostQueriesInATick{0};

    [[nodiscard]] static SwordPose mix(const SwordPose& a, const SwordPose& b, f32 t) noexcept {
        return {a.yaw + (b.yaw - a.yaw) * t, a.pitch + (b.pitch - a.pitch) * t, a.extend + (b.extend - a.extend) * t};
    }
    [[nodiscard]] bool clear(const PhysicsWorld& world, const SwordFighter& fighter, const SwordFrame& frame, const SwordPose& p,
                             std::vector<BodyHandle>& scratch) {
        const Capsule b = fighter.bladeAt(frame, p.yaw, p.pitch, p.extend);
        ++queries;
        world.overlapCapsule(Capsule{b.pointA, b.pointB, kDrawnHalfWidth + kMargin}, scratch);
        for (const BodyHandle h : scratch) {
            const RigidBody* body = world.getBody(h);
            if (body != nullptr && isSolid(*body)) {
                return false;
            }
        }
        return true;
    }
    // The longest the blade can be held out along the direction of `p`
    // without meeting anything: a sphere as thick as the blade cast from the
    // shoulder.
    [[nodiscard]] f32 clearExtend(const PhysicsWorld& world, const SwordFighter& fighter, const SwordFrame& frame, const SwordPose& p) {
        const Capsule full = fighter.bladeAt(frame, p.yaw, p.pitch, 1.0f);
        const f32 reach    = fighter.config().reach;
        const Vec3 dir     = (full.pointB - frame.origin).normalized();
        QueryFilter statics{};
        statics.bodyTypes = kQueryStatic;
        QueryFilter barriers{};
        barriers.bodyTypes = static_cast<u8>(kQueryKinematic | kQueryDynamic);
        barriers.maskBits  = kBarrierCollisionCategory;
        f32 free = reach * p.extend;
        queries += 2u;
        for (const QueryFilter* filter : {&statics, &barriers}) {
            const ShapeCastHit hit = world.sphereCast(frame.origin, kDrawnHalfWidth + kMargin, dir, reach * p.extend, *filter);
            if (hit.hit) {
                free = std::min(free, hit.startPenetrating ? 0.0f : hit.distance);
            }
        }
        return std::clamp(free / reach, 0.0f, p.extend);
    }

    // One tick: from the pose kept to the pose the fighter wants now.
    void step(const PhysicsWorld& world, const SwordFighter& fighter, const SwordFrame& frame, std::vector<BodyHandle>& scratch) {
        const u32 before       = queries;
        const SwordPose wanted = fighter.pose();
        if (!started) {
            pose    = wanted;
            started = true;
        }
        const bool striking = fighter.phase() == SwordPhase::Active;
        if (!striking) {
            stopped = false;
        }
        // The wielder moved since this pose was found clear: hold it shorter
        // if it no longer is.
        if (!clear(world, fighter, frame, pose, scratch)) {
            pose.extend = std::min(pose.extend, clearExtend(world, fighter, frame, pose));
        }
        if (!stopped) {
            const Capsule a  = fighter.bladeAt(frame, pose.yaw, pose.pitch, pose.extend);
            const Capsule b  = fighter.bladeAt(frame, wanted.yaw, wanted.pitch, wanted.extend);
            const f32 travel = std::max((b.pointB - a.pointB).length(), (b.pointA - a.pointA).length());
            const u32 steps  = static_cast<u32>(std::clamp(std::ceil(travel / kStep), 1.0f, 256.0f));
            const SwordPose from = pose;
            for (u32 k = 1; k <= steps; ++k) {
                SwordPose p = mix(from, wanted, static_cast<f32>(k) / static_cast<f32>(steps));
                if (!clear(world, fighter, frame, p, scratch)) {
                    if (striking) {
                        // The cut stops at the last pose that was clear: the contact pose.
                        stopped     = true;
                        everStopped = true;
                        break;
                    }
                    // Not a cut (raising, returning, at rest): the blade is held shorter and goes on.
                    p.extend = clearExtend(world, fighter, frame, p);
                    if (p.extend < kShortest || !clear(world, fighter, frame, p, scratch)) {
                        break;
                    }
                }
                pose = p;
            }
        }
        shortest           = std::min(shortest, pose.extend);
        mostQueriesInATick = std::max(mostQueriesInATick, queries - before);
    }
};

// ---------------------------------------------------------------------------
// The yard and a swing
// ---------------------------------------------------------------------------
struct Yard {
    PhysicsWorld world{};
    BodyHandle   target{}; // what a blow must (in the open) or must not (behind something) reach

    Yard() {
        world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    }
    BodyHandle wall(const Vec3& half, const Vec3& centre) {
        return world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), centre);
    }
    void dummy(const Vec3& centre) {
        target = world.createBody(BodyType::Dynamic, Collider::makeBox({0.25f, 0.85f, 0.2f}), PhysicsMaterial::wood(), centre);
    }
    // A leaf on a hinge that has no travel, between two posts: a locked door.
    void lockedDoor(f32 z) {
        const BodyHandle post = wall({0.1f, 1.2f, 0.1f}, {-0.75f, 1.2f, z});
        wall({0.1f, 1.2f, 0.1f}, {0.75f, 1.2f, z});
        wall({0.85f, 0.1f, 0.1f}, {0.0f, 2.5f, z});
        const BodyHandle leaf = world.createBody(BodyType::Dynamic, Collider::makeBox({0.64f, 1.18f, 0.03f}), PhysicsMaterial::wood(),
                                                 {0.0f, 1.2f, z});
        world.setCollisionFilter(leaf, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
        const JointHandle hinge = world.createHingeJoint(post, leaf, {-0.65f, 1.2f, z}, {0.0f, 1.0f, 0.0f});
        if (Joint* joint = world.getJointMut(hinge)) {
            joint->enableLimit = true;
            joint->lowerLimit  = 0.0f;
            joint->upperLimit  = 0.0f;
        }
    }
};

struct Swing {
    f32  rest{0.0f};          // clipping at rest, before the attack
    f32  worst{0.0f};         // worst clipping of the engine's blade at any pose of the attack
    f32  worstStriking{0.0f}; // of those, in the active window
    u32  clipped{0};          // poses over the tolerance
    u32  poses{0};
    u32  targetHits{0};
    u32  blocked{0};          // SwordEvents::hitsBlocked, summed
    f32  referenceWorst{0.0f};
    bool referenceStopped{false};
    f32  referenceShortest{1.0f}; // the least it held the blade out, as a fraction of arm's length
    u32  referenceQueries{0};      // most in one tick
};

// One attack from start to rest. `velocity`: the wielder walks; `nearest`:
// the z the shoulder cannot pass (a person does not walk into a wall).
Swing swing(Yard& yard, AttackKind kind, f32 hz, const SwordConfig& config = {}, const Vec3& shoulder = kShoulder,
            const Vec3& forward = kAhead, const Vec3& velocity = {}, f32 nearest = 1.0e9f) {
    const f32 dt                       = 1.0f / hz;
    yard.world.config().fixedDeltaTime = dt;
    SwordFighter fighter{config};
    ReferenceBlade reference{};
    std::vector<BodyHandle> scratch;
    SwordFrame frame{shoulder, forward.normalized(), {0.0f, 1.0f, 0.0f}};
    Swing s{};

    const auto look = [&](bool attacking) {
        const f32 engine = clipping(yard.world, frame.origin, fighter.blade(frame), scratch);
        reference.step(yard.world, fighter, frame, scratch);
        const f32 kept = clipping(yard.world, frame.origin,
                                  fighter.bladeAt(frame, reference.pose.yaw, reference.pose.pitch, reference.pose.extend), scratch);
        s.referenceWorst = std::max(s.referenceWorst, kept);
        if (!attacking) {
            s.rest = std::max(s.rest, engine);
            return;
        }
        ++s.poses;
        s.clipped += engine > kGateTolerance ? 1u : 0u;
        s.worst    = std::max(s.worst, engine);
        if (fighter.phase() == SwordPhase::Active) {
            s.worstStriking = std::max(s.worstStriking, engine);
        }
    };
    const auto tick = [&](const SwordInput& input) {
        frame.origin   = frame.origin + velocity * dt;
        frame.origin.z = std::min(frame.origin.z, nearest);
        fighter.update(input, frame, yard.world, QueryFilter{}, 1.0f, dt);
        for (const MeleeHit& hit : fighter.hits()) {
            s.targetHits += hit.body == yard.target ? 1u : 0u;
        }
        s.blocked += fighter.events().hitsBlocked;
        yard.world.stepFixed(dt);
    };

    for (int i = 0; i < static_cast<int>(0.3f * hz); ++i) { // at rest
        tick({});
        look(false);
    }
    SwordInput press{};
    press.lightPressed = kind == AttackKind::Light;
    press.heavyPressed = kind == AttackKind::Heavy;
    tick(press);
    look(true);
    AGI_EXPECT(fighter.phase() != SwordPhase::Idle);
    for (int i = 0; i < static_cast<int>(3.0f * hz) && fighter.phase() != SwordPhase::Idle; ++i) {
        tick({});
        look(true);
    }
    AGI_EXPECT(fighter.phase() == SwordPhase::Idle);
    for (int i = 0; i < static_cast<int>(0.2f * hz); ++i) { // back at rest
        tick({});
        look(true);
    }
    s.referenceStopped  = reference.everStopped;
    s.referenceShortest = reference.shortest;
    s.referenceQueries = reference.mostQueriesInATick;
    return s;
}

struct Case {
    std::string                 name;
    std::function<void(Yard&)>  build;
    AttackKind                  kind{AttackKind::Light};
    f32                         hz{120.0f};
    SwordConfig                 config{};
    Vec3                        velocity{};
    f32                         nearest{1.0e9f};
};

void run(const Case& c, bool obstacle) {
    Yard yard{};
    c.build(yard);
    const Swing s = swing(yard, c.kind, c.hz, c.config, kShoulder, kAhead, c.velocity, c.nearest);
    report(std::format("  {:<44} at rest {:>5.1f} cm | worst {:>5.1f} cm (cutting {:>5.1f}), {:>3} of {:>3} poses over {:.1f} cm | struck behind"
                       " {} (blocked {}) | reference: worst {:.1f} cm, stopped {}, held out {:.0f}% at least, {} queries a tick at most",
                       c.name, s.rest * 100.0f, s.worst * 100.0f, s.worstStriking * 100.0f, s.clipped, s.poses, kGateTolerance * 100.0f,
                       s.targetHits, s.blocked, s.referenceWorst * 100.0f, s.referenceStopped ? "yes" : "no", s.referenceShortest * 100.0f,
                       s.referenceQueries));
    if (!obstacle) {
        // The measure is honest: nothing in the way, nothing clipped, and the
        // blow lands. The reference does not stop a cut that meets only its target.
        AGI_EXPECT(s.rest == 0.0f && s.worst == 0.0f && s.clipped == 0u);
        AGI_EXPECT(s.targetHits == 1u);
        AGI_EXPECT(s.referenceWorst == 0.0f && !s.referenceStopped);
        return;
    }
    // What holds since v0.6.6: nothing behind the obstacle is struck.
    AGI_EXPECT(s.targetHits == 0u);
    // What the proposal can keep with the queries there are today.
    AGI_EXPECT(s.referenceWorst <= kGateTolerance);
    // The gate of v0.6.7, on the blade the engine draws.
    if (g_gate) {
        AGI_EXPECT(s.rest <= kGateTolerance);
        AGI_EXPECT(s.worst <= kGateTolerance);
    }
}

void testBladeAndSolids() {
    const auto thinWall = [](f32 z) {
        return [z](Yard& y) {
            y.wall({2.5f, 1.5f, 0.03f}, {0.0f, 1.5f, z + 0.03f}); // near face at z
            y.dummy({0.0f, 0.86f, z + 0.45f});
        };
    };
    const auto door = [](Yard& y) {
        y.lockedDoor(1.0f);
        y.dummy({0.0f, 0.86f, 1.45f});
    };
    const auto corner = [](Yard& y) {
        y.wall({2.5f, 1.5f, 0.03f}, {0.0f, 1.5f, 1.03f});
        y.wall({0.03f, 1.5f, 2.5f}, {0.83f, 1.5f, 0.0f}); // to the wielder's right (+X), where the light cut begins
        y.dummy({0.0f, 0.86f, 1.45f});
    };
    SwordConfig quick{};
    quick.light.windup = 0.04f;
    quick.light.active = 0.04f; // the light arc in a third of its time: 54 rad/s

    report("\n== The blade and what is solid: clipping of the drawn blade, one pose a tick ==");
    run({"open, light attack", [](Yard& y) { y.dummy({0.0f, 0.86f, 1.2f}); }, AttackKind::Light}, false);
    run({"open, heavy attack", [](Yard& y) { y.dummy({0.0f, 0.86f, 1.2f}); }, AttackKind::Heavy}, false);
    run({"wall of 6 cm at 1 m, light attack", thinWall(1.0f), AttackKind::Light}, true);
    run({"wall of 6 cm at 1 m, heavy attack", thinWall(1.0f), AttackKind::Heavy}, true);
    run({"locked door at 1 m, light attack", door, AttackKind::Light}, true);
    run({"locked door at 1 m, heavy attack", door, AttackKind::Heavy}, true);
    run({"corner (walls ahead and to the right), light", corner, AttackKind::Light}, true);
    run({"corner (walls ahead and to the right), heavy", corner, AttackKind::Heavy}, true);
    run({"fast: light attack at 30 Hz", thinWall(1.0f), AttackKind::Light, 30.0f}, true);
    run({"fast: a cut of 0.04 s (54 rad/s)", thinWall(1.0f), AttackKind::Light, 120.0f, quick}, true);
    run({"close: begun 55 cm from the wall, light", thinWall(0.55f), AttackKind::Light}, true);
    run({"close: begun 55 cm from the wall, heavy", thinWall(0.55f), AttackKind::Heavy}, true);
    run({"close: begun 30 cm from the wall, light", thinWall(0.30f), AttackKind::Light}, true);
    run({"moving: walking at 1.6 m/s into the wall, heavy", thinWall(1.6f), AttackKind::Heavy, 120.0f, {}, {0.0f, 0.0f, 1.6f}, 1.15f}, true);
    run({"moving: running at 6 m/s into the wall, light", thinWall(3.2f), AttackKind::Light, 120.0f, {}, {0.0f, 0.0f, 6.0f}, 2.75f}, true);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
        g_gate   |= std::strcmp(argv[i], "--gate") == 0;
    }
    testBladeAndSolids();

    if (g_failures != 0) {
        std::cerr << g_failures << " blade clearance check(s) failed" << (g_gate ? " (the gate of v0.6.7 is not met)" : "") << "\n";
        return 1;
    }
    std::cout << "Blade clearance tests passed" << (g_gate ? " (the gate of v0.6.7 is met)" : "") << "\n";
    return 0;
}
