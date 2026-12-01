// v0.6.3: Organic Progression played in the real village, without a window,
// through the game logic the executable runs (sandbox/src/arcana/ArcanaGame.cpp):
// the real nordic_village.scene, the CharacterController, ArcanaWorld,
// ElementWorld, SwordFighter, RpgWorld and ProgressionWorld, in the
// executable's order per tick. Nothing here calls a rule of progression
// directly to get a result: casts, blows, holds and stations are commands.
//
// The seven experiments of the delivery:
//   A  meaningful practice    a skill practised under real load goes up a level, and using it afterwards is different
//   B  artificial repetition  casts that reach nothing, a feather held, one thing hammered: little or nothing
//   C  knowledge, capacity    a technique learned, refused for want of control, then of capacity, then cast
//   D  permanent development  capacity and training that stay, under and apart from temporary effects
//   E  unique unlock          a capability acquired once: not twice, not after a reload
//   F  proficiency and cost   the same manifestation before and after: each factor applied once
//   G  persistence            the state saved, changed, restored; damaged bytes and another character's refused
// And around them:
//   bench       what the scene and the catalog hold; the bench character is the character of v0.6.2
//   systems     every skill gains from the results of its own system, and from nothing else
//   novice      a character that knows one technique, and learns in an order practice opens
//   lifecycle   reset, reload and defeat leave progression alone; nothing is granted again
//   repertoire  the queries and the selection a menu of abilities will use
//   tick        the same hold at 60, 120 and 240 Hz
//   steady      idle and busy ticks allocate nothing
//
// `--report` prints the measurements. `--only NAME` runs one group (A to G,
// bench, systems, novice, lifecycle, repertoire, tick, steady). `--bench` times
// the game's tick with practice being reported in every one.

#include "VillageYardHarness.hpp"

#include <bit>
#include <chrono>

