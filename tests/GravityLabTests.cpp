// v0.6.7B: the gravity bench the village hosts (sandbox/src/lab/GravityLab.cpp),
// every station played without a window by a character ticked as the game
// ticks it (the bench, ArcanaWorld::update, the sword, CharacterController::
// update, the physics step, the sword's settle) and, for combat, by a sword
// held where the game holds the player's (ArcanaGame::swordFrame) in the frame
// of whoever stands there.
//
//   rest        every body sleeps; the zones exist only with a visitor
//   hall        the six surfaces by the aimed surface; the slope aimed at; the
//               step on the east wall; round the pillar on a wall
//   ring        gravity following the ground: all the way round, on foot
//   zones       no weight, a quarter, two and a half times, sideways, inverted
//   changes     a new gravity every 2.5 s while running, jumping and striking
//   combat      on the floor, on a wall and on the ceiling the same blow lands
//               on the dummy that stands there, and the drawn sword is never
//               more than 1.5 cm in anything (the gate of v0.6.7A, in every frame)
//   input       W, A, S and D go where the view says on every surface
//   reset       puts everything back
//
// `--report` prints the measurements, `--bench` times a tick of the character.

#include "../sandbox/src/lab/GravityLab.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::combat;
using agi::sandbox::GravityLab;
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
#define AGI_EXPECT_IN(cond, where) check((cond), #cond, __FILE__, __LINE__, std::string{where})

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

constexpr f32 kDt            = 1.0f / 120.0f;
constexpr f32 kGateTolerance = 0.015f;
const Vec3    kOrigin{0.0f, 40.0f, -250.0f}; // where the village puts it

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }
bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool exactlyUp(const Vec3& v) { return v.x == 0.0f && v.y == 1.0f && v.z == 0.0f; }
f32 angleBetween(const Vec3& a, const Vec3& b) { return std::atan2(Vec3::cross(a, b).length(), Vec3::dot(a, b)); }

// How deep the drawn sword is in a body held where a renderer draws it.
[[nodiscard]] f32 depthIn(const RigidBody& body, const BladePose& pose, const BladeShape& shape) {
    f32 depth = 0.0f;
    const auto in = [&](const Vec3& a, const Vec3& b, f32 half) {
        const SegmentSeparation s = SpatialQuery::separationSegmentBody(body, a, b, half);
        if (s.valid) {
            depth = std::max(depth, -s.separation);
        }
    };
    in(pose.guard(), pose.tip(shape), shape.halfWidth);
    in(pose.guard(), pose.guard(), shape.guardHalfWidth);
    in(pose.pommel(shape), pose.guard(), 0.028f);
    return depth;
}

// The bench, a visitor, its sword and its view, ticked in the order the village ticks them.
struct Bench {
    PhysicsWorld                         world{};
    arcana::ArcanaWorld                  arcana{world};
    GravityLab                           lab{};
    std::unique_ptr<CharacterController> visitor;
    CharacterCamera                      camera{};
    Camera                               scene{};
    SwordFighter                         fighter{};
    bool                                 armed{false}; // the sword is ticked and measured

    u32  airTicks{0};
    u32  landings{0};
    u32  blocked{0};
    bool bad{false};
    f32  deepest{0.0f};      // of the capsule in anything static
    f32  largestTurn{0.0f};  // of the view in one tick, radians
    f32  lastLanding{0.0f};

    BodyHandle target{};
    u32  targetHits{0};
    u32  otherHits{0};
    u32  stops{0};
    u32  nowhere{0};          // ticks with no pose the sword could keep
    f32  bladeWorst{0.0f};    // of the drawn sword in anything, at the ticks and between them
    f32  bladeLength{0.0f};   // how far the steel was from its length
    struct Pose {
        Vec3 position{};
        Quat rotation{};
    };
    std::vector<Pose> before;

    Bench() {
        world.config().fixedDeltaTime = kDt;
        lab.build(world, kOrigin);
        for (int i = 0; i < 180; ++i) {
            world.stepFixed(kDt); // everything comes to rest
        }
        visitor = std::make_unique<CharacterController>(world);
        fighter.setDeferredSettle(true);
        goTo(GravityLab::Station::Hall);
    }

    // Upright at a point of the bench (bench coordinates), looking along `yawDeg`.
    void place(const Vec3& localFeet, f32 yawDeg) {
        lab.release(*visitor);
        visitor->setUpDirection({0.0f, 1.0f, 0.0f});
        visitor->teleport(kOrigin + localFeet);
        camera.setLook(math::radians(yawDeg), 0.0f);
        camera.snap();
        fighter.reset();
        run({}, 40);
        largestTurn = 0.0f; // a placement is not a turn of the view
    }
    void goTo(GravityLab::Station station) { place(lab.stand(station) - kOrigin, GravityLab::standYawDeg(station)); }
    // Standing on a surface of the hall as if it had walked there: gravity
    // towards `down`, feet at `localFeet` on it.
    void placeOn(const Vec3& localFeet, const Vec3& down) {
        lab.choose(*visitor, down);
        visitor->setUpDirection(down * -1.0f);
        visitor->teleport(kOrigin + localFeet - down * 0.02f);
        camera.setLook(0.0f, 0.0f);
        camera.snap();
        fighter.reset();
        run({}, 60);
        largestTurn = 0.0f;
    }

    // Keys as the village reads them: x is D minus A, z is W minus S.
    [[nodiscard]] CharacterInput keys(f32 x, f32 z, bool sprint = false) const {
        CharacterInput in{};
        in.move   = camera.moveRight() * x + camera.moveForward() * z;
        in.sprint = sprint;
        return in;
    }
    // ArcanaGame::swordFrame: 22 cm under the eye, 20 cm to the right, 15 cm ahead, in the wielder's frame.
    [[nodiscard]] SwordFrame swordFrame() const {
        const Vec3 up  = visitor->up();
        const Vec3 eye = visitor->position() + up * std::max(visitor->height() - 0.16f, 0.3f);
        const Vec3 dir = camera.lookDirection();
        Vec3 level     = dir - up * Vec3::dot(dir, up);
        level          = level.lengthSquared() > 1.0e-4f ? level.normalized() : camera.moveForward();
        const Vec3 right = Vec3::cross(up, level);
        return {eye - up * 0.22f + right * 0.20f + level * 0.15f, dir, up};
    }

