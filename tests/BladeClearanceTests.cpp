// The blade and what is solid: the gate of v0.6.7A (docs/V0_6_7_BLADE_COLLISION.md).
//
// The requirement: a sword must not pass through solid obstacles to the eye,
// not only spare what is behind them, and it must not get there by shrinking.
// Until v0.6.6 the blade ran its whole arc by the clock and what was drawn was
// that same pose: it went through walls, doors and corners (79 to 135 cm of it
// in the thirteen cases written at the closing of v0.6.6, which are the first
// thirteen below, unchanged). Since v0.6.7A the engine keeps a solid sword
// (combat/BladeResolver) and this test is its gate: it runs in CTest as it is.
//
// What is measured, on the sword the engine keeps and draws:
//
//   at the ticks      how much of the drawn blade lies past the first solid
//                     surface met along it from the shoulder, or how far its
//                     side, its guard or its grip is in something. Everything
//                     is solid: static geometry and bodies that move.
//   between ticks     the pose drawn a quarter, a half and three quarters of
//                     the way through each tick (SwordFighter::renderPose),
//                     against every body where a renderer that interpolates
//                     puts it at that moment: how deep the drawn sword is in it.
//   the steel         the distance from guard to tip, at every one of those
//                     poses: the sword does not shrink.
//   the blow          what was struck, whether the cut ended on something and
//                     on what, and what the resolver had to fall back to.
//
// The tick is the engine's: update (commands, phases, the cut), the wielder
// moves, the physics steps, settle (the solid sword for the world as it now is).
//
// The gate, for every case: nothing drawn is more than 1.5 cm in or past
// something solid; the steel keeps its length to a tenth of a millimetre;
// nothing behind an obstacle is struck; a blow in the open lands, when it
// always did; the resolver never reports the sword as having nowhere to be
// (but for the one case that asks for exactly that).
//
// `--report` prints every measurement, `--bench` times the solid sword.
// `--gate` is accepted and changes nothing: the gate is what this test is.

#include "agi/Engine.hpp"

#include <algorithm>
#include <chrono>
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
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line, const std::string& where) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << (where.empty() ? "" : "   [" + where + "]") << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__, std::string{})
#define AGI_EXPECT_IN(cond, where) check((cond), #cond, __FILE__, __LINE__, (where))

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

// The gate: at no drawn pose may more of the sword than this be inside or
// past something solid.
constexpr f32 kGateTolerance = 0.015f;
// And the steel is never nearer something that stands still than this: the
// resolver's skin (4 mm) less what a pose that starts inside it may creep.
constexpr f32 kLeastGap = 0.0025f;

const Vec3 kShoulder{0.0f, 1.4f, 0.0f};
const Vec3 kAhead{0.0f, 0.0f, 1.0f};

// How much of the sword as it is drawn (ArcanaVisuals::drawSword: a blade of
// 7.2 x 1.6 cm, a guard 17 cm wide, a grip and a pommel) is inside or past
// something, at this pose and with every body where the world has it now.
[[nodiscard]] f32 clipping(const PhysicsWorld& world, const BladePose& pose, const BladeShape& shape, std::vector<BodyHandle>& scratch) {
    const Vec3 guard  = pose.guard();
    const Vec3 tip    = pose.tip(shape);
    const f32 length  = pose.grip + shape.length;
    // Past the first surface along the blade. The arm is not drawn: only from the guard on.
    const RaycastHit first = world.raycast(pose.origin, pose.direction, length, QueryFilter{});
    f32 depth              = first.hit ? std::max(0.0f, length - std::max(first.distance, pose.grip)) : 0.0f;
    const auto side = [&](const Vec3& a, const Vec3& b, f32 half) {
        world.overlapCapsule(Capsule{a, b, half}, scratch);
        for (const BodyHandle h : scratch) {
            if (const RigidBody* body = world.getBody(h)) {
                depth = std::max(depth, half - std::max(SpatialQuery::closestSegmentBody(*body, a, b).distance, 0.0f));
            }
        }
    };
    side(guard, tip, shape.halfWidth);                   // the blade's side
    side(guard, guard, shape.guardHalfWidth);            // the cross-guard
    side(pose.pommel(shape), guard, 0.028f);             // grip and pommel
    return depth;
}

// The same for a body held where a renderer draws it between two ticks: how
// far the drawn sword would have to move to be out of it.
[[nodiscard]] f32 clippingIn(const RigidBody& body, const BladePose& pose, const BladeShape& shape) {
    const Vec3 guard = pose.guard();
    f32 depth        = 0.0f;
    const auto in = [&](const Vec3& a, const Vec3& b, f32 half) {
        const SegmentSeparation s = SpatialQuery::separationSegmentBody(body, a, b, half);
        if (s.valid) {
            depth = std::max(depth, -s.separation);
        }
    };
    in(guard, pose.tip(shape), shape.halfWidth);
    in(guard, guard, shape.guardHalfWidth);
    in(pose.pommel(shape), guard, 0.028f);
    return depth;
}

// ---------------------------------------------------------------------------
// The yard
// ---------------------------------------------------------------------------
struct Yard {
    PhysicsWorld world{};
    // Everything in the yard is built in a frame turned by `tilt`: the same
    // scene standing on a wall or hanging from a ceiling, gravity included.
    Quat         tilt{Quat::identity()};
    BodyHandle   target{}; // what a blow must (in the open) or must not (behind something) reach
    BodyHandle   floor{};

    explicit Yard(const Quat& frameTilt = Quat::identity()) : tilt(frameTilt) {
        world.config().gravity = tilt.rotate({0.0f, -9.81f, 0.0f});
        floor = world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), at({0.0f, -0.5f, 0.0f}), tilt);
    }
    [[nodiscard]] Vec3 at(const Vec3& p) const noexcept { return tilt.rotate(p); }
    BodyHandle wall(const Vec3& half, const Vec3& centre) {
        return world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), at(centre), tilt);
    }
    BodyHandle crate(const Vec3& half, const Vec3& centre, const PhysicsMaterial& material = PhysicsMaterial::wood()) {
        return world.createBody(BodyType::Dynamic, Collider::makeBox(half), material, at(centre), tilt);
    }
    void dummy(const Vec3& centre) { target = crate({0.25f, 0.85f, 0.2f}, centre); }
    // A leaf on a hinge between two posts. Locked: the hinge has no travel.
    BodyHandle door(f32 z, bool locked) {
        const BodyHandle post = wall({0.1f, 1.2f, 0.1f}, {-0.75f, 1.2f, z});
        wall({0.1f, 1.2f, 0.1f}, {0.75f, 1.2f, z});
        wall({0.85f, 0.1f, 0.1f}, {0.0f, 2.5f, z});
        const BodyHandle leaf = world.createBody(BodyType::Dynamic, Collider::makeBox({0.64f, 1.18f, 0.03f}), PhysicsMaterial::wood(),
                                                 at({0.0f, 1.2f, z}), tilt);
        world.setCollisionFilter(leaf, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
        const JointHandle hinge = world.createHingeJoint(post, leaf, at({-0.65f, 1.2f, z}), tilt.rotate({0.0f, 1.0f, 0.0f}));
        if (Joint* joint = world.getJointMut(hinge)) {
            joint->enableLimit = true;
            joint->lowerLimit  = locked ? 0.0f : -math::radians(100.0f);
            joint->upperLimit  = locked ? 0.0f : math::radians(100.0f);
        }
        return leaf;
    }
};