namespace {

using progression::AcquireStatus;
using progression::Aspect;
using progression::DefId;
using progression::PracticeNote;
using progression::PracticeStage;
using progression::ProgressionWorld;
using progression::RestoreStatus;
using rpg::Resource;
using rpg::Stat;

constexpr Vec3 kArcanaSpot{36.0f, 2.45f, 0.0f};   // where key 9 puts the player
constexpr Vec3 kBareRock{38.2f, 2.41f, 0.6f};     // plateau with nothing on it, 2.3 m from there
constexpr Vec3 kCrateWall{43.6f, 2.4f, -4.6f};    // the ground under the two columns of crates

[[nodiscard]] const ProgressionWorld& prog(const Yard& y) { return y.game.progression(); }
[[nodiscard]] u8 levelOf(const Yard& y, DefId id) { return prog(y).level(kPlayerCharacter, id); }
[[nodiscard]] f32 pointsOf(const Yard& y, DefId id) { return prog(y).points(kPlayerCharacter, id); }
[[nodiscard]] f32 practised(const Yard& y) { return static_cast<f32>(prog(y).get(kPlayerCharacter)->totalPractice); }
[[nodiscard]] f32 permanent(const Yard& y, Stat stat) { return prog(y).permanent(kPlayerCharacter, stat); }
[[nodiscard]] f32 factorOf(const Yard& y, DefId id, Aspect aspect) { return prog(y).factor(kPlayerCharacter, id, aspect); }
[[nodiscard]] f32 vital(const Yard& y, Resource r) { return y.game.rpg().resource(y.game.player(), r); }
[[nodiscard]] f32 vitalMax(const Yard& y, Resource r) { return y.game.rpg().resourceMax(y.game.player(), r); }
[[nodiscard]] f32 stat(const Yard& y, Stat s) { return y.game.rpg().stat(y.game.player(), s); }
[[nodiscard]] f32 baseOf(const Yard& y, Stat s) { return y.game.rpg().get(y.game.player())->base[static_cast<usize>(s)]; }
[[nodiscard]] f32 healthOf(const Yard& y, std::string_view name) {
    return y.game.rpg().get(y.target(name)->combatant)->resource(Resource::Health);
}
[[nodiscard]] bool said(const Yard& y, std::string_view text) { return y.game.message().find(text) != std::string::npos; }

void setVital(Yard& y, Resource r, f32 value) {
    rpg::RpgWorld& world = y.game.rpg();
    world.restore(y.game.player(), r, 1.0e9f);
    world.drain(y.game.player(), r, std::max(world.resource(y.game.player(), r) - value, 0.0f));
}

void cast(Yard& y, Ability ability, const Vec3& at) {
    y.select(ability);
    y.lookAt(at);
    y.press(&PlayerCommands::cast);
}

void standBefore(Yard& y, std::string_view name, f32 distance = 1.65f) {
    const Vec3 at = y.body(name).position;
    y.stand({at.x, 2.45f, at.z - distance});
    y.lookAt(at + Vec3{0.0f, 0.4f, 0.0f});
}

// In front of the four stations, aiming at one, the key pressed once.
void useStation(Yard& y, std::string_view name) {
    if ((y.character->position() - kProgressBench).length() > 0.6f) {
        y.stand(kProgressBench);
    }
    y.lookAt(y.body(name).position);
    y.press(&PlayerCommands::useStation);
}

// The 318 kg barrel of the circle, taken from the east and raised.
[[nodiscard]] bool takeBarrel(Yard& y) {
    y.select(Ability::Telekinesis);
    const Vec3 at = y.body("arcane_dyn_barrel_1").position;
    y.stand({at.x + 2.8f, 2.45f, at.z});
    y.lookAt(at);
    y.press(&PlayerCommands::cast);
    y.look({-1.0f, 0.22f, 0.0f});
    return y.game.isHolding();
}

// Mana per second of the hold in progress and its mean load, over `seconds`.
[[nodiscard]] f32 sustainRate(Yard& y, f32 seconds, f32& load) {
    const f32 mana  = vital(y, Resource::Mana);
    const int ticks = static_cast<int>(std::lround(seconds / y.dt));
    f32 sum         = 0.0f;
    int n           = 0;
    for (int i = 0; i < ticks; ++i) {
        y.tick();
        if (const Manifestation* hold = y.game.arcana().get(y.game.hold())) {
            sum += std::clamp(hold->load, 0.0f, 1.0f);
            ++n;
        }
    }
    load = n > 0 ? sum / static_cast<f32>(n) : 0.0f;
    return (mana - vital(y, Resource::Mana)) / seconds;
}

// Real practice of telekinesis: the barrel held up, let go, the yard reset,
// again. `notice`: what the game said in the tick the level was reached.
u32 practiseTelekinesis(Yard& y, u8 level, std::string* notice = nullptr) {
    u32 holds = 0;
    while (levelOf(y, skill::Telekinesis) < level && holds < 60u) {
        y.press(&PlayerCommands::resetExperiment); // the barrel back in its place, everybody rested
        if (!takeBarrel(y)) {
            break;
        }
        for (int i = 0; i < 11 * 120 && y.game.isHolding() && levelOf(y, skill::Telekinesis) < level; ++i) {
            y.tick();
        }
        if (notice != nullptr && levelOf(y, skill::Telekinesis) >= level) {
            *notice = y.game.message();
        }
        if (y.game.isHolding()) {
            y.press(&PlayerCommands::cast);
        }
        ++holds;
    }
    return holds;
}

// Real practice of gravity: inverted fields under the wall of crates, each read while it lasts.
u32 practiseGravity(Yard& y, u8 level) {
    u32 fields = 0;
    y.select(Ability::GravityField);
    y.select(FieldVariant::Inverted);
    while (levelOf(y, skill::Gravity) < level && fields < 60u) {
        y.press(&PlayerCommands::resetExperiment);
        y.stand(kByTheCrates);
        y.select(Ability::GravityField);
        y.lookAt(kCrateWall);
        y.press(&PlayerCommands::cast);
        y.run(3.5f);
        ++fields;
    }
    y.press(&PlayerCommands::resetExperiment);
    return fields;
}

[[nodiscard]] const Emitter& openEmitter(const Yard& y) {
    for (const Emitter& e : y.game.emitters()) {
        if (!e.sealed) return e;
    }
    return y.game.emitters()[0];
}

bool takeShot(Yard& y, const Emitter& emitter, const PlayerCommands& held = {}) {
    const u32 before = emitter.fired;
    for (int i = 0; i < 720 && emitter.fired == before; ++i) y.tick(held);
    for (int i = 0; i < 720 && y.active(ManifestationKind::EnergySlash) > 0u; ++i) y.tick(held);
    return emitter.fired == before + 1u;
}

// Everything a save holds, compared through the queries the game uses.
struct Snapshot {
    std::array<f32, rpg::kStatCount> permanent{};
    std::array<f32, skill::kCount>   points{};
    std::array<u16, 16>              uses{};
    u64 knowledge{0};
    u64 unlocks{0};
    f32 practice{0.0f};
    bool operator==(const Snapshot&) const = default;
};
[[nodiscard]] Snapshot snapshot(const Yard& y) {
    Snapshot s{};
    const ProgressionWorld& p = prog(y);
    for (usize i = 0; i < rpg::kStatCount; ++i) {
        s.permanent[i] = p.permanent(kPlayerCharacter, static_cast<Stat>(i));
    }
    const std::span<const progression::SkillDef> skills = p.catalog().skills();
    for (usize i = 0; i < skills.size() && i < s.points.size(); ++i) {
        s.points[i] = p.points(kPlayerCharacter, skills[i].id);
    }
    const std::span<const progression::SourceDef> sources = p.catalog().sources();
    for (usize i = 0; i < sources.size() && i < s.uses.size(); ++i) {
        s.uses[i] = p.sourceUses(kPlayerCharacter, sources[i].id);
    }
    s.knowledge = p.get(kPlayerCharacter)->knowledge;
    s.unlocks   = p.get(kPlayerCharacter)->unlocks;
    s.practice  = practised(y);
    return s;
}

// ---------------------------------------------------------------------------
void testBench() {
    Yard y;
    y.run(0.5f);
    const ProgressionWorld& p    = prog(y);
    const progression::Catalog& c = p.catalog();
    AGI_EXPECT(c.skills().size() == skill::kCount && c.knowledge().size() == 13u && c.unlocks().size() == 1u && c.sources().size() == 15u); // 13 since v0.6.7C: the reorientation
    AGI_EXPECT(y.game.stations().size() == 4u && p.count() == 1u && p.combatantOf(kPlayerCharacter) == y.game.player());
    report(std::format("\n== Bench: {} skills, {} things to know, {} unique capability, {} sources, {} stations in the scene ==", c.skills().size(),
                       c.knowledge().size(), c.unlocks().size(), c.sources().size(), y.game.stations().size()));
    // Every station of the catalog stands in the scene, and each source is named by exactly one of them.
    u32 offered = 0;
    for (const StationInfo& info : progressionStations()) {
        AGI_EXPECT(!y.find(info.sceneName).isNull());
        offered += static_cast<u32>(info.sources.size());
        for (const DefId id : info.sources) {
            AGI_EXPECT(c.source(id) != nullptr && c.source(id)->kind == info.kind);
        }
    }
    AGI_EXPECT(offered == c.sources().size());

    // The bench character is the character of v0.6.2: the nine abilities, nothing practised, nothing changed.
    AGI_EXPECT(y.game.profile() == Profile::Bench && practised(y) == 0.0f && p.get(kPlayerCharacter)->unlocks == 0u);
    const CombatRules& rules = y.game.config().rules;
    const f32 prices[kAbilityCount] = {rules.telekinesisMana, rules.fieldMana, rules.slashMana,     rules.enhancementMana, rules.fireMana,
                                       rules.frostMana,       rules.lightningMana, rules.waterMana, rules.windMana};
    const std::array<AbilityEntry, kAbilityTotal> all = y.game.repertoire();
    for (u32 i = 0; i < kAbilityCount; ++i) {
        AGI_EXPECT(all[i].known && all[i].usable() && all[i].cost == prices[i] && all[i].level == 0u && all[i].affordable);
    }
    AGI_EXPECT(!all[9].known && !all[10].known && !all[9].usable() && !all[10].usable());
    AGI_EXPECT(y.game.absorberCapacity() == y.game.config().absorberCapacity);
    for (const progression::SkillDef& def : c.skills()) {
        for (usize a = 0; a < progression::kAspectCount; ++a) {
            AGI_EXPECT(p.factor(kPlayerCharacter, def.id, static_cast<Aspect>(a)) == 1.0f);
        }
    }
    // Its permanent values are the combatant's base: one writer, the same numbers.
    for (usize i = 0; i < rpg::kStatCount; ++i) {
        AGI_EXPECT(baseOf(y, static_cast<Stat>(i)) == p.permanent(kPlayerCharacter, static_cast<Stat>(i)) &&
                   p.growth(kPlayerCharacter, static_cast<Stat>(i)) == 0.0f);
    }
    AGI_EXPECT(vitalMax(y, Resource::Mana) == 100.0f && stat(y, Stat::Will) == 10.0f);
    // The bench's attribute sets are where the character starts from: they go through its origin.
    y.press(&PlayerCommands::benchNextBuild);
    AGI_EXPECT(y.game.build() == Build::Physical && p.origin(kPlayerCharacter, Stat::Strength) == 18.0f && baseOf(y, Stat::Strength) == 18.0f &&
               stat(y, Stat::Strength) == 18.0f && p.growth(kPlayerCharacter, Stat::Strength) == 0.0f);
}

// ---------------------------------------------------------------------------
// A: a skill practised under real load goes up, and using it afterwards is different
// ---------------------------------------------------------------------------
void testExperimentA() {
    report("\n== A: meaningful practice ==");
    Yard y;
    y.run(1.0f);
    const CombatRules& rules = y.game.config().rules;
    AGI_EXPECT(levelOf(y, skill::Telekinesis) == 0u);

    // Before: what holding the 318 kg barrel costs, and how hard the hold works.
    AGI_EXPECT(takeBarrel(y));
    y.run(2.5f); // risen and steady
    const Manifestation* hold = y.game.arcana().get(y.game.hold());
    AGI_EXPECT(hold != nullptr && hold->intensity == 1.0f && y.body("arcane_dyn_barrel_1").position.y > 2.42f + 0.5f);
    f32 loadBefore       = 0.0f;
    const f32 rateBefore = sustainRate(y, 2.0f, loadBefore);
    AGI_EXPECT(loadBefore > 0.45f && loadBefore < 0.65f);
    AGI_EXPECT(near(rateBefore, rules.telekinesisManaPerSecond + rules.telekinesisManaPerLoad * loadBefore, 0.05f));
    const f32 afterOneHold = pointsOf(y, skill::Telekinesis);
    AGI_EXPECT(afterOneHold > 8.0f && y.game.lastGain().skill == skill::Telekinesis && y.game.lastGain().stage == PracticeStage::Result);
    report(std::format("before: holding {:.0f} kg costs {:.2f} mana/s at load {:.3f}; {:.1f} points of telekinesis after 4.5 s of it",
                       y.body("arcane_dyn_barrel_1").mass, rateBefore, loadBefore, afterOneHold));
    y.press(&PlayerCommands::cast); // let go

    // Practice: the same barrel, held up again and again, until the skill goes up.
    const f32 timeBefore = static_cast<f32>(prog(y).time());
    std::string notice;
    const u32 holds = practiseTelekinesis(y, 1, &notice);
    AGI_EXPECT(levelOf(y, skill::Telekinesis) == 1u && holds >= 3u && holds <= 12u);
    AGI_EXPECT(notice.find("PROGRESSO") != std::string::npos && notice.find("Telecinese") != std::string::npos);
    report(std::format("practice: level 1 after {} more holds and {:.0f} s of game ({:.1f} points); '{}'", holds,
                       static_cast<f32>(prog(y).time()) - timeBefore, pointsOf(y, skill::Telekinesis), notice));
    // No single hold gave more than one action can, and the practice was all telekinesis.
    AGI_EXPECT(near(practised(y), pointsOf(y, skill::Telekinesis), 0.01f) && pointsOf(y, skill::Gravity) == 0.0f);
    AGI_EXPECT(pointsOf(y, skill::Telekinesis) <= 30.0f * static_cast<f32>(holds + 1u) + 0.01f);

    // After: the same barrel. The hold has more force (so it works less hard) and costs less to keep.
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(takeBarrel(y));
    y.run(2.5f);
    hold = y.game.arcana().get(y.game.hold());
    AGI_EXPECT(hold != nullptr && near(hold->intensity, 1.05f, 1.0e-5f));
    f32 loadAfter       = 0.0f;
    const f32 rateAfter = sustainRate(y, 2.0f, loadAfter);
    AGI_EXPECT(near(loadAfter, loadBefore / 1.05f, 0.02f) && loadAfter < loadBefore);
    // The price: what the hold asks, times what practice made of it (0.95), once.
    AGI_EXPECT(near(rateAfter, (rules.telekinesisManaPerSecond + rules.telekinesisManaPerLoad * loadAfter) * 0.95f, 0.05f));
    AGI_EXPECT(rateAfter < 0.94f * rateBefore && factorOf(y, skill::Telekinesis, Aspect::Sustain) == 0.95f);
    report(std::format("after: the same hold costs {:.2f} mana/s at load {:.3f}: {:.1f}% of before (force x{:.2f}, sustain x{:.2f})", rateAfter,
                       loadAfter, 100.0f * rateAfter / rateBefore, hold != nullptr ? hold->intensity : 0.0f,
                       factorOf(y, skill::Telekinesis, Aspect::Sustain)));
    // Practice leaned on Will, not far enough yet for a point of it.
    AGI_EXPECT(permanent(y, Stat::Will) == 10.0f && prog(y).get(kPlayerCharacter)->attributeMeter[static_cast<usize>(Stat::Will)] > 40.0f);
}

// ---------------------------------------------------------------------------
// B: what reaches nothing, what is trivial and what is hammered are not that
// ---------------------------------------------------------------------------
void testExperimentB() {
    report("\n== B: artificial repetition ==");
    const CombatRules rules{};
    // Thirty casts of fire on bare rock: every one paid for, none of them practice.
    {
        Yard y;
        y.run(1.0f);
        y.stand(kArcanaSpot);
        f32 spent = 0.0f;
        for (int i = 0; i < 30; ++i) {
            y.rest();
            const f32 mana = vital(y, Resource::Mana);
            cast(y, Ability::Fire, kBareRock);
            spent += mana - vital(y, Resource::Mana);
            y.run(0.6f);
        }
        const ProgressGain& last = y.game.lastGain();
        AGI_EXPECT(near(spent, 30.0f * rules.fireMana, 0.5f) && pointsOf(y, skill::Fire) == 0.0f && practised(y) == 0.0f);
        AGI_EXPECT(last.skill == skill::Fire && last.stage == PracticeStage::Execution && last.note == PracticeNote::NoResult && last.points == 0.0f);
        AGI_EXPECT(prog(y).stats().reports == 60u && prog(y).stats().awards == 0u); // thirty attempts and thirty executions: no result among them
        const std::string_view onRock = last.what; // what the HUD said of the last of them, before the next cast replaces it
        // Into the sky: it reaches nothing at all. It stays the attempt it was when it was paid for.
        const u64 reports = prog(y).stats().reports;
        y.rest();
        y.run(4.5f); // the zones of before are over
        cast(y, Ability::Fire, kArcanaSpot + Vec3{6.0f, 9.0f, 0.0f});
        y.run(2.0f);
        AGI_EXPECT(prog(y).stats().reports == reports + 1u && practised(y) == 0.0f && y.game.lastGain().stage == PracticeStage::Attempt &&
                   y.game.lastGain().note == PracticeNote::NoResult);
        report(std::format("30 casts of fire on bare rock: {:.0f} mana spent, {:.1f} points of fire ('{}')", spent, pointsOf(y, skill::Fire),
                           onRock));
    }
    // Ten casts that reach something: living targets and wood, in turn.
    f32 real = 0.0f;
    {
        Yard y;
        y.run(1.0f);
        y.stand(kElementsYard);
        const char* things[] = {"element_target_1", "element_wood_crate", "element_target_2", "element_pile_2", "element_target_6"};
        f32 spent = 0.0f;
        for (int i = 0; i < 10; ++i) {
            y.rest();
            const f32 mana = vital(y, Resource::Mana);
            cast(y, Ability::Fire, y.body(things[i % 5]).position + Vec3{0.0f, 0.3f, 0.0f});
            spent += mana - vital(y, Resource::Mana);
            y.run(1.2f);
        }
        real = pointsOf(y, skill::Fire);
        AGI_EXPECT(real > 60.0f && spent <= 10.0f * rules.fireMana + 0.5f && near(practised(y), real, 0.01f));
        report(std::format("10 casts of fire on targets and wood: {:.0f} mana spent, {:.1f} points of fire", spent, real));
    }
    // A feather held is not a barrel held: the load is the measure.
    {
        Yard y;
        y.run(1.0f);
        y.stand(kByTheCrates);
        cast(y, Ability::Telekinesis, y.body("arcana_light_crate_1").position);
        AGI_EXPECT(y.game.isHolding());
        y.look({1.0f, 0.25f, 0.0f});
        y.run(8.0f);
        const f32 feather = pointsOf(y, skill::Telekinesis);
        y.press(&PlayerCommands::cast);
        Yard heavy;
        heavy.run(1.0f);
        AGI_EXPECT(takeBarrel(heavy));
        heavy.run(8.0f);
        const f32 barrel = pointsOf(heavy, skill::Telekinesis);
        AGI_EXPECT(feather < 1.5f && barrel > 15.0f && barrel > 10.0f * feather);
        report(std::format("8 s holding 16.5 kg: {:.2f} points of telekinesis; 8 s holding 318 kg: {:.1f}", feather, barrel));
    }
    // One thing hammered: each blow on the same target is worth less than the one before.
    {
        Yard y;
        y.run(1.0f);
        standBefore(y, "arcana_target_1"); // armoured: eight blows do not defeat it
        f32 first = 0.0f, last = 1.0f, sum = 0.0f;
        for (int i = 0; i < 8; ++i) {
            y.rest();
            const f32 before = pointsOf(y, skill::Blade);
            y.press(&PlayerCommands::lightAttack);
            y.run(0.6f);
            const f32 gained = pointsOf(y, skill::Blade) - before;
            first = i == 0 ? gained : first;
            last  = gained;
            sum  += gained;
        }
        AGI_EXPECT(first > 0.0f && last < 0.5f * first && last >= 0.3f * first - 0.01f && sum < 0.75f * 8.0f * first);
        AGI_EXPECT(y.game.lastGain().note == PracticeNote::Repeated && y.game.lastGain().repeatFactor < 0.5f);
        // It is still worth something: training on a post is slow, not forbidden.
        AGI_EXPECT(last > 0.0f);
        report(std::format("8 light attacks on one target: {:.2f} points for the first, {:.2f} for the last, {:.1f} in all (repetition x{:.2f})",
                           first, last, sum, y.game.lastGain().repeatFactor));
    }
}

// ---------------------------------------------------------------------------
// C: knowing a technique, controlling it and having the capacity for it
// ---------------------------------------------------------------------------
void testExperimentC() {
    report("\n== C: knowledge and capacity ==");
    Yard y;
    y.run(1.0f);
    const ProgressionWorld& p = prog(y);
    // Not known: it cannot be selected, by the round or directly.
    AGI_EXPECT(!p.knows(kPlayerCharacter, knowledge::Singularity));
    y.select(Ability::Singularity);
    AGI_EXPECT(y.game.ability() != Ability::Singularity);
    PlayerCommands direct{};
    direct.selectAbility = static_cast<i32>(Ability::Singularity);
    y.tick(direct);
    AGI_EXPECT(y.game.ability() != Ability::Singularity && said(y, "desconhecida"));

    // Learned at the station of teachings. Nothing was practised, nothing paid.
    useStation(y, "progress_station_knowledge");
    AGI_EXPECT(p.knows(kPlayerCharacter, knowledge::Singularity) && p.sourceUses(kPlayerCharacter, source::LessonSingularity) == 1u);
    AGI_EXPECT(practised(y) == 0.0f && said(y, "Singularidade"));
    report(std::format("learned: '{}'", y.game.message()));
    y.select(Ability::Singularity);
    AGI_EXPECT(y.game.ability() == Ability::Singularity);
    AbilityEntry entry = y.game.abilityEntry(Ability::Singularity);
    AGI_EXPECT(entry.known && entry.unlocked && !entry.controlled && !entry.withinCapacity && !entry.usable() && entry.cost == 130.0f &&
               entry.minLevel == 1u && entry.level == 0u);

    // Known, and not controlled: refused, with nothing spent.
    y.stand(kByTheCrates);
    y.lookAt(kCrateWall);
    const u32 fields = y.active(ManifestationKind::GravityField);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == fields && vital(y, Resource::Mana) == 100.0f && said(y, "falta controle"));
    report(std::format("known, not controlled: '{}'", y.game.message()));

