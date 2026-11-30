// v0.6.1 — the RPG core played in the real village, without a window.
//
// The same ArcanaGame the executable runs, on `nordic_village.scene`, given
// the commands a player would give (VillageYardHarness.hpp). What is read
// back is the state of the combatants: these are the rules as they reach the
// player, not the formulas (agi_rpg_core_tests has those).
//
//   yard         the fixtures as combatants; one number per actor
//   melee        damage on a target, stamina paid when the attack begins, the
//                same at 30 to 240 Hz; refusal at once and at the remembered
//                command's turn; one blow on a combatant of two bodies
//   targets      armoured, warded, vulnerable, immune; the nullifying sword
//                on the ward
//   hostile      an emitter hurts the player; guarding, guarding the wrong
//                way, guarding with no stamina
//   reflect      a reflected cut is the reflector's hit and still the
//                emitter's cut; the emitter is defeated by its own magic
//   saturation   with Arcana's event list full in every tick: same charge,
//                same damage, one death
//   mana         cost per cast, refusals that change nothing, the cut paid
//                when it leaves the blade
//   telekinesis  sustained cost by effort, the hold ending when mana does
//   enhancement  one modifier system: manifestation and effects end together
//   impacts      a thrown crate hurts by its mass; resting, pressing and being
//                walked into do not; the throw is attributed
//   fall         a long fall hurts once, a jump does not
//   defeat       what ends with the caster and what does not; no orders, no
//                recovery; reset; reload
//   sprint       running drains stamina and stops at zero
//   idle         ticks with nothing going on allocate nothing
//
// `--report` prints the measurements. `--bench` times an idle tick instead of
// running the tests.

#include "VillageYardHarness.hpp"

#include <chrono>

namespace {

using rpg::CombatantHandle;
using rpg::DamageCause;
using rpg::DamageStatus;
using rpg::DamageType;
using rpg::Resource;
using rpg::Stat;

constexpr Vec3 kNearTheEmitter{43.2f, 2.45f, -26.0f}; // 4 m in front of the first emitter
constexpr u32  kNobody = 9999u;                        // a caster number no actor has

[[nodiscard]] const rpg::Combatant& player(const Yard& y) { return *y.game.rpg().get(y.game.player()); }
[[nodiscard]] f32 vital(const Yard& y, Resource r) { return y.game.rpg().resource(y.game.player(), r); }
[[nodiscard]] const rpg::Combatant& fixture(const Yard& y, std::string_view name) {
    return *y.game.rpg().get(y.target(name)->combatant);
}
[[nodiscard]] f32 healthOf(const Yard& y, std::string_view name) { return fixture(y, name).resource(Resource::Health); }

// In front of a target stone, looking at it (the stones face south).
void standBefore(Yard& y, std::string_view name, f32 distance = 1.65f) {
    const Vec3 at = y.body(name).position;
    y.stand({at.x, 2.45f, at.z - distance});
    y.lookAt(at + Vec3{0.0f, 0.4f, 0.0f});
}

// Brings a resource of the player to `value` (the state a scenario starts from).
void setVital(Yard& y, Resource r, f32 value) {
    rpg::RpgWorld& world = y.game.rpg();
    world.restore(y.game.player(), r, 1.0e9f);
    world.drain(y.game.player(), r, std::max(world.resource(y.game.player(), r) - value, 0.0f));
}

[[nodiscard]] const Emitter& openEmitter(const Yard& y) {
    for (const Emitter& e : y.game.emitters()) {
        if (!e.sealed) return e;
    }
    return y.game.emitters()[0];
}

// Until the emitter has fired once more and that cut is gone (it landed, was
// parried, absorbed, or was sent back and landed there).
bool takeShot(Yard& y, const Emitter& emitter, const PlayerCommands& held = {}) {
    const u32 before = emitter.fired;
    for (int i = 0; i < 720 && emitter.fired == before; ++i) y.tick(held);
    for (int i = 0; i < 720 && y.active(ManifestationKind::EnergySlash) > 0u; ++i) y.tick(held);
    return emitter.fired == before + 1u;
}

// Fills Arcana's event list and leaves it full: every event of the next tick
// is dropped.
void saturateEvents(Yard& y) {
    ArcanaWorld& arcana = y.game.arcana();
    for (int i = 0; i < 300; ++i) {
        arcana.castEnhancement(kNobody, EnhancementDesc{}); // replaces the last one: two events each
    }
    arcana.endAll(kNobody, ManifestationKind::Enhancement, EndReason::Released);
}

// ---------------------------------------------------------------------------
void testYardOfCombatants() {
    Yard y;
    y.run(0.1f); // the character's first update makes its proxies; the game finds them in the tick after
    const rpg::RpgWorld& world = y.game.rpg();
    const CombatRules& rules   = y.game.config().rules;

    // The five stones are what their names say; the stool is a plain object.
    AGI_EXPECT(y.target("arcana_target_1")->profile == TargetProfile::Armoured && y.target("arcana_target_2")->profile == TargetProfile::Common &&
               y.target("arcana_target_3")->profile == TargetProfile::Warded && y.target("arcana_target_4")->profile == TargetProfile::Vulnerable &&
               y.target("arcana_target_5")->profile == TargetProfile::Immune);
    AGI_EXPECT(y.target("arcana_target_stool")->profile == TargetProfile::Plain && y.target("arcana_target_stool")->combatant.isNull());
    for (const char* name : {"arcana_target_1", "arcana_target_2", "arcana_target_3", "arcana_target_4", "arcana_target_5"}) {
        const rpg::Combatant& c = fixture(y, name);
        AGI_EXPECT(c.alive && c.resource(Resource::Health) == 100.0f && c.stat(Stat::HealthRegen) == 0.0f);
        AGI_EXPECT(world.combatantOfBody(y.find(name)) == y.target(name)->combatant && y.body(name).reportImpacts);
    }
    AGI_EXPECT(fixture(y, "arcana_target_1").stat(Stat::Armor) == rules.armouredTargetArmor);
    AGI_EXPECT(fixture(y, "arcana_target_3").stat(Stat::ResistArcane) == rules.wardedTargetResistance);
    AGI_EXPECT(fixture(y, "arcana_target_4").stat(Stat::ResistSlashing) == -rules.vulnerableTargetWeakness);
    AGI_EXPECT((fixture(y, "arcana_target_5").immunities & rpg::immunityBit(DamageType::Arcane)) != 0u);
    AGI_EXPECT(world.combatantOfBody(y.find("arcana_target_stool")).isNull() && world.combatantOfBody(y.find("arcana_light_crate_1")).isNull());

    // One number per actor, the one it casts under; nobody shares one.
    const rpg::Combatant& p = player(y);
    AGI_EXPECT(p.alive && p.resource(Resource::Health) == 100.0f && p.resource(Resource::Mana) == 100.0f && p.resource(Resource::Stamina) == 100.0f);
    AGI_EXPECT(y.game.playerCaster() == p.actor && world.findByActor(y.game.playerCaster()) == y.game.player());
    for (const Emitter& e : y.game.emitters()) {
        const rpg::Combatant* c = world.get(e.combatant);
        AGI_EXPECT(c != nullptr && c->resource(Resource::Health) == rules.emitterHealth && e.caster == c->actor && e.caster != y.game.playerCaster());
        AGI_EXPECT(world.findByActor(e.caster) == e.combatant && y.target(e.name)->combatant == e.combatant);
    }
    AGI_EXPECT(y.game.emitters()[0].caster != y.game.emitters()[1].caster);
    const Levitator& levitator = y.game.levitators()[0];
    AGI_EXPECT(levitator.caster != kNoCaster && world.findByActor(levitator.caster).isNull()); // it acts, and is nobody's opponent
    // The player; five stones and two emitters of the Arcana yard; six targets
    // of the Elements yard (v0.6.2); the persons of the social yard (v0.6.5).
    AGI_EXPECT(world.count() == 14u + socialPeople().size());

    // The character's proxies are the player's bodies.
    u32 linked = 0;
    for (const BodyHandle proxy : y.character->proxyBodies()) {
        linked += (world.combatantOfBody(proxy) == y.game.player() && y.world.getBody(proxy)->reportImpacts) ? 1u : 0u;
    }
    AGI_EXPECT(linked == 4u);
    report(std::format("\n== Yard: {} combatants ({} effects), player casts as {}, emitters as {} and {}, levitator as {} ==", world.count(),
                       world.effectCount(), y.game.playerCaster(), y.game.emitters()[0].caster, y.game.emitters()[1].caster, levitator.caster));
}

// ---------------------------------------------------------------------------
void testMeleeDamageAndStamina() {
    report("\n== Melee: damage and stamina ==");
    const CombatRules rules{};
    // One press: one payment (when the attack begins), one damage, at every tick rate.
    for (const f32 rate : {30.0f, 60.0f, 120.0f, 240.0f}) {
        Yard y;
        y.dt = 1.0f / rate;
        y.run(1.0f);
        standBefore(y, "arcana_target_2");
        y.press(&PlayerCommands::lightAttack);
        AGI_EXPECT(vital(y, Resource::Stamina) == 100.0f - rules.lightAttackStamina); // paid in the tick the attack began
        AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f);                           // preparing: nothing is hit yet
        y.run(0.6f);
        AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f - rules.lightDamage && y.target("arcana_target_2")->hits == 1u);
        AGI_EXPECT(vital(y, Resource::Stamina) == 100.0f - rules.lightAttackStamina);  // not charged again for the frames it lasted
        const HitReport& dealt = y.game.lastDealt();
        AGI_EXPECT(dealt.amount == rules.lightDamage && dealt.type == DamageType::Slashing && dealt.who == "alvo comum" && !dealt.killed);
        y.press(&PlayerCommands::heavyAttack);
        AGI_EXPECT(vital(y, Resource::Stamina) == 100.0f - rules.lightAttackStamina - rules.heavyAttackStamina);
        y.run(1.0f);
        AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f - rules.lightDamage - rules.heavyDamage);
        AGI_EXPECT(y.target("arcana_target_2")->hits == 2u); // the blade was inside it for the whole window: one hit
        AGI_EXPECT(player(y).damageDealt == rules.lightDamage + rules.heavyDamage);
        const rpg::DamageRecord& last = fixture(y, "arcana_target_2").lastDamage;
        AGI_EXPECT(last.instigator == y.game.player() && last.origin == y.game.player() && last.cause == static_cast<u8>(DamageCause::Melee));
        report(std::format("{:>3.0f} Hz: light {:.0f} then heavy {:.0f} -> target {:.0f}/100, stamina {:.1f}", rate, rules.lightDamage,
                           rules.heavyDamage, healthOf(y, "arcana_target_2"), vital(y, Resource::Stamina)));
    }

    // Not enough stamina with the sword at rest: refused in that tick, said, nothing spent.
    {
        Yard y;
        y.run(1.0f);
        standBefore(y, "arcana_target_2");
        setVital(y, Resource::Stamina, 9.0f);
        y.press(&PlayerCommands::lightAttack);
        AGI_EXPECT(y.game.fighter().phase() == combat::SwordPhase::Idle && y.game.fighter().attackSerial() == 0u);
        AGI_EXPECT(vital(y, Resource::Stamina) == 9.0f && y.game.refusalAge(Resource::Stamina) < 2.0f * kDt);
        AGI_EXPECT(y.game.message().find("stamina insuficiente") != std::string::npos);
        y.run(0.6f);
        AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f && y.target("arcana_target_2")->hits == 0u);
        // With one more point it is an attack.
        setVital(y, Resource::Stamina, 10.0f);
        y.press(&PlayerCommands::lightAttack);
        AGI_EXPECT(y.game.fighter().attackSerial() == 1u && vital(y, Resource::Stamina) == 0.0f);
    }
    // A command remembered while the sword is busy costs nothing until its
    // turn; if it cannot be paid for then, it is refused then.
    {
        Yard y;
        y.run(1.0f);
        standBefore(y, "arcana_target_2");
        setVital(y, Resource::Stamina, 30.0f);
        y.press(&PlayerCommands::lightAttack); // 20 left
        y.run(0.04f);
        y.press(&PlayerCommands::heavyAttack); // remembered
        AGI_EXPECT(y.game.fighter().bufferedCommand() == combat::AttackKind::Heavy && vital(y, Resource::Stamina) == 20.0f);
        AGI_EXPECT(y.game.refusalAge(Resource::Stamina) > 100.0f); // not judged yet
        y.run(0.5f);
        AGI_EXPECT(y.game.refusalAge(Resource::Stamina) < 0.5f && y.game.message().find("stamina insuficiente") != std::string::npos);
        AGI_EXPECT(y.game.fighter().attackSerial() == 1u && vital(y, Resource::Stamina) == 20.0f);
        AGI_EXPECT(y.target("arcana_target_2")->hits == 1u && healthOf(y, "arcana_target_2") == 100.0f - rules.lightDamage);
    }
}