// ---------------------------------------------------------------------------
// One scenario
// ---------------------------------------------------------------------------
struct Script {
    AttackKind  kind{AttackKind::Light};
    f32         hz{120.0f};
    SwordConfig config{};
    Vec3        shoulder{kShoulder};
    f32         yaw{0.0f};           // of the aim about up, radians (0: along +z)
    Vec3        velocity{};          // the wielder walks
    f32         nearest{1.0e9f};     // the z the shoulder cannot pass (a person does not walk into a wall)
    f32         turnRate{0.0f};      // the wielder turns, rad/s
    f32         restBefore{0.3f};    // seconds standing before the command
    f32         restAfter{0.2f};
    u32         attacks{1};          // 0: only stands (and walks, and turns) for restBefore
    bool        deferred{true};      // the engine's tick; false: update() settles by itself
    // v0.6.7C-R1: the sword has nowhere to be where this is run, so an attack
    // asked for is refused (SwordEvents::noRoom) instead of begun.
    bool        refusedForWantOfRoom{false};
    // Moves what the scenario moves by hand (a kinematic door), once per tick before the step.
    std::function<void(Yard&, f32 time, f32 dt)> drive{};
};

struct Run {
    f32        rest{0.0f};        // worst clipping at a tick while no attack is under way
    f32        worst{0.0f};       // worst at a tick of an attack
    f32        between{0.0f};     // worst at a pose drawn between two ticks
    f32        lengthError{0.0f}; // of the steel, at any of those poses
    f32        leastGap{1.0f};    // nearest the steel's surface ever was to a body that stands still
    u32        poses{0};
    u32        clipped{0};        // tick poses over the tolerance
    u32        targetHits{0};
    u32        otherHits{0};
    u32        stops{0};          // cuts that ended on something
    BodyHandle stoppedBy{};
    f32        stopGap{0.0f};     // between steel and what stopped it, when the tick of the stop ended
    f32        afterStop{1.0f};   // nearest the steel came to it afterwards
    u32        yielded{0};        // ticks the sword gave way
    u32        stowed{0};
    u32        obstructed{0};
    u32        snaps{0};          // ticks the sword was placed, not moved
    f32        penetration{0.0f};
    u32        mostEvaluations{0};
    u32        mostAttempts{0};
    f32        seconds{0.0f};     // from the (first) command until the sword is ready again
};

Run run(Yard& yard, const Script& script) {
    const f32 dt                       = 1.0f / script.hz;
    yard.world.config().fixedDeltaTime = dt;
    SwordFighter fighter{script.config};
    fighter.setDeferredSettle(script.deferred);
    const BladeShape shape = script.config.bladeShape();
    std::vector<BodyHandle> scratch;
    std::vector<BodyStart> before;
    Run r{};

    Vec3 shoulder = script.shoulder;
    f32 yaw       = script.yaw;
    f32 time      = 0.0f;
    const auto frameNow = [&]() {
        return SwordFrame{yard.at(shoulder), yard.tilt.rotate({std::sin(yaw), 0.0f, std::cos(yaw)}), yard.tilt.rotate({0.0f, 1.0f, 0.0f})};
    };
    BodyHandle stopBody{};
    bool attacking = false;

    const auto look = [&]() {
        const BladePose kept = fighter.solidPose();
        const f32 clip       = clipping(yard.world, kept, shape, scratch);
        r.lengthError        = std::max(r.lengthError, std::fabs((kept.tip(shape) - kept.guard()).length() - shape.length));
        if (attacking) {
            ++r.poses;
            r.clipped += clip > kGateTolerance ? 1u : 0u;
            r.worst    = std::max(r.worst, clip);
        } else {
            r.rest = std::max(r.rest, clip);
        }
        const BladeResolver& solid = fighter.solid();
        r.yielded    += solid.status() == BladeStatus::Yielded || solid.status() == BladeStatus::Stopped ? 1u : 0u;
        r.stowed     += solid.status() == BladeStatus::Stowed ? 1u : 0u;
        r.obstructed += solid.status() == BladeStatus::Obstructed ? 1u : 0u;
        r.snaps      += solid.snapped() ? 1u : 0u;
        r.penetration     = std::max(r.penetration, solid.penetration());
        r.mostEvaluations = std::max(r.mostEvaluations, solid.stats().evaluations);
        r.mostAttempts    = std::max(r.mostAttempts, solid.stats().attempts);
        // Between this tick and the one before, as it is drawn: every body where it was at that moment.
        const std::span<const RigidBody> bodies = yard.world.bodies();
        for (const f32 alpha : {0.25f, 0.5f, 0.75f, 1.0f}) {
            const BladePose drawn = fighter.renderPose(alpha);
            r.lengthError         = std::max(r.lengthError, std::fabs((drawn.tip(shape) - drawn.guard()).length() - shape.length));
            for (usize i = 0; i < bodies.size(); ++i) {
                RigidBody body = bodies[i];
                if (body.type != BodyType::Static && !body.isSleeping && i < before.size()) {
                    body.position = before[i].position + (bodies[i].position - before[i].position) * alpha;
                    body.rotation = Quat::slerp(before[i].rotation, bodies[i].rotation, alpha);
                }
                r.between = std::max(r.between, clippingIn(body, drawn, shape));
                if (body.type == BodyType::Static) {
                    const f32 gap = SpatialQuery::closestSegmentBody(body, drawn.guard(), drawn.tip(shape)).distance - shape.bladeRadius();
                    r.leastGap    = std::min(r.leastGap, gap);
                }
            }
        }
        if (const RigidBody* stopper = yard.world.getBody(stopBody)) {
            const f32 gap = SpatialQuery::closestSegmentBody(*stopper, kept.guard(), kept.tip(shape)).distance - shape.bladeRadius();
            r.afterStop   = std::min(r.afterStop, gap);
        }
    };

    const auto tick = [&](const SwordInput& input) {
        fighter.update(input, frameNow(), yard.world, QueryFilter{}, 1.0f, dt);
        for (const MeleeHit& hit : fighter.hits()) {
            (hit.body == yard.target ? r.targetHits : r.otherHits) += 1u;
        }
        const bool stopped = fighter.events().bladeStopped;
        if (stopped) {
            ++r.stops;
            r.stoppedBy = fighter.events().bladeContact.body;
        }
        // The wielder moves, the world steps.
        shoulder   = shoulder + script.velocity * dt;
        shoulder.z = std::min(shoulder.z, script.nearest);
        yaw       += script.turnRate * dt;
        if (script.drive) {
            script.drive(yard, time, dt);
        }
        const std::span<const RigidBody> bodies = yard.world.bodies();
        before.resize(bodies.size());
        for (usize i = 0; i < bodies.size(); ++i) {
            before[i] = {bodies[i].position, bodies[i].rotation};
        }
        yard.world.stepFixed(dt);
        time += dt;
        if (script.deferred) {
            fighter.settle(frameNow(), yard.world, QueryFilter{}, dt);
        }
        if (stopped) {
            stopBody = r.stoppedBy;
            if (const RigidBody* stopper = yard.world.getBody(stopBody)) {
                const BladePose kept = fighter.solidPose();
                r.stopGap            = SpatialQuery::closestSegmentBody(*stopper, kept.guard(), kept.tip(shape)).distance - shape.bladeRadius();
            }
        }
        look();
    };

    for (int i = 0; i < static_cast<int>(std::lround(script.restBefore * script.hz)); ++i) {
        tick({});
    }
    for (u32 attack = 0; attack < script.attacks; ++attack) {
        SwordInput press{};
        press.lightPressed = script.kind == AttackKind::Light;
        press.heavyPressed = script.kind == AttackKind::Heavy;
        attacking          = true;
        const f32 began    = time;
        tick(press);
        if (script.refusedForWantOfRoom) {
            AGI_EXPECT(fighter.phase() == SwordPhase::Idle && fighter.events().commandRefused && fighter.events().noRoom);
            attacking = false;
            continue;
        }
        AGI_EXPECT(fighter.phase() != SwordPhase::Idle);
        for (int i = 0; i < static_cast<int>(3.0f * script.hz) && fighter.phase() != SwordPhase::Idle; ++i) {
            tick({});
        }
        AGI_EXPECT(fighter.phase() == SwordPhase::Idle);
        r.seconds = attack == 0u ? time - began : r.seconds;
        for (int i = 0; i < static_cast<int>(std::lround(script.restAfter * script.hz)); ++i) {
            tick({});
        }
        stopBody = {};
    }
    return r;
}