    // Control comes from practice of gravity itself.
    const u32 cast1 = practiseGravity(y, 1);
    AGI_EXPECT(levelOf(y, skill::Gravity) == 1u && cast1 >= 3u && cast1 <= 14u);
    report(std::format("control: gravity level 1 after {} fields over the wall of crates ({:.1f} points)", cast1, pointsOf(y, skill::Gravity)));
    entry = y.game.abilityEntry(Ability::Singularity);
    AGI_EXPECT(entry.controlled && !entry.withinCapacity && near(entry.cost, 130.0f * 0.96f, 1.0e-3f));

    // Known and controlled, and beyond the reserve: no amount of resting pays for it.
    y.stand(kByTheCrates);
    y.select(Ability::Singularity);
    y.lookAt(kCrateWall);
    y.rest();
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u && vital(y, Resource::Mana) == 100.0f && said(y, "falta capacidade") &&
               y.game.refusalAge(Resource::Mana) < 2.0f * kDt);
    report(std::format("controlled, beyond the reserve: '{}'", y.game.message()));

    // Capacity: three parcels at the station of resonance. The reserve grows; what is in it does not.
    y.stand(kProgressBench);
    for (int i = 0; i < 3; ++i) {
        y.lookAt(y.body("progress_station_capacity").position);
        const f32 inReserve = vital(y, Resource::Mana);
        y.press(&PlayerCommands::useStation);
        // In the tick it grew, what was in the reserve is what is in it (a tick of ordinary recovery apart).
        AGI_EXPECT(vital(y, Resource::Mana) - inReserve < 0.06f && vital(y, Resource::Mana) >= inReserve);
    }
    AGI_EXPECT(vitalMax(y, Resource::Mana) == 145.0f && vital(y, Resource::Mana) < 110.0f);
    entry = y.game.abilityEntry(Ability::Singularity);
    AGI_EXPECT(entry.withinCapacity && entry.usable() && !entry.affordable);
    y.stand(kByTheCrates);
    y.select(Ability::Singularity);
    y.lookAt(kCrateWall);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u && said(y, "mana insuficiente"));

    // Rested: it is cast, and it is what it says.
    y.rest();
    const f32 mana = vital(y, Resource::Mana);
    y.press(&PlayerCommands::cast);
    const Manifestation* field = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::GravityField));
    AGI_EXPECT(field != nullptr && field->mode == GravityFieldMode::Attract && field->radius == y.game.config().singularityRadius &&
               field->strength == y.game.config().singularityStrength);
    AGI_EXPECT(mana == 145.0f && near(mana - vital(y, Resource::Mana), 130.0f * 0.96f, 0.05f));
    y.run(1.5f);
    u32 lifted = 0;
    for (const char* name : {"arcana_stack_a1", "arcana_stack_a2", "arcana_stack_a3", "arcana_stack_b1", "arcana_stack_b2", "arcana_stack_b3"}) {
        lifted += y.body(name).position.y > 2.42f + 0.8f ? 1u : 0u;
    }
    AGI_EXPECT(lifted >= 4u && pointsOf(y, skill::Gravity) > 100.0f);
    report(std::format("cast with a reserve of {:.0f}: {:.1f} mana, {} of 6 crates pulled off the ground in 1.5 s", mana,
                       mana - vital(y, Resource::Mana), lifted));
}

