// v0.6.7C — gravitational reorientation as the game plays it, without a window.
//
// The same ArcanaGame the executable runs (VillageYardHarness.hpp), given the
// commands a player gives. A small court of the test's own stands far from
// the village (a floor, four walls, no roof), so nothing of the scene is in
// the way of a line of sight.
//
//   known        the bench character knows it; the menu's entry asks what the cast asks
//   cast         paid once, a manifestation, the player on the wall it aimed at
//   sustain      mana per second while it lasts, none after
//   end          by the player (on a wall), by its time, by its mana, by defeat-like reset
//   again        cast towards another wall from the first: paid again, still one
//   refused      nothing in the crosshair, the ground it already has, no mana:
//                nothing happens and nothing is paid
//   antimagic    nullifier and absorber raised in guard end it (the absorber
//                takes its energy); a plain blade and the reflector do not
//   field        a regional field cast by the player under the reorientation,
//                and what is left when each ends
//   combat       attacks begun during the fall and the turn are made
//   tab          the historical Tab does not reach it, and leaves it
//   rates        the same cast at 60, 120 and 240 ticks per second
//
// `--report` prints the measurements.

#include "VillageYardHarness.hpp"

namespace {

using rpg::Resource;

const Vec3 kCourt{220.0f, 60.0f, 220.0f}; // the middle of the court's floor

// The court: 12 x 12 m of floor, walls 6 m high on its four sides.
struct Court {
    Yard y;
    explicit Court(f32 dt = kDt) {
        y.dt = dt;
        const auto box = [&](const Vec3& half, const Vec3& at) {
            y.world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), kCourt + at);
        };
        box({7.0f, 0.5f, 7.0f}, {0.0f, -0.5f, 0.0f});
        box({0.5f, 3.0f, 7.0f}, {6.5f, 3.0f, 0.0f});
        box({0.5f, 3.0f, 7.0f}, {-6.5f, 3.0f, 0.0f});
        box({7.0f, 3.0f, 0.5f}, {0.0f, 3.0f, 6.5f});
        box({7.0f, 3.0f, 0.5f}, {0.0f, 3.0f, -6.5f});
        y.stand(kCourt + Vec3{0.0f, 0.02f, 0.0f});
        y.run(0.5f);
        choose();
        y.rest();
    }
    void choose() {
        PlayerCommands c{};
        c.selectAbility = static_cast<i32>(Ability::Reorientation);
        y.tick(c);
    }
    [[nodiscard]] f32 mana() const { return y.game.rpg().resource(y.game.player(), Resource::Mana); }
    [[nodiscard]] Vec3 local() const { return y.character->position() - kCourt; }
    void cast() { y.press(&PlayerCommands::cast); }
    // Until the player stands, aligned (true), or `seconds` pass (false).
    bool untilStanding(f32 seconds, const PlayerCommands& held = {}) {
        const int ticks = static_cast<int>(std::lround(seconds / y.dt));
        for (int i = 0; i < ticks; ++i) {
            y.tick(held);
            if (y.character->isGrounded() && y.character->isAlignedToGravity()) return true;
        }
        return false;
    }
    [[nodiscard]] bool upright() const {
        const Vec3 up = y.character->up();
        return up.x == 0.0f && up.y == 1.0f && up.z == 0.0f;
    }
};