struct Expect {
    bool open{false};        // nothing in the way: the blow lands on the target, once
    bool behind{true};       // the target is behind something: never struck
    int  stops{-1};          // cuts that must end on something (-1: not asserted)
    bool answered{false};    // the obstacle answered the blow: a cut ended on something, or the sword pressed against it struck it
    bool obstructed{false};  // the sword is allowed to have nowhere to be
    bool still{true};        // every obstacle stands still: the steel never touches one
};

Run runCase(const std::string& name, const std::function<void(Yard&)>& build, const Script& script, const Expect& expect,
            const Quat& tilt = Quat::identity()) {
    Yard yard{tilt};
    build(yard);
    const Run r = run(yard, script);
    report(std::format("  {:<50} rest {:>4.1f} cm | attack {:>4.1f} cm | between ticks {:>4.1f} cm | nearest {:>5.1f} mm | struck {} (+{}) | ended on"
                       " something {} | gave way {} t, stowed {}, nowhere {} | {} dist./tick at most",
                       name, r.rest * 100.0f, r.worst * 100.0f, r.between * 100.0f, r.leastGap * 1000.0f, r.targetHits, r.otherHits, r.stops,
                       r.yielded, r.stowed, r.obstructed, r.mostEvaluations));
    // The gate.
    AGI_EXPECT_IN(r.rest <= kGateTolerance, name);
    AGI_EXPECT_IN(r.worst <= kGateTolerance && r.clipped == 0u, name);
    AGI_EXPECT_IN(r.between <= kGateTolerance, name);
    AGI_EXPECT_IN(r.lengthError < 1.0e-4f, name);
    if (!expect.obstructed) {
        AGI_EXPECT_IN(r.obstructed == 0u && r.penetration == 0.0f, name);
    }
    if (expect.still) {
        AGI_EXPECT_IN(r.leastGap >= kLeastGap, name);
    }
    if (expect.open) {
        AGI_EXPECT_IN(r.targetHits == script.attacks, name);
    } else if (expect.behind) {
        AGI_EXPECT_IN(r.targetHits == 0u, name);
    }
    if (expect.stops >= 0) {
        AGI_EXPECT_IN(r.stops == static_cast<u32>(expect.stops), name);
    }
    if (expect.answered) {
        AGI_EXPECT_IN(r.stops + r.otherHits >= 1u, name);
    }
    return r;
}

// ---------------------------------------------------------------------------
// The thirteen cases of the closing of v0.6.6, and the open yard
// ---------------------------------------------------------------------------
[[nodiscard]] std::function<void(Yard&)> wallAt(f32 z, f32 halfThickness = 0.03f) {
    return [z, halfThickness](Yard& y) {
        y.wall({2.5f, 1.5f, halfThickness}, {0.0f, 1.5f, z + halfThickness}); // near face at z
        y.dummy({0.0f, 0.86f, z + 2.0f * halfThickness + 0.4f});
    };
}