// ---------------------------------------------------------------------------
// D: development that stays, under and apart from what is temporary
// ---------------------------------------------------------------------------
void testExperimentD() {
    report("\n== D: permanent development ==");
    Yard y;
    y.run(1.0f);
    const ProgressionWorld& p = prog(y);
    y.stand(kProgressBench);

    // Capacity. With the reserve at 40 of 100: the maximum grows, the 40 stay 40.
    for (int i = 0; i < 3; ++i) {
        setVital(y, Resource::Mana, 40.0f);
        y.lookAt(y.body("progress_station_capacity").position);
        y.press(&PlayerCommands::useStation);
        AGI_EXPECT(vitalMax(y, Resource::Mana) == 100.0f + 15.0f * static_cast<f32>(i + 1) && near(vital(y, Resource::Mana), 40.0f, 0.06f));
    }
    report(std::format("three parcels: maximum mana 100 -> {:.0f}, mana in the reserve {:.1f} ('{}')", vitalMax(y, Resource::Mana),
                       vital(y, Resource::Mana), y.game.message()));
    // The fourth time there is nothing left to give, and nothing is given.
    for (int i = 0; i < 5; ++i) {
        useStation(y, "progress_station_capacity");
    }
    AGI_EXPECT(vitalMax(y, Resource::Mana) == 145.0f && p.growth(kPlayerCharacter, Stat::MaxMana) == 45.0f && said(y, "nada mais"));

    // Training asks for practice first.
    useStation(y, "progress_station_training");
    AGI_EXPECT(permanent(y, Stat::Will) == 10.0f && p.sourceUses(kPlayerCharacter, source::Conditioning) == 0u && said(y, "pontos de prática"));
    report(std::format("training before any practice: '{}'", y.game.message()));
    practiseGravity(y, 1);
    AGI_EXPECT(practised(y) >= 100.0f);
    const f32 regenBefore = stat(y, Stat::ManaRegen);
    useStation(y, "progress_station_training");
    AGI_EXPECT(permanent(y, Stat::Will) == 11.0f && vitalMax(y, Resource::Mana) == 150.0f && p.sourceUses(kPlayerCharacter, source::Conditioning) == 1u);
    AGI_EXPECT(near(stat(y, Stat::ManaRegen), regenBefore + 0.3f, 1.0e-4f) && near(stat(y, Stat::SustainCost), 0.98f, 1.0e-5f));
    report(std::format("training after {:.0f} points of practice: '{}'", practised(y), y.game.message()));
    // And more of it each time: the second asks for 120 points earned.
    useStation(y, "progress_station_training");
    AGI_EXPECT(p.sourceUses(kPlayerCharacter, source::Conditioning) == (practised(y) >= 120.0f ? 2u : 1u));

    // Temporary effects on top: an effect of the bench and an enhancement. They show, and they are not the character.
    const f32 will    = permanent(y, Stat::Will);
    const f32 manaMax = vitalMax(y, Resource::Mana);
    y.press(&PlayerCommands::benchNextEffect); // Strength +8 for 20 s
    y.rest();
    y.select(Ability::Enhancement);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(stat(y, Stat::Strength) == 18.0f && baseOf(y, Stat::Strength) == 10.0f && permanent(y, Stat::Strength) == 10.0f);
    AGI_EXPECT(stat(y, Stat::MoveSpeed) > 1.3f && permanent(y, Stat::MoveSpeed) == 0.0f && y.active(ManifestationKind::Enhancement) == 1u);
    // A save made now holds the character, not the effects on it.
    std::vector<u8> bytes;
    AGI_EXPECT(y.game.saveProgression(bytes));
    // Development while they are on lands under them.
    useStation(y, "progress_station_training");
    y.run(21.0f);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u);
    AGI_EXPECT(stat(y, Stat::Strength) == 10.0f && stat(y, Stat::MoveSpeed) == 1.0f);           // the temporary is gone
    AGI_EXPECT(permanent(y, Stat::Will) >= will && vitalMax(y, Resource::Mana) >= manaMax);       // the permanent is not
    AGI_EXPECT(stat(y, Stat::Will) == permanent(y, Stat::Will) && baseOf(y, Stat::Will) == permanent(y, Stat::Will));
    // Nor does a reset of the yard, a defeat or a new combatant take it.
    const Snapshot before = snapshot(y);
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(snapshot(y) == before && vitalMax(y, Resource::Mana) == before.permanent[static_cast<usize>(Stat::MaxMana)] + 40.0f + 6.0f * before.permanent[static_cast<usize>(Stat::Intelligence)]);
    y.load();
    y.run(0.5f);
    AGI_EXPECT(snapshot(y) == before && stat(y, Stat::Will) == before.permanent[static_cast<usize>(Stat::Will)]);
    // The save from under the effects restores Strength 10, not 18.
    Yard other;
    other.run(0.5f);
    AGI_EXPECT(other.game.loadProgression(bytes) == RestoreStatus::Ok && stat(other, Stat::Strength) == 10.0f && permanent(other, Stat::Will) == will &&
               vitalMax(other, Resource::Mana) == manaMax);
    report(std::format("after effects ended, a reset and a reload: Will {:.0f} ({:+.0f}), maximum mana {:.0f} ({:+.0f} permanent), Strength {:.0f}",
                       stat(y, Stat::Will), p.growth(kPlayerCharacter, Stat::Will), vitalMax(y, Resource::Mana),
                       p.growth(kPlayerCharacter, Stat::MaxMana), stat(y, Stat::Strength)));
}

// ---------------------------------------------------------------------------
// E: a capability acquired once
// ---------------------------------------------------------------------------
void testExperimentE() {
    report("\n== E: a unique capability ==");
    Yard y;
    y.run(1.0f);
    const ProgressionWorld& p = prog(y);
    // Before: the technique is not in the repertoire at all.
    y.select(Ability::AnchoredZone);
    AGI_EXPECT(y.game.ability() != Ability::AnchoredZone && !p.hasUnlock(kPlayerCharacter, unlock::Anchoring));

    useStation(y, "progress_station_unique");
    AGI_EXPECT(p.hasUnlock(kPlayerCharacter, unlock::Anchoring) && p.knows(kPlayerCharacter, knowledge::AnchoredZone) &&
               p.sourceUses(kPlayerCharacter, source::Vestige) == 1u && said(y, "Ancoragem"));
    report(std::format("acquired: '{}'", y.game.message()));
    const Snapshot once = snapshot(y);

    // Again, twenty times: nothing.
    for (int i = 0; i < 20; ++i) {
        useStation(y, "progress_station_unique");
    }
    AGI_EXPECT(snapshot(y) == once && std::popcount(p.get(kPlayerCharacter)->unlocks) == 1 && said(y, "nada mais"));
    AGI_EXPECT(p.preview(kPlayerCharacter, source::Vestige).status == AcquireStatus::Exhausted);
    report(std::format("again: '{}'", y.game.message()));
    // The stone destroyed and made again (a reload: another body, another handle): the source is the same source.
    const BodyHandle stone = y.find("progress_station_unique");
    y.load();
    y.run(0.5f);
    AGI_EXPECT(y.game.stations().size() == 4u && !y.world.isAlive(stone) && y.find("progress_station_unique") != stone);
    useStation(y, "progress_station_unique");
    AGI_EXPECT(snapshot(y) == once && said(y, "nada mais"));

    // The capability is real: a zone of fire set on the wooden crate, with no bolt.
    y.stand(kElementsYard);
    y.select(Ability::AnchoredZone);
    AGI_EXPECT(y.game.ability() == Ability::AnchoredZone && y.game.abilityEntry(Ability::AnchoredZone).usable());
    const f32 mana = vital(y, Resource::Mana);
    y.lookAt(y.body("element_wood_crate").position);
    y.press(&PlayerCommands::cast);
    const f32 paid = mana - vital(y, Resource::Mana);
    AGI_EXPECT(y.active(ManifestationKind::ElementZone) == 1u && y.active(ManifestationKind::ElementBolt) == 0u &&
               near(paid, y.game.config().rules.anchoredZoneMana, 0.05f));
    y.run(3.0f);
    const elements::ObjectView crate = y.game.elements().inspect(y.find("element_wood_crate"));
    AGI_EXPECT(crate.tracked && crate.temperature > 150.0f && pointsOf(y, skill::Fire) > 0.0f);
    report(std::format("used: a zone of fire anchored on the crate, {:.0f} mana; 3 s later the crate is at {:.0f} C{}; {:.1f} points of fire", paid,
                       crate.temperature, crate.burning ? ", burning" : "", pointsOf(y, skill::Fire)));
    // Z chooses what it is made of, and with it what it practises.
    y.press(&PlayerCommands::nextVariant);
    AGI_EXPECT(y.game.zoneElement() == Element::Frost && y.game.skillOf(Ability::AnchoredZone) == skill::Frost &&
               y.game.fieldVariant() == FieldVariant::Light); // the gravity field's own choice was not touched
}