// ---------------------------------------------------------------------------
// A combatant made of two bodies: the blade touches both in one blow (the
// sword counts hits per body), and the combatant is hurt once.
//
// Twice. With the volume that strikes alone (SwordConfig::solidBlade off, as
// until v0.6.6) the blade passes through both stones: two bodies, one blow.
// With the solid sword of v0.6.7A the cut ends on the first stone it meets:
// one body, one blow. Either way the combatant is hurt once per blow.
void oneBlowOnACombatantOfTwoBodies(bool solid) {
    Yard y;
    y.game.fighter().config().solidBlade = solid;
    y.run(1.0f);
    const CombatRules& rules = y.game.config().rules;
    const Vec3 stone         = y.body("arcana_target_2").position;
    // A second stone beside the first, belonging to the same combatant.
    const BodyHandle limb = y.world.createBody(BodyType::Static, Collider::makeBox({0.15f, 0.9f, 0.15f}), PhysicsMaterial::stone(),
                                               stone + Vec3{0.55f, 0.0f, -0.05f});
    AGI_EXPECT(y.game.rpg().linkBody(y.target("arcana_target_2")->combatant, limb));
    standBefore(y, "arcana_target_2");
    y.lookAt(stone + Vec3{0.25f, 0.4f, 0.0f});

    u32 bodiesStruck = 0, stops = 0;
    y.press(&PlayerCommands::lightAttack);
    for (int i = 0; i < 84; ++i) {
        y.tick();
        bodiesStruck = std::max(bodiesStruck, y.game.fighter().struckCount());
        stops       += y.game.fighter().events().bladeStopped ? 1u : 0u;
    }
    report(std::format("\n== One blow, a combatant of two bodies, {}: {} bodies struck, {} cut(s) ended on something, {:.0f} of damage ==",
                       solid ? "the solid sword" : "the striking volume alone", bodiesStruck, stops, 100.0f - healthOf(y, "arcana_target_2")));
    if (solid) {
        AGI_EXPECT(bodiesStruck == 1u && stops == 1u);                                    // the cut ended on the first of the two
    } else {
        AGI_EXPECT(bodiesStruck == 2u);                                                   // the blade did touch both
    }
    AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f - rules.lightDamage);             // and the combatant took one blow
    AGI_EXPECT(player(y).damageDealt == rules.lightDamage && fixture(y, "arcana_target_2").damageTaken == rules.lightDamage);
    // The next blow is another blow.
    y.rest();
    y.press(&PlayerCommands::lightAttack);
    y.run(0.7f);
    AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f - 2.0f * rules.lightDamage);
    // Unlinked, the second stone is a stone again: it takes the blow and nobody is hurt for it.
    y.game.rpg().unlinkBody(limb);
    AGI_EXPECT(y.game.rpg().combatantOfBody(limb).isNull());
}

void testOneBlowOnACombatantOfTwoBodies() {
    oneBlowOnACombatantOfTwoBodies(false);
    oneBlowOnACombatantOfTwoBodies(true);
}