    void tick(CharacterInput input, const SwordInput& sword = {}) {
        input.facing = camera.lookDirection();
        lab.tick(&arcana, *visitor, kDt);
        arcana::CharacterLink link{};
        link.controller = visitor.get();
        link.caster     = 1u;
        arcana.update(kDt, link);
        if (armed) {
            fighter.update(sword, swordFrame(), world, visitor->queryFilter(), 1.0f, kDt);
            for (const MeleeHit& hit : fighter.hits()) {
                (hit.body == target ? targetHits : otherHits) += 1u;
            }
            stops += fighter.events().bladeStopped ? 1u : 0u;
        }
        visitor->update(input, kDt);
        const std::span<const RigidBody> bodies = world.bodies();
        if (armed) {
            before.resize(bodies.size());
            for (usize i = 0; i < bodies.size(); ++i) {
                before[i] = {bodies[i].position, bodies[i].rotation};
            }
        }
        world.stepFixed(kDt);
        if (armed) {
            fighter.settle(swordFrame(), world, visitor->queryFilter(), kDt);
            measureBlade();
        }

        const CharacterEvents& e = visitor->events();
        airTicks += visitor->isGrounded() ? 0u : 1u;
        landings += e.landed ? 1u : 0u;
        blocked += e.reorientBlocked ? 1u : 0u;
        if (e.landed) lastLanding = e.landingSpeed;
        bad |= !finite(visitor->position()) || !finite(visitor->velocity()) || !near(visitor->up().length(), 1.0f, 1.0e-4f);
        deepest = std::max(deepest, penetration());

        const Vec3 look = camera.lookDirection();
        CharacterCameraTarget view{};
        view.feetPosition = visitor->position();
        view.up           = visitor->up();
        view.velocity     = visitor->relativeVelocity();
        view.grounded     = visitor->isGrounded();
        camera.update(view, world, visitor->queryFilter(kQueryStatic | kQueryKinematic), kDt);
        camera.apply(scene);
        largestTurn = std::max(largestTurn, angleBetween(look, camera.lookDirection()));
        bad |= !finite(camera.lookDirection()) || !finite(camera.pose().position);
    }
    void run(const CharacterInput& input, int ticks) {
        for (int i = 0; i < ticks; ++i) tick(input);
    }
    int runUntilStanding(const CharacterInput& input, int maxTicks) {
        for (int i = 0; i < maxTicks; ++i) {
            tick(input);
            if (visitor->isGrounded() && visitor->isAlignedToGravity()) return i + 1;
        }
        return maxTicks;
    }
    // G: gravity towards what the line from the eye along `direction` meets.
    bool aim(const Vec3& direction) {
        const Vec3 eye = visitor->position() + visitor->up() * 1.64f;
        return lab.aimAtSurface(world, *visitor, eye, direction);
    }
    // One attack, to its end.
    void strike(AttackKind kind, const CharacterInput& input = {}) {
        SwordInput press{};
        press.lightPressed = kind == AttackKind::Light;
        press.heavyPressed = kind == AttackKind::Heavy;
        tick(input, press);
        for (int i = 0; i < 360 && fighter.phase() != SwordPhase::Idle; ++i) {
            tick(input);
        }
    }
    void measureBlade() {
        if (!fighter.hasSolidPose()) {
            return;
        }
        const BladeShape shape = fighter.config().bladeShape();
        nowhere += fighter.solid().status() == BladeStatus::Obstructed ? 1u : 0u;
        const std::span<const RigidBody> bodies = world.bodies();
        for (const f32 alpha : {0.33f, 0.67f, 1.0f}) {
            const BladePose drawn = fighter.renderPose(alpha);
            bladeLength           = std::max(bladeLength, std::fabs((drawn.tip(shape) - drawn.guard()).length() - shape.length));
            for (usize i = 0; i < bodies.size(); ++i) {
                if ((bodies[i].filter.categoryBits & kCharacterCollisionCategory) != 0u) {
                    continue; // the wielder's own stand-ins: the sword is in its hand
                }
                RigidBody body = bodies[i];
                if (body.type != BodyType::Static && !body.isSleeping && i < before.size()) {
                    body.position = before[i].position + (bodies[i].position - before[i].position) * alpha;
                    body.rotation = Quat::slerp(before[i].rotation, bodies[i].rotation, alpha);
                }
                bladeWorst = std::max(bladeWorst, depthIn(body, drawn, shape));
            }
        }
    }
    [[nodiscard]] f32 penetration() const {
        const Capsule c = visitor->capsule();
        f32 deepestNow  = 0.0f;
        for (const RigidBody& b : world.bodies()) {
            if (b.type != BodyType::Static) continue;
            const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBody(b, c.pointA, c.pointB);
            deepestNow = std::max(deepestNow, c.radius - cp.distance);
        }
        return deepestNow;
    }
    [[nodiscard]] Vec3 local() const { return visitor->position() - kOrigin; }
    [[nodiscard]] Vec3 localCenter() const { return visitor->center() - kOrigin; }
};