// ---------------------------------------------------------------------------
// F: the same manifestation before and after; every factor once
// ---------------------------------------------------------------------------
void testExperimentF() {
    report("\n== F: proficiency and cost ==");
    const CombatRules rules{};
    struct Measured {
        f32 fireCost, fireIntensity, arcanePower, slashDamage, fieldDuration, enhancementDuration, lightStamina, guardStamina, guardBlocked,
            capacity;
    };
    const auto measure = [&](Yard& y) {
        Measured m{};
        m.arcanePower = stat(y, Stat::ArcanePower);
        m.capacity    = y.game.absorberCapacity();
        // A bolt of fire into the sky: what it costs and what it carries.
        y.stand(kElementsYard);
        y.rest();
        f32 mana = vital(y, Resource::Mana);
        cast(y, Ability::Fire, kElementsYard + Vec3{8.0f, 6.0f, 0.0f});
        m.fireCost = mana - vital(y, Resource::Mana);
        const Manifestation* bolt = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::ElementBolt));
        m.fireIntensity = bolt != nullptr ? bolt->intensity : 0.0f;
        y.run(1.5f);
        // An energy slash at the common target, from where the blade of the swing does not reach it.
        standBefore(y, "arcana_target_2", 4.5f);
        y.rest();
        y.select(Ability::EnergySlash);
        const f32 health = healthOf(y, "arcana_target_2");
        y.press(&PlayerCommands::cast);
        y.run(1.0f);
        m.slashDamage = health - healthOf(y, "arcana_target_2");
        // A gravity field and an enhancement: how long they are made to last.
        y.stand(kArcanaSpot);
        y.rest();
        cast(y, Ability::GravityField, kBareRock);
        const Manifestation* field = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::GravityField));
        m.fieldDuration = field != nullptr ? field->duration : 0.0f;
        y.select(Ability::Enhancement);
        y.rest();
        y.press(&PlayerCommands::cast);
        const Manifestation* boost = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::Enhancement));
        m.enhancementDuration = boost != nullptr ? boost->duration : 0.0f;
        y.press(&PlayerCommands::endEffect);
        y.press(&PlayerCommands::resetExperiment);
        // A light attack: stamina when it begins.
        const f32 stamina = vital(y, Resource::Stamina);
        y.press(&PlayerCommands::lightAttack);
        m.lightStamina = stamina - vital(y, Resource::Stamina);
        y.run(0.8f);
        // A cut of the emitter parried with plain steel: what the guard stopped, and what that cost.
        y.character->teleport(kInTheLane);
        y.tick();
        y.rest();
        const Emitter& emitter = openEmitter(y);
        y.lookAt(emitter.muzzle);
        PlayerCommands guard{};
        guard.guardHeld = true;
        y.run(0.3f, guard);
        const f32 before = vital(y, Resource::Stamina);
        takeShot(y, emitter, guard);
        m.guardBlocked = y.game.lastTaken().blocked;
        m.guardStamina = before - vital(y, Resource::Stamina);
        return m;
    };

    Yard y;
    y.run(1.0f);
    const Measured novice = measure(y);
    AGI_EXPECT(novice.fireCost == rules.fireMana && novice.fireIntensity == novice.arcanePower && novice.arcanePower == 1.0f);
    AGI_EXPECT(near(novice.slashDamage, rules.slashDamage, 1.0e-3f) && novice.fieldDuration == 14.0f && novice.enhancementDuration == 10.0f);
    AGI_EXPECT(novice.lightStamina == rules.lightAttackStamina && near(novice.guardStamina, 1.2f * novice.guardBlocked, 0.05f) && novice.capacity == 100.0f);

    // The experienced character of the bench: levels 3 in fire, slash and gravity, 2 in enhancement and artifacts, 4 with the blade.
    y.press(&PlayerCommands::benchNextProfile);
    y.press(&PlayerCommands::benchNextProfile);
    AGI_EXPECT(y.game.profile() == Profile::Veteran && levelOf(y, skill::Fire) == 3u && levelOf(y, skill::Blade) == 4u);
    const Measured veteran = measure(y);
    // Cost: the rule's price times the skill's factor. Nothing else touches it.
    AGI_EXPECT(near(veteran.fireCost, rules.fireMana * 0.88f, 1.0e-3f));
    // Intensity: ArcanePower (the attribute's share) times the skill's factor, once. Not squared, not applied again at the hit.
    AGI_EXPECT(near(veteran.arcanePower, 1.06f, 1.0e-5f) && near(veteran.fireIntensity, veteran.arcanePower * 1.09f, 1.0e-4f));
    AGI_EXPECT(near(veteran.slashDamage, rules.slashDamage * veteran.arcanePower * 1.09f, 0.01f));
    AGI_EXPECT(near(veteran.fieldDuration, 14.0f * 1.18f, 1.0e-3f) && near(veteran.enhancementDuration, 10.0f * 1.16f, 1.0e-3f));
    AGI_EXPECT(near(veteran.lightStamina, rules.lightAttackStamina * 0.88f, 1.0e-3f));
    // The guard stops what it stopped before, and pays 88% of the price for it.
    AGI_EXPECT(veteran.guardBlocked > 0.0f && near(veteran.guardStamina, 1.2f * 0.88f * veteran.guardBlocked, 0.05f));
    AGI_EXPECT(near(veteran.capacity, 116.0f, 1.0e-3f));
    report(std::format("fire: {:.2f} mana at intensity {:.3f}  ->  {:.2f} mana at {:.3f} (ArcanePower {:.2f} x 1.09)", novice.fireCost,
                       novice.fireIntensity, veteran.fireCost, veteran.fireIntensity, veteran.arcanePower));
    report(std::format("energy slash on the common target: {:.2f}  ->  {:.2f} damage; field {:.1f} -> {:.2f} s; enhancement {:.1f} -> {:.1f} s",
                       novice.slashDamage, veteran.slashDamage, novice.fieldDuration, veteran.fieldDuration, novice.enhancementDuration,
                       veteran.enhancementDuration));
    report(std::format("light attack {:.1f} -> {:.2f} stamina; guard {:.2f} -> {:.2f} stamina for {:.1f} and {:.1f} stopped; absorbing sword {:.0f} -> {:.0f}",
                       novice.lightStamina, veteran.lightStamina, novice.guardStamina, veteran.guardStamina, novice.guardBlocked,
                       veteran.guardBlocked, novice.capacity, veteran.capacity));
    // No cost becomes irrelevant, and no intensity leaves the range it is bounded to, at the last level of everything.
    ProgressionWorld& p = y.game.progression();
    for (const progression::SkillDef& def : p.catalog().skills()) {
        p.setPoints(kPlayerCharacter, def.id, p.pointsForLevel(p.config().maxLevel));
    }
    for (const AbilityEntry& entry : y.game.repertoire()) {
        AGI_EXPECT(entry.cost >= 0.6f * (entry.ability == Ability::Singularity ? rules.singularityMana : 4.0f) - 1.0e-3f && entry.cost > 0.0f);
    }
    AGI_EXPECT(near(y.game.abilityEntry(Ability::Fire).cost, rules.fireMana * 0.6f, 1.0e-3f) && y.game.absorberCapacity() == 180.0f);
    y.game.rpg().config().powerPerIntelligence = 10.0f; // an absurd attribute rule on top
    p.setOrigin(kPlayerCharacter, Stat::Intelligence, 100.0f);
    y.stand(kElementsYard);
    y.rest();
    cast(y, Ability::Fire, kElementsYard + Vec3{8.0f, 6.0f, 0.0f});
    const Manifestation* bolt = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::ElementBolt));
    AGI_EXPECT(bolt != nullptr && bolt->intensity == y.game.config().maxCastIntensity && stat(y, Stat::ArcanePower) == 4.0f);
}

