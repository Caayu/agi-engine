// v0.6.7C-R1 — the sword where there is no room for it.
//
// Until now BladeResolver, with no clear pose near the one asked for and none
// among its stowed poses, kept "the least bad" one: a pose known to be inside
// something, drawn like any other and able to strike. These tests stand a
// fighter where that happened and ask for what a solid sword owes:
//
//   closet      a shaft 0.8 m wide under a ceiling at 1.9 m: no pose at
//               arm's length fits, the sword held point down beside the
//               body does. Nothing drawn is inside anything
//   attic       the same shaft with a block over the shoulder: no pose in the
//               hand fits. The sword is drawn back against the body
//               (Withdrawn): clear of everything, and not a weapon
//   crushed     something through the body's own room: nowhere (Obstructed).
//               What is kept is not called free, strikes nothing, reports no
//               contact, and says how deep it is
//   strikes     with the sword in the hand an attack in a tight place still
//               ends on the wall; withdrawn or obstructed it is refused, and
//               nothing behind a wall is ever struck
//   recovery    when the walls go, the sword is back in the hand within a
//               tick, and the next attack is an ordinary one
//   rates       the same at 60, 120 and 240 ticks per second
//
// `--report` prints the measurements.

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

// How much of the sword at a pose is inside something: the blade's capsule
// and the hilt's (BladeResolver::solids), against every body of the world,
// by the signed distance. 0 when it is clear of all of them.
[[nodiscard]] f32 inside(const PhysicsWorld& world, const BladeResolver& sword, const BladePose& pose) {
    f32 depth = 0.0f;
    for (const Capsule& solid : sword.solids(pose)) {
        for (const RigidBody& body : world.bodies()) {
            const SegmentSeparation s = SpatialQuery::separationSegmentBody(body, solid.pointA, solid.pointB, solid.radius);
            if (s.valid) {
                depth = std::max(depth, -s.separation);
            }
        }
    }
    return depth;
}

// A fighter standing at the origin of a shaft: feet on the floor, 1.8 m tall,
// 0.35 m of radius, facing +Z. The shoulder is where the game puts it.
struct Shaft {
    PhysicsWorld world{};
    SwordFighter fighter{};
    SwordFrame   frame{};
    f32          dt{1.0f / 120.0f};
    std::vector<BodyHandle> walls;
    BodyHandle   dummy{};
    u32          struck{0};       // blows that landed on anything, since the start
    u32          struckDummy{0};  // of them, on the dummy
    u32          stops{0};        // cuts that ended on something
    u32          refused{0};
    u32          noRoom{0};      // of them, for want of room
    u32          withdrawn{0};   // attacks that ended because the sword left the hand
    u32          started{0};
    u32          strikesNotInHand{0}; // blows landed in a tick that ended with the sword not in the hand
    f32          worstInside{0.0f}; // of every pose drawn, at the start, the middle and the end of each tick