// ---------------------------------------------------------------------------
void testKnownAndPriced() {
    Court c;
    const CombatRules& rules = c.y.game.config().rules;
    const AbilityEntry entry = c.y.game.abilityEntry(Ability::Reorientation);
    AGI_EXPECT(c.y.game.ability() == Ability::Reorientation);
    AGI_EXPECT(entry.known && entry.usable() && entry.affordable && entry.category == AbilityCategory::Motion);
    AGI_EXPECT(entry.skill == skill::Gravity && entry.knowledge == knowledge::Reorientation);
    AGI_EXPECT(near(entry.cost, c.y.game.abilityEntry(Ability::Reorientation).cost, 1.0e-5f) && entry.cost > 0.0f && entry.cost <= rules.reorientMana);
    AGI_EXPECT(c.y.game.abilityDuration(Ability::Reorientation) >= c.y.game.config().reorientDuration);
    AGI_EXPECT(c.y.game.abilityReach(Ability::Reorientation) == c.y.game.config().reorientReach);
    AGI_EXPECT(!c.y.game.isReoriented() && c.y.active(ManifestationKind::GravityShift) == 0u);
    // The historical Tab goes round the eleven older techniques: it does not reach this one, and leaves it.
    for (u32 i = 0; i < kAbilityTotal + 2u; ++i) {
        c.y.press(&PlayerCommands::nextAbility);
        AGI_EXPECT(c.y.game.ability() != Ability::Reorientation);
    }
    report(std::format("reorientation: {:.1f} mana to cast, {:.2f} mana/s to keep, up to {:.0f} s, reach {:.0f} m", entry.cost,
                       c.y.game.reorientManaPerSecond(), c.y.game.abilityDuration(Ability::Reorientation), c.y.game.abilityReach(Ability::Reorientation)));
}

void testCastSustainEnd() {
    Court c;
    const f32 cost   = c.y.game.abilityEntry(Ability::Reorientation).cost;
    const f32 before = c.mana();
    c.y.look({1.0f, 0.0f, 0.0f}); // the east wall, 6 m away
    c.cast();
    AGI_EXPECT(c.y.game.isReoriented() && c.y.active(ManifestationKind::GravityShift) == 1u);
    AGI_EXPECT(near(before - c.mana(), cost, 0.1f)); // paid once (and a tick of keeping it)
    AGI_EXPECT(c.y.character->hasPersonalGravity() && !c.y.character->isGrounded());
    const Manifestation* shift = c.y.game.arcana().get(c.y.game.reorientation());
    AGI_EXPECT(shift != nullptr && shift->owner == c.y.game.playerCaster() && near(shift->origin.x - kCourt.x, 6.0f, 0.01f));
    AGI_EXPECT(c.untilStanding(3.0f));
    AGI_EXPECT(near(c.local().x, 6.0f, 0.01f) && c.y.character->up().x < -0.9999f);

    // Keeping it: mana per second, as the game says it costs (recovery is the bearer's own and goes on).
    const f32 perSecond = c.y.game.reorientManaPerSecond();
    AGI_EXPECT(perSecond > 0.0f);
    Court idle; // the same character doing nothing, for what recovery alone gives
    const f32 idleStart = idle.mana();
    const f32 start     = c.mana();
    // Both from the same level of mana, so recovery is the same in both.
    AGI_EXPECT(near(start, idleStart - cost, 3.0f));
    c.y.run(2.0f);
    const f32 kept = start - c.mana();
    report(std::format("cast: {:.1f} mana; kept 2 s on the wall: {:.2f} mana net of recovery ({:.2f} mana/s asked)", cost, kept, perSecond));
    AGI_EXPECT(kept < perSecond * 2.0f + 0.05f); // never more than it says
    AGI_EXPECT(c.y.game.isReoriented());

    // Walks and jumps there; then ends it, on the wall, mid-stride.
    CharacterInput walk{};
    walk.move = {0.0f, 0.0f, 1.0f};
    c.y.run(0.4f, {}, walk);
    AGI_EXPECT(c.y.character->isGrounded() && c.y.character->velocity().length() > 4.0f);
    const Vec3 at       = c.y.character->position();
    const Vec3 velocity = c.y.character->velocity();
    PlayerCommands end{};
    end.endEffect = true;
    c.y.tick(end, walk);
    AGI_EXPECT(!c.y.game.isReoriented() && !c.y.character->hasPersonalGravity());
    AGI_EXPECT((c.y.character->position() - at).length() < velocity.length() * c.y.dt + 0.09f); // not put anywhere
    AGI_EXPECT((c.y.character->velocity() - velocity).length() < 0.6f);                        // nor stopped
    AGI_EXPECT(c.untilStanding(4.0f) && c.upright() && near(c.local().y, 0.0f, 0.01f));
    // Ending it again says there is none, and costs nothing.
    const f32 after = c.mana();
    c.y.tick(end);
    AGI_EXPECT(c.mana() >= after);
}

