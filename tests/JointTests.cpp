// v0.6.6B Constraint System: joints of PhysicsWorld over the real step.
//
//   distance   a rod (pendulum: length and period), a tether that only pulls
//   fixed      a weld through an impact, light on heavy
//   hinge      a door: free swing, limits, a locked door hit by a crate, a
//              motor against its torque limit, the door against its stop
//   slider     a gate lifted by a motor and dropped back onto its limit
//   mass       chains with a heavy end: how far the joints give
//   sleeping   a hanging body sleeps and wakes with what it hangs from
//   lifetime   removal of bodies and joints, stale handles, clear(), slot reuse
//   contacts   jointed bodies do not collide unless asked
//   cost       joints of sleeping bodies are not solved; no allocation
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

constexpr f32 kDt = 1.0f / 120.0f;
constexpr f32 kG  = 9.81f;

BodyHandle addFloor(PhysicsWorld& world) {
    return world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
}
BodyHandle addBox(PhysicsWorld& world, const Vec3& half, const Vec3& position, BodyType type = BodyType::Dynamic,
                  const PhysicsMaterial& material = PhysicsMaterial::wood()) {
    return world.createBody(type, Collider::makeBox(half), material, position);
}
void run(PhysicsWorld& world, int ticks) {
    for (int i = 0; i < ticks; ++i) world.stepFixed(kDt);
}
// Distance between the two anchors of a joint: what a point joint should keep at 0.
f32 anchorGap(const PhysicsWorld& world, JointHandle joint) {
    Vec3 a{}, b{}, axis{};
    return world.jointWorldFrame(joint, a, b, axis) ? (b - a).length() : -1.0f;
}

// ---------------------------------------------------------------------------
// Distance
// ---------------------------------------------------------------------------
void testRodPendulum() {
    PhysicsWorld world{};
    const BodyHandle pivot = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 5.0f, 0.0f}, BodyType::Static);
    const f32 length = 2.0f;
    const f32 start  = math::radians(10.0f);
    const Vec3 at{length * std::sin(start), 5.0f - length * std::cos(start), 0.0f};
    const BodyHandle bob = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.15f), PhysicsMaterial::metal(), at);
    world.getBodyMut(bob)->material.linearDamping  = 0.0f;
    world.getBodyMut(bob)->material.angularDamping = 0.0f;
    const JointHandle rod = world.createDistanceJoint(pivot, bob, {0.0f, 5.0f, 0.0f}, at);
    AGI_EXPECT(!rod.isNull() && world.jointCount() == 1u);
    AGI_EXPECT(std::fabs(world.jointPosition(rod) - length) < 1.0e-5f);

    f32 worst = 0.0f;
    int crossings = 0, firstCrossing = -1, lastCrossing = -1;
    f32 previousX = world.getBody(bob)->position.x;
    f32 swing     = 0.0f; // furthest it gets on the other side in the last swing
    for (int i = 0; i < 20 * 120; ++i) {
        world.stepFixed(kDt);
        const f32 x = world.getBody(bob)->position.x;
        worst = std::max(worst, std::fabs(world.jointPosition(rod) - length));
        if ((previousX > 0.0f) != (x > 0.0f)) {
            ++crossings;
            if (firstCrossing < 0) firstCrossing = i;
            lastCrossing = i;
        }
        if (i > 18 * 120) swing = std::max(swing, std::fabs(x));
        previousX = x;
    }
    // Half a period between crossings of the vertical.
    const f32 period   = 2.0f * static_cast<f32>(lastCrossing - firstCrossing) * kDt / static_cast<f32>(crossings - 1);
    const f32 expected = 2.0f * math::kPi * std::sqrt(length / kG) * (1.0f + start * start / 16.0f);
    report(std::format("\n== Rod pendulum (2 m, 10 deg): length error {:.2e} m, period {:.4f} s (theory {:.4f}), amplitude after 20 s {:.3f} m"
                       " (started {:.3f}) ==", worst, period, expected, swing, at.x));
    AGI_EXPECT(worst < 0.001f);
    AGI_EXPECT(std::fabs(period - expected) < 0.02f * expected);
    AGI_EXPECT(swing > 0.85f * at.x && swing < 1.02f * at.x); // neither damped away nor pumped
    AGI_EXPECT(world.lastStepStats().joints == 1u);
}