// ---------------------------------------------------------------------------
void testRest() {
    PhysicsWorld world{};
    world.config().fixedDeltaTime = kDt;
    arcana::ArcanaWorld arcana{world};
    GravityLab lab{};
    lab.build(world, kOrigin);
    for (int i = 0; i < 240; ++i) world.stepFixed(kDt);
    u32 awake = 0;
    for (const RigidBody& b : world.bodies()) awake += (b.type == BodyType::Dynamic && !b.isSleeping) ? 1u : 0u;
    AGI_EXPECT(awake == 0u); // the dummies fixed to a wall and to the ceiling included
    AGI_EXPECT(lab.bodyCount() > 40u && !lab.dummy(0).isNull() && !lab.dummy(1).isNull() && !lab.dummy(2).isNull());
    report(std::format("rest: {} bodies of the bench, none awake after 2 s", lab.bodyCount()));

    // No visitor on the platform: no zone, nothing cast. A visitor: five fields. Gone again: none.
    CharacterController visitor{world};
    visitor.teleport({0.0f, 0.5f, 0.0f}); // the village, 250 m away
    lab.tick(&arcana, visitor, kDt);
    AGI_EXPECT(!lab.zonesActive() && arcana.count() == 0u);
    visitor.teleport(lab.arrival());
    lab.tick(&arcana, visitor, kDt);
    AGI_EXPECT(lab.zonesActive() && arcana.count() == GravityLab::kZones);
    arcana.clear(); // a reset of the game's experiments ends them; the next tick casts them again
    lab.tick(&arcana, visitor, kDt);
    AGI_EXPECT(arcana.count() == GravityLab::kZones);
    visitor.teleport({0.0f, 0.5f, 0.0f});
    lab.tick(&arcana, visitor, kDt);
    AGI_EXPECT(!lab.zonesActive() && arcana.count() == 0u);
    lab.destroy(world, &arcana);
    AGI_EXPECT(lab.bodyCount() == 0u && world.bodyCount() == 0u);
}

// The hall: gravity to each surface by aiming at it, and what stands on them.
void testHall() {
    Bench b;
    const Vec3 c = b.lab.hallCenter() - kOrigin; // the middle of the floor, bench coordinates
    const Vec3 h = GravityLab::kHallHalf;
    AGI_EXPECT(exactlyUp(b.visitor->up()) && b.visitor->isGrounded());

    struct Leg {
        Vec3        aim;
        Vec3        up;
        const char* name;
    };
    // East wall, ceiling, west wall, north wall, south wall, floor.
    const Leg legs[] = {{{1, 0, 0}, {-1, 0, 0}, "east wall"}, {{0, 1, 0}, {0, -1, 0}, "ceiling"},   {{-1, 0, 0}, {1, 0, 0}, "west wall"},
                        {{0, 0, 1}, {0, 0, -1}, "north wall"}, {{0, 0, -1}, {0, 0, 1}, "south wall"}, {{0, -1, 0}, {0, 1, 0}, "floor"}};
    f32 turn = 0.0f;
    for (const Leg& leg : legs) {
        // From a spot whose lines of sight miss the fixtures of the hall.
        b.place({c.x - 2.0f, 0.02f, c.z + 2.0f}, 0.0f);
        b.landings = 0;
        AGI_EXPECT_IN(b.aim(leg.aim), leg.name);
        const Vec3 middle = b.visitor->center();
        const int ticks   = b.runUntilStanding({}, 900);
        AGI_EXPECT_IN(ticks < 400, leg.name);
        AGI_EXPECT_IN(angleBetween(b.visitor->up(), leg.up) < 1.0e-4f, leg.name);
        // Feet on the surface aimed at: 7 m from the middle sideways, at 0 or 7 m of height.
        const f32 along = Vec3::dot(b.local() - Vec3{c.x, h.y, c.z}, leg.aim);
        AGI_EXPECT_IN(near(along, leg.aim.y != 0.0f ? h.y : h.x, 0.01f), leg.name);
        // It fell straight: across the fall the middle of the capsule is where it was.
        const Vec3 moved = b.visitor->center() - middle;
        const Vec3 drift = moved - leg.aim * Vec3::dot(moved, leg.aim);
        AGI_EXPECT_IN(drift.length() < 0.06f, leg.name);
        if (leg.aim.y >= 0.0f) AGI_EXPECT_IN(b.landings == 1u, leg.name);
        turn = std::max(turn, b.largestTurn);
        report(std::format("hall, {}: standing after {} ticks ({:.2f} s), landing at {:.1f} m/s, sideways drift of the fall {:.3f} m",
                           leg.name, ticks, static_cast<f32>(ticks) * kDt, b.lastLanding, drift.length()));
    }
    AGI_EXPECT(exactlyUp(b.visitor->up()));
    AGI_EXPECT(turn <= b.visitor->config().reorientMaxRate * kDt + 1.0e-3f);

    // Aimed at the slope of 45 degrees: gravity goes to the slope's own
    // normal. For that gravity the floor is a slope of 45 degrees, which is
    // walkable: the visitor leans where it stands and does not slide. Walking
    // on, the slope is level ground to it, and it stands on it.
    b.place({c.x - 2.0f, 0.02f, c.z - 1.0f}, -90.0f);
    AGI_EXPECT(b.aim({-1.0f, 0.0f, 0.0f}));
    b.airTicks = 0;
    AGI_EXPECT(b.runUntilStanding({}, 900) < 100);
    const f32 s = std::sqrt(0.5f);
    AGI_EXPECT(angleBetween(b.visitor->up(), {s, s, 0.0f}) < 1.0e-3f && b.airTicks == 0u);
    AGI_EXPECT(near(b.local().y, 0.0f, 0.25f)); // still by the floor it was on
    {
        CharacterInput in{};
        in.move   = {-1.0f, 0.0f, 0.0f};
        f32 plane = 1.0e9f; // least distance of the feet to the slope's face while over it
        Vec3 where{};
        for (int i = 0; i < 130; ++i) {
            b.tick(in);
            const Vec3 p = b.local();
            const f32 d  = std::fabs((p.x - (c.x - h.x + 2.0f)) * s + p.y * s);
            if (p.x < c.x - h.x + 1.8f && p.x > c.x - h.x + 0.4f && b.visitor->isGrounded() && d < plane) {
                plane = d;
                where = p;
            }
        }
        AGI_EXPECT(plane < 0.02f && b.airTicks == 0u);
        report(std::format("hall, slope of 45 degrees: gravity to its normal, walked onto it: feet {:.3f} m from its face at ({:.2f}, {:.2f})", plane, where.x - c.x, where.y));
    }

    // The step on the east wall (24 cm), for whoever has that wall as its ground: walked up, and down again.
    b.placeOn({c.x + h.x, h.y, c.z - 0.6f}, {1.0f, 0.0f, 0.0f});
    AGI_EXPECT(b.visitor->isGrounded() && near(b.local().x, c.x + h.x, 0.01f));
    bool stepped = false;
    f32 highest  = 0.0f;
    for (int i = 0; i < 200; ++i) {
        CharacterInput in{};
        in.move = {0.0f, 0.0f, -1.0f}; // along the wall, towards the step
        b.tick(in);
        stepped |= b.visitor->events().steppedUp;
        highest = std::max(highest, c.x + h.x - b.local().x);
    }
    AGI_EXPECT(stepped && near(highest, 0.24f, 0.015f));
    AGI_EXPECT(b.local().z < c.z - 4.6f && near(b.local().x, c.x + h.x, 0.01f)); // past it, back on the wall
    report(std::format("hall, step on the east wall: climbed, {:.3f} m off the wall at the most", highest));

    // Round the pillar, standing on the ceiling: blocked by its faces, slid along them, never in it.
    b.placeOn({c.x + 3.5f, 2.0f * h.y, c.z + 1.5f}, {0.0f, 1.0f, 0.0f});
    b.deepest = 0.0f;
    for (int i = 0; i < 360; ++i) {
        const f32 t = static_cast<f32>(i) * kDt;
        CharacterInput in{};
        in.move = Vec3{std::sin(t * 1.3f) * 0.6f, 0.0f, 1.0f}; // into the pillar, weaving
        b.tick(in);
    }
    AGI_EXPECT(b.visitor->isGrounded() && near(b.local().y, 2.0f * h.y, 0.01f));
    AGI_EXPECT(b.deepest < 0.005f);
    AGI_EXPECT(b.local().z > c.z + 3.5f); // it got past the pillar by sliding round it

    AGI_EXPECT(!b.bad && b.blocked == 0u);
    report(std::format("hall: largest turn of the view in a tick {:.2f} deg (limit {:.2f})", math::degrees(turn),
                       math::degrees(b.visitor->config().reorientMaxRate * kDt)));
}