void testAgainAndTime() {
    Court c;
    const f32 cost = c.y.game.abilityEntry(Ability::Reorientation).cost;
    c.y.look({1.0f, 0.0f, 0.0f});
    c.cast();
    AGI_EXPECT(c.untilStanding(3.0f));
    const u32 serial = c.y.game.arcana().get(c.y.game.reorientation())->serial;
    // From the east wall, the north one: paid again, the first replaced.
    const f32 before = c.mana();
    c.y.look({0.0f, 0.0f, 1.0f});
    c.cast();
    AGI_EXPECT(c.y.active(ManifestationKind::GravityShift) == 1u && c.y.game.arcana().get(c.y.game.reorientation())->serial != serial);
    AGI_EXPECT(near(before - c.mana(), cost, 0.1f));
    AGI_EXPECT(c.untilStanding(4.0f) && near(c.local().z, 6.0f, 0.01f));

    // Its time: three seconds here.
    Court t;
    t.y.game.config().reorientDuration = 3.0f;
    const f32 duration = t.y.game.abilityDuration(Ability::Reorientation);
    t.y.look({-1.0f, 0.0f, 0.0f});
    t.cast();
    t.y.run(duration - 0.1f);
    AGI_EXPECT(t.y.game.isReoriented());
    t.y.run(0.2f);
    AGI_EXPECT(!t.y.game.isReoriented());
    AGI_EXPECT(t.untilStanding(4.0f) && t.upright());

    // Its mana: kept at a price the reserve cannot pay for long, it gives way.
    Court m;
    m.y.game.config().rules.reorientManaPerSecond = 60.0f;
    m.y.look({1.0f, 0.0f, 0.0f});
    m.cast();
    AGI_EXPECT(m.y.game.isReoriented());
    m.y.run(4.0f);
    AGI_EXPECT(!m.y.game.isReoriented() && m.y.game.refusalAge(Resource::Mana) < 4.0f);
    AGI_EXPECT(m.untilStanding(4.0f) && m.upright());

    // A reset of the experiments ends it like everything else.
    Court r;
    r.y.look({0.0f, 0.0f, -1.0f});
    r.cast();
    AGI_EXPECT(r.untilStanding(3.0f));
    r.y.press(&PlayerCommands::resetExperiment);
    r.y.tick();
    AGI_EXPECT(!r.y.game.isReoriented() && !r.y.character->hasPersonalGravity());
    AGI_EXPECT(r.untilStanding(4.0f) && r.upright());
}

void testRefused() {
    Court c;
    const auto unchanged = [&](const char* what, f32 before) {
        const bool ok = !c.y.game.isReoriented() && !c.y.character->hasPersonalGravity() && c.y.character->isGrounded() && c.mana() >= before - 1.0e-3f;
        check(ok, what, __FILE__, __LINE__);
    };
    // The open sky: nothing within reach.
    f32 before = c.mana();
    c.y.look({0.0f, 1.0f, 0.0f});
    c.cast();
    unchanged("nothing under the crosshair", before);
    // The floor it stands on is already its ground.
    before = c.mana();
    c.y.look({0.0f, -1.0f, 0.0f});
    c.cast();
    unchanged("the ground it already has", before);
    // Too far: the wall is 6 m away, the reach is cut to 3.
    c.y.game.config().reorientReach = 3.0f;
    before = c.mana();
    c.y.look({1.0f, 0.0f, 0.0f});
    c.cast();
    unchanged("out of reach", before);
    c.y.game.config().reorientReach = 40.0f;
    // A thing that moves is not a surface to fall to: the line goes through it to the wall behind.
    const BodyHandle crate = c.y.world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.9f, 0.5f}), PhysicsMaterial::wood(),
                                                  kCourt + Vec3{2.0f, 0.91f, 0.0f});
    c.y.run(0.5f);
    c.cast();
    AGI_EXPECT(c.y.game.isReoriented());
    AGI_EXPECT(near(c.y.game.arcana().get(c.y.game.reorientation())->origin.x - kCourt.x, 6.0f, 0.01f));
    PlayerCommands end{};
    end.endEffect = true;
    c.y.tick(end);
    c.y.world.removeBody(crate);
    AGI_EXPECT(c.untilStanding(4.0f));
    // No mana: refused in the tick it is asked, said, and nothing paid.
    c.y.press(&PlayerCommands::benchDrain);
    before = c.mana();
    AGI_EXPECT(before < c.y.game.abilityEntry(Ability::Reorientation).cost);
    c.cast();
    unchanged("no mana", before);
    AGI_EXPECT(c.y.game.refusalAge(Resource::Mana) < 0.1f);
    // A technique the character does not know is not cast, whatever is asked.
    c.y.press(&PlayerCommands::benchNextProfile); // the novice: telekinesis and nothing else
    AGI_EXPECT(!c.y.game.abilityEntry(Ability::Reorientation).known);
    c.choose();
    AGI_EXPECT(c.y.game.ability() != Ability::Reorientation);
    c.y.rest();
    c.cast();
    AGI_EXPECT(!c.y.game.isReoriented());
}