void testTether() {
    // A tether only pulls: slack while the bob falls, taut at its length.
    PhysicsWorld world{};
    const BodyHandle pivot = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 6.0f, 0.0f}, BodyType::Static);
    const BodyHandle bob   = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.15f), PhysicsMaterial::metal(), {0.5f, 5.8f, 0.0f});
    const JointHandle rope = world.createDistanceJoint(pivot, bob, {0.0f, 6.0f, 0.0f}, {0.5f, 5.8f, 0.0f}, 0.0f, 3.0f);
    AGI_EXPECT(!rope.isNull());
    f32 longest = 0.0f, fastestWhileSlack = 0.0f;
    for (int i = 0; i < 6 * 120; ++i) {
        world.stepFixed(kDt);
        const f32 len = world.jointPosition(rope);
        longest = std::max(longest, len);
        if (len < 2.5f && i < 100) fastestWhileSlack = std::max(fastestWhileSlack, world.getBody(bob)->linearVelocity.length());
    }
    report(std::format("== Tether (max 3 m): longest {:.4f} m, speed while slack {:.2f} m/s, rests at {:.4f} m ==",
                       longest, fastestWhileSlack, world.jointPosition(rope)));
    AGI_EXPECT(fastestWhileSlack > 5.0f);  // it fell freely first
    AGI_EXPECT(longest < 3.0f + 0.01f);     // caught at its length (speculative row: no overshoot to pull back)
    AGI_EXPECT(world.jointPosition(rope) > 2.9f);
}

// ---------------------------------------------------------------------------
// Fixed
// ---------------------------------------------------------------------------
struct WeldError {
    f32 offset{0.0f}; // m
    f32 angle{0.0f};  // rad
};
WeldError weldError(const PhysicsWorld& world, BodyHandle a, BodyHandle b, const Vec3& localOffset, const Quat& localRotation) {
    const RigidBody& ba = *world.getBody(a);
    const RigidBody& bb = *world.getBody(b);
    WeldError e{};
    e.offset       = (bb.position - (ba.position + ba.rotation.rotate(localOffset))).length();
    const Quat rel = (ba.rotation.conjugate() * bb.rotation).normalized();
    const Quat d   = (rel * localRotation.conjugate()).normalized();
    e.angle        = 2.0f * std::atan2(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), std::fabs(d.w));
    return e;
}

void testWeld() {
    for (const f32 lightDensity : {600.0f, 119.0f, 6.0f}) { // arm 20x, 100x and 1700x lighter than the base
        PhysicsWorld world{};
        addFloor(world);
        PhysicsMaterial light = PhysicsMaterial::wood();
        light.density         = lightDensity;
        const Quat tilt       = Quat::fromAxisAngle(Vec3{1.0f, 0.0f, 1.0f}.normalized(), math::radians(25.0f));
        const BodyHandle base = world.createBody(BodyType::Dynamic, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(),
                                                 {0.0f, 3.0f, 0.0f}, tilt);
        const Vec3 offset{0.75f, 0.2f, 0.0f};
        const BodyHandle arm  = world.createBody(BodyType::Dynamic, Collider::makeBox({0.35f, 0.1f, 0.1f}), light,
                                                 Vec3{0.0f, 3.0f, 0.0f} + tilt.rotate(offset), tilt);
        const JointHandle weld = world.createFixedJoint(base, arm);
        AGI_EXPECT(!weld.isNull());
        WeldError worst{};
        for (int i = 0; i < 6 * 120; ++i) {
            world.stepFixed(kDt);
            const WeldError e = weldError(world, base, arm, offset, Quat::identity());
            worst.offset = std::max(worst.offset, e.offset);
            worst.angle  = std::max(worst.angle, e.angle);
        }
        const WeldError rest = weldError(world, base, arm, offset, Quat::identity());
        report(std::format("{}== Weld dropped 3 m, masses {:.1f} : {:.1f} kg: worst {:.2f} mm / {:.3f} deg, at rest {:.3f} mm / {:.4f} deg, asleep {} ==",
                           lightDensity > 100.0f ? "\n" : "", world.getBody(base)->mass, world.getBody(arm)->mass,
                           worst.offset * 1000.0f, math::degrees(worst.angle), rest.offset * 1000.0f, math::degrees(rest.angle),
                           world.getBody(base)->isSleeping && world.getBody(arm)->isSleeping));
        if (lightDensity > 100.0f) {
            AGI_EXPECT(worst.offset < 0.01f && worst.angle < math::radians(1.5f)); // through the impact
        } else {
            AGI_EXPECT(worst.offset < 0.05f && worst.angle < math::radians(12.0f)); // gives, holds together
        }
        AGI_EXPECT(rest.offset < 0.001f && rest.angle < math::radians(0.1f));  // and no drift left
        AGI_EXPECT(world.getBody(base)->isSleeping && world.getBody(arm)->isSleeping);
    }
}