// The ring with gravity following the ground: from the floor up the wall,
// across the ceiling and down the other side, on foot, without leaving it.
void testRing() {
    Bench b;
    const Vec3 axis = b.lab.ringCenter() - kOrigin;
    // Without it: the first face is a ramp of 30 degrees, the second (60) is a wall.
    b.goTo(GravityLab::Station::Ring);
    b.run(b.keys(0.0f, 1.0f), 480);
    AGI_EXPECT(exactlyUp(b.visitor->up()));
    AGI_EXPECT(b.local().y < 1.2f);
    const f32 reached = b.local().y;

    for (const bool sprint : {false, true}) {
        b.goTo(GravityLab::Station::Ring);
        b.lab.setSurfaceMode(*b.visitor, true);
        AGI_EXPECT(b.lab.mode() == GravityLab::Mode::Surface);
        b.airTicks   = 0;
        b.deepest    = 0.0f;
        f32 turned   = 0.0f; // of up about the ring's axis, accumulated
        f32 nearest  = 1.0e9f;
        f32 farthest = 0.0f;
        Vec3 last    = b.visitor->up();
        bool straight = true;
        int ticks    = 0;
        for (; ticks < 1500 && turned < math::kTwoPi; ++ticks) {
            b.tick(b.keys(0.0f, 1.0f, sprint));
            const Vec3 up = b.visitor->up();
            turned += std::fabs(std::atan2(last.x * up.y - last.y * up.x, last.x * up.x + last.y * up.y));
            last            = up;
            const Vec3 feet = b.local() - axis;
            const f32 r     = std::hypot(feet.x, feet.y);
            nearest         = std::min(nearest, r);
            farthest        = std::max(farthest, r);
            straight &= std::fabs(feet.z) < 0.5f;
        }
        AGI_EXPECT(straight); // round the ring, not along the tunnel
        AGI_EXPECT_IN(turned >= math::kTwoPi, sprint ? "running" : "walking");
        // Feet on the faces all the way: between the apothem and the corner of two faces (4.00 to 4.14 m).
        AGI_EXPECT(nearest > GravityLab::kRingApothem - 0.02f && farthest < GravityLab::kRingApothem / std::cos(math::kPi / 12.0f) + 0.02f);
        AGI_EXPECT(b.airTicks == 0u);
        AGI_EXPECT(b.deepest < 0.005f);
        report(std::format("ring, {}: all the way round in {:.2f} s, feet {:.3f} to {:.3f} m from the axis, {} ticks in the air, deepest overlap {:.2f} mm",
                           sprint ? "running" : "walking", static_cast<f32>(ticks) * kDt, nearest, farthest, b.airTicks, b.deepest * 1000.0f));
        // Stopped on the ceiling of the ring it stays there; released, it falls to the floor and stands.
        b.goTo(GravityLab::Station::Ring);
        b.lab.setSurfaceMode(*b.visitor, true);
        // (Running, the capsule is still turning to each face as it reaches the
        // next: it stops on the top face or on one beside it.)
        for (int i = 0; i < 1500 && b.visitor->up().y > -0.95f; ++i) b.tick(b.keys(0.0f, 1.0f, sprint));
        b.run({}, 120);
        report(std::format("ring, stopped at its top: up ({:.3f}, {:.3f}), feet {:.3f} m high, {}", b.visitor->up().x, b.visitor->up().y, b.local().y,
                           b.visitor->isGrounded() ? "standing" : "in the air"));
        AGI_EXPECT(b.visitor->isGrounded() && b.visitor->isAlignedToGravity() && b.visitor->up().y < -0.86f && b.local().y > 7.4f);
        const Vec3 held = b.visitor->position();
        b.run({}, 240);
        AGI_EXPECT((b.visitor->position() - held).length() < 1.0e-4f); // and stays, upside down, without creeping
        b.lab.release(*b.visitor);
        AGI_EXPECT(b.runUntilStanding({}, 900) < 500 && exactlyUp(b.visitor->up()) && near(b.local().y, 0.0f, 0.01f));
    }
    AGI_EXPECT(!b.bad && b.blocked == 0u);
    report(std::format("ring, gravity not following the ground: stopped {:.2f} m up, at the face of 60 degrees", reached));
}