void testAntimagic() {
    struct Case {
        Sword       sword;
        bool        ends;
        const char* name;
    };
    const Case cases[] = {{Sword::Nullifier, true, "nullifier"}, {Sword::Absorber, true, "absorber"},
                          {Sword::Reflector, false, "reflector"}, {Sword::Steel, false, "steel"}};
    for (const Case& k : cases) {
        Court c;
        c.y.game.giveBenchKit();
        AGI_EXPECT(c.y.game.equipSword(k.sword));
        c.y.look({1.0f, 0.0f, 0.0f});
        c.cast();
        AGI_EXPECT(c.untilStanding(3.0f));
        const f32 charge = c.y.game.charge();
        PlayerCommands guard{};
        guard.guardHeld = true;
        c.y.run(0.6f, guard); // the guard takes a moment to be up
        check(c.y.game.isReoriented() == !k.ends, k.name, __FILE__, __LINE__);
        if (k.sword == Sword::Absorber) {
            check(near(c.y.game.charge() - charge, c.y.game.arcana().config().shiftEnergy, 0.5f), k.name, __FILE__, __LINE__);
        } else {
            check(c.y.game.charge() == charge, k.name, __FILE__, __LINE__);
        }
        if (k.ends) {
            check(c.untilStanding(4.0f) && c.upright(), k.name, __FILE__, __LINE__);
        } else {
            c.y.run(0.5f);
            check(c.y.character->isGrounded() && near(c.local().x, 6.0f, 0.01f), k.name, __FILE__, __LINE__);
        }
    }
    // An absorber that is full leaves it where it is.
    Court c;
    c.y.game.giveBenchKit();
    AGI_EXPECT(c.y.game.equipSword(Sword::Absorber));
    c.y.game.config().absorberCapacity = c.y.game.arcana().config().shiftEnergy - 5.0f;
    c.y.look({1.0f, 0.0f, 0.0f});
    c.cast();
    AGI_EXPECT(c.untilStanding(3.0f));
    PlayerCommands guard{};
    guard.guardHeld = true;
    c.y.run(0.6f, guard);
    AGI_EXPECT(c.y.game.isReoriented() && c.y.game.charge() == 0.0f);
}

// The player's own field under the player's own reorientation.
void testWithAField() {
    Court c;
    // An inverted field over the court, by the game's own magic.
    PlayerCommands pick{};
    pick.selectAbility = static_cast<i32>(Ability::GravityField);
    c.y.tick(pick);
    c.y.select(FieldVariant::Inverted);
    c.y.look({0.0f, -1.0f, 0.2f});
    c.y.press(&PlayerCommands::cast);
    AGI_EXPECT(c.y.active(ManifestationKind::GravityField) == 1u);
    c.y.run(0.5f);
    AGI_EXPECT(!c.y.character->isGrounded() && c.y.character->velocity().y > 0.0f); // it is being lifted
    // The reorientation from inside it: to the east wall, whatever the field says.
    c.choose();
    c.y.look({1.0f, 0.0f, 0.0f});
    c.cast();
    AGI_EXPECT(c.y.game.isReoriented() && c.y.active(ManifestationKind::GravityField) == 1u); // both live
    AGI_EXPECT(c.untilStanding(4.0f) && near(c.local().x, 6.0f, 0.01f));
    // Ended: what is left is the field, if the player is still in it, or the world.
    PlayerCommands end{};
    end.endEffect = true;
    c.y.tick(end);
    AGI_EXPECT(!c.y.game.isReoriented() && c.y.active(ManifestationKind::GravityField) == 1u);
    c.y.tick();
    AGI_EXPECT(!c.y.character->hasPersonalGravity());
    // Ending the reorientation did not end the field (R acts on the selected technique).
    pick.selectAbility = static_cast<i32>(Ability::GravityField);
    c.y.tick(pick);
    c.y.tick(end);
    AGI_EXPECT(c.y.active(ManifestationKind::GravityField) == 0u);
    AGI_EXPECT(c.untilStanding(6.0f) && c.upright());
}