// ---------------------------------------------------------------------------
// Hinge: doors
// ---------------------------------------------------------------------------
struct Door {
    PhysicsWorld world{};
    BodyHandle   frame{};
    BodyHandle   leaf{};
    JointHandle  hinge{};
    // A doorway in the plane x = 0: posts at z = -0.6 and z = +0.6, the leaf
    // (0.98 x 2.0 x 0.08 m, oak; 2 cm of clearance) hinged on the post at
    // z = -0.5. Angle 0 is closed; it opens towards +X as the angle grows.
    explicit Door(f32 lower, f32 upper, bool limited = true) {
        addFloor(world);
        frame = addBox(world, {0.1f, 1.1f, 0.1f}, {0.0f, 1.1f, -0.6f}, BodyType::Static, PhysicsMaterial::stone());
        addBox(world, {0.1f, 1.1f, 0.1f}, {0.0f, 1.1f, 0.6f}, BodyType::Static, PhysicsMaterial::stone());
        leaf  = addBox(world, {0.04f, 1.0f, 0.49f}, {0.0f, 1.02f, -0.01f});
        hinge = world.createHingeJoint(frame, leaf, {0.0f, 1.02f, -0.5f}, {0.0f, 1.0f, 0.0f});
        Joint* j       = world.getJointMut(hinge);
        j->enableLimit = limited;
        j->lowerLimit  = lower;
        j->upperLimit  = upper;
    }
    [[nodiscard]] f32 angle() const { return world.jointPosition(hinge); }
};

void testDoorSwingAndLimits() {
    Door door(0.0f, math::radians(100.0f));
    AGI_EXPECT(!door.hinge.isNull());
    AGI_EXPECT(std::fabs(door.angle()) < 1.0e-4f);
    // A shove at the free edge, towards +X.
    const f32 mass = door.world.getBody(door.leaf)->mass;
    door.world.getBodyMut(door.leaf)->applyImpulseAtPoint({mass * 4.0f, 0.0f, 0.0f}, {0.0f, 1.02f, 0.48f});
    f32 widest = 0.0f, lowest = 0.0f, worstGap = 0.0f, worstTilt = 0.0f;
    for (int i = 0; i < 8 * 120; ++i) {
        door.world.stepFixed(kDt);
        widest   = std::max(widest, door.angle());
        lowest   = std::min(lowest, door.angle());
        worstGap = std::max(worstGap, anchorGap(door.world, door.hinge));
        // The leaf stays upright: its Y axis is the hinge axis.
        const Vec3 up = door.world.getBody(door.leaf)->rotation.rotate({0.0f, 1.0f, 0.0f});
        worstTilt     = std::max(worstTilt, std::acos(std::clamp(up.y, -1.0f, 1.0f)));
    }
    report(std::format("\n== Door ({:.0f} kg) shoved at 4 m/s: widest {:.2f} deg (limit 100), lowest {:.2f} deg (limit 0), hinge gap {:.3f} mm,"
                       " tilt {:.4f} deg, rests at {:.2f} deg, asleep {} ==",
                       mass, math::degrees(widest), math::degrees(lowest), worstGap * 1000.0f, math::degrees(worstTilt),
                       math::degrees(door.angle()), door.world.getBody(door.leaf)->isSleeping));
    AGI_EXPECT(widest > math::radians(60.0f));            // it did open
    AGI_EXPECT(widest < math::radians(100.5f));           // and stopped at the limit
    AGI_EXPECT(lowest > math::radians(-0.5f));
    AGI_EXPECT(worstGap < 0.002f);
    AGI_EXPECT(worstTilt < math::radians(0.2f));
    AGI_EXPECT(door.world.getBody(door.leaf)->isSleeping); // hanging from its hinge is being held
}

void testLockedDoor() {
    // A locked door is a hinge whose limits leave no room. A crate thrown at
    // it does not open it and does not get through.
    Door door(0.0f, 0.0f);
    PhysicsMaterial heavy = PhysicsMaterial::wood();
    const BodyHandle crate = addBox(door.world, {0.3f, 0.3f, 0.3f}, {-3.0f, 1.0f, 0.1f}, BodyType::Dynamic, heavy);
    RigidBody* c      = door.world.getBodyMut(crate);
    c->linearVelocity = {15.0f, 0.5f, 0.0f};
    const f32 crateMass = c->mass;
    f32 widest = 0.0f, furthest = -10.0f, worstGap = 0.0f;
    for (int i = 0; i < 5 * 120; ++i) {
        door.world.stepFixed(kDt);
        widest   = std::max(widest, std::fabs(door.angle()));
        furthest = std::max(furthest, door.world.getBody(crate)->position.x); // its centre
        worstGap = std::max(worstGap, anchorGap(door.world, door.hinge));
    }
    report(std::format("\n== Locked door ({:.0f} kg) hit by a {:.0f} kg crate at 15 m/s: opens {:.3f} deg at most, crate's centre reaches x = {:.3f} m"
                       " (touching the door: -0.34), hinge gap {:.3f} mm ==",
                       door.world.getBody(door.leaf)->mass, crateMass, math::degrees(widest), furthest, worstGap * 1000.0f));
    AGI_EXPECT(widest < math::radians(1.0f));
    AGI_EXPECT(furthest < -0.2f);                    // sinks into the leaf at first contact (12.5 cm a step), never through it
    AGI_EXPECT(door.world.getBody(crate)->position.x < -0.3f);
    AGI_EXPECT(worstGap < 0.005f);
}