    explicit Shaft(f32 ceiling = 1.9f, f32 tick = 1.0f / 120.0f) : dt(tick) {
        const Vec3 eye{0.0f, 1.64f, 0.0f};
        frame.origin  = eye - Vec3{0.0f, 0.22f, 0.0f} + Vec3{0.20f, 0.0f, 0.0f} + Vec3{0.0f, 0.0f, 0.15f};
        frame.forward = {0.0f, 0.0f, 1.0f};
        frame.up      = {0.0f, 1.0f, 0.0f};
        frame.feet       = {0.0f, 0.0f, 0.0f};
        frame.bodyHeight = 1.8f;
        frame.bodyRadius = 0.35f;
        world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
        const auto wall = [&](const Vec3& half, const Vec3& at) {
            walls.push_back(world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), at));
        };
        // Four walls 6 cm thick, 0.40 m from the fighter's axis, and the ceiling.
        wall({0.03f, 1.5f, 0.46f}, {0.43f, 1.5f, 0.0f});
        wall({0.03f, 1.5f, 0.46f}, {-0.43f, 1.5f, 0.0f});
        wall({0.46f, 1.5f, 0.03f}, {0.0f, 1.5f, 0.43f});
        wall({0.46f, 1.5f, 0.03f}, {0.0f, 1.5f, -0.43f});
        wall({0.46f, 0.05f, 0.46f}, {0.0f, ceiling + 0.05f, 0.0f});
        // Somebody on the other side of the wall ahead: never to be struck through it.
        dummy = world.createBody(BodyType::Dynamic, Collider::makeBox({0.25f, 0.6f, 0.2f}), PhysicsMaterial::wood(), {0.2f, 1.2f, 1.25f});
        if (RigidBody* b = world.getBodyMut(dummy)) {
            b->gravityScale = 0.0f;
        }
        world.updateBroadphase();
    }

    void tick(const SwordInput& input = {}) {
        fighter.update(input, frame, world, QueryFilter{}, 1.0f, dt);
        const SwordEvents& e = fighter.events();
        started += e.attackStarted ? 1u : 0u;
        refused += e.commandRefused ? 1u : 0u;
        noRoom  += e.commandRefused && e.noRoom ? 1u : 0u;
        withdrawn += e.bladeWithdrawn ? 1u : 0u;
        stops   += e.bladeStopped ? 1u : 0u;
        for (const MeleeHit& hit : fighter.hits()) {
            ++struck;
            struckDummy += hit.body == dummy ? 1u : 0u;
        }
        strikesNotInHand += (!fighter.hits().empty() || e.bladeStopped) && !fighter.canStrike() ? 1u : 0u;
        world.stepFixed(dt);
        if (fighter.hasSolidPose()) {
            for (const f32 alpha : {0.0f, 0.5f, 1.0f}) {
                worstInside = std::max(worstInside, inside(world, fighter.solid(), fighter.renderPose(alpha)));
            }
        }
    }
    void run(f32 seconds, const SwordInput& input = {}) {
        const int ticks = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < ticks; ++i) {
            tick(input);
        }
    }
    void press(bool heavy) {
        SwordInput in{};
        in.lightPressed = !heavy;
        in.heavyPressed = heavy;
        tick(in);
    }
    // A block over the shoulder, outside the body's room (its nearest corner
    // is 0.357 m from the middle of the head): the sword held point down
    // beside the body no longer fits under it.
    void blockOverShoulder() {
        walls.push_back(world.createBody(BodyType::Static, Collider::makeBox({0.115f, 0.08f, 0.14f}), PhysicsMaterial::stone(), {0.285f, 1.82f, 0.26f}));
        world.updateBroadphase();
    }
    // A shelf right across the shaft, through where the body is.
    void shelfThroughTheBody() {
        walls.push_back(world.createBody(BodyType::Static, Collider::makeBox({0.46f, 0.05f, 0.46f}), PhysicsMaterial::stone(), {0.0f, 1.0f, 0.0f}));
        world.updateBroadphase();
    }
    // How far the sword at a pose leaves the body's own room, m (0: inside it).
    [[nodiscard]] f32 outsideBody(const BladePose& pose) const {
        const Vec3 a = frame.feet + frame.up * frame.bodyRadius;
        const Vec3 b = frame.feet + frame.up * (frame.bodyHeight - frame.bodyRadius);
        f32 out      = 0.0f;
        for (const Capsule& solid : fighter.solid().solids(pose)) {
            for (const Vec3& p : {solid.pointA, solid.pointB}) {
                const f32 t = std::clamp(Vec3::dot(p - a, b - a) / (b - a).lengthSquared(), 0.0f, 1.0f);
                out         = std::max(out, (p - (a + (b - a) * t)).length() + solid.radius - frame.bodyRadius);
            }
        }
        return out;
    }
    void open() { // the walls and the ceiling go
        for (const BodyHandle wall : walls) {
            world.removeBody(wall);
        }
        walls.clear();
        world.updateBroadphase();
    }
    [[nodiscard]] const BladeResolver& sword() const { return fighter.solid(); }
};