// Attacks asked for during the fall and the turn are made: the spell takes nothing from the hands.
void testCombatDuringTheTurn() {
    Court c;
    c.y.look({1.0f, 0.0f, 0.0f});
    c.cast();
    const combat::SwordFighter& sword = c.y.game.fighter();
    AGI_EXPECT(sword.phase() == combat::SwordPhase::Idle);
    c.y.run(0.1f);
    AGI_EXPECT(!c.y.character->isAlignedToGravity()); // turning
    const f32 stamina = c.y.game.rpg().resource(c.y.game.player(), Resource::Stamina);
    c.y.press(&PlayerCommands::lightAttack);
    c.y.run(0.05f);
    AGI_EXPECT(sword.phase() != combat::SwordPhase::Idle);
    AGI_EXPECT(c.y.game.rpg().resource(c.y.game.player(), Resource::Stamina) < stamina);
    AGI_EXPECT(c.untilStanding(4.0f));
    c.y.run(1.0f);
    AGI_EXPECT(sword.phase() == combat::SwordPhase::Idle && c.y.game.isReoriented());
    // And a jump from the wall, with the spell still up.
    PlayerCommands none{};
    CharacterInput jump{};
    jump.jumpPressed = true;
    jump.jumpHeld    = true;
    c.y.tick(none, jump);
    AGI_EXPECT(c.y.character->events().jumped && c.y.character->velocity().x < -3.0f);
    AGI_EXPECT(c.untilStanding(3.0f) && near(c.local().x, 6.0f, 0.01f));
}

void testTickRates() {
    f32 paid[3]{};
    f32 stood[3]{};
    const f32 rates[] = {60.0f, 120.0f, 240.0f};
    for (int k = 0; k < 3; ++k) {
        Court c(1.0f / rates[k]);
        const f32 before = c.mana();
        c.y.look({1.0f, 0.0f, 0.0f});
        c.cast();
        paid[k] = before - c.mana();
        AGI_EXPECT(c.y.game.isReoriented());
        for (int i = 0; i < 2000; ++i) {
            c.y.tick();
            if (c.y.character->isGrounded() && c.y.character->isAlignedToGravity()) {
                stood[k] = static_cast<f32>(i + 1) * c.y.dt;
                break;
            }
        }
        AGI_EXPECT(stood[k] > 0.0f && near(c.local().x, 6.0f, 0.01f));
    }
    AGI_EXPECT(near(paid[0], paid[1], 0.1f) && near(paid[2], paid[1], 0.1f));
    AGI_EXPECT(near(stood[0], stood[1], 0.04f) && near(stood[2], stood[1], 0.04f));
    report(std::format("60 / 120 / 240 Hz: paid {:.2f} / {:.2f} / {:.2f} mana, standing on the wall at {:.3f} / {:.3f} / {:.3f} s", paid[0], paid[1],
                       paid[2], stood[0], stood[1], stood[2]));
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) g_report |= std::strcmp(argv[i], "--report") == 0;
    testKnownAndPriced();
    testCastSustainEnd();
    testAgainAndTime();
    testRefused();
    testAntimagic();
    testWithAField();
    testCombatDuringTheTurn();
    testTickRates();
    if (g_failures != 0) {
        std::cerr << g_failures << " reorientation village test failure(s)\n";
        return 1;
    }
    std::cout << "All reorientation village tests passed.\n";
    return 0;
}