void testTheThirteenCases() {
    const auto open = [](Yard& y) { y.dummy({0.0f, 0.86f, 1.2f}); };
    const auto door = [](Yard& y) {
        y.door(1.0f, true);
        y.dummy({0.0f, 0.86f, 1.45f});
    };
    const auto corner = [](Yard& y) {
        y.wall({2.5f, 1.5f, 0.03f}, {0.0f, 1.5f, 1.03f});
        y.wall({0.03f, 1.5f, 2.5f}, {0.83f, 1.5f, 0.0f}); // to the wielder's right (+X), where the light cut begins
        y.dummy({0.0f, 0.86f, 1.45f});
    };
    Script light{};
    Script heavy{};
    heavy.kind = AttackKind::Heavy;
    Script slow = light;
    slow.hz     = 30.0f;
    Script quick = light;
    quick.config.light.windup = 0.04f;
    quick.config.light.active = 0.04f; // the light arc in a third of its time: 54 rad/s
    Script walking = heavy;
    walking.velocity = {0.0f, 0.0f, 1.6f};
    walking.nearest  = 1.15f;
    Script running   = light;
    running.velocity = {0.0f, 0.0f, 6.0f};
    running.nearest  = 2.75f;
    const Expect inTheOpen{true, false, 1};
    const Expect behind{};
    // A wall that stands still a metre away: the cut gets on its arc and ends on the wall.
    Expect ends = behind;
    ends.stops  = 1;
    // A locked door is a body on a hinge: it gives a little under the blow, so "never touches" is not asked of it.
    Expect onDoor = ends;
    onDoor.still  = false;
    // At a long tick or with a very fast cut the windup may end with the sword
    // still held back by the wall (the last stretch of it is one long step):
    // the cut then never gets on its arc and the wall is struck by the sword
    // pressed against it. Either way the wall answers the blow.
    Expect answers  = behind;
    answers.answered = true;

    report("\n== The thirteen cases of the closing of v0.6.6, on the sword the engine keeps and draws ==");
    runCase("open, light attack", open, light, inTheOpen);
    runCase("open, heavy attack", open, heavy, inTheOpen);
    const Run wallLight = runCase("wall of 6 cm at 1 m, light attack", wallAt(1.0f), light, ends);
    const Run wallHeavy = runCase("wall of 6 cm at 1 m, heavy attack", wallAt(1.0f), heavy, ends);
    runCase("locked door at 1 m, light attack", door, light, onDoor);
    runCase("locked door at 1 m, heavy attack", door, heavy, onDoor);
    runCase("corner (walls ahead and to the right), light", corner, light, behind);
    runCase("corner (walls ahead and to the right), heavy", corner, heavy, ends);
    runCase("fast: light attack at 30 Hz", wallAt(1.0f), slow, answers);
    runCase("fast: a cut of 0.04 s (54 rad/s)", wallAt(1.0f), quick, answers);
    const Run close55 = runCase("close: begun 55 cm from the wall, light", wallAt(0.55f), light, behind);
    runCase("close: begun 55 cm from the wall, heavy", wallAt(0.55f), heavy, behind);
    const Run close30 = runCase("close: begun 30 cm from the wall, light", wallAt(0.30f), light, behind);
    runCase("moving: walking at 1.6 m/s into the wall, heavy", wallAt(1.6f), walking, behind);
    runCase("moving: running at 6 m/s into the wall, light", wallAt(3.2f), running, behind);

    // The cut ends: the pose at the end of the tick of the stop is one of
    // contact (the steel a skin away from the wall, no more than the clearance
    // of a pose it gave way to) and no later pose is nearer the wall.
    for (const Run* r : {&wallLight, &wallHeavy}) {
        AGI_EXPECT(r->stopGap > kLeastGap && r->stopGap < 0.02f);
        AGI_EXPECT(r->afterStop >= r->stopGap - 1.0e-3f);
        // And it is shorter than a whole attack: the active window gave way to the recovery.
        AGI_EXPECT(r->seconds > 0.0f);
    }
    // A wall the cut has no room before: the sword was held back from the
    // start and the wall was struck by it, pressed; no cut ended because none got under way.
    for (const Run* r : {&close55, &close30}) {
        AGI_EXPECT(r->stops == 0u && r->otherHits >= 1u && r->yielded > 0u);
    }
}