// The five zones: fields of ArcanaWorld, on the visitor and on the crates alike.
void testZones() {
    Bench b;
    using S = GravityLab::Station;
    const f32 g = 9.81f;
    const auto crateGravity = [&](S station) {
        const RigidBody* crate = b.world.getBody(b.lab.loose(station).front());
        return crate != nullptr && crate->hasGravityOverride ? crate->gravityOverride : b.world.config().gravity;
    };
    const auto jumpApex = [&] {
        CharacterInput jump{};
        jump.jumpPressed = true;
        jump.jumpHeld    = true;
        const f32 floor  = b.local().y;
        b.tick(jump);
        f32 apex = 0.0f;
        CharacterInput held{};
        held.jumpHeld = true;
        for (int i = 0; i < 1500 && !(i > 5 && b.visitor->isGrounded()); ++i) {
            b.tick(held);
            apex = std::max(apex, b.local().y - floor);
        }
        return apex;
    };

    // Weightless: walking in, the weight goes, the walk goes on as a drift,
    // and comes out the other side as a walk again.
    b.goTo(S::Weightless);
    bool floated = false;
    for (int i = 0; i < 420; ++i) {
        b.tick(b.keys(0.0f, 1.0f));
        floated |= b.visitor->isWeightless() && !b.visitor->isGrounded();
    }
    AGI_EXPECT(floated);
    AGI_EXPECT(crateGravity(S::Weightless).length() < 1.0e-3f);
    report(std::format("zone without gravity, walked through: at z {:.2f} ({} m past its middle), {}, up.y {:.3f}", b.local().z,
                       b.local().z - GravityLab::kRowZ, b.visitor->isGrounded() ? "standing" : "in the air", b.visitor->up().y));
    AGI_EXPECT(b.local().z > GravityLab::kRowZ + 5.0f && b.visitor->isGrounded() && exactlyUp(b.visitor->up()));
    // In the middle, at rest: a push-off, and nothing brings it down inside the zone.
    b.place(Vec3{b.lab.zone(S::Weightless).center.x - kOrigin.x, 0.05f, GravityLab::kRowZ}, 0.0f);
    AGI_EXPECT(b.visitor->isWeightless());
    CharacterInput jump{};
    jump.jumpPressed = true;
    b.tick(jump);
    AGI_EXPECT(b.visitor->events().jumped);
    b.run({}, 40);
    AGI_EXPECT(b.visitor->velocity().y > 5.0f); // still rising at the speed it left with
    // It leaves the zone at its top, where there is weight again, and is
    // sent back in: down to the floor, where it stops, floating. Nothing
    // lands inside the zone.
    f32 top = 0.0f;
    for (int i = 0; i < 1500; ++i) {
        b.tick({});
        top = std::max(top, b.local().y);
    }
    AGI_EXPECT(top > 5.0f && b.local().y < 0.35f && b.visitor->isWeightless() && !b.visitor->isGrounded());
    AGI_EXPECT(b.visitor->velocity().length() < 0.05f);
    report(std::format("zone without gravity: floats in walking, pushes off the floor, rises to {:.2f} m (the zone ends at 8), comes back and stops at the floor", top));

    // Light and heavy: the same legs, another fall.
    b.place(Vec3{b.lab.zone(S::Light).center.x - kOrigin.x - 1.5f, 0.02f, GravityLab::kRowZ - 2.0f}, 0.0f);
    AGI_EXPECT(b.visitor->isGrounded() && near(b.visitor->gravity().length(), 0.25f * g * 1.5f, 0.01f));
    const f32 light = jumpApex();
    AGI_EXPECT(near(light, 1.15f / 0.25f, 0.12f));
    AGI_EXPECT(near(crateGravity(S::Light).y, -0.25f * g, 0.01f));
    b.place(Vec3{b.lab.zone(S::Heavy).center.x - kOrigin.x - 1.5f, 0.02f, GravityLab::kRowZ - 2.0f}, 0.0f);
    const f32 heavy = jumpApex();
    AGI_EXPECT(near(heavy, 1.15f / 2.5f, 0.02f));
    report(std::format("zones of 0.25 g and 2.5 g: jump apex {:.2f} m and {:.2f} m (1.15 m outside)", light, heavy));

    // Sideways: walked into, the visitor leans as the field's edge fades in,
    // falls to the wall and stands on it. The crates went there before it.
    b.goTo(S::Sideways);
    b.deepest     = 0.0f;
    b.largestTurn = 0.0f;
    b.run(b.keys(0.0f, 1.0f), 200);
    AGI_EXPECT(b.runUntilStanding({}, 900) < 600);
    const f32 wall = b.lab.zone(S::Sideways).center.x - kOrigin.x + 3.5f;
    AGI_EXPECT(angleBetween(b.visitor->up(), {-1.0f, 0.0f, 0.0f}) < 1.0e-3f && near(b.local().x, wall, 0.01f));
    for (const BodyHandle crate : b.lab.loose(S::Sideways)) {
        const RigidBody* body = b.world.getBody(crate);
        AGI_EXPECT(body != nullptr && body->position.x - kOrigin.x > wall - 0.4f);
    }
    AGI_EXPECT(b.largestTurn <= b.visitor->config().reorientMaxRate * kDt + 1.0e-3f);
    // Walks on the wall, then off its top edge: out of the zone, the world's gravity takes it back to the floor.
    b.airTicks = 0;
    {
        CharacterInput up{};
        up.move = {0.0f, 1.0f, 0.0f}; // up the wall: forward, for whoever stands on it
        b.run(up, 40);
        AGI_EXPECT(b.airTicks == 0u && b.local().y > 1.0f);
        CharacterInput along{};
        along.move = {0.0f, 0.0f, 1.0f}; // along it to its north edge (3.5 m away) and off
        b.run(along, 120);
    }
    const int back = b.runUntilStanding({}, 900);
    report(std::format("sideways zone, off the wall's edge: standing after {} more ticks at ({:.2f}, {:.2f}, {:.2f}), up ({:.3f}, {:.3f}, {:.3f})", back,
                       b.local().x, b.local().y, b.local().z, b.visitor->up().x, b.visitor->up().y, b.visitor->up().z));
    AGI_EXPECT(back < 600 && exactlyUp(b.visitor->up()));
    report(std::format("sideways zone: standing on the wall, then off its edge and back upright; deepest overlap {:.2f} mm", b.deepest * 1000.0f));

    // Inverted: up to the underside of the slab, and the crates with it.
    b.goTo(S::Inverted);
    b.run(b.keys(0.0f, 1.0f), 190);
    AGI_EXPECT(b.runUntilStanding({}, 900) < 700);
    AGI_EXPECT(angleBetween(b.visitor->up(), {0.0f, -1.0f, 0.0f}) < 1.0e-3f && near(b.local().y, 5.5f, 0.01f));
    for (const BodyHandle crate : b.lab.loose(S::Inverted)) {
        const RigidBody* body = b.world.getBody(crate);
        AGI_EXPECT(body != nullptr && body->position.y - kOrigin.y > 4.9f);
    }
    b.airTicks = 0;
    b.run(b.keys(1.0f, 0.0f), 25); // a step on the ceiling
    b.run({}, 40);                  // and still: what it does next keeps the speed it has
    AGI_EXPECT(b.airTicks == 0u);
    // Its own gravity has the last word over a zone's: chosen downwards, it falls from the slab inside the zone.
    b.lab.choose(*b.visitor, {0.0f, -1.0f, 0.0f});
    AGI_EXPECT(b.runUntilStanding({}, 900) < 400 && exactlyUp(b.visitor->up()) && near(b.local().y, 0.0f, 0.01f));
    b.lab.release(*b.visitor); // and given up, the zone has it again
    const int again = b.runUntilStanding({}, 900);
    report(std::format("inverted zone, own gravity released: standing after {} ticks at ({:.2f}, {:.2f}, {:.2f}), up.y {:.3f}", again, b.local().x,
                       b.local().y, b.local().z, b.visitor->up().y));
    AGI_EXPECT(again < 700 && b.visitor->up().y < -0.999f);
    AGI_EXPECT(!b.bad && b.deepest < 0.005f);
    report("inverted zone: standing under the slab with the crates; own gravity overrides the zone, and gives way to it when released");
}