// ---------------------------------------------------------------------------
void testTargetsResist() {
    report("\n== Targets: the same blow and the same cut on each ==");
    Yard y;
    y.run(1.0f);
    const CombatRules& rules = y.game.config().rules;
    const char* names[] = {"arcana_target_2", "arcana_target_1", "arcana_target_3", "arcana_target_4", "arcana_target_5"};
    const f32 armour    = y.game.rpg().config().armorHalf / (y.game.rpg().config().armorHalf + rules.armouredTargetArmor);
    const f32 afterBlow[] = {rules.lightDamage, rules.lightDamage * armour, rules.lightDamage, rules.lightDamage * 2.0f, rules.lightDamage};
    const f32 afterCut[]  = {rules.slashDamage, rules.slashDamage, rules.slashDamage * (1.0f - rules.wardedTargetResistance), rules.slashDamage, 0.0f};

    y.select(Ability::EnergySlash);
    for (int i = 0; i < 5; ++i) {
        // A light attack from in front of it.
        y.rest();
        standBefore(y, names[i]);
        y.press(&PlayerCommands::lightAttack);
        y.run(0.7f);
        const f32 blow = 100.0f - healthOf(y, names[i]);
        AGI_EXPECT(near(blow, afterBlow[i], 1.0e-3f));
        // An energy slash from 3.2 m: the blade does not reach, the cut does.
        y.rest();
        standBefore(y, names[i], 3.2f);
        y.press(&PlayerCommands::cast);
        y.run(1.0f);
        const f32 cut = 100.0f - blow - healthOf(y, names[i]);
        AGI_EXPECT(near(cut, afterCut[i], 1.0e-3f));
        report(std::format("{:16s} light attack {:5.1f}, energy slash {:5.1f} -> {:.1f}/100", y.target(names[i])->label, blow, cut, healthOf(y, names[i])));
    }
    // What the last hit on each said.
    AGI_EXPECT(y.target("arcana_target_5")->lastStatus == DamageStatus::Immune && y.game.lastDealt().status == DamageStatus::Immune);
    AGI_EXPECT(y.game.message().find("IMUNE") != std::string::npos);
    AGI_EXPECT(y.target("arcana_target_2")->lastStatus == DamageStatus::Applied);

    // The ward is magic: the nullifying blade takes it away, and the next cut lands whole.
    y.rest();
    y.select(Sword::Nullifier);
    standBefore(y, "arcana_target_3");
    const f32 warded = healthOf(y, "arcana_target_3");
    y.press(&PlayerCommands::lightAttack);
    y.run(0.7f);
    AGI_EXPECT(near(warded - healthOf(y, "arcana_target_3"), rules.lightDamage, 1.0e-3f)); // the blow it already took is not undone
    AGI_EXPECT(fixture(y, "arcana_target_3").stat(Stat::ResistArcane) == 0.0f && y.game.message().find("anulação") != std::string::npos);
    y.rest();
    standBefore(y, "arcana_target_3", 3.2f);
    const f32 bare = healthOf(y, "arcana_target_3");
    y.press(&PlayerCommands::cast);
    y.run(1.0f);
    AGI_EXPECT(near(bare - healthOf(y, "arcana_target_3"), rules.slashDamage, 1.0e-3f));
    // The blade's own damage on the armoured one is not nullified with anything: armour is not magic.
    standBefore(y, "arcana_target_1");
    y.rest();
    const f32 armoured = healthOf(y, "arcana_target_1");
    y.press(&PlayerCommands::lightAttack);
    y.run(0.7f);
    AGI_EXPECT(near(armoured - healthOf(y, "arcana_target_1"), rules.lightDamage * armour, 1.0e-3f));

    // Defeating one: it stays down, takes nothing more, and a blow on it is still a blow.
    y.select(Sword::Steel);
    standBefore(y, "arcana_target_4");
    for (int i = 0; i < 4 && fixture(y, "arcana_target_4").alive; ++i) {
        y.rest();
        y.press(&PlayerCommands::heavyAttack);
        y.run(1.0f);
    }
    AGI_EXPECT(!fixture(y, "arcana_target_4").alive && healthOf(y, "arcana_target_4") == 0.0f && player(y).kills == 1u);
    const u32 hits = y.target("arcana_target_4")->hits;
    y.rest();
    y.press(&PlayerCommands::lightAttack);
    y.run(0.7f);
    AGI_EXPECT(y.target("arcana_target_4")->hits == hits + 1u && y.target("arcana_target_4")->lastStatus == DamageStatus::TargetDead);
    AGI_EXPECT(fixture(y, "arcana_target_4").deaths == 1u && player(y).kills == 1u);
    // Reset: everybody is back, and the ward with them.
    y.press(&PlayerCommands::resetExperiment);
    for (const char* name : names) {
        AGI_EXPECT(fixture(y, name).alive && healthOf(y, name) == 100.0f);
    }
    AGI_EXPECT(fixture(y, "arcana_target_3").stat(Stat::ResistArcane) == rules.wardedTargetResistance);
}

// ---------------------------------------------------------------------------
void testHostileEmitterAndGuard() {
    report("\n== The emitter hurts; the guard is a choice ==");
    Yard y;
    y.run(1.0f);
    y.character->teleport(kInTheLane);
    y.tick();
    const Emitter& emitter   = openEmitter(y);
    const CombatRules& rules = y.game.config().rules;
    const rpg::RpgConfig& rc = y.game.rpg().config();
    y.lookAt(emitter.muzzle);
    PlayerCommands guard{};
    guard.guardHeld = true;

    // Unguarded: the whole cut, attributed to who cast it.
    AGI_EXPECT(takeShot(y, emitter));
    AGI_EXPECT(near(vital(y, Resource::Health), 100.0f - rules.slashDamage, 1.0e-3f));
    const HitReport& taken = y.game.lastTaken();
    AGI_EXPECT(near(taken.amount, rules.slashDamage, 1.0e-3f) && taken.type == DamageType::Arcane && taken.cause == DamageCause::Manifestation);
    AGI_EXPECT(taken.who.find("emissor") != std::string::npos && taken.blocked == 0.0f);
    AGI_EXPECT(player(y).lastDamage.instigator == emitter.combatant && player(y).lastDamage.origin == emitter.combatant);

    // Guarding towards it: the blade stops its share, and stamina pays for that.
    const f32 blockShare = rc.blockEfficiency[static_cast<usize>(DamageType::Arcane)];
    f32 health           = vital(y, Resource::Health);
    y.lookAt(emitter.muzzle);
    AGI_EXPECT(takeShot(y, emitter, guard));
    AGI_EXPECT(near(health - vital(y, Resource::Health), rules.slashDamage * (1.0f - blockShare), 1.0e-3f));
    AGI_EXPECT(near(y.game.lastTaken().blocked, rules.slashDamage * blockShare, 1.0e-3f) && !y.game.lastTaken().guardBroken);
    AGI_EXPECT(y.game.message().find("defesa contra") != std::string::npos);
    report(std::format("guarded: {:.1f} of {:.0f} through, {:.1f} blocked for {:.1f} stamina", health - vital(y, Resource::Health),
                       rules.slashDamage, y.game.lastTaken().blocked, rc.blockStaminaPerDamage * y.game.lastTaken().blocked));

    // Guarding the other way is not guarding: position still matters.
    health = vital(y, Resource::Health);
    y.look(Vec3{0.0f, 0.0f, 1.0f});
    AGI_EXPECT(takeShot(y, emitter, guard));
    AGI_EXPECT(near(health - vital(y, Resource::Health), rules.slashDamage, 1.0e-3f) && y.game.lastTaken().blocked == 0.0f);

    // Guarding with half the stamina the block costs: half the block, and the guard is reported broken.
    y.lookAt(emitter.muzzle);
    y.rest();
    y.game.rpg().setBase(y.game.player(), Stat::StaminaRegen, -1000.0f); // so that what is left is what is there when the cut arrives
    const f32 cost = rc.blockStaminaPerDamage * rules.slashDamage * blockShare;
    setVital(y, Resource::Stamina, 0.5f * cost);
    health = vital(y, Resource::Health);
    AGI_EXPECT(takeShot(y, emitter, guard));
    AGI_EXPECT(y.game.lastTaken().guardBroken && near(y.game.lastTaken().blocked, 0.5f * rules.slashDamage * blockShare, 1.0e-3f));
    AGI_EXPECT(near(health - vital(y, Resource::Health), rules.slashDamage * (1.0f - 0.5f * blockShare), 1.0e-3f));
    AGI_EXPECT(vital(y, Resource::Stamina) == 0.0f && y.game.message().find("GUARDA ROMPIDA") != std::string::npos);
    report(std::format("guard with half the stamina: {:.1f} blocked, {:.1f} through, broken", y.game.lastTaken().blocked,
                       health - vital(y, Resource::Health)));
    // And with none: the raised blade stops nothing.
    health = vital(y, Resource::Health);
    AGI_EXPECT(takeShot(y, emitter, guard));
    AGI_EXPECT(y.game.lastTaken().guardBroken && y.game.lastTaken().blocked == 0.0f);
    AGI_EXPECT(near(health - vital(y, Resource::Health), rules.slashDamage, 1.0e-3f));
}