// ---------------------------------------------------------------------------
// What v0.6.7A adds
// ---------------------------------------------------------------------------
void testWhatIsNew() {
    Script light{};
    Script heavy{};
    heavy.kind = AttackKind::Heavy;
    Expect behind{};
    Expect ends = behind;
    ends.stops  = 1;
    Expect moving = behind; // something in the yard moves: "never touches" is not asked
    moving.still  = false;
    Expect answers   = behind;
    answers.answered = true;

    report("\n== A wall of 1 cm ==");
    Script quick = light;
    quick.config.light.windup = 0.04f;
    quick.config.light.active = 0.04f;
    Script slow = light;
    slow.hz     = 30.0f;
    Script fine = light;
    fine.hz     = 240.0f;
    runCase("wall of 1 cm at 1 m, light", wallAt(1.0f, 0.005f), light, ends);
    runCase("wall of 1 cm at 1 m, heavy", wallAt(1.0f, 0.005f), heavy, ends);
    runCase("wall of 1 cm, a cut of 0.04 s (54 rad/s)", wallAt(1.0f, 0.005f), quick, answers);
    runCase("wall of 1 cm, light at 30 Hz", wallAt(1.0f, 0.005f), slow, answers);
    runCase("wall of 1 cm, light at 240 Hz", wallAt(1.0f, 0.005f), fine, ends);
    Script sprint   = light;
    sprint.velocity = {0.0f, 0.0f, 6.0f};
    sprint.nearest  = 2.75f;
    runCase("wall of 1 cm, running at 6 m/s into it, light", wallAt(3.2f, 0.005f), sprint, behind);

    report("\n== Bodies that move are solid too ==");
    BodyHandle heavyCrate{};
    const auto crateAhead = [&heavyCrate](Yard& y) {
        heavyCrate = y.crate({0.4f, 0.6f, 0.3f}, {0.0f, 0.61f, 1.0f}, PhysicsMaterial::stone()); // a block of stone: a blow does not move it much
        y.dummy({0.0f, 0.86f, 1.8f});
    };
    Script low = light;
    low.shoulder = {0.0f, 1.0f, 0.0f}; // a cut at the height of the crate
    const Run onCrate = runCase("a block of stone (dynamic) at 1 m, light (low)", crateAhead, low, moving);
    AGI_EXPECT(onCrate.stops == 1u && onCrate.stoppedBy == heavyCrate && onCrate.otherHits >= 1u);
    BodyHandle loose{};
    const auto looseAhead = [&loose](Yard& y) {
        loose = y.crate({0.3f, 0.3f, 0.3f}, {0.35f, 1.3f, 1.0f}); // in the light cut's arc, at its height, hanging there
        if (RigidBody* body = y.world.getBodyMut(loose)) {
            body->gravityScale = 0.0f;
        }
        y.dummy({-0.6f, 0.86f, 1.1f}); // further along the arc: the cut that ends on the crate does not get to it
    };
    const Run onLoose = runCase("a loose crate in the arc, the target further along it", looseAhead, light, moving);
    AGI_EXPECT(onLoose.stops == 1u && onLoose.stoppedBy == loose && onLoose.otherHits == 1u);
    // An unlocked door: the cut ends on the leaf, the leaf takes the blow and swings, nothing behind is struck by that cut.
    BodyHandle leaf{};
    const auto unlocked = [&leaf](Yard& y) {
        leaf = y.door(1.0f, false);
        y.dummy({0.0f, 0.86f, 1.9f});
    };
    // (The light cut comes from the side and ends on the door's post, the heavy one on its lintel.)
    const Run onFrame = runCase("an unlocked door at 1 m, light", unlocked, light, moving);
    AGI_EXPECT(onFrame.stops == 1u);
    runCase("an unlocked door at 1 m, heavy", unlocked, heavy, moving);
    // The leaf alone, on a post beside it: the overhead cut ends on the leaf and the leaf swings.
    const auto leafAlone = [&leaf](Yard& y) {
        const BodyHandle post = y.wall({0.05f, 1.0f, 0.05f}, {-0.72f, 1.0f, 1.0f});
        leaf = y.world.createBody(BodyType::Dynamic, Collider::makeBox({0.64f, 0.98f, 0.03f}), PhysicsMaterial::wood(), y.at({0.0f, 1.0f, 1.0f}), y.tilt);
        y.world.createHingeJoint(post, leaf, y.at({-0.65f, 1.0f, 1.0f}), y.tilt.rotate({0.0f, 1.0f, 0.0f}));
        y.dummy({0.0f, 0.86f, 1.9f});
    };
    const Run onLeaf = runCase("a leaf on a hinge, nothing over it, heavy", leafAlone, heavy, moving);
    AGI_EXPECT(onLeaf.stops == 1u && onLeaf.stoppedBy == leaf);
    // A door that is driven (kinematic) and swings into a sword at rest, then away.
    BodyHandle driven{};
    const auto drivenDoor = [&driven](Yard& y) {
        driven = y.world.createBody(BodyType::Kinematic, Collider::makeBox({0.6f, 1.2f, 0.03f}), PhysicsMaterial::wood(), {0.0f, 1.2f, 1.9f});
        y.world.setCollisionFilter(driven, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
    };
    Script waiting{};
    waiting.attacks    = 0;
    waiting.restBefore = 3.0f;
    waiting.drive      = [&driven](Yard& y, f32 time, f32) {
        // Hinged at x = -0.6, z = 1.9: swings 85 degrees towards the wielder and back, 2.3 rad/s at its fastest.
        const f32 angle = math::radians(85.0f) * 0.5f * (1.0f - std::cos(time * 2.0f * math::kPi / 2.0f));
        const f32 rate  = math::radians(85.0f) * 0.5f * std::sin(time * 2.0f * math::kPi / 2.0f) * math::kPi;
        if (RigidBody* body = y.world.getBodyMut(driven)) {
            const Quat turn       = Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, angle);
            body->angularVelocity = {0.0f, rate, 0.0f};
            body->linearVelocity  = Vec3::cross(body->angularVelocity, turn.rotate({0.6f, 0.0f, 0.0f}));
        }
    };
    const Run swung = runCase("a door driven into the sword at rest and away", drivenDoor, waiting, moving);
    AGI_EXPECT(swung.yielded > 20u); // the sword gave way while the door was there
    Script cutting = light;
    cutting.attacks    = 3;
    cutting.restBefore = 0.4f;
    cutting.drive      = waiting.drive;
    runCase("the same door while three light cuts are made", drivenDoor, cutting, moving);

    report("\n== Corners and narrow places ==");
    const auto corridor = [](Yard& y) {
        y.wall({0.03f, 1.5f, 4.0f}, {-0.53f, 1.5f, 1.0f});
        y.wall({0.03f, 1.5f, 4.0f}, {0.53f, 1.5f, 1.0f}); // 1 m between the walls
        y.dummy({0.0f, 0.86f, 1.3f});
    };
    Expect inCorridor{};
    inCorridor.behind = false; // the target is in front, in reach: whether the cut gets to it is measured, not asked
    Script two = light;
    two.attacks = 2; // the second comes back the other way
    const Run corridorLight = runCase("a corridor of 1 m, two light attacks", corridor, two, inCorridor);
    const Run corridorHeavy = runCase("a corridor of 1 m, heavy attack", corridor, heavy, inCorridor);
    AGI_EXPECT(corridorHeavy.targetHits == 1u); // the overhead cut has the room it needs
    (void)corridorLight;
    const auto lowCeiling = [](Yard& y) {
        y.wall({3.0f, 0.05f, 3.0f}, {0.0f, 2.25f, 0.0f}); // a ceiling at 2.2 m: the heavy cut is raised to 3.1 m
        y.dummy({0.0f, 0.86f, 1.2f});
    };
    const Run underCeiling = runCase("a ceiling at 2.2 m, heavy attack", lowCeiling, heavy, inCorridor);
    AGI_EXPECT(underCeiling.targetHits == 1u); // held back by the ceiling, the sword joins the arc on its way down
    const auto closet = [](Yard& y) {
        y.wall({0.03f, 1.5f, 0.8f}, {-0.63f, 1.5f, 0.0f});
        y.wall({0.03f, 1.5f, 0.8f}, {0.63f, 1.5f, 0.0f});
        y.wall({0.8f, 1.5f, 0.03f}, {0.0f, 1.5f, 0.63f});
        y.wall({0.8f, 1.5f, 0.03f}, {0.0f, 1.5f, -0.63f}); // 1.2 x 1.2 m, open above
    };
    runCase("a closet of 1.2 x 1.2 m, open above, light", closet, light, inCorridor);
    runCase("the same closet, heavy", closet, heavy, inCorridor);
    const auto pillars = [](Yard& y) {
        y.wall({0.12f, 1.5f, 0.12f}, {0.55f, 1.5f, 0.9f});
        y.wall({0.12f, 1.5f, 0.12f}, {-0.55f, 1.5f, 0.9f});
        y.dummy({0.0f, 0.86f, 1.3f});
    };
    runCase("between two pillars, two light attacks", pillars, two, inCorridor);
    runCase("between two pillars, heavy", pillars, heavy, inCorridor);

    report("\n== At rest near things, walking, turning ==");
    Script standing{};
    standing.attacks    = 0;
    standing.restBefore = 1.0f;
    for (const f32 distance : {1.2f, 0.9f, 0.55f, 0.30f}) {
        const Run atRest = runCase(std::format("at rest {:.0f} cm from a wall", distance * 100.0f), wallAt(distance), standing, behind);
        AGI_EXPECT(atRest.snaps <= 1u); // placed once, when it first exists; never jumped afterwards
    }
    Script strafing = standing;
    strafing.velocity   = {1.6f, 0.0f, 0.0f};
    strafing.restBefore = 1.5f;
    runCase("walking along a wall 55 cm away", wallAt(0.55f), strafing, behind);
    Script turning = standing;
    turning.turnRate   = 3.0f;
    turning.restBefore = 2.5f; // a turn and a fifth: the wall passes in front of the sword and behind it
    runCase("turning on the spot 55 cm from a wall, 3 rad/s", wallAt(0.55f), turning, behind);
    turning.turnRate = 12.0f; // a flick of the mouse
    runCase("the same at 12 rad/s", wallAt(0.55f), turning, behind);
    Script approach = standing;
    approach.shoulder   = {0.0f, 1.4f, -1.5f};
    approach.velocity   = {0.0f, 0.0f, 1.6f};
    approach.nearest    = 0.0f;
    approach.restBefore = 2.0f;
    runCase("walking up to a wall and standing 30 cm from it", wallAt(0.30f), approach, behind);
    approach.velocity = {0.0f, 0.0f, 6.0f};
    runCase("running up to it", wallAt(0.30f), approach, behind);
    Script backing = light;
    backing.velocity = {0.0f, 0.0f, -1.6f};
    runCase("walking back from a wall 55 cm away while cutting", wallAt(0.55f), backing, behind);
    Script spinning = light;
    spinning.turnRate = 6.0f;
    spinning.attacks  = 3;
    runCase("three light cuts while turning at 6 rad/s, a wall at 1 m", wallAt(1.0f), spinning, behind);
    runCase("at rest over a low crate", [](Yard& y) { y.wall({0.5f, 0.6f, 0.5f}, {0.3f, 0.6f, 1.0f}); }, standing, behind);

    report("\n== Other ticks, and update() settling by itself ==");
    for (const f32 hz : {60.0f, 240.0f}) {
        Script at = light;
        at.hz     = hz;
        runCase(std::format("wall of 6 cm at 1 m, light, {:.0f} Hz", hz), wallAt(1.0f), at, answers);
        at.kind = AttackKind::Heavy;
        runCase(std::format("wall of 6 cm at 1 m, heavy, {:.0f} Hz", hz), wallAt(1.0f), at, ends);
    }
    Script simple = light;
    simple.deferred = false;
    runCase("wall of 6 cm at 1 m, light, update() alone", wallAt(1.0f), simple, ends);
    simple.velocity = {0.0f, 0.0f, 6.0f};
    simple.nearest  = 2.75f;
    runCase("running at 6 m/s into the wall, light, update() alone", wallAt(3.2f), simple, behind);

    report("\n== Other frames: the same yard standing on a wall, hanging from a ceiling, askew ==");
    const Quat frames[] = {Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(90.0f)), Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, math::radians(180.0f)),
                           Quat::fromAxisAngle(Vec3{1.0f, 2.0f, 3.0f}.normalized(), math::radians(137.0f))};
    const char* frameNames[] = {"up is -x", "up is -y", "askew"};
    Script walking = heavy;
    walking.velocity = {0.0f, 0.0f, 1.6f};
    walking.nearest  = 1.15f;
    for (usize i = 0; i < 3; ++i) {
        const Run level  = runCase(std::format("{}: wall of 6 cm at 1 m, light", frameNames[i]), wallAt(1.0f), light, ends, frames[i]);
        runCase(std::format("{}: wall of 6 cm at 1 m, heavy", frameNames[i]), wallAt(1.0f), heavy, ends, frames[i]);
        runCase(std::format("{}: begun 30 cm from the wall, light", frameNames[i]), wallAt(0.30f), light, behind, frames[i]);
        runCase(std::format("{}: walking into the wall, heavy", frameNames[i]), wallAt(1.6f), walking, behind, frames[i]);
        const Run open   = runCase(std::format("{}: open, light", frameNames[i]), [](Yard& y) { y.dummy({0.0f, 0.86f, 1.2f}); }, light,
                                   Expect{true, false, 1}, frames[i]);
        AGI_EXPECT(level.stops == 1u && open.targetHits == 1u);
    }
}