void testDoorAgainstItsStop() {
    // The contact has the last word: a motor pushing a door into a post it
    // cannot pass leaves the door on the post, not through it.
    Door door(math::radians(-170.0f), math::radians(170.0f));
    // A stop behind the door (it would open towards -X).
    const BodyHandle stop = addBox(door.world, {0.1f, 1.0f, 0.1f}, {-0.3f, 1.0f, 0.35f}, BodyType::Static, PhysicsMaterial::stone());
    Joint* j         = door.world.getJointMut(door.hinge);
    j->enableMotor   = true;
    j->motorSpeed    = -3.0f;   // rad/s towards the stop
    j->maxMotorForce = 4000.0f; // N*m
    f32 deepest = 0.0f, widest = 0.0f, worstGap = 0.0f;
    for (int i = 0; i < 4 * 120; ++i) {
        door.world.stepFixed(kDt);
        for (const ContactManifold& m : door.world.activeManifolds()) {
            if (m.bodyA != stop && m.bodyB != stop) continue;
            for (u32 p = 0; p < m.pointCount; ++p) deepest = std::max(deepest, m.points[p].penetration);
        }
        widest   = std::min(widest, door.angle());
        worstGap = std::max(worstGap, anchorGap(door.world, door.hinge));
    }
    const f32 turning = door.world.getBody(door.leaf)->angularVelocity.length();
    report(std::format("\n== Door driven by a 4 kN*m motor into a stop: held at {:.2f} deg (widest {:.2f}), {:.2f} mm into the stop at most,"
                       " hinge gap {:.3f} mm, still turning {:.4f} rad/s ==",
                       math::degrees(door.angle()), math::degrees(widest), deepest * 1000.0f, worstGap * 1000.0f, turning));
    // The stop's corner is 14.9 deg from the hinge; the leaf is 8 cm thick.
    AGI_EXPECT(door.angle() < math::radians(-8.0f) && widest > math::radians(-15.0f));
    AGI_EXPECT(deepest < 0.025f); // the blow itself: the edge arrives at 2.3 m/s, 2 cm a step
    f32 resting = 0.0f;
    for (const ContactManifold& m : door.world.activeManifolds()) {
        if (m.bodyA != stop && m.bodyB != stop) continue;
        for (u32 p = 0; p < m.pointCount; ++p) resting = std::max(resting, m.points[p].penetration);
    }
    AGI_EXPECT(resting < 0.006f); // pressed on by the motor it stays at the stop's surface
    AGI_EXPECT(worstGap < 0.002f);
    AGI_EXPECT(turning < 0.05f);
}