// ---------------------------------------------------------------------------
void testReflectedCutIsAttributed() {
    report("\n== Reflection: whose hit, whose cut ==");
    Yard y;
    y.run(1.0f);
    y.character->teleport(kInTheLane);
    y.tick();
    const Emitter& emitter   = openEmitter(y);
    const CombatRules& rules = y.game.config().rules;
    const f32 kept           = y.game.arcana().config().reflectRetention;
    y.lookAt(emitter.muzzle);
    y.select(Sword::Reflector);
    PlayerCommands guard{};
    guard.guardHeld = true;

    AGI_EXPECT(takeShot(y, emitter, guard));
    const rpg::Combatant* stone = y.game.rpg().get(emitter.combatant);
    AGI_EXPECT(near(stone->resource(Resource::Health), rules.emitterHealth - rules.slashDamage * kept, 1.0e-3f));
    // The reflector answers for the hit; the cut still names who cast it.
    AGI_EXPECT(stone->lastDamage.instigator == y.game.player() && stone->lastDamage.origin == emitter.combatant);
    AGI_EXPECT(stone->lastDamage.reflections == 1u && stone->lastDamage.cause == static_cast<u8>(DamageCause::Manifestation));
    AGI_EXPECT(near(player(y).damageDealt, rules.slashDamage * kept, 1.0e-3f) && vital(y, Resource::Health) == 100.0f);
    AGI_EXPECT(y.game.lastDealt().who == "emissor" && y.target(emitter.name)->lastBy == "corte refletido");
    report(std::format("one cut sent back: emitter {:.1f}/{:.0f}, by the player ({:.1f} dealt), cast by the emitter", stone->resource(Resource::Health),
                       rules.emitterHealth, player(y).damageDealt));

    // Its own magic defeats it; then its lane is dark, and stays so.
    int shots = 1;
    while (y.game.rpg().isAlive(emitter.combatant) && shots < 8) {
        AGI_EXPECT(takeShot(y, emitter, guard));
        ++shots;
    }
    AGI_EXPECT(!y.game.rpg().isAlive(emitter.combatant) && player(y).kills == 1u && y.game.lastDealt().killed);
    AGI_EXPECT(shots == static_cast<int>(std::ceil(rules.emitterHealth / (rules.slashDamage * kept))));
    const u32 fired = emitter.fired;
    y.run(6.0f, guard);
    AGI_EXPECT(emitter.fired == fired && !emitter.active && y.active(ManifestationKind::EnergySlash) == 0u);
    report(std::format("defeated after {} reflected cuts; it fired {} and no more", shots, emitter.fired));
    // The sealed one, which the reflector cannot turn, still fires.
    const Emitter* sealed = nullptr;
    for (const Emitter& e : y.game.emitters()) {
        if (e.sealed) sealed = &e;
    }
    AGI_EXPECT(sealed != nullptr && y.game.rpg().isAlive(sealed->combatant));
}

// ---------------------------------------------------------------------------
// What a scripted stay in the lane leaves, tick by tick: the absorbing sword
// through four shots and a fifth that does not fit, then plain steel lowered.
struct LaneTrace {
    std::vector<f32> charge, health, stamina;
    std::vector<u32> fired;
    u32              dropped{0};
    u32              deaths{0};
    f32              diedAt{-1.0f};
};

LaneTrace playTheLane(bool saturated) {
    LaneTrace trace;
    Yard y;
    y.run(1.0f);
    y.character->teleport(kNearTheEmitter);
    y.tick();
    const Emitter& emitter = openEmitter(y);
    y.lookAt(emitter.muzzle);
    y.select(Sword::Absorber);
    PlayerCommands guard{};
    guard.guardHeld = true;
    const int guardedTicks = static_cast<int>(11.5f / kDt);
    const int totalTicks   = static_cast<int>(40.0f / kDt);
    for (int i = 0; i < totalTicks; ++i) {
        if (saturated) {
            saturateEvents(y);
        }
        y.tick(i < guardedTicks ? guard : PlayerCommands{});
        trace.charge.push_back(y.game.charge());
        trace.health.push_back(vital(y, Resource::Health));
        trace.stamina.push_back(vital(y, Resource::Stamina));
        trace.fired.push_back(emitter.fired);
        if (trace.diedAt < 0.0f && y.game.isDefeated()) {
            trace.diedAt = static_cast<f32>(i + 1) * kDt;
        }
    }
    trace.dropped = y.game.arcana().stats().eventsDropped;
    trace.deaths  = player(y).deaths;
    return trace;
}

void testEventSaturationChangesNothing() {
    report("\n== Arcana's event list full in every tick ==");
    const LaneTrace read = playTheLane(false);
    const LaneTrace full = playTheLane(true);
    AGI_EXPECT(read.dropped == 0u && full.dropped > 1000u); // in one run every event was told, in the other none
    // The same charge, health and stamina in every one of the 4800 ticks.
    AGI_EXPECT(read.charge == full.charge && read.health == full.health && read.stamina == full.stamina && read.fired == full.fired);
    // And they are what the rules say, not merely equal: four cuts absorbed
    // (the charge full), the fifth parried, then cuts taken whole until defeat.
    const f32 capacity = ArcanaGameConfig{}.absorberCapacity;
    f32 mostCharge     = 0.0f;
    for (const f32 c : full.charge) mostCharge = std::max(mostCharge, c);
    AGI_EXPECT(mostCharge == capacity && full.charge.back() == capacity);
    AGI_EXPECT(full.health.back() == 0.0f && full.deaths == 1u && read.deaths == 1u && full.diedAt > 12.0f && full.diedAt == read.diedAt);
    AGI_EXPECT(full.fired.back() == read.fired.back());
    report(std::format("events dropped: {} against {}; charge {:.0f}/{:.0f}, defeated at {:.2f} s after {} shots, in both; one death in both",
                       full.dropped, read.dropped, full.charge.back(), capacity, full.diedAt, full.fired.back()));
}