// A field cast on the visitor as the game's own magic casts one (an inverted
// field, nullifiable), and ended as an antimagic blade ends one. While it
// lasts the visitor stands on the ceiling; ended, it has the gravity that is
// left, the world's, from where it is and with the speed it has: nothing is
// put back anywhere.
void testFieldEnded() {
    Bench b;
    const Vec3 c = b.lab.hallCenter() - kOrigin;
    const Vec3 h = GravityLab::kHallHalf;
    b.place({c.x - 2.0f, 0.02f, c.z + 2.0f}, 0.0f);
    arcana::GravityFieldDesc desc{};
    desc.center = b.visitor->center() + Vec3{0.0f, 2.6f, 0.0f};
    desc.radius = 6.0f;
    desc.scale  = -1.0f;
    const arcana::ManifestationHandle field = b.arcana.castGravityField(7u, desc);
    AGI_EXPECT(!field.isNull());
    AGI_EXPECT(b.runUntilStanding({}, 900) < 500);
    AGI_EXPECT(b.visitor->up().y < -0.999f && near(b.local().y, 2.0f * h.y, 0.01f));
    AGI_EXPECT(!b.visitor->hasPersonalGravity()); // the field's gravity, not the visitor's own
    b.run(b.keys(0.0f, 1.0f), 50);                // walking on the ceiling when the field ends
    const Vec3 before   = b.visitor->position();
    const Vec3 velocity = b.visitor->velocity();
    AGI_EXPECT(b.arcana.end(field, arcana::EndReason::Nullified, 9u));
    b.tick(b.keys(0.0f, 1.0f));
    AGI_EXPECT((b.visitor->position() - before).length() < 0.12f); // one tick of its own motion and of the turn, no more
    AGI_EXPECT((b.visitor->velocity() - velocity).length() < 0.5f);
    AGI_EXPECT(!b.visitor->isGrounded());
    AGI_EXPECT(b.runUntilStanding({}, 900) < 500 && exactlyUp(b.visitor->up()) && near(b.local().y, 0.0f, 0.01f));
    AGI_EXPECT(!b.bad && b.deepest < 0.005f);
    report("field ended by an artifact: from the ceiling back to the floor under the gravity that is left, with the motion it had");
}