// ---------------------------------------------------------------------------
// In the open the solid sword changes nothing: the same blows at the same
// ticks as the volume that strikes alone, and the sword where the clock says.
// ---------------------------------------------------------------------------
void testOpenFieldIsUnchanged() {
    for (const AttackKind kind : {AttackKind::Light, AttackKind::Heavy}) {
        std::vector<int> hitTick[2];
        std::vector<Vec3> hitPoint[2];
        f32 swordError = 0.0f;
        for (int solid = 0; solid < 2; ++solid) {
            Yard yard{};
            // Three crates the cut reaches one after the other, each beyond the reach of the steel (1.8 m):
            // the volume that strikes is 11 cm thick and reaches them, the solid blade (3.7 cm) does not.
            for (const f32 angle : {40.0f, 0.0f, -40.0f}) {
                const f32 a        = math::radians(angle);
                const BodyHandle h = yard.crate({0.1f, 0.5f, 0.1f}, kShoulder + Vec3{std::sin(a), 0.0f, std::cos(a)} * 1.99f);
                yard.world.getBodyMut(h)->gravityScale = 0.0f;
            }
            SwordFighter fighter{};
            fighter.config().solidBlade = solid == 1;
            const SwordFrame frame{kShoulder, kAhead, {0.0f, 1.0f, 0.0f}};
            const f32 dt = 1.0f / 120.0f;
            for (int i = 0; i < 200; ++i) {
                SwordInput input{};
                (kind == AttackKind::Light ? input.lightPressed : input.heavyPressed) = i == 10;
                fighter.update(input, frame, yard.world, QueryFilter{}, 1.0f, dt);
                for (const MeleeHit& hit : fighter.hits()) {
                    hitTick[solid].push_back(i);
                    hitPoint[solid].push_back(hit.point);
                }
                if (solid == 1) {
                    const SwordPose asked = fighter.pose();
                    const BladePose clock = fighter.worldPose(frame, asked);
                    swordError            = std::max(swordError, (clock.tip(fighter.config().bladeShape()) - fighter.solidPose().tip(fighter.config().bladeShape())).length());
                    AGI_EXPECT(!fighter.events().bladeStopped && fighter.solid().status() == BladeStatus::Free);
                }
                yard.world.stepFixed(dt);
            }
        }
        report(std::format("\n== In the open, {}: {} blow(s) with the striking volume alone, {} with the solid sword, at the same ticks; the solid"
                           " sword is {:.1e} m from where the clock says at most ==", attackKindName(kind), hitTick[0].size(), hitTick[1].size(), swordError));
        AGI_EXPECT(!hitTick[0].empty() && hitTick[0] == hitTick[1]);
        for (usize i = 0; i < std::min(hitPoint[0].size(), hitPoint[1].size()); ++i) {
            const Vec3 &a = hitPoint[0][i], &b = hitPoint[1][i];
            AGI_EXPECT(a.x == b.x && a.y == b.y && a.z == b.z); // bit for bit: the same samples of the same arc
        }
        AGI_EXPECT(swordError < 1.0e-5f);
    }
}