// What may be inside something of a pose that is drawn: the resolver's own
// skin is 4 mm, so a pose kept clear is clear by that much. Nothing.
constexpr f32 kNothing = 0.0005f;

// ---------------------------------------------------------------------------
void testClosetKeepsTheSwordInTheHand() {
    Shaft s;
    s.run(0.5f);
    const f32 depth = inside(s.world, s.sword(), s.sword().pose());
    report(std::format("closet (0.8 m shaft, ceiling 1.9 m): sword {} ({}), {:.1f} cm inside something; worst pose drawn {:.1f} cm; reported {:.1f} cm",
                       bladeStatusName(s.sword().status()), static_cast<int>(s.sword().status()), depth * 100.0f, s.worstInside * 100.0f,
                       s.sword().penetration() * 100.0f));
    AGI_EXPECT(s.fighter.hasSolidPose());
    AGI_EXPECT(s.sword().status() != BladeStatus::Obstructed);
    AGI_EXPECT(depth <= kNothing && s.worstInside <= kNothing);
    AGI_EXPECT(s.sword().penetration() == 0.0f);
    // In the hand: point down beside the body (stowed there, then leaning as far
    // towards where it rests as the walls let it), the hand no further back than it may go.
    AGI_EXPECT(s.sword().isClear() && s.sword().inHand() && s.fighter.canStrike());
    AGI_EXPECT(s.sword().pose().direction.y < -0.8f && s.sword().pose().grip >= -s.sword().tuning().maxDrawBack - 1.0e-5f);
    AGI_EXPECT((s.sword().pose().origin - s.frame.origin).length() < 1.0e-5f); // the shoulder is where it is
    // And it stays as it is: the same pose tick after tick, not a different one each time.
    const BladePose kept = s.sword().pose();
    s.run(0.5f);
    AGI_EXPECT((s.sword().pose().direction - kept.direction).length() < 1.0e-6f && s.sword().pose().grip == kept.grip);
}

// No pose in the hand: drawn back against the body, inside the body's room.
void testAtticWithdrawsTheSword() {
    Shaft s;
    s.blockOverShoulder();
    s.run(0.5f);
    const BladePose pose = s.sword().pose();
    report(std::format("attic (a block over the shoulder): sword {}; {:.1f} cm inside something; {:.1f} cm outside the body's own room; worst pose drawn {:.1f} cm",
                       bladeStatusName(s.sword().status()), inside(s.world, s.sword(), pose) * 100.0f, s.outsideBody(pose) * 100.0f,
                       s.worstInside * 100.0f));
    AGI_EXPECT(s.sword().status() == BladeStatus::Withdrawn);
    AGI_EXPECT(s.sword().isClear() && !s.sword().inHand() && !s.fighter.canStrike() && s.sword().penetration() == 0.0f);
    AGI_EXPECT(inside(s.world, s.sword(), pose) <= kNothing && s.worstInside <= kNothing);
    AGI_EXPECT(s.outsideBody(pose) <= 0.0f);
    AGI_EXPECT(!s.sword().contact().touching); // nothing is met by a sword that is not held out
    // Not a weapon: a command is refused at once, for want of room, and nothing is struck.
    for (int i = 0; i < 4; ++i) {
        s.press(i % 2 == 1);
        s.run(0.6f);
    }
    report(std::format("attic, four attacks asked for: {} begun, {} refused for want of room, {} blows landed", s.started, s.noRoom, s.struck));
    AGI_EXPECT(s.started == 0u && s.noRoom == 4u && s.struck == 0u && s.stops == 0u && s.strikesNotInHand == 0u);
}