// A new gravity every 2.5 s in the hall, for 40 s, running, jumping and
// striking all the while. Nothing is crossed, the view never jumps, and the
// sword that is drawn is never in anything.
void testChanges() {
    Bench b;
    const Vec3 c = b.lab.hallCenter() - kOrigin;
    const Vec3 h = GravityLab::kHallHalf;
    b.armed = true;
    b.place({c.x - 2.0f, 0.02f, c.z + 2.0f}, 30.0f);
    b.lab.setSequence(*b.visitor, true);
    u32 changes  = 0;
    Vec3 down    = b.lab.down();
    u32 attacks  = 0;
    bool inside  = true;
    for (int i = 0; i < 4800; ++i) {
        CharacterInput in = b.keys(std::sin(static_cast<f32>(i) * 0.011f), 1.0f, (i / 300) % 2 == 0);
        in.jumpPressed    = i % 97 == 0;
        in.jumpHeld       = true;
        SwordInput sword{};
        sword.lightPressed = i % 150 == 20;
        sword.heavyPressed = i % 150 == 95;
        attacks += (sword.lightPressed || sword.heavyPressed) ? 1u : 0u;
        b.camera.addLook(0.004f * std::sin(static_cast<f32>(i) * 0.003f), 0.0f); // the player looks about
        b.tick(in, sword);
        if ((b.lab.down() - down).lengthSquared() > 0.5f) {
            ++changes;
            down = b.lab.down();
        }
        const Vec3 p = b.localCenter();
        inside &= std::fabs(p.x - c.x) < h.x && p.y > 0.0f && p.y < 2.0f * h.y && std::fabs(p.z - c.z) < h.z;
    }
    AGI_EXPECT(inside); // the middle of the capsule never left the room
    AGI_EXPECT(changes >= 14u);
    AGI_EXPECT(!b.bad);
    AGI_EXPECT(b.deepest < 0.035f);
    AGI_EXPECT(b.bladeWorst <= kGateTolerance);
    AGI_EXPECT(b.bladeLength < 1.0e-4f);
    report(std::format("changes: {} changes of gravity and {} attacks in 40 s; capsule at most {:.1f} mm in anything, drawn sword at most {:.1f} cm,"
                       " {} ticks with no pose for the sword, {} turns refused, {} bodies struck",
                       changes, attacks, b.deepest * 1000.0f, b.bladeWorst * 100.0f, b.nowhere, b.blocked, b.targetHits + b.otherHits));
    b.lab.release(*b.visitor);
    AGI_EXPECT(b.runUntilStanding({}, 900) < 600 && exactlyUp(b.visitor->up()));
}

// The same blows on the floor, on a wall and on the ceiling.
void testCombat() {
    const Vec3 h = GravityLab::kHallHalf;
    struct Place {
        Vec3        feet; // relative to the middle of the hall's floor
        Vec3        down;
        usize       dummy;
        const char* name;
    };
    // 1.2 m short of each dummy, on the surface it stands on, facing it.
    const Place places[] = {{{2.0f, 0.0f, 0.5f - 1.2f}, {0.0f, -1.0f, 0.0f}, 0, "floor"},
                            {{0.0f, h.y - 1.2f, h.z}, {0.0f, 0.0f, 1.0f}, 1, "north wall"},
                            {{-2.0f, 2.0f * h.y, -2.0f - 1.2f}, {0.0f, 1.0f, 0.0f}, 2, "ceiling"}};
    u32 hits[3]{};
    for (usize k = 0; k < 3; ++k) {
        Bench b;
        const Vec3 c = b.lab.hallCenter() - kOrigin;
        b.armed  = true;
        b.target = b.lab.dummy(places[k].dummy);
        b.placeOn(c + places[k].feet, places[k].down);
        AGI_EXPECT_IN(b.visitor->isGrounded() && b.visitor->isAlignedToGravity(), places[k].name);
        // The dummy is ahead, along the surface.
        const RigidBody* dummy = b.world.getBody(b.target);
        const Vec3 to          = dummy->position - b.visitor->center();
        AGI_EXPECT_IN(Vec3::dot(to.normalized(), b.camera.moveForward()) > 0.95f, places[k].name);
        b.run({}, 30);
        b.strike(AttackKind::Light);
        const u32 light = b.targetHits;
        b.run({}, 40);
        b.strike(AttackKind::Heavy);
        hits[k] = b.targetHits;
        AGI_EXPECT_IN(light >= 1u && b.targetHits > light, places[k].name);
        AGI_EXPECT_IN(b.bladeWorst <= kGateTolerance && b.bladeLength < 1.0e-4f && b.nowhere == 0u, places[k].name);
        // A step forward and a blow at arm's length: the blade ends on the dummy, not in it.
        b.run(b.keys(0.0f, 1.0f), 20);
        b.strike(AttackKind::Light);
        b.run({}, 40);
        // And with the back to it and a wall of the hall within reach: nothing is cut through.
        b.camera.addLook(math::kPi, 0.0f);
        b.run({}, 30);
        b.strike(AttackKind::Heavy);
        AGI_EXPECT_IN(b.bladeWorst <= kGateTolerance && b.bladeLength < 1.0e-4f, places[k].name);
        AGI_EXPECT_IN(!b.bad && b.deepest < 0.005f, places[k].name);
        report(std::format("combat on the {}: light then heavy struck the dummy {} time(s), {} cut(s) ended on something, drawn sword at most {:.1f} cm in anything",
                           places[k].name, hits[k], b.stops, b.bladeWorst * 100.0f));
    }
    AGI_EXPECT(hits[0] == hits[1] && hits[1] == hits[2]); // the same blows land the same, whatever is down
}