// ---------------------------------------------------------------------------
void testManaCosts() {
    report("\n== Mana: what casting costs ==");
    Yard y;
    y.run(1.0f);
    y.stand(kByTheCrates);
    const CombatRules& rules = y.game.config().rules;

    // A gravity field: paid once, when it exists.
    y.select(Ability::GravityField);
    y.lookAt({40.5f, 2.4f, 1.5f});
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 1u && vital(y, Resource::Mana) == 100.0f - rules.fieldMana);
    y.press(&PlayerCommands::cast);
    y.press(&PlayerCommands::cast);
    y.press(&PlayerCommands::cast); // the fourth takes the place of the first: still three, and paid for
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 3u && vital(y, Resource::Mana) == 100.0f - 4.0f * rules.fieldMana);
    // No mana: nothing is cast, nothing is paid, and the fields that exist are
    // not touched (a cast that would have replaced the oldest replaces nothing).
    u32 serials[3]{};
    u32 found = 0;
    for (const Manifestation& m : y.game.arcana().manifestations()) {
        if (m.kind == ManifestationKind::GravityField && found < 3u) serials[found++] = m.serial;
    }
    const u32 cast = y.game.arcana().stats().castTotal;
    y.press(&PlayerCommands::cast);
    u32 same = 0;
    for (const Manifestation& m : y.game.arcana().manifestations()) {
        for (const u32 serial : serials) same += (m.kind == ManifestationKind::GravityField && m.serial == serial) ? 1u : 0u;
    }
    AGI_EXPECT(same == 3u && y.game.arcana().stats().castTotal == cast && vital(y, Resource::Mana) == 0.0f);
    AGI_EXPECT(y.game.refusalAge(Resource::Mana) < 2.0f * kDt && y.game.message().find("mana insuficiente") != std::string::npos);
    // It comes back by itself: nothing for 1.5 s, then 5 a second.
    y.run(1.4f);
    AGI_EXPECT(vital(y, Resource::Mana) == 0.0f);
    y.run(2.1f);
    AGI_EXPECT(near(vital(y, Resource::Mana), 5.0f * 2.0f, 0.2f));

    // The enhancement.
    y.rest();
    y.select(Ability::Enhancement);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u && vital(y, Resource::Mana) == 100.0f - rules.enhancementMana);
    y.press(&PlayerCommands::endEffect);

    // The energy slash is paid when the cut leaves the blade, not when the swing begins.
    y.rest();
    y.select(Ability::EnergySlash);
    y.look(Vec3{-1.0f, 0.1f, 0.0f}); // west, where nothing stands in its way
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.fighter().attack() == combat::AttackKind::Arcane && vital(y, Resource::Mana) == 100.0f);
    y.run(y.game.fighter().config().arcane.windup + 0.02f);
    AGI_EXPECT(y.active(ManifestationKind::EnergySlash) == 1u && vital(y, Resource::Mana) == 100.0f - rules.slashMana);
    y.run(2.0f);
    AGI_EXPECT(vital(y, Resource::Mana) == 100.0f - rules.slashMana || vital(y, Resource::Mana) > 100.0f - rules.slashMana); // once
    // Without the mana the swing itself does not begin.
    setVital(y, Resource::Mana, rules.slashMana - 1.0f);
    const u32 swings = y.game.fighter().attackSerial();
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.fighter().attackSerial() == swings && y.game.fighter().phase() == combat::SwordPhase::Idle);
    AGI_EXPECT(vital(y, Resource::Mana) == rules.slashMana - 1.0f && y.active(ManifestationKind::EnergySlash) == 0u);
    AGI_EXPECT(y.game.refusalAge(Resource::Mana) < 2.0f * kDt);

    // Intelligence is the strength of what is cast: the same cut from a mind twice as sharp.
    y.rest();
    y.game.rpg().setBase(y.game.player(), Stat::Intelligence, 20.0f);
    y.rest();
    y.press(&PlayerCommands::cast);
    y.run(y.game.fighter().config().arcane.windup + 0.02f);
    const Manifestation* strong = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::EnergySlash));
    AGI_EXPECT(strong != nullptr && near(strong->intensity, 1.3f, 1.0e-5f));
}

// ---------------------------------------------------------------------------
void testTelekinesisCostsMana() {
    report("\n== Telekinesis: sustained by mana ==");
    Yard y;
    y.run(1.0f);
    y.stand(kByTheCrates);
    const CombatRules& rules = y.game.config().rules;
    const f32 maxForce       = y.game.arcana().config().telekinesisMaxForce;
    const f32 gravity        = y.world.config().gravity.length();

    // Holding a body still: a base rate plus the effort of carrying its weight.
    struct Case {
        const char* name;
        f32         perSecond{0.0f};
    };
    Case cases[] = {{"arcana_light_crate_1"}, {"arcana_stack_a3"}};
    for (Case& c : cases) {
        y.rest();
        const BodyHandle crate = y.find(c.name);
        const f32 mass         = y.body(crate).mass;
        y.lookAt(y.body(crate).position);
        y.press(&PlayerCommands::cast);
        // Taking it costs its price, and that same tick is the first it is held for.
        AGI_EXPECT(y.game.isHolding() && near(vital(y, Resource::Mana), 100.0f - rules.telekinesisMana, 0.05f) &&
                   vital(y, Resource::Mana) < 100.0f - rules.telekinesisMana);
        y.look(Vec3{1.0f, 0.25f, 0.0f}); // up and ahead, clear of everything
        y.run(2.5f);                      // carried there and settled
        const f32 before = vital(y, Resource::Mana);
        y.run(4.0f);
        c.perSecond = (before - vital(y, Resource::Mana)) / 4.0f;
        const f32 expected = rules.telekinesisManaPerSecond + rules.telekinesisManaPerLoad * (mass * gravity / maxForce);
        report(std::format("holding {:5.1f} kg: {:.2f} mana per second (base {:.1f} + effort: {:.2f})", mass, c.perSecond,
                           rules.telekinesisManaPerSecond, expected));
        AGI_EXPECT(near(c.perSecond, expected, 0.05f));
        y.press(&PlayerCommands::cast); // let it go
        AGI_EXPECT(!y.game.isHolding());
        y.run(2.0f);
    }
    AGI_EXPECT(cases[1].perSecond > cases[0].perSecond + 0.3f); // the heavier, the dearer

    // Will makes sustaining cheaper.
    y.rest();
    y.game.rpg().setBase(y.game.player(), Stat::Will, 20.0f);
    y.lookAt(y.body("arcana_light_crate_1").position);
    y.press(&PlayerCommands::cast);
    y.look(Vec3{1.0f, 0.25f, 0.0f});
    y.run(2.5f);
    f32 before = vital(y, Resource::Mana);
    y.run(4.0f);
    AGI_EXPECT(near((before - vital(y, Resource::Mana)) / 4.0f, 0.8f * cases[0].perSecond, 0.05f));
    y.game.rpg().setBase(y.game.player(), Stat::Will, 10.0f);

    // The mana ends: the hold ends in that tick, and what it held is a body
    // like any other. It falls, it rests, it can be taken again.
    const BodyHandle crate = y.find("arcana_light_crate_1");
    setVital(y, Resource::Mana, 3.0f);
    const f32 heldAt = y.body(crate).position.y;
    f32 releasedAt   = -1.0f;
    for (int i = 0; i < 480 && releasedAt < 0.0f; ++i) {
        y.tick();
        if (!y.game.isHolding()) releasedAt = static_cast<f32>(i + 1) * kDt;
    }
    report(std::format("3 mana left: the hold ended after {:.2f} s, the crate was at {:.2f} m", releasedAt, heldAt));
    AGI_EXPECT(releasedAt > 0.8f && releasedAt < 1.8f);
    AGI_EXPECT(vital(y, Resource::Mana) < 0.05f && y.game.refusalAge(Resource::Mana) < 2.0f * kDt);
    AGI_EXPECT(y.game.message().find("mana esgotada") != std::string::npos && y.active(ManifestationKind::Telekinesis) == 1u); // the levitator's
    const f32 spentAt = vital(y, Resource::Mana);
    y.run(1.0f);
    AGI_EXPECT(y.world.isAlive(crate) && y.body(crate).type == BodyType::Dynamic && y.body(crate).position.y < heldAt - 0.5f);
    AGI_EXPECT(vital(y, Resource::Mana) == spentAt); // nothing more was drained once it was let go
    y.run(4.0f);
    AGI_EXPECT(y.body(crate).isSleeping);
    // With nothing to pay with, taking it again is refused; rested, it is taken.
    setVital(y, Resource::Mana, rules.telekinesisMana - 1.0f);
    y.lookAt(y.body(crate).position);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(!y.game.isHolding() && vital(y, Resource::Mana) == rules.telekinesisMana - 1.0f);
    y.rest();
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.isHolding());
}