// Something in the body's own room: nowhere. Kept, never called free.
void testCrushedIsNotAPose() {
    Shaft s;
    s.blockOverShoulder();
    s.shelfThroughTheBody();
    s.run(0.5f);
    report(std::format("crushed (a shelf through the body's room): sword {}; reported {:.1f} cm inside; measured {:.1f} cm",
                       bladeStatusName(s.sword().status()), s.sword().penetration() * 100.0f,
                       inside(s.world, s.sword(), s.sword().pose()) * 100.0f));
    AGI_EXPECT(s.sword().status() == BladeStatus::Obstructed);
    AGI_EXPECT(!s.sword().isClear() && !s.sword().inHand() && !s.fighter.canStrike());
    AGI_EXPECT(s.sword().penetration() > 0.01f);
    // What it says is what an independent measurement finds (the resolver's skin apart).
    AGI_EXPECT(std::fabs(s.sword().penetration() - inside(s.world, s.sword(), s.sword().pose())) < 0.006f);
    // Where it is kept is where it would be withdrawn to: against the body, not through a wall.
    AGI_EXPECT(s.outsideBody(s.sword().pose()) <= 0.0f);
    for (int i = 0; i < 4; ++i) {
        s.press(i % 2 == 1);
        s.run(0.6f);
    }
    AGI_EXPECT(s.started == 0u && s.noRoom == 4u && s.struck == 0u && s.stops == 0u && s.strikesNotInHand == 0u);

    // A wielder with no room of its own to offer (a fixture): the same, with
    // the least bad pose kept. Still not free, still no weapon.
    Shaft f;
    f.frame.bodyHeight = 0.0f;
    f.blockOverShoulder();
    f.run(0.5f);
    f.press(false);
    f.run(0.6f);
    AGI_EXPECT(f.sword().status() == BladeStatus::Obstructed && !f.sword().isClear() && f.sword().penetration() > 0.0f);
    AGI_EXPECT(f.started == 0u && f.noRoom == 1u && f.struck == 0u);
}

// A cut that is under way when the sword loses its room ends there, striking nothing.
void testACutEndsWhenTheSwordLeavesTheHand() {
    Shaft s;
    s.open(); // in the open first
    s.world.removeBody(s.dummy);
    s.run(0.2f);
    AGI_EXPECT(s.sword().status() == BladeStatus::Free);
    // As the game runs a fighter: the sword is settled after the wielder has
    // moved and the world has stepped, with the frame the wielder has then.
    s.fighter.setDeferredSettle(true);
    const auto step = [&](const SwordInput& input) {
        s.fighter.update(input, s.frame, s.world, QueryFilter{}, 1.0f, s.dt);
        s.withdrawn += s.fighter.events().bladeWithdrawn ? 1u : 0u;
        s.struck    += static_cast<u32>(s.fighter.hits().size());
        s.strikesNotInHand += !s.fighter.hits().empty() && !s.fighter.canStrike() ? 1u : 0u;
        s.world.stepFixed(s.dt);
    };
    const auto settle = [&] {
        s.fighter.settle(s.frame, s.world, QueryFilter{}, s.dt);
        for (const f32 alpha : {0.0f, 0.5f, 1.0f}) {
            s.worstInside = std::max(s.worstInside, inside(s.world, s.sword(), s.fighter.renderPose(alpha)));
        }
    };
    SwordInput heavy{};
    heavy.heavyPressed = true;
    step(heavy); // a heavy attack begins
    settle();
    for (int i = 0; i < 400 && s.fighter.phase() != SwordPhase::Active; ++i) {
        step({});
        settle();
    }
    AGI_EXPECT(s.fighter.phase() == SwordPhase::Active && s.fighter.canStrike());
    // In the middle of the cut, between the fighter's update and the settling
    // of its sword, the wielder is somewhere with no room for it (here the
    // place closes round it: walls, ceiling and the block over the shoulder).
    step({});
    const auto wall = [&](const Vec3& half, const Vec3& at) {
        s.walls.push_back(s.world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), at));
    };
    wall({0.03f, 1.5f, 0.46f}, {0.43f, 1.5f, 0.0f});
    wall({0.03f, 1.5f, 0.46f}, {-0.43f, 1.5f, 0.0f});
    wall({0.46f, 1.5f, 0.03f}, {0.0f, 1.5f, 0.43f});
    wall({0.46f, 1.5f, 0.03f}, {0.0f, 1.5f, -0.43f});
    wall({0.46f, 0.05f, 0.46f}, {0.0f, 1.95f, 0.0f});
    s.blockOverShoulder();
    const u32 struckBefore = s.struck;
    s.worstInside          = 0.0f;
    settle();
    AGI_EXPECT(s.sword().status() == BladeStatus::Withdrawn && s.fighter.phase() == SwordPhase::Active);
    for (int i = 0; i < 180; ++i) {
        step({});
        settle();
    }
    report(std::format("a heavy cut under way when the place closes: {} ended for want of room, {} blows after that, worst pose drawn {:.1f} cm inside, sword {}",
                       s.withdrawn, s.struck - struckBefore, s.worstInside * 100.0f, bladeStatusName(s.sword().status())));
    AGI_EXPECT(s.withdrawn == 1u && s.struck == struckBefore && s.strikesNotInHand == 0u);
    AGI_EXPECT(s.fighter.phase() == SwordPhase::Idle && s.sword().status() == BladeStatus::Withdrawn);
    AGI_EXPECT(s.worstInside <= kNothing);
}