// ---------------------------------------------------------------------------
// What the resolver falls back to, said out loud
// ---------------------------------------------------------------------------
void testFallbacks() {
    report("\n== When there is no pose: what the resolver says ==");
    // A shaft of 60 x 60 cm with a lid 20 cm over the shoulder: a rod of 1.6 m
    // fits nowhere in it. The sword is reported as having nowhere to be, with
    // how deep it is; it is not hidden and it does not shrink.
    const auto shaft = [](Yard& y) {
        y.wall({0.03f, 1.5f, 0.4f}, {-0.33f, 1.5f, 0.0f});
        y.wall({0.03f, 1.5f, 0.4f}, {0.33f, 1.5f, 0.0f});
        y.wall({0.4f, 1.5f, 0.03f}, {0.0f, 1.5f, 0.33f});
        y.wall({0.4f, 1.5f, 0.03f}, {0.0f, 1.5f, -0.33f});
        y.wall({0.4f, 0.03f, 0.4f}, {0.0f, 1.63f, 0.0f});
    };
    {
        Yard yard{};
        shaft(yard);
        Script standing{};
        standing.attacks    = 0;
        standing.restBefore = 0.5f;
        const Run r = run(yard, standing);
        report(std::format("  a shaft of 60 x 60 cm with a lid: nowhere to be for {} ticks, {:.1f} cm deep at worst, the steel off by {:.1e} m",
                           r.obstructed, r.penetration * 100.0f, r.lengthError));
        AGI_EXPECT(r.obstructed > 0u && r.penetration > 0.0f); // said, not hidden
        AGI_EXPECT(r.lengthError < 1.0e-4f);                   // and not solved by shrinking
        // A blow from in there is refused: a sword with nowhere to be is not a
        // weapon (v0.6.7C-R1; until then the blow was made from the pose it
        // was kept in, 12 cm inside the wall, and struck what that pose rested against).
        Script attack{};
        attack.refusedForWantOfRoom = true;
        Yard again{};
        shaft(again);
        again.dummy({0.0f, 0.86f, 1.0f});
        const Run blow = run(again, attack);
        AGI_EXPECT(blow.targetHits == 0u);
    }
    // Appearing right in front of a wall (a teleport, a respawn): the sword is
    // placed in a pose that gives way to the wall at once, not swept through it.
    {
        Yard yard{};
        wallAt(0.30f)(yard);
        SwordFighter fighter{};
        std::vector<BodyHandle> scratch;
        const SwordFrame frame{kShoulder, kAhead, {0.0f, 1.0f, 0.0f}};
        fighter.update({}, frame, yard.world, QueryFilter{}, 1.0f, 1.0f / 120.0f);
        const BladeResolver& solid = fighter.solid();
        report(std::format("  appearing 30 cm from a wall: {} at once, clipping {:.1f} cm", bladeStatusName(solid.status()),
                           clipping(yard.world, solid.pose(), fighter.config().bladeShape(), scratch) * 100.0f));
        AGI_EXPECT(solid.snapped() && solid.status() == BladeStatus::Yielded);
        AGI_EXPECT(clipping(yard.world, solid.pose(), fighter.config().bladeShape(), scratch) == 0.0f);
        // A jump of ten metres to another wall: placed again, clear again.
        Yard far{};
        far.wall({2.5f, 1.5f, 0.03f}, {10.0f, 1.5f, 0.33f});
        SwordFighter mover{};
        SwordFrame there{kShoulder, kAhead, {0.0f, 1.0f, 0.0f}};
        mover.update({}, there, far.world, QueryFilter{}, 1.0f, 1.0f / 120.0f);
        AGI_EXPECT(mover.solid().status() == BladeStatus::Free);
        there.origin.x = 10.0f;
        mover.update({}, there, far.world, QueryFilter{}, 1.0f, 1.0f / 120.0f);
        AGI_EXPECT(mover.solid().snapped() && mover.solid().status() == BladeStatus::Yielded);
        AGI_EXPECT(clipping(far.world, mover.solid().pose(), mover.config().bladeShape(), scratch) == 0.0f);
        // reset() (a respawn): the sword is placed anew, wherever the wielder now is.
        mover.reset();
        AGI_EXPECT(!mover.hasSolidPose());
        mover.update({}, there, far.world, QueryFilter{}, 1.0f, 1.0f / 120.0f);
        AGI_EXPECT(mover.hasSolidPose() && mover.solid().snapped());
    }
    // A deferred settle that is never called is made up for at the next update().
    {
        Yard yard{};
        wallAt(1.0f)(yard);
        SwordFighter fighter{};
        fighter.setDeferredSettle(true);
        std::vector<BodyHandle> scratch;
        const SwordFrame frame{kShoulder, kAhead, {0.0f, 1.0f, 0.0f}};
        f32 worst = 0.0f;
        for (int i = 0; i < 200; ++i) {
            SwordInput input{};
            input.lightPressed = i == 40;
            fighter.update(input, frame, yard.world, QueryFilter{}, 1.0f, 1.0f / 120.0f); // and no settle()
            if (fighter.hasSolidPose()) {
                worst = std::max(worst, clipping(yard.world, fighter.solidPose(), fighter.config().bladeShape(), scratch));
            }
        }
        AGI_EXPECT(fighter.hasSolidPose() && worst <= kGateTolerance);
    }
}

// ---------------------------------------------------------------------------
// Several fighters, the cost of one, and nothing allocated
// ---------------------------------------------------------------------------
struct Cost {
    f64 microseconds{0.0}; // per fighter per tick, update and settle
    f64 worstTick{0.0};    // the same in the slowest tick of the run but the three slowest (the scheduler's)
    f64 evaluations{0.0};  // exact distances per fighter per tick
    f64 casts{0.0};
    f64 reused{0.0};       // resolves answered from the tick before
};