// ---------------------------------------------------------------------------
void testEnhancementIsOneModifierSystem() {
    report("\n== Enhancement: a manifestation and its effects, one thing ==");
    Yard y;
    y.run(1.0f);
    const EnhancementDesc desc     = y.game.config().enhancement;
    const CombatRules& rules       = y.game.config().rules;
    const CombatantHandle me       = y.game.player();
    rpg::RpgWorld& world           = y.game.rpg();
    PlayerCommands guard{};
    guard.guardHeld = true;

    standBefore(y, "arcana_target_2");
    y.select(Ability::Enhancement);
    y.press(&PlayerCommands::cast);
    // The scales are effects on the player's stats, and the character and the
    // blade read them from there.
    AGI_EXPECT(near(world.stat(me, Stat::MoveSpeed), desc.speedScale, 1.0e-5f) && near(world.stat(me, Stat::JumpHeight), desc.jumpScale, 1.0e-5f) &&
               near(world.stat(me, Stat::PhysicalPower), desc.strengthScale, 1.0e-5f));
    AGI_EXPECT(y.character->modifiers().speedScale == world.stat(me, Stat::MoveSpeed) &&
               y.character->modifiers().jumpHeightScale == world.stat(me, Stat::JumpHeight));
    AGI_EXPECT(y.game.strength() == world.stat(me, Stat::PhysicalPower) && world.get(me)->base[static_cast<usize>(Stat::Strength)] == 10.0f);
    // Cast again: replaced, never stacked.
    y.rest();
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u && near(world.stat(me, Stat::PhysicalPower), desc.strengthScale, 1.0e-5f));
    // A blow under it.
    y.press(&PlayerCommands::lightAttack);
    y.run(0.7f);
    AGI_EXPECT(near(100.0f - healthOf(y, "arcana_target_2"), rules.lightDamage * desc.strengthScale, 1.0e-3f));
    report(std::format("enhanced light attack: {:.1f} (x{:.2f})", 100.0f - healthOf(y, "arcana_target_2"), world.stat(me, Stat::PhysicalPower)));

    // Nullified by its wielder's guard: the manifestation and every effect of it, in the same tick.
    y.select(Sword::Nullifier);
    y.run(0.3f, guard);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u && world.stat(me, Stat::PhysicalPower) == 1.0f && world.stat(me, Stat::MoveSpeed) == 1.0f);
    AGI_EXPECT(y.character->modifiers() == CharacterModifiers{} && y.game.strength() == 1.0f && world.effectCount() == 1u); // the ward of the warded target
    AGI_EXPECT(healthOf(y, "arcana_target_2") < 100.0f); // what the blow did under it stays done

    // Effects that are no manifestation at all (the bench's) are nullified the same way.
    y.press(&PlayerCommands::benchNextEffect); // strength +8
    y.press(&PlayerCommands::benchNextEffect); // stone skin
    AGI_EXPECT(world.stat(me, Stat::Strength) == 18.0f && world.stat(me, Stat::Armor) == 100.0f && world.effectCount() == 3u);
    y.run(0.3f, guard);
    AGI_EXPECT(world.stat(me, Stat::Strength) == 10.0f && world.stat(me, Stat::Armor) == 0.0f && world.effectCount() == 1u);
    AGI_EXPECT(y.game.message().find("anulação") != std::string::npos);

    // The other way round: the effects dispelled (as another's nullifying
    // blade would), the manifestation ends too.
    y.select(Sword::Steel);
    y.rest();
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u);
    AGI_EXPECT(world.dispel(me) == 3u);
    y.tick();
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u && y.character->modifiers() == CharacterModifiers{});

    // And by time: ten seconds, then nothing of it is left.
    y.rest();
    y.press(&PlayerCommands::cast);
    y.run(desc.duration - 0.1f);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u && near(world.stat(me, Stat::MoveSpeed), desc.speedScale, 1.0e-5f));
    y.run(0.2f);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u && world.stat(me, Stat::MoveSpeed) == 1.0f && world.effectCount() == 1u);
    AGI_EXPECT(y.character->modifiers() == CharacterModifiers{});

    // A bench effect runs out by itself, and the same one again starts its time over.
    y.press(&PlayerCommands::resetExperiment);
    y.press(&PlayerCommands::benchNextEffect);
    y.run(rules.benchEffectDuration - 1.0f);
    AGI_EXPECT(world.stat(me, Stat::Strength) == 18.0f);
    y.run(1.2f);
    AGI_EXPECT(world.stat(me, Stat::Strength) == 10.0f && world.effectCount() == 1u);
}

// ---------------------------------------------------------------------------
// A crate put in the air and sent at something: physics as the state of a scenario.
void launch(Yard& y, std::string_view crate, const Vec3& from, const Vec3& velocity) {
    const BodyHandle handle = y.find(crate);
    y.world.teleportBody(handle, from, Quat::identity());
    RigidBody* body       = y.world.getBodyMut(handle);
    body->linearVelocity  = velocity;
    body->angularVelocity = Vec3::zero();
}

void testImpactsHurt() {
    report("\n== Impacts: what a moving body does to who it strikes ==");
    const CombatRules rules{};
    // The same throw (12 m/s) of a light crate and of a heavy one at the common target.
    f32 damage[2]{};
    const char* crates[2] = {"arcana_light_crate_2", "arcana_stack_b3"};
    for (int k = 0; k < 2; ++k) {
        Yard y;
        y.run(1.0f);
        const Vec3 target = y.body("arcana_target_2").position;
        const f32 mass    = y.body(crates[k]).mass;
        launch(y, crates[k], target + Vec3{0.0f, 0.6f, -2.5f}, {0.0f, 0.0f, 12.0f});
        y.run(0.6f);
        damage[k] = 100.0f - healthOf(y, "arcana_target_2");
        const rpg::DamageRecord& record = fixture(y, "arcana_target_2").lastDamage;
        AGI_EXPECT(damage[k] > 0.0f && record.type == DamageType::Blunt && record.cause == static_cast<u8>(DamageCause::Impact));
        AGI_EXPECT(record.instigator.isNull()); // nobody threw it: an accident is nobody's hit
        AGI_EXPECT(damage[k] <= rules.impact.maxDamage);
        const f32 byEnergy = rules.impact.fromEnergy(0.5f * mass * 144.0f);
        report(std::format("{:5.1f} kg at 12 m/s: {:.1f} of damage (all of its energy would give {:.1f})", mass, damage[k], byEnergy));
        AGI_EXPECT(damage[k] <= byEnergy + 0.5f && damage[k] > 0.35f * byEnergy);
        // It came to rest against or beside the target: a contact that
        // persists is not struck again.
        const f32 after = healthOf(y, "arcana_target_2");
        y.run(5.0f);
        AGI_EXPECT(healthOf(y, "arcana_target_2") == after);
    }
    AGI_EXPECT(damage[1] > 2.5f * damage[0]); // the heavy one is another matter

    // Thrown by telekinesis, it is the thrower's hit.
    {
        Yard y;
        y.run(1.0f);
        y.stand(kByTheCrates);
        const BodyHandle crate = y.find("arcana_light_crate_1");
        y.lookAt(y.body(crate).position);
        y.press(&PlayerCommands::cast);
        AGI_EXPECT(y.game.isHolding());
        const Vec3 target = y.body("arcana_target_4").position + Vec3{0.0f, 0.9f, 0.0f}; // at its top: the crate drops half a metre on the way
        y.lookAt(target);
        y.run(1.6f); // swung round to face it
        y.lookAt(target);
        y.press(&PlayerCommands::throwObject);
        const f32 speed = y.body(crate).linearVelocity.length();
        const Vec3 from = y.body(crate).position;
        f32 nearest     = 1.0e9f;
        Vec3 nearestAt{};
        for (int i = 0; i < 180; ++i) {
            y.tick();
            const f32 d = (y.body(crate).position - target).length();
            if (d < nearest) {
                nearest   = d;
                nearestAt = y.body(crate).position;
            }
        }
        report(std::format("thrown from ({:.2f}, {:.2f}, {:.2f}) towards ({:.2f}, {:.2f}, {:.2f}); nearest {:.2f} m at ({:.2f}, {:.2f}, {:.2f})", from.x, from.y,
                           from.z, target.x, target.y, target.z, nearest, nearestAt.x, nearestAt.y, nearestAt.z));
        const rpg::Combatant& struck = fixture(y, "arcana_target_4");
        report(std::format("light crate thrown at {:.1f} m/s at a target 9 m away: {:.1f} of blunt damage, attributed to the thrower: {}",
                           speed, 100.0f - struck.resource(Resource::Health), struck.lastDamage.instigator == y.game.player() ? "yes" : "no"));
        AGI_EXPECT(struck.resource(Resource::Health) < 100.0f && struck.lastDamage.cause == static_cast<u8>(DamageCause::Impact));
        AGI_EXPECT(struck.lastDamage.instigator == y.game.player() && struck.lastDamage.type == DamageType::Blunt);
        AGI_EXPECT(y.game.lastDealt().cause == DamageCause::Impact && y.game.lastDealt().who == "alvo vulnerável" && player(y).damageDealt > 0.0f);
        // Telekinesis by itself never hurt it: the crate held near it for a
        // while would have left it whole (held bodies obey physics, and a
        // gentle touch is below any injury).
    }

    // On the player: a crate dropped from 3 m hurts once, and lying on or by
    // the player afterwards does not go on hurting.
    {
        Yard y;
        y.run(1.0f);
        y.stand({36.0f, 2.45f, 0.0f});
        const Vec3 head = y.character->position() + Vec3{0.0f, 1.8f, 0.0f};
        launch(y, "arcana_stack_b3", head + Vec3{0.0f, 3.0f, 0.0f}, Vec3::zero());
        f32 lowest = 100.0f;
        for (int i = 0; i < 180; ++i) {
            y.tick();
            lowest = std::min(lowest, vital(y, Resource::Health));
        }
        const f32 taken = 100.0f - vital(y, Resource::Health);
        report(std::format("76.5 kg crate dropped 3 m onto the player: {:.1f} of damage, once", taken));
        AGI_EXPECT(taken > 2.0f && taken < 30.0f && y.game.lastTaken().cause == DamageCause::Impact && y.game.lastTaken().type == DamageType::Blunt);
        y.game.rpg().setBase(y.game.player(), Stat::HealthRegen, -1000.0f); // so that nothing mends while we watch
        const f32 after = vital(y, Resource::Health);
        y.run(6.0f);
        AGI_EXPECT(vital(y, Resource::Health) == after);
    }
    // Walking, and running, into things at rest: the player is not struck by
    // what it walks into, however heavy.
    {
        Yard y;
        y.run(1.0f);
        const Vec3 barrel = y.body("arcane_dyn_barrel_1").position;
        y.stand({barrel.x - 4.0f, 2.45f, barrel.z});
        CharacterInput in{};
        in.move   = {1.0f, 0.0f, 0.0f};
        in.sprint = true;
        f32 fastest = 0.0f;
        for (int i = 0; i < 240; ++i) {
            y.tick({}, in);
            fastest = std::max(fastest, y.character->velocity().length());
        }
        AGI_EXPECT(fastest > 6.0f && (y.body("arcane_dyn_barrel_1").position - barrel).length() > 0.05f); // it did run into it
        AGI_EXPECT(vital(y, Resource::Health) == 100.0f && player(y).damageTaken == 0.0f);
        // Nor is a target struck by a crate merely pushed against it.
        const Vec3 stone = y.body("arcana_target_2").position;
        launch(y, "arcana_light_crate_3", stone + Vec3{0.0f, 0.3f, -0.9f}, {0.0f, 0.0f, 1.5f});
        y.run(2.0f);
        AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f);
    }
}