// When there is room again the sword is in the hand again, and attacks are ordinary ones.
void testTheSwordComesBack() {
    for (const bool crushed : {false, true}) {
        Shaft s;
        s.blockOverShoulder();
        if (crushed) {
            s.shelfThroughTheBody();
        }
        s.run(0.5f);
        AGI_EXPECT(!s.fighter.canStrike());
        s.open();
        s.worstInside = 0.0f;
        s.tick();
        const BladeStatus after = s.sword().status();
        // In the hand the tick the walls go (from against the body it is placed
        // there: the two are not a sweep apart), and where it rests.
        AGI_EXPECT(bladeInHand(after) && s.fighter.canStrike());
        s.run(0.25f);
        report(std::format("{}: one tick after the walls go the sword is {}", crushed ? "crushed" : "withdrawn", bladeStatusName(after)));
        AGI_EXPECT(s.sword().status() == BladeStatus::Free && s.sword().isClear() && s.fighter.canStrike());
        AGI_EXPECT(inside(s.world, s.sword(), s.sword().pose()) <= kNothing);
        AGI_EXPECT((s.sword().pose().origin - s.frame.origin).length() < 1.0e-5f && s.worstInside <= kNothing);
        // The dummy that stood behind the wall is in reach now: a light attack strikes it, once.
        s.press(false);
        s.run(1.2f);
        report(std::format("{}: a light attack then: {} begun, {} on the dummy", crushed ? "crushed" : "withdrawn", s.started, s.struckDummy));
        AGI_EXPECT(s.started == 1u && s.struckDummy == 1u && s.refused == 0u);
    }
    // And an attack asked for a tick after the walls go is made: the way back does not hold the command.
    Shaft s;
    s.blockOverShoulder();
    s.run(0.5f);
    s.open();
    s.tick();
    s.press(false);
    s.run(1.2f);
    AGI_EXPECT(s.started == 1u && s.refused == 0u && s.struckDummy == 1u);
}

