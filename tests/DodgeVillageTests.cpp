// v0.6.7D: the dodge as the game plays it, in the real village: what it
// costs, when it is refused, what it does to the sword (a windup, a cut and
// the guard are broken off; an attack asked for during it leaves from its
// last stride), the press that waits, and the walls of the village.
// Ticked as the executable ticks: ArcanaGame::tick, CharacterController::update,
// PhysicsWorld::stepFixed, ArcanaGame::lateTick.
#include "VillageYardHarness.hpp"

namespace {

using combat::AttackKind;
using combat::SwordPhase;
using rpg::Resource;

// Where the bench of progression stands: open ground, the stations to the east.
constexpr Vec3 kOpen{57.6f, 2.45f, 0.0f};

// Of eight directions across up, the one with the longest free way (up to 5 m).
Vec3 openDirection(const Yard& yard) {
    Vec3 best{};
    f32 longest = -1.0f;
    for (int i = 0; i < 8; ++i) {
        const f32 a = static_cast<f32>(i) * math::kPi * 0.25f;
        const Vec3 d{std::sin(a), 0.0f, std::cos(a)};
        Capsule lifted = yard.character->capsule(); // off the ground it stands on
        lifted.pointA += yard.character->up() * 0.08f;
        lifted.pointB += yard.character->up() * 0.08f;
        const ShapeCastHit hit = yard.world.capsuleCast(lifted, d, 5.0f, yard.character->queryFilter(kQueryStatic));
        const f32 free = hit.hit ? hit.distance : 5.0f;
        if (free > longest) {
            longest = free;
            best    = d;
        }
    }
    AGI_EXPECT(longest >= 3.6f);
    return best;
}

PlayerCommands dodgeTo(const Vec3& direction, const PlayerCommands& held = {}) {
    PlayerCommands c  = held;
    c.dodge           = true;
    c.dodgeDirection  = direction;
    return c;
}

f32 stamina(const Yard& yard) { return yard.game.rpg().resource(yard.game.player(), Resource::Stamina); }

void testCostAndRefusal() {
    Yard yard;
    yard.stand(kOpen);
    yard.rest();
    yard.run(0.3f);
    const Vec3 way   = openDirection(yard);
    const Vec3 from  = yard.character->position();
    const f32 before = stamina(yard);
    yard.tick(dodgeTo(way));
    AGI_EXPECT(yard.game.dodges() == 1u && yard.character->isDodging());
    const f32 paid = before - stamina(yard);
    AGI_EXPECT(paid > 14.5f && paid <= 15.0f + 1.0e-3f); // 15, less what came back in the tick
    yard.run(0.4f);
    const Vec3 moved = yard.character->position() - from;
    AGI_EXPECT(Vec3::dot(moved, way) > 2.8f);
    AGI_EXPECT(yard.character->fits(yard.character->position(), yard.character->height()));
    report(std::format("village: dodge paid {:.2f} stamina, went {:.2f} m", paid, Vec3::dot(moved, way)));

    // No stamina: refused at once, said, and not remembered.
    yard.press(&PlayerCommands::benchDrain);
    yard.tick(dodgeTo(way));
    AGI_EXPECT(yard.game.dodges() == 1u && !yard.character->isDodging());
    AGI_EXPECT(yard.game.refusalAge(Resource::Stamina) <= yard.dt + 1.0e-6f);
    yard.rest();
    yard.run(0.3f);
    AGI_EXPECT(yard.game.dodges() == 1u); // the refused press did not come back with the stamina
}

void testSword() {
    Yard yard;
    yard.stand(kOpen);
    yard.rest();
    yard.run(0.3f);
    const Vec3 way = openDirection(yard);
    yard.look(way * -1.0f);

    // A heavy attack in its windup is broken off: it never strikes.
    yard.press(&PlayerCommands::heavyAttack);
    yard.run(0.1f);
    AGI_EXPECT(yard.game.fighter().phase() == SwordPhase::Windup);
    yard.tick(dodgeTo(way));
    AGI_EXPECT(yard.game.fighter().phase() == SwordPhase::Recovery);
    bool struck = false;
    for (int i = 0; i < 80; ++i) {
        yard.tick();
        struck |= yard.game.fighter().events().activeStarted;
    }
    AGI_EXPECT(!struck);
    yard.rest();
    yard.run(0.5f);

    // An attack asked for early in a dodge waits for its last stride, and is not lost.
    yard.tick(dodgeTo(way * -1.0f));
    yard.run(0.05f);
    yard.press(&PlayerCommands::lightAttack);
    AGI_EXPECT(yard.game.heldAttack() == AttackKind::Light && yard.game.fighter().phase() != SwordPhase::Windup);
    f32 startedAt  = -1.0f;
    bool dodgingThen = false;
    for (int i = 0; i < 60 && startedAt < 0.0f; ++i) {
        const f32 into = yard.character->dodgeTime();
        const bool was = yard.character->isDodging();
        yard.tick();
        if (yard.game.fighter().events().attackStarted) {
            startedAt   = into;
            dodgingThen = was;
        }
    }
    AGI_EXPECT(dodgingThen && startedAt >= yard.game.config().rules.dodgeAttackAfter - 1.0e-4f);
    AGI_EXPECT(yard.game.heldAttack() == AttackKind::None);
    report(std::format("village: light attack held during the dodge began {:.3f} s into it", startedAt));
    yard.rest();
    yard.run(0.8f);

    // The guard drops for the dodge and comes back after it while still held.
    PlayerCommands guard{};
    guard.guardHeld = true;
    yard.run(0.2f, guard);
    AGI_EXPECT(yard.game.fighter().isGuarding());
    yard.tick(dodgeTo(way, guard));
    AGI_EXPECT(!yard.game.fighter().isGuarding());
    bool guardedDuring = false;
    while (yard.character->isDodging()) {
        yard.tick(guard);
        guardedDuring |= yard.game.fighter().isGuarding() && yard.character->isDodging() &&
                         yard.character->dodgeTime() < yard.game.config().rules.dodgeAttackAfter;
    }
    AGI_EXPECT(!guardedDuring);
    yard.run(0.15f, guard);
    AGI_EXPECT(yard.game.fighter().isGuarding());
}

// One press during a dodge, before its chain point, begins the next one there.
void testBuffer() {
    Yard yard;
    yard.stand(kOpen);
    yard.rest();
    yard.run(0.3f);
    const Vec3 way = openDirection(yard);
    yard.tick(dodgeTo(way));
    yard.run(0.1f);
    yard.tick(dodgeTo(way * -1.0f));
    AGI_EXPECT(yard.game.dodges() == 1u);
    yard.run(0.3f);
    AGI_EXPECT(yard.game.dodges() == 2u);
    yard.run(0.5f);
}

// Sideways into the walls of a narrow lane of the village: never inside one.
void testVillageWalls() {
    Yard yard;
    yard.stand(kInTheLane);
    yard.rest();
    yard.run(0.3f);
    f32 deepest = 0.0f;
    for (const Vec3 d : {Vec3{1.0f, 0.0f, 0.0f}, Vec3{-1.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 1.0f}.normalized(), Vec3{-1.0f, 0.0f, -1.0f}.normalized()}) {
        yard.rest();
        yard.tick(dodgeTo(d));
        for (int i = 0; i < 70; ++i) {
            yard.tick();
            AGI_EXPECT(!yard.character->events().crushed);
            const bool fits = yard.character->fits(yard.character->position(), yard.character->height());
            deepest = std::max(deepest, fits ? 0.0f : 1.0f);
        }
    }
    AGI_EXPECT(deepest == 0.0f);
    AGI_EXPECT(yard.game.dodges() == 4u);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) g_report = true;
    }
    testCostAndRefusal();
    testSword();
    testBuffer();
    testVillageWalls();
    if (g_failures == 0) {
        std::cout << "agi_dodge_village_tests: all passed\n";
        return 0;
    }
    std::cerr << "agi_dodge_village_tests: " << g_failures << " failure(s)\n";
    return 1;
}