// ---------------------------------------------------------------------------
void testFallDamage() {
    report("\n== Falling ==");
    Yard y;
    y.run(1.0f);
    y.stand({36.0f, 2.45f, 0.0f});
    const CombatRules& rules = y.game.config().rules;
    y.game.rpg().setBase(y.game.player(), Stat::HealthRegen, -1000.0f);
    const Vec3 ground = y.character->position();
    const f32 mass    = y.character->config().mass;
    const f32 g       = y.world.config().gravity.length() * y.character->config().gravityScale;

    // A jump is not a fall.
    CharacterInput jump{};
    jump.jumpPressed = jump.jumpHeld = true;
    y.tick({}, jump);
    y.run(1.5f);
    AGI_EXPECT(vital(y, Resource::Health) == 100.0f);
    // Nor is a drop of two metres.
    y.character->teleport(ground + Vec3{0.0f, 2.0f, 0.0f});
    y.run(1.5f);
    AGI_EXPECT(vital(y, Resource::Health) == 100.0f);
    // Twelve metres is: the energy above what the legs take, once.
    y.character->teleport(ground + Vec3{0.0f, 12.0f, 0.0f});
    f32 landing = 0.0f;
    for (int i = 0; i < 360; ++i) {
        y.tick();
        if (y.character->events().landed) landing = y.character->events().landingSpeed;
    }
    const f32 taken    = 100.0f - vital(y, Resource::Health);
    const f32 expected = rules.impact.fromEnergy(0.5f * mass * (landing * landing - rules.fallSafeSpeed * rules.fallSafeSpeed));
    report(std::format("12 m fall: landed at {:.2f} m/s (free fall {:.2f}), {:.1f} of damage", landing, std::sqrt(2.0f * g * 12.0f), taken));
    AGI_EXPECT(landing > rules.fallSafeSpeed && near(taken, expected, 1.0e-3f) && taken > 20.0f && taken < rules.impact.maxDamage);
    AGI_EXPECT(y.game.lastTaken().cause == DamageCause::Fall && y.game.lastTaken().type == DamageType::Blunt);
    AGI_EXPECT(player(y).lastDamage.instigator.isNull());
    y.run(3.0f);
    AGI_EXPECT(near(100.0f - vital(y, Resource::Health), taken, 0.0f));
    // A field that lifts the player and lets go is a fall like any other: no
    // field hurts by existing (the player stood in one above for none of this).
}