void testHingeMotor() {
    // A wheel on an axle: the motor reaches its speed, and against a load it
    // cannot move it applies its limit and no more.
    PhysicsWorld world{};
    const BodyHandle axle  = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 3.0f, 0.0f}, BodyType::Static);
    const BodyHandle wheel = addBox(world, {0.6f, 0.6f, 0.1f}, {0.0f, 3.0f, 0.0f});
    world.getBodyMut(wheel)->material.angularDamping = 0.0f;
    const JointHandle hinge = world.createHingeJoint(axle, wheel, {0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    Joint* j         = world.getJointMut(hinge);
    j->enableMotor   = true;
    j->motorSpeed    = 2.0f;
    j->maxMotorForce = 50.0f;
    const f32 inertia = (1.0f / 12.0f) * world.getBody(wheel)->mass * (1.2f * 1.2f + 1.2f * 1.2f);
    int ticksToSpeed = -1;
    for (int i = 0; i < 4 * 120; ++i) {
        world.stepFixed(kDt);
        if (ticksToSpeed < 0 && world.getBody(wheel)->angularVelocity.z > 1.99f) ticksToSpeed = i + 1;
    }
    const f32 speed = world.getBody(wheel)->angularVelocity.z;
    report(std::format("\n== Hinge motor (50 N*m on {:.1f} kg*m^2): 2 rad/s after {:.3f} s (torque limit says {:.3f}), holds {:.4f} rad/s ==",
                       inertia, static_cast<f32>(ticksToSpeed) * kDt, 2.0f * inertia / 50.0f, speed));
    AGI_EXPECT(std::fabs(speed - 2.0f) < 0.01f);
    AGI_EXPECT(std::fabs(static_cast<f32>(ticksToSpeed) * kDt - 2.0f * inertia / 50.0f) < 0.05f);
    // Stalled by a limit it is already at: bounded impulse, no creep.
    j              = world.getJointMut(hinge);
    j->enableLimit = true;
    j->lowerLimit  = world.jointPosition(hinge) - 0.5f;
    j->upperLimit  = world.jointPosition(hinge);
    const f32 held = world.jointPosition(hinge);
    run(world, 240);
    report(std::format("== Stalled at its limit for 2 s: moved {:.4f} deg, motor impulse {:.4f} N*m*s (limit {:.4f}) ==",
                       math::degrees(world.jointPosition(hinge) - held), world.getJoint(hinge)->motorImpulse, 50.0f * kDt));
    AGI_EXPECT(std::fabs(world.jointPosition(hinge) - held) < math::radians(0.3f));
    AGI_EXPECT(std::fabs(world.getJoint(hinge)->motorImpulse) <= 50.0f * kDt * 1.0001f);
}

// ---------------------------------------------------------------------------
// Slider
// ---------------------------------------------------------------------------
void testGate() {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle lintel = addBox(world, {0.2f, 0.2f, 1.2f}, {0.0f, 4.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
    const BodyHandle gate   = addBox(world, {0.06f, 1.0f, 1.0f}, {0.0f, 1.002f, 0.0f}, BodyType::Dynamic, PhysicsMaterial::metal());
    const f32 mass          = world.getBody(gate)->mass;
    const JointHandle rail  = world.createSliderJoint(lintel, gate, {0.0f, 1.0f, 0.0f});
    AGI_EXPECT(!rail.isNull());
    Joint* j         = world.getJointMut(rail);
    j->enableLimit   = true;
    j->lowerLimit    = 0.0f;
    j->upperLimit    = 1.6f;
    j->enableMotor   = true;
    j->motorSpeed    = 0.8f;
    j->maxMotorForce = mass * kG * 1.5f;
    f32 highest = 0.0f, worstSide = 0.0f, worstTurn = 0.0f;
    auto watch = [&] {
        const RigidBody& g = *world.getBody(gate);
        highest   = std::max(highest, world.jointPosition(rail));
        worstSide = std::max(worstSide, std::hypot(g.position.x, g.position.z));
        worstTurn = std::max(worstTurn, 2.0f * std::acos(std::clamp(std::fabs(g.rotation.w), 0.0f, 1.0f)));
    };
    // Somebody leans on it sideways while it rises.
    for (int i = 0; i < 4 * 120; ++i) {
        world.getBodyMut(gate)->applyForceAtPoint({mass * 3.0f, 0.0f, mass * 2.0f}, world.getBody(gate)->position + Vec3{0.0f, 0.8f, 0.7f});
        world.stepFixed(kDt);
        watch();
    }
    const f32 raised = world.jointPosition(rail);
    // Motor off: it falls back onto its lower limit (the floor is 2 mm below).
    world.getJointMut(rail)->enableMotor = false;
    f32 lowest = raised;
    for (int i = 0; i < 4 * 120; ++i) {
        world.stepFixed(kDt);
        watch();
        lowest = std::min(lowest, world.jointPosition(rail));
    }
    report(std::format("\n== Gate ({:.0f} kg) on a slider: raised to {:.4f} m (limit 1.6, highest {:.4f}), dropped to {:.4f} m (lowest {:.4f}),"
                       " sideways {:.3f} mm, turned {:.4f} deg, asleep {} ==",
                       mass, raised, highest, world.jointPosition(rail), lowest, worstSide * 1000.0f, math::degrees(worstTurn),
                       world.getBody(gate)->isSleeping));
    AGI_EXPECT(std::fabs(raised - 1.6f) < 0.005f);
    AGI_EXPECT(highest < 1.6f + 0.005f);
    AGI_EXPECT(lowest > -0.004f && std::fabs(world.jointPosition(rail)) < 0.004f);
    AGI_EXPECT(worstSide < 0.002f);
    AGI_EXPECT(worstTurn < math::radians(0.2f));
    AGI_EXPECT(world.getBody(gate)->isSleeping);
}

// ---------------------------------------------------------------------------
// Mass ratios
// ---------------------------------------------------------------------------
void testHeavyEnd() {
    // Three light links and a load at the end, each on a hinge: the classic
    // hard case for sequential impulses. Measured, not hidden: how far the
    // joints give as the load grows.
    f32 gapAt1 = 0.0f, gapAt100 = 0.0f;
    for (const f32 loadDensity : {600.0f, 6000.0f, 60000.0f}) {
        PhysicsWorld world{};
        const BodyHandle top = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 8.0f, 0.0f}, BodyType::Static);
        std::vector<JointHandle> joints;
        BodyHandle previous = top;
        Vec3 pivot{0.0f, 8.0f, 0.0f};
        for (int i = 0; i < 4; ++i) {
            const bool last = i == 3;
            PhysicsMaterial material = PhysicsMaterial::wood();
            material.density         = last ? loadDensity : 600.0f;
            // Links hang sideways at first, so the chain swings down.
            const BodyHandle link = world.createBody(BodyType::Dynamic, Collider::makeBox({0.25f, 0.06f, 0.06f}), material,
                                                     pivot + Vec3{0.25f, 0.0f, 0.0f});
            joints.push_back(world.createHingeJoint(previous, link, pivot, {0.0f, 0.0f, 1.0f}));
            previous = link;
            pivot.x += 0.5f;
        }
        f32 worst = 0.0f;
        for (int i = 0; i < 6 * 120; ++i) {
            world.stepFixed(kDt);
            for (const JointHandle h : joints) worst = std::max(worst, anchorGap(world, h));
        }
        f32 atRest = 0.0f;
        for (const JointHandle h : joints) atRest = std::max(atRest, anchorGap(world, h));
        const f32 ratio = loadDensity / 600.0f;
        report(std::format("{}== Chain of 4 hinged links, load {:.0f} x a link: worst joint gap {:.2f} mm while swinging, {:.3f} mm after 6 s ==",
                           ratio < 2.0f ? "\n" : "", ratio, worst * 1000.0f, atRest * 1000.0f));
        if (ratio < 2.0f) gapAt1 = worst;
        if (ratio > 50.0f) gapAt100 = worst;
    }
    AGI_EXPECT(gapAt1 < 0.002f);
    AGI_EXPECT(gapAt100 < 0.03f); // gives, but does not come apart
}

// ---------------------------------------------------------------------------
// Sleeping and wake-up
// ---------------------------------------------------------------------------
void testSleepAndWake() {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle hook = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 4.0f, 0.0f}, BodyType::Static);
    const BodyHandle lamp = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::metal(), {0.0f, 2.5f, 0.0f});
    world.getBodyMut(lamp)->material.linearDamping = 2.5f; // it stops swinging within seconds
    const JointHandle chain = world.createDistanceJoint(hook, lamp, {0.0f, 4.0f, 0.0f}, {0.0f, 2.5f, 0.0f});
    // A second body welded to the lamp, far from anything else.
    const BodyHandle charm = addBox(world, {0.05f, 0.05f, 0.05f}, {0.0f, 2.2f, 0.0f});
    world.createFixedJoint(lamp, charm);
    run(world, 2 * 120);
    AGI_EXPECT(world.getBody(lamp)->isSleeping && world.getBody(charm)->isSleeping);
    AGI_EXPECT(world.lastStepStats().joints == 0u); // nothing awake: no joint is solved
    AGI_EXPECT(std::fabs(world.getBody(lamp)->position.y - 2.5f) < 0.002f);

    // One of them touched: the other wakes with it, through the joint.
    world.getBodyMut(charm)->applyImpulse({0.2f, 0.0f, 0.0f});
    world.stepFixed(kDt);
    AGI_EXPECT(!world.getBody(lamp)->isSleeping && !world.getBody(charm)->isSleeping);
    AGI_EXPECT(world.lastStepStats().joints == 2u);
    run(world, 6 * 120);
    AGI_EXPECT(world.getBody(lamp)->isSleeping && world.getBody(charm)->isSleeping);

    // What it hangs from is moved: it wakes and follows.
    world.teleportBody(hook, {1.0f, 4.0f, 0.0f}, Quat::identity());
    world.stepFixed(kDt);
    AGI_EXPECT(!world.getBody(lamp)->isSleeping);
    run(world, 8 * 120);
    report(std::format("\n== Hook moved 1 m: the lamp hangs at x = {:.3f} m, chain {:.4f} m, asleep {} ==",
                       world.getBody(lamp)->position.x, world.jointPosition(chain), world.getBody(lamp)->isSleeping));
    AGI_EXPECT(std::fabs(world.getBody(lamp)->position.x - 1.0f) < 0.1f);
    AGI_EXPECT(std::fabs(world.jointPosition(chain) - 1.5f) < 0.002f);
    AGI_EXPECT(world.getBody(lamp)->isSleeping);

    // Editing a joint wakes its bodies; so does removing it, and then they fall.
    world.getJointMut(chain)->upperLimit = 2.0f;
    AGI_EXPECT(!world.getBody(lamp)->isSleeping);
    run(world, 8 * 120);
    AGI_EXPECT(world.getBody(lamp)->isSleeping && world.jointPosition(chain) > 1.95f);
    AGI_EXPECT(world.removeJoint(chain));
    AGI_EXPECT(!world.getBody(lamp)->isSleeping);
    run(world, 4 * 120);
    AGI_EXPECT(world.getBody(lamp)->position.y < 0.6f);

    // A kinematic body in motion keeps what is jointed to it awake, and
    // wakes it when it starts to move.
    PhysicsWorld lift{};
    const BodyHandle arm  = addBox(lift, {0.1f, 0.1f, 0.1f}, {0.0f, 4.0f, 0.0f}, BodyType::Kinematic);
    const BodyHandle load = addBox(lift, {0.2f, 0.2f, 0.2f}, {0.0f, 3.0f, 0.0f});
    const JointHandle rod = lift.createDistanceJoint(arm, load, {0.0f, 4.0f, 0.0f}, {0.0f, 3.0f, 0.0f});
    run(lift, 2 * 120);
    AGI_EXPECT(lift.getBody(load)->isSleeping);
    lift.getBodyMut(arm)->linearVelocity = {0.0f, 0.5f, 0.0f};
    run(lift, 2 * 120);
    AGI_EXPECT(!lift.getBody(load)->isSleeping);
    AGI_EXPECT(std::fabs(lift.getBody(load)->position.y - 4.0f) < 0.02f); // went up 1 m with it
    AGI_EXPECT(std::fabs(lift.jointPosition(rod) - 1.0f) < 0.002f);
}