// ---------------------------------------------------------------------------
// G: the state saved, changed and restored
// ---------------------------------------------------------------------------
void testExperimentG() {
    report("\n== G: persistence ==");
    Yard y;
    y.run(1.0f);
    // A character with something in every part: practised for real, taught, grown, with a unique capability.
    y.press(&PlayerCommands::benchNextProfile);
    y.press(&PlayerCommands::benchNextProfile); // the experienced one
    useStation(y, "progress_station_unique");
    useStation(y, "progress_station_knowledge"); // nothing left for it to learn there
    practiseGravity(y, 4);
    useStation(y, "progress_station_training");
    y.press(&PlayerCommands::benchNextBuild); // another set of attributes to start from
    const Snapshot saved = snapshot(y);
    const f32 manaMax    = vitalMax(y, Resource::Mana);
    AGI_EXPECT(saved.unlocks != 0u && saved.practice > 100.0f && levelOf(y, skill::Gravity) == 4u && saved.permanent[static_cast<usize>(Stat::Strength)] == 19.0f);

    std::vector<u8> bytes;
    AGI_EXPECT(y.game.saveProgression(bytes) && !bytes.empty());
    report(std::format("saved: {} bytes; practice {:.0f}, maximum mana {:.0f}, knowledge {:#x}, unlocks {:#x}", bytes.size(), saved.practice,
                       manaMax, saved.knowledge, saved.unlocks));

    // Changed: another character altogether.
    y.game.setProfile(Profile::Novice);
    AGI_EXPECT(!(snapshot(y) == saved) && vitalMax(y, Resource::Mana) == 88.0f && y.game.ability() == Ability::Telekinesis);
    // Damaged bytes are refused whole, and say why.
    std::vector<u8> damaged = bytes;
    damaged[damaged.size() / 2] ^= 0x10u;
    const Snapshot novice = snapshot(y);
    AGI_EXPECT(y.game.loadProgression(damaged) == RestoreStatus::BadChecksum && snapshot(y) == novice && said(y, "NÃO restaurada"));
    AGI_EXPECT(y.game.loadProgression(std::span<const u8>(bytes.data(), bytes.size() - 9)) != RestoreStatus::Ok && snapshot(y) == novice);
    AGI_EXPECT(y.game.loadProgression({}) == RestoreStatus::TooShort && snapshot(y) == novice && y.game.profile() == Profile::Novice);
    // Somebody else's progression is not the player's.
    ProgressionWorld elsewhere;
    registerProgressionContent(elsewhere.catalog());
    elsewhere.createCharacter(77);
    elsewhere.grow(77, Stat::MaxMana, 250.0f);
    std::vector<u8> stranger;
    elsewhere.save(77, stranger);
    AGI_EXPECT(y.game.loadProgression(stranger) == RestoreStatus::BadCharacter && snapshot(y) == novice && prog(y).count() == 1u);

    // Restored: the permanent attributes, the knowledge, the proficiency and the unlocks, as they were.
    AGI_EXPECT(y.game.loadProgression(bytes) == RestoreStatus::Ok && snapshot(y) == saved && y.game.profile() == Profile::Restored);
    AGI_EXPECT(vitalMax(y, Resource::Mana) == manaMax && stat(y, Stat::Strength) == 19.0f && levelOf(y, skill::Gravity) == 4u);
    AGI_EXPECT(prog(y).hasUnlock(kPlayerCharacter, unlock::Anchoring) && prog(y).knows(kPlayerCharacter, knowledge::Singularity));
    // What sources gave before the save is still given; nothing can be acquired twice by saving and loading.
    useStation(y, "progress_station_unique");
    for (int i = 0; i < 4; ++i) {
        useStation(y, "progress_station_capacity");
    }
    AGI_EXPECT(snapshot(y) == saved);
    // A reload of the scene after it: still the same character.
    y.load();
    y.run(0.5f);
    AGI_EXPECT(snapshot(y) == saved && vitalMax(y, Resource::Mana) == manaMax);

    // In another run of the game (a game that never saw this character): the same.
    Yard later;
    later.run(0.5f);
    AGI_EXPECT(later.game.loadProgression(bytes) == RestoreStatus::Ok && snapshot(later) == saved && vitalMax(later, Resource::Mana) == manaMax);
    std::vector<u8> again;
    AGI_EXPECT(later.game.saveProgression(again) && again == bytes);
    // And it plays as it did: the same cost for the same cast.
    AGI_EXPECT(later.game.abilityEntry(Ability::GravityField).cost == y.game.abilityEntry(Ability::GravityField).cost &&
               near(later.game.abilityEntry(Ability::GravityField).cost, 25.0f * 0.84f, 1.0e-3f));
    report(std::format("restored over a novice, after a reload and in another game: the same state; saved again, the same {} bytes", again.size()));
    report("this is the state of progression only: the world, the yard and the player's place are not in it");
}

// ---------------------------------------------------------------------------
// Every skill gains from the results of its own system
// ---------------------------------------------------------------------------
void testSystems() {
    report("\n== Practice from the results of each system ==");
    const auto line = [](const Yard& y, std::string_view what, DefId id) {
        report(std::format("{}: {:.1f} points of {} (last: '{}', {})", what, pointsOf(y, id), prog(y).catalog().skill(id)->name,
                           y.game.lastGain().what, progression::practiceNoteName(y.game.lastGain().note)));
    };
    // Elements: a bolt of fire on a living target, and the heat that then hurts it.
    {
        Yard y;
        y.run(1.0f);
        y.stand(kElementsYard);
        cast(y, Ability::Fire, y.body("element_target_1").position + Vec3{0.0f, 0.3f, 0.0f});
        y.run(0.6f);
        const f32 onLanding = pointsOf(y, skill::Fire);
        AGI_EXPECT(near(onLanding, 10.0f, 0.5f) || onLanding > 10.0f);
        y.run(4.0f);
        AGI_EXPECT(pointsOf(y, skill::Fire) > onLanding + 5.0f && healthOf(y, "element_target_1") < 100.0f);
        line(y, "fire on a living target", skill::Fire);
        // Frost on a puddle: no health anywhere, and matter changed.
        y.rest();
        cast(y, Ability::Frost, Vec3{46.0f, 2.41f, 32.0f});
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Frost) > 0.0f);
        line(y, "frost on a puddle", skill::Frost);
        // Lightning through the mineral puddle to the targets in it.
        y.rest();
        cast(y, Ability::Lightning, Vec3{46.2f, 2.41f, 32.5f});
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Lightning) > 0.0f);
        line(y, "lightning through wet ground", skill::Lightning);
        // Water over a target; wind on the four masses of the lane.
        y.rest();
        cast(y, Ability::Water, y.body("element_target_6").position + Vec3{0.0f, 0.4f, 0.0f});
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Water) > 0.0f);
        line(y, "water on a target", skill::Water);
        y.stand({42.0f, 2.45f, 37.6f});
        y.rest();
        cast(y, Ability::Wind, {46.0f, 2.65f, 37.6f});
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Wind) > 5.0f);
        line(y, "wind on four masses", skill::Wind);
        // A gust into the open sky moves nothing.
        const f32 wind = pointsOf(y, skill::Wind);
        y.rest();
        cast(y, Ability::Wind, Vec3{42.0f, 30.0f, 37.6f});
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Wind) == wind);
        // None of it was any other skill's.
        AGI_EXPECT(pointsOf(y, skill::Telekinesis) == 0.0f && pointsOf(y, skill::Blade) == 0.0f && pointsOf(y, skill::Artifacts) == 0.0f);
    }
    // Sword and Arcana.
    {
        Yard y;
        y.run(1.0f);
        standBefore(y, "arcana_target_2");
        y.press(&PlayerCommands::heavyAttack);
        y.run(1.0f);
        AGI_EXPECT(near(pointsOf(y, skill::Blade), 25.0f, 0.5f) && healthOf(y, "arcana_target_2") == 70.0f); // 30 of damage over 12
        line(y, "a heavy attack that took 30", skill::Blade);
        // A blow through the air: paid for, begun, and an attempt to the end.
        const u64 awards = prog(y).stats().awards;
        y.stand(kArcanaSpot);
        y.look({-1.0f, 0.0f, 0.0f});
        y.run(1.0f); // the gain of a moment ago is no longer what the HUD is showing
        y.rest();
        const f32 stamina = vital(y, Resource::Stamina);
        y.press(&PlayerCommands::lightAttack);
        y.run(0.8f);
        AGI_EXPECT(prog(y).stats().awards == awards && near(pointsOf(y, skill::Blade), 25.0f, 0.5f) && vital(y, Resource::Stamina) < stamina);
        AGI_EXPECT(y.game.lastGain().stage == PracticeStage::Attempt && y.game.lastGain().skill == skill::Blade);
        // The stool sent flying is something, if not much.
        standBefore(y, "arcana_target_stool", 1.2f);
        y.lookAt(y.body("arcana_target_stool").position);
        y.rest();
        y.press(&PlayerCommands::lightAttack);
        y.run(0.8f);
        const f32 afterStool = pointsOf(y, skill::Blade);
        AGI_EXPECT(afterStool > 25.5f && afterStool < 30.0f);
        // The energy slash, on a target.
        standBefore(y, "arcana_target_4", 4.5f);
        y.rest();
        y.select(Ability::EnergySlash);
        y.press(&PlayerCommands::cast);
        y.run(1.0f);
        AGI_EXPECT(near(pointsOf(y, skill::EnergySlash), 15.0f, 0.5f)); // 18 of damage over 12
        line(y, "an energy slash that took 18", skill::EnergySlash);
        // Thrown by telekinesis into a target: the blunt damage is practice of telekinesis.
        y.press(&PlayerCommands::resetExperiment);
        y.stand(kByTheCrates);
        cast(y, Ability::Telekinesis, y.body("arcana_light_crate_1").position);
        AGI_EXPECT(y.game.isHolding());
        const f32 held = pointsOf(y, skill::Telekinesis);
        y.lookAt(y.body("arcana_target_4").position + Vec3{0.0f, 0.5f, 0.0f});
        y.run(1.6f);
        const f32 health = healthOf(y, "arcana_target_4");
        y.press(&PlayerCommands::throwObject);
        y.run(1.5f);
        if (healthOf(y, "arcana_target_4") < health) {
            AGI_EXPECT(pointsOf(y, skill::Telekinesis) > held + 1.0f);
            line(y, "a crate thrown into a target", skill::Telekinesis);
        }
        // Running, and a jump: stamina really spent.
        y.press(&PlayerCommands::resetExperiment);
        const f32 yaw = math::radians(y.manifest.spawnYawDegrees());
        y.stand(y.manifest.spawnPosition());
        CharacterInput in{};
        in.move   = {std::sin(yaw), 0.0f, std::cos(yaw)};
        in.sprint = true;
        const f32 rested = vital(y, Resource::Stamina);
        y.run(2.0f, {}, in);
        AGI_EXPECT(vital(y, Resource::Stamina) < rested - 8.0f && pointsOf(y, skill::Athletics) > 0.8f);
        const f32 ran = pointsOf(y, skill::Athletics);
        CharacterInput jump{};
        jump.jumpPressed = true;
        y.tick({}, jump);
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Athletics) > ran);
        line(y, "two seconds of running and a jump", skill::Athletics);
    }
    // Artifacts: somebody else's magic sent back, ended and taken; and one's own, undone.
    {
        Yard y;
        y.run(1.0f);
        y.character->teleport(kInTheLane);
        y.tick();
        const Emitter& emitter = openEmitter(y);
        y.lookAt(emitter.muzzle);
        PlayerCommands guard{};
        guard.guardHeld = true;
        y.select(Sword::Reflector);
        AGI_EXPECT(takeShot(y, emitter, guard));
        const f32 reflected = pointsOf(y, skill::Artifacts);
        // The reflection itself, and then the cut that landed on who cast it: both the artifact's doing.
        AGI_EXPECT(reflected > 12.0f && pointsOf(y, skill::EnergySlash) == 0.0f && pointsOf(y, skill::Blade) == 0.0f);
        line(y, "an emitter's cut reflected back into it", skill::Artifacts);
        y.select(Sword::Nullifier);
        AGI_EXPECT(takeShot(y, emitter, guard) && pointsOf(y, skill::Artifacts) > reflected + 3.0f);
        const f32 nullified = pointsOf(y, skill::Artifacts);
        y.select(Sword::Absorber);
        AGI_EXPECT(takeShot(y, emitter, guard) && pointsOf(y, skill::Artifacts) > nullified + 3.0f && y.game.charge() > 0.0f);
        line(y, "then one nullified and one absorbed", skill::Artifacts);
        // One's own enhancement stripped by raising the nullifying blade: worth little.
        y.stand(kArcanaSpot);
        y.select(Sword::Nullifier);
        y.select(Ability::Enhancement);
        y.rest();
        y.press(&PlayerCommands::cast);
        AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u);
        const f32 before = pointsOf(y, skill::Artifacts);
        y.run(0.5f, guard);
        AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u);
        const f32 own = pointsOf(y, skill::Artifacts) - before;
        AGI_EXPECT(own > 0.0f && own < 2.0f);
        report(std::format("one's own enhancement stripped by the nullifying blade: {:.2f} points (a foreign one is worth about 12)", own));
        // The rules of the swords are what they were: nothing here changed what a blade may do.
        AGI_EXPECT(y.game.arcana().config().maxReflections == 3u && y.game.config().absorberCapacity == 100.0f);
    }
    // Enhancement: a cast alone is nothing; what the body does while it lasts is.
    {
        Yard y;
        y.run(1.0f);
        standBefore(y, "arcana_target_1");
        y.select(Ability::Enhancement);
        y.press(&PlayerCommands::cast);
        y.run(0.5f);
        AGI_EXPECT(pointsOf(y, skill::Enhancement) == 0.0f);
        y.press(&PlayerCommands::heavyAttack);
        y.run(1.0f);
        AGI_EXPECT(pointsOf(y, skill::Enhancement) > 1.0f && pointsOf(y, skill::Blade) > pointsOf(y, skill::Enhancement));
        line(y, "a heavy attack while enhanced", skill::Enhancement);
    }
}