// ---------------------------------------------------------------------------
void testDefeatAndReset() {
    report("\n== Defeat, and the way back ==");
    // The real way down: unguarded in front of the emitter.
    {
        Yard y;
        y.run(1.0f);
        y.character->teleport(kNearTheEmitter);
        y.tick();
        const Emitter& emitter = openEmitter(y);
        const f32 damage       = y.game.config().rules.slashDamage;
        f32 defeatedAt = -1.0f;
        for (int i = 0; i < 2400 && defeatedAt < 0.0f; ++i) {
            y.tick();
            if (y.game.isDefeated()) defeatedAt = static_cast<f32>(i + 1) * kDt;
        }
        const u32 needed = static_cast<u32>(std::ceil(100.0f / damage));
        report(std::format("unguarded in the lane: defeated at {:.2f} s by shot {} of {:.0f} each", defeatedAt, emitter.fired, damage));
        AGI_EXPECT(defeatedAt > 0.0f && emitter.fired == needed && vital(y, Resource::Health) == 0.0f && player(y).deaths == 1u);
        AGI_EXPECT(y.game.lastTaken().killed && y.game.rpg().get(emitter.combatant)->kills == 1u);
        y.tick();
        AGI_EXPECT(y.game.message().find("DERROTADO") != std::string::npos);
        // Nothing fires at the defeated, and nothing more happens to them.
        y.run(8.0f);
        AGI_EXPECT(emitter.fired == needed && !emitter.active && player(y).deaths == 1u && vital(y, Resource::Health) == 0.0f);
    }

    // What ends with its caster and what does not.
    Yard y;
    y.run(1.0f);
    y.stand(kByTheCrates);
    rpg::RpgWorld& world     = y.game.rpg();
    const CombatantHandle me = y.game.player();
    y.select(Ability::GravityField);
    y.lookAt({44.0f, 2.4f, 8.0f});
    y.press(&PlayerCommands::cast);   // independent of its caster from here on
    y.select(Ability::Enhancement);
    y.press(&PlayerCommands::cast);   // on the caster
    y.select(Ability::Telekinesis);
    const BodyHandle crate = y.find("arcana_light_crate_1");
    y.lookAt(y.body(crate).position);
    y.press(&PlayerCommands::cast);   // sustained by the caster
    y.look(Vec3{1.0f, 0.25f, 0.0f});
    y.run(1.5f);
    y.press(&PlayerCommands::benchNextEffect);
    AGI_EXPECT(y.game.isHolding() && y.active(ManifestationKind::GravityField) == 1u && y.active(ManifestationKind::Enhancement) == 1u);
    const f32 heldAt = y.body(crate).position.y;

    rpg::DamageRequest blow{};
    blow.target = me;
    blow.cause  = DamageCause::Experiment;
    blow.add(DamageType::Arcane, 1000.0f);
    AGI_EXPECT(world.applyDamage(blow).killed);
    const f32 mana    = vital(y, Resource::Mana);
    const f32 stamina = vital(y, Resource::Stamina);
    y.tick();
    AGI_EXPECT(y.game.isDefeated() && !y.game.isHolding() && y.active(ManifestationKind::Enhancement) == 0u);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 1u);                         // already cast: it goes on without its caster
    AGI_EXPECT(world.effectCount() == 1u && world.stat(me, Stat::MoveSpeed) == 1.0f);    // only the warded target's ward is left
    AGI_EXPECT(y.character->modifiers() == CharacterModifiers{} && !y.game.canSprint());
    y.run(1.0f);
    AGI_EXPECT(y.world.isAlive(crate) && y.body(crate).position.y < heldAt - 0.5f);      // what it held fell: a body like any other

    // The defeated give no orders.
    const u32 swings = y.game.fighter().attackSerial();
    const u32 cast   = y.game.arcana().stats().castTotal;
    const Ability ability = y.game.ability();
    y.press(&PlayerCommands::lightAttack);
    y.press(&PlayerCommands::heavyAttack);
    y.press(&PlayerCommands::nextAbility);
    y.lookAt(y.body(crate).position);
    y.press(&PlayerCommands::cast);
    PlayerCommands guard{};
    guard.guardHeld = true;
    y.run(0.5f, guard);
    AGI_EXPECT(y.game.fighter().attackSerial() == swings && y.game.fighter().phase() == combat::SwordPhase::Idle && !y.game.fighter().isGuarding());
    AGI_EXPECT(y.game.ability() == ability && !y.game.isHolding());
    u32 fixturesCast = 0; // the levitator may take its crate up again: that is not the player
    for (const Manifestation& m : y.game.arcana().manifestations()) fixturesCast += m.source != y.game.playerCaster() ? 1u : 0u;
    AGI_EXPECT(y.game.arcana().stats().castTotal <= cast + fixturesCast);
    // They do not recover, the bench does not heal them, and they die once.
    y.press(&PlayerCommands::benchHeal);
    y.press(&PlayerCommands::benchRestore);
    y.press(&PlayerCommands::benchNextEffect);
    y.run(8.0f);
    AGI_EXPECT(vital(y, Resource::Health) == 0.0f && vital(y, Resource::Mana) == mana && vital(y, Resource::Stamina) == stamina);
    AGI_EXPECT(world.effectCount() == 1u && world.applyDamage(blow).status == DamageStatus::TargetDead && player(y).deaths == 1u);
    // The field runs its time out by itself.
    y.run(y.game.config().fieldDuration);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u && y.overrides() == 0u);

    // Reset: alive and rested, where they were, with nothing left of before.
    const Vec3 where = y.character->position();
    world.applyDamage([&] {
        rpg::DamageRequest hit{};
        hit.target = y.target("arcana_target_2")->combatant;
        hit.cause  = DamageCause::Experiment;
        hit.add(DamageType::Arcane, 40.0f);
        return hit;
    }());
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(!y.game.isDefeated() && vital(y, Resource::Health) == 100.0f && vital(y, Resource::Mana) == 100.0f && vital(y, Resource::Stamina) == 100.0f);
    AGI_EXPECT(player(y).deaths == 0u && player(y).damageTaken == 0.0f && y.game.lastTaken().age > 100.0f && y.game.lastDealt().age > 100.0f);
    AGI_EXPECT(world.effectCount() == 1u && y.game.arcana().count() == 0u && y.game.charge() == 0.0f && y.overrides() == 0u);
    AGI_EXPECT(healthOf(y, "arcana_target_2") == 100.0f && near(y.character->position(), where, 0.05f));
    y.tick();
    AGI_EXPECT(y.character->modifiers() == CharacterModifiers{} && y.game.canSprint());
    // And they can act again.
    y.press(&PlayerCommands::lightAttack);
    AGI_EXPECT(y.game.fighter().attackSerial() == swings + 1u);

    // A reload: other combatants altogether. Handles of before resolve to
    // nothing and the numbers of before are nobody's.
    const CombatantHandle oldPlayer = me;
    const CombatantHandle oldStone  = y.target("arcana_target_2")->combatant;
    const CasterId oldCaster        = y.game.playerCaster();
    y.press(&PlayerCommands::benchNextEffect);
    world.applyDamage(blow);
    y.load();
    y.tick();
    AGI_EXPECT(!world.exists(oldPlayer) && !world.exists(oldStone) && y.game.player() != oldPlayer);
    AGI_EXPECT(y.game.playerCaster() > oldCaster && world.findByActor(oldCaster).isNull());
    AGI_EXPECT(world.count() == 14u + socialPeople().size() && world.effectCount() == 1u && !y.game.isDefeated() && vital(y, Resource::Health) == 100.0f);
    blow.target = oldPlayer;
    AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::InvalidTarget && vital(y, Resource::Health) == 100.0f);
    report(std::format("after a reload the player casts as {} (was {}); {} combatants, {} effect", y.game.playerCaster(), oldCaster, world.count(),
                       world.effectCount()));
}

// ---------------------------------------------------------------------------
void testSprintCostsStamina() {
    report("\n== Running ==");
    Yard y;
    y.run(1.0f);
    y.game.config().rules.sprintStaminaPerSecond = 40.0f; // the rule, at a rate that empties the bar inside the village
    const f32 yaw = math::radians(y.manifest.spawnYawDegrees());
    y.stand(y.manifest.spawnPosition());
    CharacterInput in{};
    in.move = {std::sin(yaw), 0.0f, std::cos(yaw)};
    f32 emptiedAt = -1.0f, resumedAt = -1.0f, lowest = 100.0f;
    u32 sprintTicks = 0;
    for (int i = 0; i < 720; ++i) {
        in.sprint = y.game.canSprint(); // as the application masks the key
        y.tick({}, in);
        sprintTicks += y.character->moveState() == CharacterMoveState::Sprinting ? 1u : 0u;
        lowest       = std::min(lowest, vital(y, Resource::Stamina));
        const f32 t  = static_cast<f32>(i + 1) * kDt;
        if (emptiedAt < 0.0f && !y.game.canSprint()) emptiedAt = t;
        if (emptiedAt > 0.0f && resumedAt < 0.0f && y.game.canSprint()) resumedAt = t;
    }
    report(std::format("at 40 stamina per second: running stopped at {:.2f} s, allowed again at {:.2f} s", emptiedAt, resumedAt));
    AGI_EXPECT(emptiedAt > 2.3f && emptiedAt < 3.0f && lowest == 0.0f);
    AGI_EXPECT(resumedAt > emptiedAt + 0.8f && resumedAt < emptiedAt + 2.5f); // the wait, then enough of it back
    AGI_EXPECT(sprintTicks > 280u && y.game.refusalAge(Resource::Stamina) < 6.0f);
}

// ---------------------------------------------------------------------------
void testIdleTicksAllocateNothing() {
    Yard y;
    y.run(8.0f); // the yard settled, the levitator holding its crate
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    y.run(20.0f);
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== 2400 idle ticks of the whole game: {} allocations{} ==", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
    AGI_EXPECT(vital(y, Resource::Health) == 100.0f && vital(y, Resource::Mana) == 100.0f && vital(y, Resource::Stamina) == 100.0f);
}

// `--bench`: what an idle tick of the game costs, and how much of it is the
// RPG core's own update. A measurement of use, not a benchmark.
void benchIdleTick() {
    using Clock = std::chrono::steady_clock;
    Yard y;
    y.run(8.0f);
    constexpr int kTicks = 24000;
    f64 gameNs = 0.0;
    for (int i = 0; i < kTicks; ++i) {
        const auto t0 = Clock::now();
        y.game.tick({}, y.aim(), *y.character, kDt);
        gameNs += std::chrono::duration<f64, std::nano>(Clock::now() - t0).count();
        y.character->update({}, kDt);
        y.world.stepFixed(kDt);
    }
    const auto t0 = Clock::now();
    for (int i = 0; i < kTicks * 10; ++i) {
        y.game.rpg().update(kDt);
    }
    const f64 rpgNs = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / (kTicks * 10.0);
    std::cout << std::format("idle tick of the game: {:.0f} ns (mean of {} ticks, {} combatants, {} effect); RpgWorld::update alone: {:.0f} ns\n",
                             gameNs / kTicks, kTicks, y.game.rpg().count(), y.game.rpg().effectCount(), rpgNs);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
        if (std::strcmp(argv[i], "--bench") == 0) {
            benchIdleTick();
            return 0;
        }
    }
    testYardOfCombatants();
    testMeleeDamageAndStamina();
    testOneBlowOnACombatantOfTwoBodies();
    testTargetsResist();
    testHostileEmitterAndGuard();
    testReflectedCutIsAttributed();
    testEventSaturationChangesNothing();
    testManaCosts();
    testTelekinesisCostsMana();
    testEnhancementIsOneModifierSystem();
    testImpactsHurt();
    testFallDamage();
    testDefeatAndReset();
    testSprintCostsStamina();
    testIdleTicksAllocateNothing();
    if (g_failures != 0) {
        std::cerr << g_failures << " RPG village test failure(s)\n";
        return 1;
    }
    std::cout << "All RPG village tests passed.\n";
    return 0;
}