// ---------------------------------------------------------------------------
// Lifetime
// ---------------------------------------------------------------------------
void testLifetime() {
    PhysicsWorld world{};
    addFloor(world);
    const BodyHandle post = addBox(world, {0.1f, 1.0f, 0.1f}, {0.0f, 1.0f, 0.0f}, BodyType::Static);
    const BodyHandle a    = addBox(world, {0.2f, 0.2f, 0.2f}, {1.0f, 3.0f, 0.0f});
    const BodyHandle b    = addBox(world, {0.2f, 0.2f, 0.2f}, {2.0f, 3.0f, 0.0f});
    // Refused: unknown bodies, a body with itself, two that cannot move, bad numbers.
    AGI_EXPECT(world.createFixedJoint(a, BodyHandle{}).isNull());
    AGI_EXPECT(world.createFixedJoint(a, a).isNull());
    AGI_EXPECT(world.createFixedJoint(post, addFloor(world)).isNull());
    AGI_EXPECT(world.createHingeJoint(a, b, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}).isNull());
    AGI_EXPECT(world.createDistanceJoint(a, b, {std::nanf(""), 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}).isNull());
    AGI_EXPECT(world.createDistanceJoint(a, b, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 2.0f, 1.0f).isNull());
    AGI_EXPECT(world.jointCount() == 0u);

    world.getBodyMut(a)->material.linearDamping = 2.5f;
    world.getBodyMut(b)->material.linearDamping = 2.5f;
    const JointHandle pa = world.createDistanceJoint(post, a, {0.0f, 6.0f, 0.0f}, {1.0f, 3.0f, 0.0f}); // 3.16 m
    const JointHandle ab = world.createDistanceJoint(a, b, {1.0f, 3.0f, 0.0f}, {2.0f, 3.0f, 0.0f});
    AGI_EXPECT(world.jointCount() == 2u && world.isAlive(pa) && world.isAlive(ab));
    run(world, 3 * 120);
    AGI_EXPECT(world.getBody(b)->isSleeping || world.getBody(b)->linearVelocity.length() < 0.5f);

    // Removing a body removes its joints and wakes what hung from it.
    run(world, 6 * 120);
    const f32 hangingY = world.getBody(b)->position.y;
    AGI_EXPECT(world.removeBody(a));
    AGI_EXPECT(world.jointCount() == 0u && !world.isAlive(pa) && !world.isAlive(ab));
    AGI_EXPECT(world.getJoint(pa) == nullptr && world.getJointMut(ab) == nullptr);
    AGI_EXPECT(!world.removeJoint(pa));
    AGI_EXPECT(world.jointPosition(ab) == 0.0f);
    Vec3 p{}, q{}, axis{};
    AGI_EXPECT(!world.jointWorldFrame(ab, p, q, axis));
    AGI_EXPECT(!world.getBody(b)->isSleeping);
    run(world, 3 * 120);
    AGI_EXPECT(hangingY > 1.5f && world.getBody(b)->position.y < 0.3f); // it hung 1.8 m up and is on the floor now

    // A new joint in the freed slot is a different joint to the old handle.
    const BodyHandle c     = addBox(world, {0.2f, 0.2f, 0.2f}, {1.0f, 3.0f, 2.0f});
    const JointHandle next = world.createFixedJoint(post, c);
    AGI_EXPECT(!next.isNull() && next != pa && next != ab && !world.isAlive(pa) && !world.isAlive(ab));
    AGI_EXPECT(world.jointCount() == 1u);
    // The joint outlives a body that stops being dynamic, and does nothing.
    world.getBodyMut(c)->type = BodyType::Static;
    world.getBodyMut(c)->recalculateMassProperties();
    run(world, 30);
    AGI_EXPECT(world.isAlive(next) && world.lastStepStats().joints == 0u);

    world.clear();
    AGI_EXPECT(world.jointCount() == 0u && !world.isAlive(next) && world.getJoint(next) == nullptr);
    // Usable again after clear().
    const BodyHandle s = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 3.0f, 0.0f}, BodyType::Static);
    const BodyHandle d = addBox(world, {0.1f, 0.1f, 0.1f}, {0.0f, 2.0f, 0.0f});
    const JointHandle again = world.createDistanceJoint(s, d, {0.0f, 3.0f, 0.0f}, {0.0f, 2.0f, 0.0f});
    run(world, 120);
    AGI_EXPECT(world.isAlive(again) && std::fabs(world.jointPosition(again) - 1.0f) < 0.001f);
}