// ---------------------------------------------------------------------------
void testNovice() {
    report("\n== A novice ==");
    Yard y;
    y.run(1.0f);
    y.press(&PlayerCommands::benchNextProfile);
    const ProgressionWorld& p = prog(y);
    AGI_EXPECT(y.game.profile() == Profile::Novice && vitalMax(y, Resource::Mana) == 88.0f && stat(y, Stat::Intelligence) == 8.0f &&
               near(stat(y, Stat::ArcanePower), 0.94f, 1.0e-5f));
    // One technique. The round stays on it; the key of the elements finds none.
    u32 known = 0;
    for (const AbilityEntry& entry : y.game.repertoire()) {
        known += entry.known ? 1u : 0u;
    }
    AGI_EXPECT(known == 1u && y.game.ability() == Ability::Telekinesis);
    y.press(&PlayerCommands::nextAbility);
    AGI_EXPECT(y.game.ability() == Ability::Telekinesis);
    y.press(&PlayerCommands::nextElement);
    AGI_EXPECT(y.game.ability() == Ability::Telekinesis && said(y, "nenhuma técnica elemental"));
    // What it does not know it cannot cast, whatever selects it.
    y.stand(kElementsYard);
    const f32 mana = vital(y, Resource::Mana);
    for (const Ability ability : {Ability::Fire, Ability::GravityField, Ability::Enhancement, Ability::Singularity, Ability::AnchoredZone}) {
        PlayerCommands direct{};
        direct.selectAbility = static_cast<i32>(ability);
        y.tick(direct);
        y.press(&PlayerCommands::cast);
    }
    AGI_EXPECT(y.game.ability() == Ability::Telekinesis && vital(y, Resource::Mana) == mana && y.game.arcana().stats().castTotal <= 2u);

    // The station of teachings gives what asks for nothing first, in its order: enhancement, fire, frost, water, wind.
    const DefId expected[] = {knowledge::Enhancement, knowledge::Fire, knowledge::Frost, knowledge::Water, knowledge::Wind};
    for (const DefId id : expected) {
        AGI_EXPECT(!p.knows(kPlayerCharacter, id));
        useStation(y, "progress_station_knowledge");
        AGI_EXPECT(p.knows(kPlayerCharacter, id));
    }
    // Then it has only what asks for something: the first of them says what.
    useStation(y, "progress_station_knowledge");
    AGI_EXPECT(!p.knows(kPlayerCharacter, knowledge::GravityField) && said(y, "Telecinese no grau 1"));
    report(std::format("with five lessons taken: '{}'", y.game.message()));
    // Practice opens the next: telekinesis to level 1, then the field of gravity is taught, and the singularity after it.
    practiseTelekinesis(y, 1);
    useStation(y, "progress_station_knowledge");
    AGI_EXPECT(p.knows(kPlayerCharacter, knowledge::GravityField));
    useStation(y, "progress_station_knowledge");
    AGI_EXPECT(p.knows(kPlayerCharacter, knowledge::Singularity));
    // Lightning waits for fire to be practised, the slash for the blade, the principle for more telekinesis.
    useStation(y, "progress_station_knowledge");
    AGI_EXPECT(!p.knows(kPlayerCharacter, knowledge::Lightning) && !p.knows(kPlayerCharacter, knowledge::EnergySlash) &&
               !p.knows(kPlayerCharacter, knowledge::SustainEconomy));
    // What it learned it can now select and cast: fire, for 14 mana at a novice's intensity.
    y.stand(kElementsYard);
    y.rest();
    cast(y, Ability::Fire, kElementsYard + Vec3{8.0f, 6.0f, 0.0f});
    const Manifestation* bolt = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::ElementBolt));
    AGI_EXPECT(y.game.ability() == Ability::Fire && bolt != nullptr && near(bolt->intensity, 0.94f, 1.0e-5f));
    report(std::format("a novice: {:.0f} of mana, intensity {:.2f}; 8 of 11 techniques known after practice opened the way", vitalMax(y, Resource::Mana),
                       bolt != nullptr ? bolt->intensity : 0.0f));
    // No global level anywhere: what gated each lesson was a skill, or another thing known.
    for (const progression::SourceDef& def : p.catalog().sources()) {
        for (usize i = 0; i < def.requirementCount; ++i) {
            AGI_EXPECT(def.requirements[i].kind != progression::RequirementKind::Permanent);
        }
    }
}

