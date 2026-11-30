// v0.6.6 closing: what a body thrown by telekinesis does to what it hits, with
// the sweep (ArcanaConfig::sweepHeldBodies, RigidBody::sweptCcd; the default
// since this closing) and without it (the only way until then).
//
//   default   the configuration a game gets is the swept one
//   barrier   thrown at walls of 10, 3 and 1 cm, at the speed telekinesis
//             throws and at three times it: the crate stays on its side
//   stack     thrown at the top of the village's stack of crates. Swept: the
//             impact that is reported, how deep the crate is in the stack
//             when they touch, the momentum and the kinetic energy of crate
//             and stack before and after, that the blow lands with the face
//             (no tumbling), what the struck crate does, how the stack ends.
//             Not swept: the same throw as the discrete step always gave it
//
// The swept blow is the solver's: the sweep stops the crate where it touches
// a dynamic body and the next substep answers. Until this closing the sweep
// answered itself, against the first body touched alone, and this throw left
// the crate tumbling at 13.9 rad/s (it met two crates of the stack at once);
// the limit on the spin below is the regression of that.
//
// `--report` prints the measurements the assertions are made on; `--trace`
// adds the ticks around the touch, one line each.

#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::arcana;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;
bool g_trace    = false;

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
// The crates of the village (assets/village/nordic_village.scene): the light
// one a person throws (scale 0.6, 16.5 kg) and those of the stack (76 kg).
constexpr Vec3 kLightHalf{0.246f, 0.105f, 0.123f};
constexpr Vec3 kStackHalf{0.41f, 0.175f, 0.205f};