// `scene`: 0 open and idle, 1 open and cutting, 2 at rest 55 cm from a wall,
// 3 cutting into a wall at 1 m, 4 cutting in a corridor.
[[nodiscard]] Cost measure(int scene, bool solid, u32 fighters, int ticks) {
    Yard yard{};
    std::vector<SwordFighter> swords(fighters);
    std::vector<SwordFrame> frames(fighters);
    for (u32 i = 0; i < fighters; ++i) {
        const f32 x = 6.0f * static_cast<f32>(i);
        frames[i]   = {{x, 1.4f, 0.0f}, kAhead, {0.0f, 1.0f, 0.0f}};
        swords[i].config().solidBlade = solid;
        swords[i].setDeferredSettle(true);
        if (scene == 2) {
            yard.wall({1.5f, 1.5f, 0.03f}, {x, 1.5f, 0.58f});
        } else if (scene == 3) {
            yard.wall({1.5f, 1.5f, 0.03f}, {x, 1.5f, 1.03f});
        } else if (scene == 4) {
            yard.wall({0.03f, 1.5f, 2.0f}, {x - 0.53f, 1.5f, 1.0f});
            yard.wall({0.03f, 1.5f, 2.0f}, {x + 0.53f, 1.5f, 1.0f});
        }
    }
    const f32 dt        = 1.0f / 120.0f;
    const bool cutting  = scene == 1 || scene == 3 || scene == 4;
    using Clock         = std::chrono::steady_clock;
    Clock::duration spent{};
    u64 evaluations = 0, casts = 0, reused = 0;
    std::vector<f64> perTick;
    perTick.reserve(static_cast<usize>(std::max(ticks, 0)));
    for (int t = -240; t < ticks; ++t) { // two seconds to settle before the clock runs
        SwordInput input{};
        input.lightPressed = cutting && (t % 60 == 0);
        const auto t0 = Clock::now();
        for (u32 i = 0; i < fighters; ++i) {
            swords[i].update(input, frames[i], yard.world, QueryFilter{}, 1.0f, dt);
        }
        const auto t1 = Clock::now();
        yard.world.stepFixed(dt);
        const auto t2 = Clock::now();
        for (u32 i = 0; i < fighters; ++i) {
            swords[i].settle(frames[i], yard.world, QueryFilter{}, dt);
        }
        const auto t3 = Clock::now();
        if (t >= 0) {
            spent += (t1 - t0) + (t3 - t2);
            perTick.push_back(std::chrono::duration<f64, std::micro>((t1 - t0) + (t3 - t2)).count() / static_cast<f64>(fighters));
            for (u32 i = 0; i < fighters; ++i) {
                evaluations += swords[i].solid().stats().evaluations;
                casts       += swords[i].solid().stats().casts;
                reused      += swords[i].solid().stats().reused;
            }
        }
    }
    const f64 samples = static_cast<f64>(ticks) * static_cast<f64>(fighters);
    std::sort(perTick.begin(), perTick.end());
    const f64 worst = perTick.size() > 3u ? perTick[perTick.size() - 4u] : 0.0;
    return {std::chrono::duration<f64, std::micro>(spent).count() / samples, worst, static_cast<f64>(evaluations) / samples,
            static_cast<f64>(casts) / samples, static_cast<f64>(reused) / samples};
}

void testSeveralFightersAndAllocations() {
    // Eight fighters in one world, each before its own wall: every one keeps the gate.
    Yard yard{};
    constexpr u32 kFighters = 8;
    std::vector<SwordFighter> swords(kFighters);
    std::vector<SwordFrame> frames(kFighters);
    std::vector<BodyHandle> scratch;
    for (u32 i = 0; i < kFighters; ++i) {
        const f32 x = 6.0f * static_cast<f32>(i);
        frames[i]   = {{x, 1.4f, 0.0f}, kAhead, {0.0f, 1.0f, 0.0f}};
        swords[i].setDeferredSettle(true);
        yard.wall({1.5f, 1.5f, 0.03f}, {x, 1.5f, 0.6f + 0.1f * static_cast<f32>(i) + 0.03f});
    }
    const f32 dt = 1.0f / 120.0f;
    f32 worst    = 0.0f;
    u32 stops    = 0;
    const auto tick = [&](int t) {
        for (u32 i = 0; i < kFighters; ++i) {
            SwordInput input{};
            input.lightPressed = t % 90 == static_cast<int>(i) * 7;
            input.heavyPressed = t % 90 == 45 + static_cast<int>(i);
            swords[i].update(input, frames[i], yard.world, QueryFilter{}, 1.0f, dt);
            stops += swords[i].events().bladeStopped ? 1u : 0u;
        }
        yard.world.stepFixed(dt);
        for (u32 i = 0; i < kFighters; ++i) {
            swords[i].settle(frames[i], yard.world, QueryFilter{}, dt);
            worst = std::max(worst, clipping(yard.world, swords[i].solidPose(), swords[i].config().bladeShape(), scratch));
        }
    };
    for (int t = 0; t < 360; ++t) {
        tick(t);
    }
    // In regime, nothing is allocated: three more seconds of the same.
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int t = 360; t < 720; ++t) {
        for (u32 i = 0; i < kFighters; ++i) {
            SwordInput input{};
            input.lightPressed = t % 90 == static_cast<int>(i) * 7;
            input.heavyPressed = t % 90 == 45 + static_cast<int>(i);
            swords[i].update(input, frames[i], yard.world, QueryFilter{}, 1.0f, dt);
        }
        yard.world.stepFixed(dt);
        for (u32 i = 0; i < kFighters; ++i) {
            swords[i].settle(frames[i], yard.world, QueryFilter{}, dt);
        }
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== Eight fighters, each before a wall 0.6 to 1.3 m away, 6 s of light and heavy attacks: worst clipping {:.1f} cm, {} cuts ended"
                       " on a wall; {} allocation(s) in the last 3 s{} ==", worst * 100.0f, stops, delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    AGI_EXPECT(worst <= kGateTolerance);
    AGI_EXPECT(stops > 0u);
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

void bench() {
    const char* scenes[] = {"open, at rest", "open, a light cut every 0.5 s", "at rest 55 cm from a wall", "a light cut every 0.5 s into a wall at 1 m",
                            "a light cut every 0.5 s in a corridor of 1 m"};
    std::cout << "\n== Cost of the solid sword per fighter per tick (update + settle), 8 fighters, 120 Hz, median of 9 runs of 6000 ticks ==\n";
    for (int scene = 0; scene < 5; ++scene) {
        f64 with[9], without[9], worst[9];
        Cost last{};
        for (int k = 0; k < 9; ++k) {
            without[k] = measure(scene, false, 8, 6000).microseconds;
            last       = measure(scene, true, 8, 6000);
            with[k]    = last.microseconds;
            worst[k]   = last.worstTick;
        }
        std::sort(with, with + 9);
        std::sort(without, without + 9);
        std::sort(worst, worst + 9);
        std::cout << std::format("  {:<44} {:>6.3f} us with the solid sword, {:>6.3f} us without: {:>+6.3f} us | slowest tick {:>6.2f} us | {:.2f} exact"
                                 " distances, {:.2f} sweeps, {:.2f} answers reused a tick\n", scenes[scene], with[4], without[4], with[4] - without[4],
                                 worst[4], last.evaluations, last.casts, last.reused);
    }
}

} // namespace

int main(int argc, char** argv) {
    bool timeIt = false;
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
        timeIt   |= std::strcmp(argv[i], "--bench") == 0;
    }
    if (timeIt) {
        bench();
        return 0;
    }
    testTheThirteenCases();
    testWhatIsNew();
    testOpenFieldIsUnchanged();
    testFallbacks();
    testSeveralFightersAndAllocations();

    if (g_failures != 0) {
        std::cerr << g_failures << " blade clearance check(s) failed (the gate of v0.6.7A is not met)\n";
        return 1;
    }
    std::cout << "Blade clearance tests passed (the gate of v0.6.7A is met)\n";
    return 0;
}