// ---------------------------------------------------------------------------
// Jointed bodies and their own contact
// ---------------------------------------------------------------------------
void testCollideConnected() {
    for (const bool collide : {false, true}) {
        PhysicsWorld world{};
        const BodyHandle base = addBox(world, {0.5f, 0.5f, 0.5f}, {0.0f, 2.0f, 0.0f}, BodyType::Static);
        // Overlapping the base by 10 cm, hinged to it.
        const BodyHandle arm  = addBox(world, {0.5f, 0.1f, 0.1f}, {0.9f, 2.0f, 0.0f});
        world.getBodyMut(arm)->canSleep = false;
        const JointHandle hinge = world.createHingeJoint(base, arm, {0.5f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
        world.getJointMut(hinge)->collideConnected = collide;
        u32 touching = 0;
        for (int i = 0; i < 60; ++i) {
            world.stepFixed(kDt);
            for (const ContactManifold& m : world.activeManifolds()) {
                touching += ((m.bodyA == base && m.bodyB == arm) || (m.bodyA == arm && m.bodyB == base)) ? 1u : 0u;
            }
        }
        report(std::format("{}== Hinged and overlapping, collideConnected {}: {} manifolds between the two in 60 steps ==",
                           collide ? "" : "\n", collide, touching));
        AGI_EXPECT(collide ? touching > 0u : touching == 0u);
    }
}

// ---------------------------------------------------------------------------
// Cost
// ---------------------------------------------------------------------------
void testCostFollowsActivity() {
    PhysicsWorld world{};
    addFloor(world);
    // A row of 64 hanging signs, all at rest, and one that keeps swinging.
    std::vector<BodyHandle> signs;
    for (int i = 0; i < 64; ++i) {
        const f32 x = static_cast<f32>(i) * 1.5f - 48.0f;
        const BodyHandle post = addBox(world, {0.05f, 0.05f, 0.05f}, {x, 3.0f, 0.0f}, BodyType::Static);
        const BodyHandle sign = addBox(world, {0.3f, 0.2f, 0.02f}, {x, 2.5f, 0.0f});
        world.createHingeJoint(post, sign, {x, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
        signs.push_back(sign);
    }
    run(world, 3 * 120);
    u32 asleep = 0;
    for (const BodyHandle h : signs) asleep += world.getBody(h)->isSleeping ? 1u : 0u;
    AGI_EXPECT(asleep == 64u && world.lastStepStats().joints == 0u);

    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    u32 mostSolved = 0;
    for (int i = 0; i < 6 * 120; ++i) {
        if (i % 60 == 0) {
            world.getBodyMut(signs[10])->applyImpulseAtPoint({0.0f, 0.0f, 3.0f}, world.getBody(signs[10])->position - Vec3{0.0f, 0.2f, 0.0f});
        }
        world.stepFixed(kDt);
        mostSolved = std::max(mostSolved, world.lastStepStats().joints);
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== 64 hinged signs, one swinging: {} joint(s) solved per step at most, {} allocations in 6 s{} ==",
                       mostSolved, delta.allocations, MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    AGI_EXPECT(mostSolved == 1u);
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testRodPendulum();
    testTether();
    testWeld();
    testDoorSwingAndLimits();
    testLockedDoor();
    testDoorAgainstItsStop();
    testHingeMotor();
    testGate();
    testHeavyEnd();
    testSleepAndWake();
    testLifetime();
    testCollideConnected();
    testCostFollowsActivity();

    if (g_failures != 0) {
        std::cerr << g_failures << " joint check(s) failed\n";
        return 1;
    }
    std::cout << "Joint tests passed\n";
    return 0;
}