BodyHandle addFloor(PhysicsWorld& world) {
    return world.createBody(BodyType::Static, Collider::makeBox({60.0f, 0.5f, 60.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
}
BodyHandle addBox(PhysicsWorld& world, const Vec3& half, const Vec3& position, BodyType type = BodyType::Dynamic,
                  const PhysicsMaterial& material = PhysicsMaterial::wood()) {
    return world.createBody(type, Collider::makeBox(half), material, position);
}

[[nodiscard]] f32 kineticEnergy(const RigidBody& b) {
    if (b.type != BodyType::Dynamic) {
        return 0.0f;
    }
    const Vec3 w = b.rotation.conjugate().rotate(b.angularVelocity); // in the body's axes, where the inertia is diagonal
    f32 rotational = 0.0f;
    if (b.localInvInertia.x > 0.0f) rotational += w.x * w.x / b.localInvInertia.x;
    if (b.localInvInertia.y > 0.0f) rotational += w.y * w.y / b.localInvInertia.y;
    if (b.localInvInertia.z > 0.0f) rotational += w.z * w.z / b.localInvInertia.z;
    return 0.5f * b.mass * b.linearVelocity.lengthSquared() + 0.5f * rotational;
}

// A light crate taken by telekinesis, brought to a point and thrown.
struct Thrower {
    PhysicsWorld world{};
    ArcanaWorld  arcana;
    BodyHandle   crate{};
    f32          speed{0.0f};

    Thrower(bool swept, f32 throwSpeed) : arcana(world, configFor(swept, throwSpeed)) {
        world.config().fixedDeltaTime = kDt;
        addFloor(world);
        crate = addBox(world, kLightHalf, {0.0f, kLightHalf.y + 0.002f, 0.0f});
        world.getBodyMut(crate)->reportImpacts = true;
    }
    static ArcanaConfig configFor(bool swept, f32 throwSpeed) {
        ArcanaConfig config{};
        config.sweepHeldBodies = swept; // said, never left to the default: both are contracts
        if (throwSpeed > 0.0f) {
            config.telekinesisThrowSpeed   = throwSpeed;
            config.telekinesisThrowImpulse = 1.0e6f; // the speed is what limits
        }
        return config;
    }
    void tick() {
        arcana.update(kDt);
        world.stepFixed(kDt);
    }
    // Held at `from` for two seconds, then thrown at `at`.
    void throwFrom(const Vec3& from, const Vec3& at) {
        TelekinesisDesc desc{};
        desc.target    = crate;
        desc.anchor    = from + Vec3{-1.5f, 0.6f, 0.0f};
        desc.holdPoint = from;
        const ManifestationHandle hold = arcana.castTelekinesis(1u, desc);
        AGI_EXPECT(!hold.isNull());
        for (int i = 0; i < 2 * 120; ++i) tick();
        AGI_EXPECT((world.getBody(crate)->position - from).length() < 0.05f);
        AGI_EXPECT(arcana.throwTelekinesis(hold, (at - from).normalized()));
        speed = world.getBody(crate)->linearVelocity.length();
    }
};

// ---------------------------------------------------------------------------
// The default
// ---------------------------------------------------------------------------
void testDefaultIsSwept() {
    // Decided at the closing of v0.6.6, for the integrity of what is thrown.
    // Turning it off again is a decision to make with this file in hand.
    AGI_EXPECT(ArcanaConfig{}.sweepHeldBodies);
    PhysicsWorld world{};
    addFloor(world);
    ArcanaWorld arcana{world};
    const BodyHandle crate = addBox(world, kLightHalf, {0.0f, kLightHalf.y + 0.002f, 0.0f});
    AGI_EXPECT(!world.getBody(crate)->sweptCcd); // nobody took it yet
    TelekinesisDesc desc{};
    desc.target    = crate;
    desc.anchor    = {-1.0f, 1.5f, 0.0f};
    desc.holdPoint = {0.5f, 1.2f, 0.0f};
    const ManifestationHandle hold = arcana.castTelekinesis(1u, desc);
    AGI_EXPECT(!hold.isNull() && world.getBody(crate)->sweptCcd);
    AGI_EXPECT(arcana.end(hold, EndReason::Released));
    AGI_EXPECT(world.getBody(crate)->sweptCcd); // let go, it may still be in flight: the flag stays
}

// ---------------------------------------------------------------------------
// Barriers
// ---------------------------------------------------------------------------
void testBarriers() {
    report("\n== Thrown at a wall: how far the crate's centre gets (the wall's near face is at x = 4.000) ==");
    for (const f32 throwSpeed : {0.0f, 50.0f})   // the default (17 m/s) and three times it
    for (const f32 thickness : {0.10f, 0.03f, 0.01f})
    for (const bool swept : {false, true}) {
        Thrower t{swept, throwSpeed};
        const f32 face = 4.0f;
        addBox(t.world, {0.5f * thickness, 2.0f, 4.0f}, {face + 0.5f * thickness, 2.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        t.throwFrom({1.0f, 1.2f, 0.0f}, {face, 1.25f, 0.0f});
        f32 furthest = -10.0f;
        u32 mostSubSteps = 0;
        for (int i = 0; i < 2 * 120; ++i) {
            t.tick();
            furthest     = std::max(furthest, t.world.getBody(t.crate)->position.x);
            mostSubSteps = std::max(mostSubSteps, t.world.lastStepStats().ccdSubSteps);
        }
        const bool crossed = t.world.getBody(t.crate)->position.x > face;
        report(std::format("  {:>4.0f} m/s, wall of {:>2.0f} cm, {:<8}: centre reaches x = {:.3f} m, ends at {:.3f}{}; world substeps at most {}",
                           t.speed, thickness * 100.0f, swept ? "swept" : "substeps", furthest, t.world.getBody(t.crate)->position.x,
                           crossed ? "  ** THROUGH THE WALL **" : "", mostSubSteps));
        // The crate's centre can come no nearer the wall than its smallest
        // half extent (0.105 m); it stays more than half of that short.
        if (swept) {
            // Whatever the speed and however thin the wall.
            AGI_EXPECT(furthest < face - 0.05f && !crossed);
            AGI_EXPECT(mostSubSteps == 1u); // and its speed cost the world no substeps
        } else {
            // Without the sweep the substeps held in every case measured here
            // too; what they cost is the whole world stepping 3 and 9 times.
            AGI_EXPECT(furthest < face - 0.05f && !crossed);
            AGI_EXPECT(mostSubSteps >= 2u);
        }
    }
}

// ---------------------------------------------------------------------------
// The stack
// ---------------------------------------------------------------------------
struct StackBlow {
    f32  speed{0.0f};              // of the crate when it leaves
    f32  speedAtTouch{0.0f};       // the tick before the two touch
    f32  closing{0.0f};            // fastest impact the physics reports for the crate in the tick they touch
    f32  deepest{0.0f};            // deepest contact point of the crate in its first three ticks of contact, m
    f32  momentumBefore{0.0f};     // of crate and stack along the throw, the tick before they touch
    f32  momentumAfter{0.0f};      // three ticks after
    f32  stackMomentumAfter{0.0f}; // of the stack alone, then
    f32  energyBefore{0.0f};
    f32  energyAfter{0.0f};
    f32  energyPeak{0.0f};         // the most the system ever had after the touch
    f32  crateSpinAfter{0.0f};     // rad/s, three ticks after
    f32  crateAlongAfter{0.0f};    // m/s along the throw, three ticks after (negative: it came back)
    f32  topSpeed{0.0f};           // the fastest the struck crate got
    f32  topMoved{0.0f};           // where it ended, from where it was
    f32  lowest{1.0e9f};           // lowest centre of any body, ever
    u32  mostSubSteps{0};
    bool settled{false};           // everything asleep at the end
    bool sound{true};              // finite
};

StackBlow throwAtStack(bool swept) {
    Thrower t{swept, 0.0f};
    PhysicsWorld& world = t.world;
    // Two columns of three, as in the village's yard.
    std::vector<BodyHandle> stack;
    for (const f32 z : {0.0f, -0.48f}) {
        for (int level = 0; level < 3; ++level) {
            stack.push_back(addBox(world, kStackHalf, {4.0f, kStackHalf.y + 0.002f + 0.355f * static_cast<f32>(level), z}));
        }
    }
    const BodyHandle top = stack[2];
    for (int i = 0; i < 2 * 120; ++i) t.tick(); // the stack rests
    const Vec3 topStart = world.getBody(top)->position;
    const Vec3 from{1.2f, topStart.y + 0.05f, 0.0f};
    t.throwFrom(from, topStart);
    const Vec3 along = (topStart - from).normalized();

    StackBlow blow{};
    blow.speed = t.speed;
    const auto stackMomentum = [&] {
        Vec3 p{};
        for (const BodyHandle h : stack) p += world.getBody(h)->linearVelocity * world.getBody(h)->mass;
        return Vec3::dot(p, along);
    };
    const auto crateAlong = [&] { return Vec3::dot(world.getBody(t.crate)->linearVelocity, along); };
    const auto momentum   = [&] { return stackMomentum() + world.getBody(t.crate)->mass * crateAlong(); };
    const auto energy     = [&] {
        f32 e = kineticEnergy(*world.getBody(t.crate));
        for (const BodyHandle h : stack) e += kineticEnergy(*world.getBody(h));
        return e;
    };
    bool touched = false;
    u32 sinceTouch = 0;
    f32 momentumLast = momentum(), energyLast = energy(), speedLast = t.speed;
    for (u32 i = 0; i < 4u * 120u; ++i) {
        t.tick();
        blow.mostSubSteps = std::max(blow.mostSubSteps, world.lastStepStats().ccdSubSteps);
        bool touching = false;
        for (const ContactManifold& m : world.activeManifolds()) {
            const bool crateIsA = m.bodyA == t.crate, crateIsB = m.bodyB == t.crate;
            if ((crateIsA || crateIsB) && std::find(stack.begin(), stack.end(), crateIsA ? m.bodyB : m.bodyA) != stack.end()) {
                touching = true;
                if (sinceTouch < 3u) {
                    for (u32 p = 0; p < m.pointCount; ++p) blow.deepest = std::max(blow.deepest, m.points[p].penetration);
                }
            }
        }
        f32 heard = 0.0f;
        for (const ContactImpact& impact : world.impacts()) {
            if (impact.bodyA == t.crate || impact.bodyB == t.crate) {
                touching = true;
                heard    = std::max(heard, impact.closingSpeed);
            }
        }
        if (!touched && touching) {
            touched             = true;
            blow.closing        = heard;
            blow.speedAtTouch   = speedLast;
            blow.momentumBefore = momentumLast;
            blow.energyBefore   = energyLast;
        }
        if (touched) {
            ++sinceTouch;
            blow.energyPeak = std::max(blow.energyPeak, energy());
            if (sinceTouch == 3u) {
                blow.momentumAfter      = momentum();
                blow.stackMomentumAfter = stackMomentum();
                blow.energyAfter        = energy();
                blow.crateSpinAfter     = world.getBody(t.crate)->angularVelocity.length();
                blow.crateAlongAfter    = crateAlong();
            }
        }
        if (g_trace && (touched ? sinceTouch <= 6u : (world.getBody(t.crate)->position.x > 3.0f))) {
            const RigidBody& c = *world.getBody(t.crate);
            const RigidBody& s = *world.getBody(top);
            std::cout << std::format("    tick {:>3} {}: crate x {:.3f} v ({:+.2f}, {:+.2f}, {:+.2f}) spin {:.2f} | struck v ({:+.2f}, {:+.2f}, {:+.2f}) spin"
                                     " {:.2f} | p {:.0f} E {:.0f} | impacts {} manifolds {} substeps {} swept hits {}\n",
                                     i, touched ? "T" : " ", c.position.x, c.linearVelocity.x, c.linearVelocity.y, c.linearVelocity.z,
                                     c.angularVelocity.length(), s.linearVelocity.x, s.linearVelocity.y, s.linearVelocity.z,
                                     s.angularVelocity.length(), momentum(), energy(), world.impacts().size(), world.activeManifolds().size(),
                                     world.lastStepStats().ccdSubSteps, world.lastStepStats().sweptHits);
        }
        momentumLast  = momentum();
        energyLast    = energy();
        speedLast     = world.getBody(t.crate)->linearVelocity.length();
        blow.topSpeed = std::max(blow.topSpeed, world.getBody(top)->linearVelocity.length());
        for (const RigidBody& b : world.bodies()) {
            if (b.type == BodyType::Dynamic) {
                blow.lowest = std::min(blow.lowest, b.position.y);
                blow.sound  = blow.sound && std::isfinite(b.position.x) && std::isfinite(b.position.y) && std::isfinite(b.position.z);
            }
        }
    }
    blow.topMoved = (world.getBody(top)->position - topStart).length();
    blow.settled  = world.lastStepStats().awakeBodies == 0u;
    return blow;
}

void describe(const char* name, const StackBlow& b) {
    report(std::format("  {:<8}: thrown at {:.1f} m/s, touches at {:.1f} m/s, impact reported at {:.1f} m/s, {:.1f} mm deep at the touch;\n"
                       "            momentum of crate and stack {:.0f} -> {:.0f} kg m/s ({:+.0f}%), of which the stack {:.0f} ({:.0f}% of what"
                       " came); energy {:.0f} -> {:.0f} J (peak {:.0f});\n"
                       "            the crate leaves at {:+.1f} m/s along the throw, spinning {:.2f} rad/s; the struck crate gets to {:.2f} m/s"
                       " and ends {:.2f} m away;\n            lowest centre {:.3f} m; world substeps at most {}; all asleep at the end: {}",
                       name, b.speed, b.speedAtTouch, b.closing, b.deepest * 1000.0f, b.momentumBefore, b.momentumAfter,
                       100.0f * (b.momentumAfter / b.momentumBefore - 1.0f), b.stackMomentumAfter,
                       100.0f * b.stackMomentumAfter / b.momentumBefore, b.energyBefore, b.energyAfter, b.energyPeak, b.crateAlongAfter,
                       b.crateSpinAfter, b.topSpeed, b.topMoved, b.lowest, b.mostSubSteps, b.settled));
}

void testStack() {
    report("\n== Thrown at the top of the stack of crates (16.5 kg at the top crate of two columns of three, 76 kg each; wood on wood,"
           " restitution 0.52) ==");
    const StackBlow off = throwAtStack(false);
    const StackBlow on  = throwAtStack(true);
    describe("substeps", off);
    describe("swept", on);

    // ---- The swept configuration: the contract ------------------------------
    // Integrity: it is stopped where it touches, within the solver's slop,
    // and the world took no substeps for its speed.
    AGI_EXPECT(on.deepest <= PhysicsConfig{}.penetrationSlop);
    AGI_EXPECT(on.mostSubSteps == 1u);
    // Impact: what the physics reports (and the RPG core turns into damage)
    // is the speed the crate arrived with, not what was left of it.
    AGI_EXPECT(on.closing > 0.97f * on.speedAtTouch && on.closing <= 1.01f * on.speedAtTouch);
    // Energy: none is made, and the materials' restitution is delivered. The
    // stack takes more momentum than came (the crate comes back): between a
    // dead blow (90% for the two crates touched) and the most wood on wood
    // can give (137%).
    AGI_EXPECT(on.energyPeak <= on.energyBefore * 1.001f);
    AGI_EXPECT(std::fabs(on.momentumAfter - on.momentumBefore) < 0.15f * on.momentumBefore); // the floor takes its share by friction
    AGI_EXPECT(on.stackMomentumAfter > 1.10f * on.momentumBefore && on.stackMomentumAfter < 1.40f * on.momentumBefore);
    AGI_EXPECT(on.crateAlongAfter < -2.0f); // it bounces back
    // The blow lands with the face: the crate does not leave tumbling. (The
    // regression of the sweep that answered for the first body touched alone:
    // 13.9 rad/s.)
    AGI_EXPECT(on.crateSpinAfter < 2.0f);
    // The stack: the struck crate is thrown off, nothing sinks or explodes,
    // and everything comes to rest.
    AGI_EXPECT(on.topSpeed > 2.0f && on.topMoved > 0.3f);
    AGI_EXPECT(on.sound && on.lowest > kLightHalf.y - 0.01f && on.settled);

    // ---- Without the sweep: the blow of the discrete step, as it was --------
    AGI_EXPECT(off.mostSubSteps >= 2u); // its speed is paid for by the whole world
    AGI_EXPECT(off.energyPeak <= off.energyBefore * 1.001f);
    AGI_EXPECT(std::fabs(off.momentumAfter - off.momentumBefore) < 0.15f * off.momentumBefore);
    AGI_EXPECT(off.topSpeed > 2.0f && off.topMoved > 0.3f);
    AGI_EXPECT(off.sound && off.lowest > kLightHalf.y - 0.01f && off.settled);
}

// ---------------------------------------------------------------------------
// Allocation
// ---------------------------------------------------------------------------
// A crate taken, thrown at a wall and taken again, over and over: once every
// path has run, a tick allocates nothing, swept or not. (In every build
// configuration: the first version of the sweep allocated in Debug only.)
void testNoAllocationInSteadyState() {
    for (const bool swept : {false, true}) {
        Thrower t{swept, 0.0f};
        addBox(t.world, {0.05f, 2.0f, 4.0f}, {4.05f, 2.0f, 0.0f}, BodyType::Static, PhysicsMaterial::stone());
        const Vec3 from{1.0f, 1.2f, 0.0f};
        u64 allocations = 0, worstTick = 0;
        std::string where;
        const auto volley = [&](bool count) {
            t.world.teleportBody(t.crate, {0.0f, kLightHalf.y + 0.002f, 0.0f}, Quat::identity());
            if (RigidBody* b = t.world.getBodyMut(t.crate)) {
                b->linearVelocity  = Vec3::zero();
                b->angularVelocity = Vec3::zero();
            }
            TelekinesisDesc desc{};
            desc.target    = t.crate;
            desc.anchor    = from + Vec3{-1.5f, 0.6f, 0.0f};
            desc.holdPoint = from;
            const ManifestationHandle hold = t.arcana.castTelekinesis(1u, desc);
            for (int i = 0; i < 150; ++i) {
                if (i == 60) {
                    (void)t.arcana.throwTelekinesis(hold, Vec3{1.0f, 0.02f, 0.0f}.normalized());
                }
                const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
                t.tick();
                const u64 made = MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
                if (count && made != 0u) {
                    allocations += made;
                    if (made > worstTick) {
                        worstTick = made;
                        where     = std::format("tick {} of a volley (thrown at 60): {} swept, {} swept hits, {} substeps, {} manifolds", i,
                                                t.world.lastStepStats().sweptBodies, t.world.lastStepStats().sweptHits,
                                                t.world.lastStepStats().ccdSubSteps, t.world.activeManifolds().size());
                    }
                }
            }
            t.arcana.clearEvents();
        };
        for (int i = 0; i < 6; ++i) volley(false);
        for (int i = 0; i < 40; ++i) volley(true);
        report(std::format("{}  40 volleys of take, throw at a wall and take again, {:<8}: {} allocations in 6000 ticks{}{}",
                           swept ? "" : "\n== Allocation in steady state ==\n", swept ? "swept" : "substeps", allocations,
                           MemoryTracker::isEnabled() ? "" : " (counter disabled in this configuration)",
                           where.empty() ? std::string{} : "; the worst: " + where));
        if (MemoryTracker::isEnabled()) {
            AGI_EXPECT(allocations == 0u);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
        g_trace  |= std::strcmp(argv[i], "--trace") == 0;
    }
    testDefaultIsSwept();
    testBarriers();
    testStack();
    testNoAllocationInSteadyState();

    if (g_failures != 0) {
        std::cerr << g_failures << " telekinesis throw check(s) failed\n";
        return 1;
    }
    std::cout << "Telekinesis throw tests passed\n";
    return 0;
}