// W, A, S and D go where the view says, on every surface, whichever way it is turned.
void testInput() {
    Bench b;
    const Vec3 c = b.lab.hallCenter() - kOrigin;
    const Vec3 h = GravityLab::kHallHalf;
    struct Surface {
        Vec3        feet;
        Vec3        down;
        const char* name;
    };
    const Surface surfaces[] = {{{-2.0f, 0.0f, 0.5f}, {0, -1, 0}, "floor"},        {{h.x, h.y, 0.5f}, {1, 0, 0}, "east wall"},
                                {{-2.0f, 2.0f * h.y, 0.5f}, {0, 1, 0}, "ceiling"}, {{-h.x, 4.5f, 2.5f}, {-1, 0, 0}, "west wall"},
                                {{-3.0f, h.y, -h.z}, {0, 0, -1}, "south wall"}};
    f32 worst = 1.0f;
    for (const Surface& surface : surfaces) {
        for (const f32 yawDeg : {0.0f, 135.0f, -70.0f}) {
            b.placeOn(c + surface.feet, surface.down);
            b.camera.addLook(math::radians(yawDeg), math::radians(10.0f));
            b.run({}, 10);
            for (const Vec3 key : {Vec3{0, 0, 1}, Vec3{1, 0, 0}, Vec3{0, 0, -1}, Vec3{-1, 0, 0}}) {
                b.run({}, 40);
                const Vec3 wish  = b.camera.moveRight() * key.x + b.camera.moveForward() * key.z;
                const Vec3 start = b.visitor->position();
                b.airTicks       = 0;
                b.run(b.keys(key.x, key.z), 48);
                const Vec3 moved = b.visitor->position() - start;
                const f32 along  = moved.length() > 1.0e-3f ? Vec3::dot(moved.normalized(), wish) : 0.0f;
                worst            = std::min(worst, along);
                AGI_EXPECT_IN(moved.length() > 1.0f && along > 0.999f && b.airTicks == 0u, surface.name);
                // To the right is to the right of whoever stands there, seen from above its own feet.
                AGI_EXPECT_IN((Vec3::cross(b.visitor->up(), b.camera.moveForward()) - b.camera.moveRight()).length() < 1.0e-3f, surface.name);
                b.run(b.keys(-key.x, -key.z), 48); // and back, so the next key has room
            }
        }
    }
    AGI_EXPECT(!b.bad);
    report(std::format("input: 60 key presses on five surfaces; the least aligned moved at {:.5f} of where the view pointed", worst));
}

void testReset() {
    Bench b;
    using S = GravityLab::Station;
    const BodyHandle crate = b.lab.loose(S::Sideways).front();
    const Vec3 placed      = kOrigin + Vec3{35.0f, 0.31f, GravityLab::kRowZ - 1.2f}; // where build() puts it
    b.goTo(S::Sideways);
    b.run({}, 360); // the zone exists: the crates slide to its wall
    AGI_EXPECT((b.world.getBody(crate)->position - placed).length() > 1.0f);
    b.goTo(S::Hall); // away from the crates' zone, not from the bench: the zones stay
    b.lab.reset(b.world);
    AGI_EXPECT((b.world.getBody(crate)->position - placed).length() < 0.02f); // where it was built (a centimetre over where it rests)
    AGI_EXPECT(b.world.getBody(crate)->linearVelocity.length() == 0.0f);
}

// What a tick of the character costs upright, standing on a wall and turning.
void bench() {
    using Clock = std::chrono::steady_clock;
    const auto measure = [](const char* name, auto&& prepare, auto&& input) {
        f64 best = 1.0e30;
        for (int round = 0; round < 5; ++round) {
            Bench b;
            prepare(b);
            constexpr int kTicks = 6000;
            f64 total            = 0.0;
            for (int i = 0; i < kTicks; ++i) {
                const CharacterInput in = input(b, i);
                b.lab.tick(nullptr, *b.visitor, kDt);
                const auto t0 = Clock::now();
                b.visitor->update(in, kDt);
                total += std::chrono::duration<f64, std::micro>(Clock::now() - t0).count();
                b.world.stepFixed(kDt);
            }
            best = std::min(best, total / kTicks);
        }
        std::cout << std::format("  {:<46} {:6.2f} us per CharacterController::update (best of 5 rounds of 6000 ticks)\n", name, best);
    };
    const auto walk = [](Bench& b, int i) {
        CharacterInput in{};
        const Vec3 up   = b.visitor->up();
        const Vec3 side = Vec3::cross(up, std::fabs(up.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f}).normalized();
        in.move         = (i / 240) % 2 == 0 ? side : side * -1.0f;
        return in;
    };
    std::cout << "== CharacterController::update on the gravity bench ==\n";
    measure("standing on the floor, world gravity", [](Bench&) {}, [](Bench&, int) { return CharacterInput{}; });
    measure("walking on the floor, world gravity", [](Bench&) {}, walk);
    measure("walking on the floor, own gravity downwards", [](Bench& b) { b.lab.choose(*b.visitor, {0.0f, -1.0f, 0.0f}); }, walk);
    measure("walking on the east wall",
            [](Bench& b) {
                const Vec3 c = b.lab.hallCenter() - kOrigin;
                b.placeOn(c + Vec3{GravityLab::kHallHalf.x, GravityLab::kHallHalf.y, 0.5f}, {1.0f, 0.0f, 0.0f});
            }, walk);
    measure("walking on the ceiling",
            [](Bench& b) {
                const Vec3 c = b.lab.hallCenter() - kOrigin;
                b.placeOn(c + Vec3{-2.0f, 2.0f * GravityLab::kHallHalf.y, 0.5f}, {0.0f, 1.0f, 0.0f});
            }, walk);
    measure("gravity changing every 2.5 s (falls and turns)", [](Bench& b) { b.lab.setSequence(*b.visitor, true); }, walk);
}

} // namespace

int main(int argc, char** argv) {
    bool timing = false;
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
        timing |= std::strcmp(argv[i], "--bench") == 0;
    }
    if (timing) {
        bench();
        return 0;
    }
    testRest();
    testHall();
    testRing();
    testZones();
    testFieldEnded();
    testChanges();
    testCombat();
    testInput();
    testReset();
    if (g_failures != 0) {
        std::cerr << g_failures << " gravity bench check(s) failed\n";
        return 1;
    }
    std::cout << "agi_gravity_lab_tests: all checks passed\n";
    return 0;
}