// From where the world left it in the hand (leaning in the closet), the sword
// goes back to where it rests as a movement of the arm: never more of a turn
// in a tick than the resolver's returnRate. It used to be made in one tick.
void testTheWayBackIsAMovement() {
    std::string line;
    for (const f32 rate : {60.0f, 120.0f, 240.0f}) {
        Shaft s(1.9f, 1.0f / rate);
        s.run(0.5f);
        const Vec3 leaning = s.sword().pose().direction;
        s.open();
        f32 fastest    = 0.0f;
        Vec3 direction = leaning;
        int arrived    = -1;
        for (int i = 0; i < static_cast<int>(rate); ++i) {
            s.tick();
            fastest   = std::max(fastest, std::acos(std::clamp(Vec3::dot(direction, s.sword().pose().direction), -1.0f, 1.0f)) / s.dt);
            direction = s.sword().pose().direction;
            arrived   = arrived < 0 && s.sword().status() == BladeStatus::Free ? i + 1 : arrived;
        }
        const f32 whole = std::acos(std::clamp(Vec3::dot(leaning, direction), -1.0f, 1.0f));
        line += std::format(" {:.0f} Hz: {:.0f} deg in {:.3f} s, {:.0f} deg/s at most;", rate, math::degrees(whole), static_cast<f32>(arrived) / rate,
                            math::degrees(fastest));
        AGI_EXPECT(whole > math::radians(60.0f)); // it was far from where it rests
        AGI_EXPECT(arrived > 2 && static_cast<f32>(arrived) / rate < 0.4f);
        AGI_EXPECT(fastest <= s.sword().tuning().returnRate * 1.02f);
        AGI_EXPECT(s.worstInside <= kNothing);
    }
    report("the way back from the closet to rest:" + line);
}

void testTheSameAtEveryTickRate() {
    std::string line;
    for (const f32 rate : {60.0f, 120.0f, 240.0f}) {
        Shaft closet(1.9f, 1.0f / rate);
        closet.run(0.5f);
        closet.press(true);
        closet.run(1.5f);
        Shaft attic(1.9f, 1.0f / rate);
        attic.blockOverShoulder();
        attic.run(0.5f);
        attic.press(true);
        attic.run(1.5f);
        line += std::format(" {:.0f} Hz: {} / {}, worst drawn {:.2f} / {:.2f} cm;", rate, bladeStatusName(closet.sword().status()),
                            bladeStatusName(attic.sword().status()), closet.worstInside * 100.0f, attic.worstInside * 100.0f);
        // (After its attack the closet's sword rests against what it met on the way back: in the hand, clear.)
        AGI_EXPECT(closet.sword().inHand() && closet.sword().isClear() && attic.sword().status() == BladeStatus::Withdrawn);
        AGI_EXPECT(closet.worstInside <= kNothing && attic.worstInside <= kNothing);
        AGI_EXPECT(closet.started == 1u && attic.started == 0u && attic.noRoom == 1u && attic.struck == 0u);
        AGI_EXPECT(closet.struckDummy == 0u && attic.struckDummy == 0u);
    }
    report("tick rates (closet / attic):" + line);
}

void testNothingIsStruckThroughAWall() {
    Shaft s;
    s.run(0.25f);
    for (int i = 0; i < 4; ++i) {
        s.press(i % 2 == 1);
        s.run(1.2f);
    }
    report(std::format("closet, two light and two heavy attacks: {} begun, {} refused, {} ended on something, {} blows landed, {} on who stands behind the wall; "
                       "worst pose drawn {:.1f} cm inside",
                       s.started, s.refused, s.stops, s.struck, s.struckDummy, s.worstInside * 100.0f));
    AGI_EXPECT(s.struckDummy == 0u);
    AGI_EXPECT(s.worstInside <= kNothing);
    // The sword is in the hand there (stowed): the attacks are made, and a blow lands on the wall.
    AGI_EXPECT(s.started == 4u && s.refused == 0u && s.struck >= 1u && s.strikesNotInHand == 0u);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report = g_report || std::strcmp(argv[i], "--report") == 0;
    }
    testClosetKeepsTheSwordInTheHand();
    testNothingIsStruckThroughAWall();
    testAtticWithdrawsTheSword();
    testCrushedIsNotAPose();
    testACutEndsWhenTheSwordLeavesTheHand();
    testTheSwordComesBack();
    testTheWayBackIsAMovement();
    testTheSameAtEveryTickRate();
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "blade recovery tests: OK\n";
    return 0;
}