// ---------------------------------------------------------------------------
void testLifecycle() {
    report("\n== Reset, reload, defeat ==");
    Yard y;
    y.run(1.0f);
    useStation(y, "progress_station_capacity");
    useStation(y, "progress_station_unique");
    standBefore(y, "arcana_target_2");
    y.press(&PlayerCommands::heavyAttack);
    y.run(1.0f);
    const Snapshot before = snapshot(y);
    AGI_EXPECT(before.practice > 20.0f && before.unlocks != 0u);
    const rpg::CombatantHandle firstBody = y.game.player();

    // A reset of the yard: every combatant rested and whole; the character as it was.
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(snapshot(y) == before && healthOf(y, "arcana_target_2") == 100.0f && vital(y, Resource::Mana) == 115.0f);
    // Reloads: a new combatant each time, the same character, nothing granted again.
    for (int i = 0; i < 4; ++i) {
        y.load();
        y.run(0.3f);
        AGI_EXPECT(snapshot(y) == before && y.game.player() != firstBody && prog(y).combatantOf(kPlayerCharacter) == y.game.player());
        AGI_EXPECT(vitalMax(y, Resource::Mana) == 115.0f && vital(y, Resource::Mana) == 115.0f && y.game.stations().size() == 4u);
        useStation(y, "progress_station_unique");
        AGI_EXPECT(snapshot(y) == before);
    }
    AGI_EXPECT(prog(y).count() == 1u && prog(y).sourceUses(kPlayerCharacter, source::ParcelA) == 1u);
    // Defeated by the emitter, and revived by the reset: what was learned and developed is not lost with a life.
    y.character->teleport({43.2f, 2.45f, -26.0f});
    y.lookAt(openEmitter(y).muzzle);
    for (int i = 0; i < 30 * 120 && !y.game.isDefeated(); ++i) {
        y.tick();
    }
    AGI_EXPECT(y.game.isDefeated() && snapshot(y) == before);
    // The defeated practise nothing and acquire nothing.
    useStation(y, "progress_station_capacity");
    AGI_EXPECT(snapshot(y) == before);
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(!y.game.isDefeated() && snapshot(y) == before && vitalMax(y, Resource::Mana) == 115.0f);
    // Killing the same target again after each reset is practice each time, and never a prize: there is none for a kill.
    const f32 blade = pointsOf(y, skill::Blade);
    for (int round = 0; round < 3; ++round) {
        y.press(&PlayerCommands::resetExperiment);
        standBefore(y, "arcana_target_4"); // the vulnerable one: two heavy attacks
        for (int i = 0; i < 2; ++i) {
            y.rest();
            y.press(&PlayerCommands::heavyAttack);
            y.run(1.0f);
        }
    }
    const f32 gained = pointsOf(y, skill::Blade) - blade;
    AGI_EXPECT(gained > 0.0f && gained <= 6.0f * 30.0f && y.game.rpg().get(y.game.player())->kills >= 0u);
    report(std::format("progression after a reset, four reloads and a defeat: unchanged; three rounds of the same kill: {:.1f} points of blade", gained));
}

// ---------------------------------------------------------------------------
void testRepertoire() {
    report("\n== The repertoire, as a menu will ask for it ==");
    Yard y;
    y.run(0.5f);
    y.press(&PlayerCommands::benchNextProfile);
    y.press(&PlayerCommands::benchNextProfile); // the experienced one: ten known, one waiting for a capability
    const std::array<AbilityEntry, kAbilityTotal> all = y.game.repertoire();
    u32 perCategory[kAbilityCategoryCount]{};
    for (u32 i = 0; i < kAbilityTotal; ++i) {
        const AbilityEntry& e = all[i];
        AGI_EXPECT(static_cast<u32>(e.ability) == i && e.name == abilityName(e.ability) && e.category == abilityCategory(e.ability));
        AGI_EXPECT(e.cost > 0.0f && e.skill != progression::kNoDef && e.knowledge != progression::kNoDef);
        AGI_EXPECT(e.level == levelOf(y, e.skill));
        ++perCategory[static_cast<usize>(e.category)];
        report(std::format("  {:22} {:24} {} · level {} · {:5.1f} mana{}{}{}", abilityCategoryName(e.category), e.name,
                           e.known ? "known  " : "unknown", e.level, e.cost, e.unlocked ? "" : " · needs a capability",
                           e.controlled ? "" : " · needs control", e.withinCapacity ? "" : " · beyond the reserve"));
    }
    AGI_EXPECT(perCategory[0] == 4u && perCategory[1] == 1u && perCategory[2] == 1u && perCategory[3] == 6u); // 4 of motion since v0.6.7C
    AGI_EXPECT(all[9].known && all[9].usable() && !all[10].known);
    AGI_EXPECT(all[11].ability == Ability::Reorientation && all[11].known && all[11].usable()); // v0.6.7C
    // Direct selection: what a menu, a favourite or a shortcut does. Known: selected. Unknown or absurd: refused.
    for (const Ability ability : {Ability::Wind, Ability::Singularity, Ability::Telekinesis, Ability::Lightning}) {
        PlayerCommands direct{};
        direct.selectAbility = static_cast<i32>(ability);
        y.tick(direct);
        AGI_EXPECT(y.game.ability() == ability);
    }
    for (const i32 bad : {static_cast<i32>(Ability::AnchoredZone), static_cast<i32>(kAbilityTotal), 999, -5}) { // "11" until v0.6.7C made it a technique
        PlayerCommands direct{};
        direct.selectAbility = bad;
        y.tick(direct);
        AGI_EXPECT(y.game.ability() == Ability::Lightning);
    }
    // The round goes through the ten that are known and comes back.
    y.select(Ability::Telekinesis);
    for (u32 i = 0; i < 10; ++i) {
        y.press(&PlayerCommands::nextAbility);
        AGI_EXPECT(y.game.ability() != Ability::AnchoredZone);
    }
    AGI_EXPECT(y.game.ability() == Ability::Telekinesis);
}

// The same hold at 60, 120 and 240 ticks a second: the same practice.
void testTickRate() {
    f32 reference = 0.0f;
    std::string line;
    for (const f32 rate : {60.0f, 120.0f, 240.0f}) {
        Yard y;
        y.dt = 1.0f / rate;
        y.run(1.0f);
        AGI_EXPECT(takeBarrel(y));
        y.run(6.0f);
        const f32 points = pointsOf(y, skill::Telekinesis);
        reference        = reference == 0.0f ? points : reference;
        AGI_EXPECT(points > 10.0f && near(points, reference, 0.06f * reference));
        line += std::format(" {:.0f} Hz {:.2f}", rate, points);
    }
    report("\n== Tick rate: 6 s holding the barrel:" + line + " points ==");
}

void testSteadyState() {
    Yard y;
    y.run(2.0f); // settle
    CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    y.run(10.0f);
    CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== 1200 idle ticks of the game with progression: {} allocations{} ==", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
    AGI_EXPECT(practised(y) == 0.0f && prog(y).stats().reports == 0u); // nothing happened: nothing was even asked

    // Busy: the barrel held (practice reported in every tick) under a gravity field (sampled every second).
    AGI_EXPECT(takeBarrel(y));
    y.run(2.0f);
    const u64 reports = prog(y).stats().reports;
    before            = MemoryTracker::captureSnapshot();
    y.run(4.0f);
    delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("== 480 ticks holding the barrel: {} practice reports, {} allocations ==", prog(y).stats().reports - reports, delta.allocations));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
    AGI_EXPECT(prog(y).stats().reports - reports >= 470u && prog(y).stats().actionsRefused == 0u);
}

// `--bench`: the game's tick idle and with practice reported in every tick.
void bench() {
    using Clock = std::chrono::steady_clock;
    Yard y;
    y.run(2.0f);
    const auto time = [&](int ticks) {
        const auto t0 = Clock::now();
        for (int i = 0; i < ticks; ++i) {
            y.game.tick({}, y.aim(), *y.character, y.dt);
        }
        const f64 game = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / ticks;
        for (int i = 0; i < ticks; ++i) { // and the world goes on
            y.character->update({}, y.dt);
            y.world.stepFixed(y.dt);
        }
        return game;
    };
    const f64 idle = time(24000);
    (void)takeBarrel(y);
    y.run(2.0f);
    y.game.config().rules.telekinesisManaPerSecond = 0.0f; // held for as long as the measurement takes
    y.game.config().rules.telekinesisManaPerLoad   = 0.0f;
    const u64 reports = y.game.progression().stats().reports;
    const f64 holding = time(24000);
    std::cout << std::format("progression village bench: game tick idle {:.0f} ns, holding the barrel {:.0f} ns ({} practice reports in 24000 ticks)\n",
                             idle, holding, y.game.progression().stats().reports - reports);
}

} // namespace

int main(int argc, char** argv) {
    const char* only = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
        if (std::strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            only = argv[++i];
        }
        if (std::strcmp(argv[i], "--bench") == 0) {
            bench();
            return 0;
        }
    }
    struct Group {
        const char* name;
        void (*run)();
    };
    const Group groups[] = {{"bench", testBench},       {"A", testExperimentA},        {"B", testExperimentB}, {"C", testExperimentC},
                            {"D", testExperimentD},     {"E", testExperimentE},        {"F", testExperimentF}, {"G", testExperimentG},
                            {"systems", testSystems},   {"novice", testNovice},        {"lifecycle", testLifecycle},
                            {"repertoire", testRepertoire}, {"tick", testTickRate},    {"steady", testSteadyState}};
    for (const Group& group : groups) {
        if (only == nullptr || std::strcmp(only, group.name) == 0) {
            group.run();
        }
    }
    if (g_failures == 0) {
        std::cout << "All progression village tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " progression village test(s) failed.\n";
    return 1;
}
