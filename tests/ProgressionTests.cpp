// v0.6.3 Organic Progression tests: agi::progression::ProgressionWorld, the
// rules by which a character develops, exercised through the calls the game
// makes, over a real rpg::RpgWorld where the two meet.
//
//   catalog      definitions accepted and refused
//   levels       the curve from points to level, and back
//   stages       attempt, execution and result are not the same thing
//   repetition   the same thing again is worth less; variety and time restore it
//   action       one action gives no more than one action can, however long
//   freshness    a budget that empties and comes back with time
//   challenge    what was asked over what the character can do
//   tick rate    the same practice at 30 to 240 Hz gives the same points
//   attributes   practice develops the attribute a skill leans on, a little
//   permanent    growth is permanent; what an effect adds is not, and never becomes it
//   resources    a maximum that grows restores nothing
//   sources      uses, requirements, nothing given twice
//   knowledge    knowing a technique is not being able to use it
//   factors      what a level and a principle make of a cost, inside a limit
//   identity     the character outlives the combatant that plays it
//   persistence  round trip, another catalog order, what is of the moment
//   corruption   every damaged or impossible save is refused whole
//   robustness   numbers that are not numbers, saturation, full stores
//   steady       no allocation per report
//
// `--report` prints the measurements the assertions are made on. `--bench`
// times a report and a factor query instead of running the tests.

#include "agi/Engine.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <vector>

namespace {

using namespace agi;
using namespace agi::progression;
using rpg::Resource;
using rpg::Stat;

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

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

constexpr f32 kNaN = std::numeric_limits<f32>::quiet_NaN();
constexpr f32 kInf = std::numeric_limits<f32>::infinity();

// A small catalog with nothing of the village in it: the rules are generic.
constexpr DefId kLift = 101, kFlame = 102, kBlade = 103, kRelic = 104;
constexpr DefId kEcho = 201, kSpare = 202;
constexpr DefId kVortex = 301, kAnchor = 302, kEconomy = 303, kFree = 304;
constexpr DefId kParcelA = 401, kParcelB = 402, kTraining = 403, kVestige = 404, kVestigeTwin = 405, kLesson = 406,
                kLessonEconomy = 407, kTutor = 408;
constexpr CharacterId kHero = 1;

void fillCatalog(Catalog& c, bool reversed = false) {
    SkillDef lift{};
    lift.id = kLift; lift.key = "skill.lift"; lift.name = "Lift";
    lift.hasAttribute = true; lift.attribute = Stat::Will; lift.attributeShare = 0.5f;
    lift.aspect(Aspect::Sustain, -0.05f, 0.5f);
    lift.aspect(Aspect::Intensity, 0.05f, 1.5f);
    SkillDef flame{};
    flame.id = kFlame; flame.key = "skill.flame"; flame.name = "Flame";
    flame.hasAttribute = true; flame.attribute = Stat::Intelligence; flame.attributeShare = 0.25f;
    flame.aspect(Aspect::Cost, -0.04f, 0.6f);
    flame.aspect(Aspect::Intensity, 0.03f, 1.3f);
    SkillDef blade{};
    blade.id = kBlade; blade.key = "skill.blade"; blade.name = "Blade";
    blade.hasAttribute = true; blade.attribute = Stat::Strength; blade.attributeShare = 0.25f;
    blade.aspect(Aspect::Cost, -0.03f, 0.7f);
    SkillDef relic{};
    relic.id = kRelic; relic.key = "skill.relic"; relic.name = "Relic";
    relic.aspect(Aspect::Capacity, 0.08f, 1.8f);
    if (reversed) {
        AGI_EXPECT(c.addSkill(relic) && c.addSkill(blade) && c.addSkill(flame) && c.addSkill(lift));
    } else {
        AGI_EXPECT(c.addSkill(lift) && c.addSkill(flame) && c.addSkill(blade) && c.addSkill(relic));
    }

    const UnlockDef echo{kEcho, "unlock.echo", "Echo"};
    const UnlockDef spare{kSpare, "unlock.spare", "Spare"};
    AGI_EXPECT(reversed ? (c.addUnlock(spare) && c.addUnlock(echo)) : (c.addUnlock(echo) && c.addUnlock(spare)));

    KnowledgeDef vortex{};
    vortex.id = kVortex; vortex.key = "technique.vortex"; vortex.name = "Vortex"; vortex.skill = kLift; vortex.minLevel = 1;
    KnowledgeDef anchor{};
    anchor.id = kAnchor; anchor.key = "technique.anchor"; anchor.name = "Anchor"; anchor.skill = kFlame; anchor.unlock = kEcho;
    KnowledgeDef economy{};
    economy.id = kEconomy; economy.key = "principle.economy"; economy.name = "Economy"; economy.kind = KnowledgeKind::Principle;
    economy.skill = kLift; economy.aspect = Aspect::Sustain; economy.bonus = -0.10f;
    KnowledgeDef free{};
    free.id = kFree; free.key = "technique.free"; free.name = "Free";
    if (reversed) {
        AGI_EXPECT(c.addKnowledge(free) && c.addKnowledge(economy) && c.addKnowledge(anchor) && c.addKnowledge(vortex));
    } else {
        AGI_EXPECT(c.addKnowledge(vortex) && c.addKnowledge(anchor) && c.addKnowledge(economy) && c.addKnowledge(free));
    }

    SourceDef parcelA{};
    parcelA.id = kParcelA; parcelA.key = "source.parcel.a"; parcelA.kind = SourceKind::Capacity;
    parcelA.grant(grantGrowth(Stat::MaxMana, 15.0f));
    SourceDef parcelB = parcelA;
    parcelB.id = kParcelB; parcelB.key = "source.parcel.b";
    SourceDef training{};
    training.id = kTraining; training.key = "source.training"; training.kind = SourceKind::Training; training.maxUses = 3;
    training.require(requirePractice(50.0f, 50.0f));
    training.grant(grantGrowth(Stat::Will, 1.0f));
    training.grant(grantGrowth(Stat::MaxMana, 5.0f));
    SourceDef vestige{};
    vestige.id = kVestige; vestige.key = "source.vestige"; vestige.kind = SourceKind::Unique;
    vestige.grant(grantUnlock(kEcho));
    SourceDef twin = vestige;
    twin.id = kVestigeTwin; twin.key = "source.vestige.twin";
    SourceDef lesson{};
    lesson.id = kLesson; lesson.key = "source.lesson"; lesson.kind = SourceKind::Knowledge;
    lesson.require(requireLevel(kFlame, 1));
    lesson.grant(grantKnowledge(kVortex));
    SourceDef lessonEconomy{};
    lessonEconomy.id = kLessonEconomy; lessonEconomy.key = "source.lesson.economy"; lessonEconomy.kind = SourceKind::Knowledge;
    lessonEconomy.require(requireKnowledge(kVortex));
    lessonEconomy.grant(grantKnowledge(kEconomy));
    SourceDef tutor{};
    tutor.id = kTutor; tutor.key = "source.tutor"; tutor.kind = SourceKind::Training; tutor.maxUses = 2;
    tutor.require(requirePermanent(Stat::Strength, 10.0f));
    tutor.grant(grantPractice(kBlade, 80.0f));
    if (reversed) {
        AGI_EXPECT(c.addSource(tutor) && c.addSource(lessonEconomy) && c.addSource(lesson) && c.addSource(twin) &&
                   c.addSource(vestige) && c.addSource(training) && c.addSource(parcelB) && c.addSource(parcelA));
    } else {
        AGI_EXPECT(c.addSource(parcelA) && c.addSource(parcelB) && c.addSource(training) && c.addSource(vestige) &&
                   c.addSource(twin) && c.addSource(lesson) && c.addSource(lessonEconomy) && c.addSource(tutor));
    }
}

struct World {
    ProgressionWorld world;
    explicit World(const ProgressionConfig& config = {}, bool reversed = false) : world(config) {
        fillCatalog(world.catalog(), reversed);
        AGI_EXPECT(world.createCharacter(kHero));
    }
    PracticeAward result(DefId skill, f32 effort = 1.0f, u64 action = 0, u32 context = 0, f32 challenge = 1.0f) {
        PracticeReport r{};
        r.character = kHero;
        r.skill     = skill;
        r.stage     = PracticeStage::Result;
        r.effort    = effort;
        r.challenge = challenge;
        r.action    = action;
        r.context   = context;
        return world.practice(r);
    }
    PracticeAward staged(DefId skill, PracticeStage stage, u32 context = 0) {
        PracticeReport r{};
        r.character = kHero;
        r.skill     = skill;
        r.stage     = stage;
        r.context   = context;
        return world.practice(r);
    }
};

// A configuration with the limits out of the way, to look at one rule alone.
[[nodiscard]] ProgressionConfig unlimited() {
    ProgressionConfig c{};
    c.freshBudget        = 1.0e6f;
    c.repeatFalloff      = 1.0f;
    c.maxPointsPerAction = 1.0e6f;
    return c;
}

// ---------------------------------------------------------------------------
void testCatalog() {
    Catalog c;
    fillCatalog(c);
    AGI_EXPECT(c.skills().size() == 4u && c.knowledge().size() == 4u && c.unlocks().size() == 2u && c.sources().size() == 8u);
    AGI_EXPECT(c.skillIndex(kFlame) == 1u && c.skillIndex(999u) == kNoIndex && c.skill(kNoDef) == nullptr);

    SkillDef skill{};
    skill.id = kNoDef;
    AGI_EXPECT(!c.addSkill(skill)); // id 0
    skill.id = kLift;
    AGI_EXPECT(!c.addSkill(skill)); // already there
    skill.id = 150;
    skill.attributeShare = kNaN;
    AGI_EXPECT(!c.addSkill(skill));
    skill.attributeShare = 0.2f;
    skill.hasAttribute   = true;
    skill.attribute      = Stat::MaxMana; // not a fundamental attribute
    AGI_EXPECT(!c.addSkill(skill));
    skill.attribute = Stat::Vigor;
    skill.aspect(Aspect::Cost, -0.04f, 50.0f); // a limit nobody may ask for
    AGI_EXPECT(!c.addSkill(skill));
    skill.aspects[0].limit = 0.6f;
    AGI_EXPECT(c.addSkill(skill) && c.skills().size() == 5u);

    KnowledgeDef k{};
    k.id = 350;
    k.skill = 999u; // a skill that does not exist
    AGI_EXPECT(!c.addKnowledge(k));
    k.skill = kNoDef;
    k.kind  = KnowledgeKind::Principle; // a principle of nothing
    AGI_EXPECT(!c.addKnowledge(k));
    k.kind   = KnowledgeKind::Technique;
    k.unlock = 999u;
    AGI_EXPECT(!c.addKnowledge(k));
    k.unlock = kNoDef;
    k.bonus  = kInf;
    AGI_EXPECT(!c.addKnowledge(k));
    k.bonus = 0.0f;
    AGI_EXPECT(c.addKnowledge(k));

    SourceDef s{};
    s.id = 450;
    AGI_EXPECT(!c.addSource(s)); // gives nothing
    s.grant(grantGrowth(Stat::MaxMana, -5.0f));
    AGI_EXPECT(!c.addSource(s)); // a negative grant
    s.grants[0] = grantGrowth(Stat::MaxMana, 5.0f);
    s.maxUses   = 0;
    AGI_EXPECT(!c.addSource(s)); // unlimited is not a number of uses
    s.maxUses = 1;
    s.require(requireLevel(999u, 1));
    AGI_EXPECT(!c.addSource(s)); // asks for a skill that does not exist
    s.requirements[0] = requirePractice(kNaN);
    AGI_EXPECT(!c.addSource(s));
    s.requirements[0] = requirePractice(10.0f);
    AGI_EXPECT(c.addSource(s));
    s.id = kParcelA;
    AGI_EXPECT(!c.addSource(s));

    // Tables are bounded, and say so.
    Catalog full;
    for (u32 i = 1; i <= kMaxSkills; ++i) {
        SkillDef d{};
        d.id = i;
        AGI_EXPECT(full.addSkill(d));
    }
    SkillDef extra{};
    extra.id = 1000;
    AGI_EXPECT(!full.addSkill(extra) && full.skills().size() == kMaxSkills);
    for (u32 i = 1; i <= kMaxKnowledge; ++i) {
        KnowledgeDef d{};
        d.id = i;
        AGI_EXPECT(full.addKnowledge(d));
    }
    KnowledgeDef extraK{};
    extraK.id = 1000;
    AGI_EXPECT(!full.addKnowledge(extraK));
}

void testLevels() {
    World w;
    const ProgressionWorld& p = w.world;
    AGI_EXPECT(p.pointsForLevel(0) == 0.0f && p.pointsForLevel(1) == 100.0f && near(p.pointsForLevel(2), 250.0f, 0.01f) &&
               near(p.pointsForLevel(3), 475.0f, 0.01f));
    AGI_EXPECT(p.levelForPoints(0.0f) == 0u && p.levelForPoints(99.99f) == 0u && p.levelForPoints(100.0f) == 1u &&
               p.levelForPoints(249.9f) == 1u && p.levelForPoints(250.0f) == 2u && p.levelForPoints(-5.0f) == 0u &&
               p.levelForPoints(kNaN) == 0u);
    const f32 top = p.pointsForLevel(p.config().maxLevel);
    AGI_EXPECT(p.levelForPoints(top) == 10u && p.levelForPoints(1.0e12f) == 10u && p.pointsForLevel(200) == top);
    // Every level is where its own threshold says.
    for (u8 l = 0; l <= 10; ++l) {
        AGI_EXPECT(p.levelForPoints(p.pointsForLevel(l)) == l);
    }
    report(std::format("\n== Levels: 1 at {:.0f}, 2 at {:.0f}, 3 at {:.0f}, 5 at {:.0f}, 10 at {:.0f} points ==", p.pointsForLevel(1),
                       p.pointsForLevel(2), p.pointsForLevel(3), p.pointsForLevel(5), top));

    AGI_EXPECT(w.world.setPoints(kHero, kLift, 175.0f) && p.level(kHero, kLift) == 1u && near(p.levelProgress(kHero, kLift), 0.5f, 1.0e-4f));
    AGI_EXPECT(w.world.setPoints(kHero, kLift, 1.0e12f) && p.points(kHero, kLift) == top && p.levelProgress(kHero, kLift) == 1.0f);
    AGI_EXPECT(w.world.setPoints(kHero, kLift, -3.0f) && p.points(kHero, kLift) == 0.0f);
    AGI_EXPECT(!w.world.setPoints(kHero, kLift, kNaN) && !w.world.setPoints(kHero, 999u, 5.0f) && !w.world.setPoints(77, kLift, 5.0f));
}

// Commanding, doing and achieving. Only the last is practice by default: an
// action that produced nothing valid is not rewarded, however often.
void testStages() {
    World w;
    const PracticeAward attempt = w.staged(kFlame, PracticeStage::Attempt);
    const PracticeAward ran     = w.staged(kFlame, PracticeStage::Execution);
    AGI_EXPECT(attempt.note == PracticeNote::NoResult && attempt.points == 0.0f);
    AGI_EXPECT(ran.note == PracticeNote::NoResult && ran.points == 0.0f);
    for (int i = 0; i < 5000; ++i) { // thousands of empty casts against a wall
        w.world.advance(0.5f);
        w.staged(kFlame, PracticeStage::Execution, 1u);
    }
    AGI_EXPECT(w.world.points(kHero, kFlame) == 0.0f && w.world.get(kHero)->totalPractice == 0.0);

    const PracticeAward done = w.staged(kFlame, PracticeStage::Result, 2u);
    AGI_EXPECT(done.note == PracticeNote::Granted && done.points == 10.0f && w.world.points(kHero, kFlame) == 10.0f);
    report(std::format("\n== Stages: attempt {:.1f}, execution {:.1f} (5000 more: {:.1f}), result {:.1f} points ==", attempt.points,
                       ran.points, 0.0f, done.points));

    // A game that wants doing without achieving to count for something says
    // how much; it is still no way to get far.
    ProgressionConfig lenient{};
    lenient.stageWeight = {0.0f, 0.1f, 1.0f};
    World w2(lenient);
    f32 empty = 0.0f;
    for (int i = 0; i < 1000; ++i) {
        w2.world.advance(0.5f);
        empty += w2.staged(kFlame, PracticeStage::Execution, 1u).points;
    }
    World w3(lenient);
    f32 real = 0.0f;
    for (int i = 0; i < 1000; ++i) {
        w3.world.advance(0.5f);
        real += w3.staged(kFlame, PracticeStage::Result, 1u).points;
    }
    AGI_EXPECT(empty > 0.0f && real > 4.0f * empty);
    report(std::format("with execution worth 10%: 1000 empty casts {:.1f} points, 1000 effective ones {:.1f}", empty, real));
}

void testRepetition() {
    World w;
    // The same thing, at once: 1, 0.85, 0.85^2, ... never below the floor.
    f32 expected = 1.0f;
    f32 last     = 0.0f;
    for (int i = 0; i < 12; ++i) {
        const PracticeAward a = w.result(kBlade, 1.0f, 0, 7u);
        AGI_EXPECT(near(a.repeatFactor, std::max(expected, 0.3f), 1.0e-4f) && near(a.points, 10.0f * a.repeatFactor, 1.0e-3f));
        AGI_EXPECT(i == 0 ? a.note == PracticeNote::Granted : a.note == PracticeNote::Repeated);
        expected *= 0.85f;
        last      = a.repeatFactor;
    }
    AGI_EXPECT(last == 0.3f);
    // Something else is as fresh as the first time, in the same skill and in another.
    AGI_EXPECT(w.result(kBlade, 1.0f, 0, 8u).repeatFactor == 1.0f && w.result(kFlame, 1.0f, 0, 7u).repeatFactor == 1.0f);
    // Time gives it back: one time constant later a heat of 12 is 4.4.
    w.world.advance(30.0f);
    const f32 rested = w.result(kBlade, 1.0f, 0, 7u).repeatFactor;
    AGI_EXPECT(near(rested, std::pow(0.85f, 12.0f * std::exp(-1.0f)), 1.0e-3f) && rested > 0.45f);
    w.world.advance(600.0f);
    AGI_EXPECT(w.result(kBlade, 1.0f, 0, 7u).repeatFactor > 0.999f);

    // Paced and varied practice against hammering one thing, same number of uses.
    World hammer;
    World varied;
    f32 a = 0.0f, b = 0.0f;
    for (int i = 0; i < 40; ++i) {
        hammer.world.advance(1.0f);
        a += hammer.result(kBlade, 1.0f, 0, 1u).points;
        varied.world.advance(1.0f);
        b += varied.result(kBlade, 1.0f, 0, static_cast<u32>(i % 4)).points;
    }
    AGI_EXPECT(b > 1.25f * a && a >= 40.0f * 10.0f * 0.3f - 0.01f);
    report(std::format("\n== Repetition: 40 uses a second apart give {:.0f} points on one thing, {:.0f} on four in turn ==", a, b));

    // More kinds than there are places to remember them: the oldest is forgotten, nothing breaks.
    World many;
    for (u32 i = 0; i < 100; ++i) {
        many.world.advance(0.1f);
        AGI_EXPECT(many.result(kBlade, 1.0f, 0, i).repeatFactor == 1.0f);
    }
}

void testActionLimit() {
    World w;
    // One hold, reported every tick for a minute: it stops at what one action gives.
    f32 total = 0.0f;
    u32 capped = 0;
    for (int i = 0; i < 120 * 60; ++i) {
        w.world.advance(1.0f / 120.0f);
        const PracticeAward a = w.result(kLift, 1.0f / 120.0f, 42u, 3u);
        total  += a.points;
        capped += a.note == PracticeNote::Capped ? 1u : 0u;
    }
    AGI_EXPECT(near(total, 30.0f, 0.01f) && capped > 6000u && near(w.world.points(kHero, kLift), 30.0f, 0.01f));
    // Let go and taken again is another action, with a limit of its own; and
    // two short holds of the same thing, one after the other: the second is
    // worth less for being the same thing again.
    f32 holds[2]{};
    for (u64 action = 0; action < 2; ++action) {
        for (int i = 0; i < 120 * 2; ++i) {
            w.world.advance(1.0f / 120.0f);
            holds[action] += w.result(kLift, 1.0f / 120.0f, 50u + action, 8u).points;
        }
    }
    AGI_EXPECT(near(holds[0], 20.0f, 0.05f) && holds[1] < 0.9f * holds[0] && holds[1] > 0.8f * holds[0]);
    report(std::format("\n== One action: a hold of a minute gives {:.2f} points (limit 30); two holds of 2 s of one thing, {:.2f} then {:.2f} ==",
                       total, holds[0], holds[1]));
    // A single report can never exceed it either, with or without an identity.
    World w2;
    AGI_EXPECT(w2.result(kLift, 1000.0f, 5u).points == 30.0f && w2.result(kLift, 1000.0f, 0u, 9u).points <= 30.0f);
    // The same number under another skill is another action.
    World w3;
    AGI_EXPECT(w3.result(kLift, 4.0f, 5u).points == 30.0f && w3.result(kFlame, 4.0f, 5u).points == 30.0f);
    // An action nobody reported about for longer than its memory is over: its number may be used again.
    World w4;
    AGI_EXPECT(w4.result(kLift, 4.0f, 5u).points == 30.0f && w4.result(kLift, 4.0f, 5u).note == PracticeNote::Capped);
    w4.world.advance(21.0f);
    AGI_EXPECT(w4.result(kLift, 4.0f, 5u).points > 0.0f);
}

void testFreshness() {
    ProgressionConfig config{};
    config.repeatFalloff = 1.0f; // this rule alone
    World w(config);
    f32 total = 0.0f;
    for (u32 i = 0; i < 15; ++i) {
        const PracticeAward a = w.result(kFlame, 1.0f, 0, i);
        AGI_EXPECT(a.note == PracticeNote::Granted && a.points == 10.0f && a.freshShare == 1.0f);
        total += a.points;
    }
    AGI_EXPECT(total == 150.0f && w.world.get(kHero)->fresh[1] == 0.0f);
    const PracticeAward tired = w.result(kFlame);
    AGI_EXPECT(tired.note == PracticeNote::Tired && near(tired.points, 2.5f, 1.0e-4f) && tired.freshShare == 0.0f);
    // Another skill is as fresh as ever.
    AGI_EXPECT(w.result(kBlade).points == 10.0f);
    // It comes back with time, at its rate: 4 s are 6 points.
    w.world.advance(4.0f);
    const PracticeAward partly = w.result(kFlame);
    AGI_EXPECT(near(partly.points, 6.0f + 4.0f * 0.25f, 1.0e-3f) && near(partly.freshShare, 0.6f, 1.0e-3f));
    w.world.advance(10000.0f);
    AGI_EXPECT(w.result(kFlame).points == 10.0f && near(w.world.get(kHero)->fresh[1], 140.0f, 1.0e-3f)); // never above the budget
    report(std::format("\n== Freshness: 150 points in full, then {:.1f} of 10; 4 s later {:.2f} ==", tired.points, partly.points));
}

void testChallenge() {
    World w(unlimited());
    const f32 trivial = w.result(kLift, 1.0f, 0, 1u, 0.0f).points;
    const f32 half    = w.result(kLift, 1.0f, 0, 2u, 0.5f).points;
    const f32 limit   = w.result(kLift, 1.0f, 0, 3u, 1.0f).points;
    const f32 beyond  = w.result(kLift, 1.0f, 0, 4u, 50.0f).points;
    AGI_EXPECT(near(trivial, 1.5f, 1.0e-4f) && near(half, 5.75f, 1.0e-4f) && limit == 10.0f && near(beyond, 12.5f, 1.0e-4f));
    report(std::format("\n== Challenge: trivial {:.2f}, half {:.2f}, at the limit {:.2f}, beyond it {:.2f} points ==", trivial, half, limit,
                       beyond));
}

// A hold of six seconds at half effort, then another: the same points whatever the tick.
void testTickRate() {
    f32 reference = 0.0f;
    std::string line;
    for (const f32 hz : {30.0f, 60.0f, 120.0f, 240.0f}) {
        World w;
        const f32 dt = 1.0f / hz;
        const int n  = static_cast<int>(std::lround(6.0f * hz));
        for (u64 action = 1; action <= 2; ++action) {
            for (int i = 0; i < n; ++i) {
                w.world.advance(dt);
                w.result(kLift, 0.5f * dt, action, 3u, 0.5f);
            }
            for (int i = 0; i < static_cast<int>(std::lround(2.0f * hz)); ++i) {
                w.world.advance(dt);
            }
        }
        const f32 points = w.world.points(kHero, kLift);
        if (reference == 0.0f) {
            reference = points;
        }
        AGI_EXPECT(points > 20.0f && near(points, reference, 0.01f * reference));
        line += std::format(" {:.0f} Hz {:.3f}", hz, points);
    }
    report("\n== Tick rate: two holds of 6 s:" + line + " points ==");
}

void testAttributesFromPractice() {
    ProgressionConfig config = unlimited();
    World w(config);
    rpg::RpgWorld rpg;
    const rpg::CombatantHandle body = rpg.create();
    AGI_EXPECT(w.world.bind(kHero, rpg, body));
    const f32 regenBefore = rpg.stat(body, Stat::ManaRegen);
    // Lift sends half of its points to Will; the first point of Will costs 300.
    u32 gains = 0;
    for (u32 i = 0; i < 59; ++i) {
        gains += w.result(kLift, 1.0f, 0, i).attributeGained ? 1u : 0u;
    }
    AGI_EXPECT(gains == 0u && rpg.get(body)->base[static_cast<usize>(Stat::Will)] == 10.0f && near(w.world.get(kHero)->attributeMeter[5], 295.0f, 0.01f));
    const PracticeAward gained = w.result(kLift, 1.0f, 0, 60u);
    AGI_EXPECT(gained.attributeGained && gained.attribute == Stat::Will);
    AGI_EXPECT(w.world.permanent(kHero, Stat::Will) == 11.0f && w.world.growth(kHero, Stat::Will) == 1.0f && w.world.origin(kHero, Stat::Will) == 10.0f);
    AGI_EXPECT(rpg.get(body)->base[static_cast<usize>(Stat::Will)] == 11.0f && rpg.stat(body, Stat::Will) == 11.0f &&
               near(rpg.stat(body, Stat::ManaRegen), regenBefore + 0.3f, 1.0e-4f));
    AGI_EXPECT(w.world.get(kHero)->organicPoints[5] == 1u && w.world.permanent(kHero, Stat::Strength) == 10.0f);
    // To the end of the skill: the points practice can give an attribute are limited.
    for (u32 i = 0; i < 3000; ++i) {
        w.result(kLift, 4.0f, 0, i);
    }
    AGI_EXPECT(w.world.level(kHero, kLift) == 10u && w.world.get(kHero)->organicPoints[5] == 5u && w.world.permanent(kHero, Stat::Will) == 15.0f);
    report(std::format("\n== Attributes from practice: Will 10 -> {:.0f} over a whole skill ({} points from practice, the limit) ==",
                       w.world.permanent(kHero, Stat::Will), w.world.get(kHero)->organicPoints[5]));
    // A skill with no attribute develops none.
    World w2(config);
    for (u32 i = 0; i < 3000; ++i) {
        w2.result(kRelic, 4.0f, 0, i);
    }
    for (usize a = 0; a < rpg::kAttributeCount; ++a) {
        AGI_EXPECT(w2.world.get(kHero)->growth[a] == 0.0f && w2.world.get(kHero)->attributeMeter[a] == 0.0f);
    }
    // An attribute at the top of its scale takes no more, and the meter does not pile up.
    World w3(config);
    AGI_EXPECT(w3.world.setOrigin(kHero, Stat::Will, 100.0f));
    for (u32 i = 0; i < 3000; ++i) {
        w3.result(kLift, 4.0f, 0, i);
    }
    AGI_EXPECT(w3.world.permanent(kHero, Stat::Will) == 100.0f && w3.world.growth(kHero, Stat::Will) == 0.0f &&
               w3.world.get(kHero)->attributeMeter[5] <= 300.0f);
}

// Growth is permanent and is written to the base. What an effect adds for a
// while is neither read back nor kept.
void testPermanentAndTemporary() {
    World w;
    rpg::RpgWorld rpg;
    const rpg::CombatantHandle body = rpg.create();
    AGI_EXPECT(w.world.bind(kHero, rpg, body) && w.world.combatantOf(kHero) == body);

    rpg::EffectDesc boost{};
    boost.target = body; boost.group = 9u; boost.stat = Stat::Strength; boost.op = rpg::ModifierOp::Flat; boost.magnitude = 8.0f;
    boost.duration = 5.0f; boost.flags = rpg::kEffectMagical;
    rpg::EffectDesc reserve = boost;
    reserve.stat = Stat::MaxMana; reserve.op = rpg::ModifierOp::Percent; reserve.magnitude = 0.5f;
    AGI_EXPECT(!rpg.addEffect(boost).isNull() && !rpg.addEffect(reserve).isNull());
    AGI_EXPECT(rpg.stat(body, Stat::Strength) == 18.0f && rpg.stat(body, Stat::MaxMana) == 150.0f);

    // Development while the effects are on: it lands on the base, under them.
    AGI_EXPECT(w.world.grow(kHero, Stat::Strength, 2.0f) == 2.0f && w.world.acquire(kHero, kParcelA).status == AcquireStatus::Granted);
    AGI_EXPECT(rpg.get(body)->base[static_cast<usize>(Stat::Strength)] == 12.0f && rpg.stat(body, Stat::Strength) == 20.0f);
    AGI_EXPECT(rpg.get(body)->base[static_cast<usize>(Stat::MaxMana)] == 15.0f && near(rpg.stat(body, Stat::MaxMana), 172.5f, 1.0e-3f));
    AGI_EXPECT(w.world.permanent(kHero, Stat::Strength) == 12.0f && w.world.permanent(kHero, Stat::MaxMana) == 15.0f);

    // A save made now holds the permanent values, not what the effects show.
    std::vector<u8> bytes;
    AGI_EXPECT(w.world.save(kHero, bytes));

    // The effects end (time, then a dispel for another pair): the growth stays.
    rpg.update(6.0f);
    AGI_EXPECT(rpg.effectCount() == 0u && rpg.stat(body, Stat::Strength) == 12.0f && rpg.stat(body, Stat::MaxMana) == 115.0f);
    boost.duration = 0.0f;
    AGI_EXPECT(!rpg.addEffect(boost).isNull() && rpg.stat(body, Stat::Strength) == 20.0f && rpg.dispel(body) == 1u);
    AGI_EXPECT(rpg.stat(body, Stat::Strength) == 12.0f && w.world.permanent(kHero, Stat::Strength) == 12.0f);
    // Death ends effects and takes nothing permanent.
    rpg::DamageRequest lethal{};
    lethal.target = body;
    lethal.add(rpg::DamageType::Arcane, 1.0e6f);
    AGI_EXPECT(rpg.applyDamage(lethal).killed && rpg.reset(body) && rpg.stat(body, Stat::Strength) == 12.0f && rpg.stat(body, Stat::MaxMana) == 115.0f);

    World other;
    AGI_EXPECT(other.world.restore(bytes).status == RestoreStatus::Ok && other.world.permanent(kHero, Stat::Strength) == 12.0f &&
               other.world.permanent(kHero, Stat::MaxMana) == 15.0f);
    report(std::format("\n== Permanent and temporary: Strength 10 +2 grown under a +8 effect: {:.0f} with it, {:.0f} after; saved as {:.0f} ==",
                       20.0f, rpg.stat(body, Stat::Strength), other.world.permanent(kHero, Stat::Strength)));

    // Only RpgWorld's own rule for all values at once is used to write them.
    std::array<f32, rpg::kStatCount> values = rpg::defaultBaseStats();
    values[0] = kNaN;
    AGI_EXPECT(!rpg.setBases(body, values) && rpg.stat(body, Stat::Strength) == 12.0f);
    values[0] = 500.0f;
    AGI_EXPECT(rpg.setBases(body, values) && rpg.stat(body, Stat::Strength) == 100.0f && !rpg.setBases({}, values));
}

// A maximum that grows keeps the amount the resource had: nothing is restored.
void testResourceMaxima() {
    World w;
    rpg::RpgWorld rpg;
    const rpg::CombatantHandle body = rpg.create();
    AGI_EXPECT(w.world.bind(kHero, rpg, body));
    AGI_EXPECT(rpg.spend(body, Resource::Mana, 90.0f) && rpg.resource(body, Resource::Mana) == 10.0f);
    AGI_EXPECT(w.world.acquire(kHero, kParcelA).status == AcquireStatus::Granted && w.world.acquire(kHero, kParcelB).status == AcquireStatus::Granted);
    AGI_EXPECT(rpg.resourceMax(body, Resource::Mana) == 130.0f && rpg.resource(body, Resource::Mana) == 10.0f);
    // Health and stamina the same way, by any path of growth.
    rpg::DamageRequest wound{};
    wound.target = body;
    wound.add(rpg::DamageType::Arcane, 60.0f);
    AGI_EXPECT(rpg.applyDamage(wound).applied == 60.0f);
    AGI_EXPECT(w.world.grow(kHero, Stat::Constitution, 5.0f) == 5.0f && rpg.resourceMax(body, Resource::Health) == 130.0f &&
               rpg.resource(body, Resource::Health) == 40.0f);
    AGI_EXPECT(w.world.grow(kHero, Stat::MaxStamina, 50.0f) == 50.0f && rpg.resource(body, Resource::Stamina) == 100.0f &&
               rpg.resourceMax(body, Resource::Stamina) == 150.0f);
    // A maximum that shrinks (a lower origin, a test bench) clamps what is above it and gives nothing back when it returns.
    AGI_EXPECT(w.world.setOrigin(kHero, Stat::MaxStamina, -100.0f) && rpg.resourceMax(body, Resource::Stamina) == 50.0f &&
               rpg.resource(body, Resource::Stamina) == 50.0f);
    AGI_EXPECT(w.world.setOrigin(kHero, Stat::MaxStamina, 0.0f) && rpg.resourceMax(body, Resource::Stamina) == 150.0f &&
               rpg.resource(body, Resource::Stamina) == 50.0f);
    // Limits of growth: per stat, said by the configuration, and reported by what was really added.
    AGI_EXPECT(w.world.grow(kHero, Stat::MaxMana, 1.0e9f) == 270.0f && w.world.growth(kHero, Stat::MaxMana) == 300.0f &&
               w.world.grow(kHero, Stat::MaxMana, 1.0f) == 0.0f);
    AGI_EXPECT(w.world.grow(kHero, Stat::Will, 1000.0f) == 30.0f && w.world.permanent(kHero, Stat::Will) == 40.0f);
    AGI_EXPECT(w.world.grow(kHero, Stat::SustainCost, 0.2f) == 0.0f); // a larger cost is not development
    AGI_EXPECT(w.world.grow(kHero, Stat::Will, -1.0f) == 0.0f && w.world.grow(kHero, Stat::Will, kNaN) == 0.0f &&
               w.world.grow(kHero, Stat::Will, kInf) == 0.0f && w.world.grow(99, Stat::Will, 1.0f) == 0.0f);
    AGI_EXPECT(rpg.resource(body, Resource::Mana) == 10.0f && rpg.resourceMax(body, Resource::Mana) == 400.0f);
    report(std::format("\n== Resource maxima: mana 10/100 -> {:.0f}/{:.0f} after every growth there is; health {:.0f}/{:.0f} ==",
                       rpg.resource(body, Resource::Mana), rpg.resourceMax(body, Resource::Mana), rpg.resource(body, Resource::Health),
                       rpg.resourceMax(body, Resource::Health)));
}

void testSources() {
    World w(unlimited());
    ProgressionWorld& p = w.world;
    // Unknown things are said to be unknown.
    AGI_EXPECT(p.acquire(kHero, 999u).status == AcquireStatus::UnknownSource && p.acquire(77, kParcelA).status == AcquireStatus::UnknownCharacter);

    // A parcel of capacity: once.
    const AcquireResult preview = p.preview(kHero, kParcelA);
    AGI_EXPECT(preview.status == AcquireStatus::Granted && preview.applied[0] == 15.0f && p.sourceUses(kHero, kParcelA) == 0u &&
               p.growth(kHero, Stat::MaxMana) == 0.0f); // a preview changes nothing
    const AcquireResult first = p.acquire(kHero, kParcelA);
    AGI_EXPECT(first.status == AcquireStatus::Granted && first.applied[0] == 15.0f && first.uses == 1u && first.maxUses == 1u);
    for (int i = 0; i < 50; ++i) {
        const AcquireResult again = p.acquire(kHero, kParcelA);
        AGI_EXPECT(again.status == AcquireStatus::Exhausted && again.uses == 1u);
    }
    AGI_EXPECT(p.growth(kHero, Stat::MaxMana) == 15.0f);

    // Training: gated by practice really done, more of it each time, a limited number of times.
    AcquireResult t = p.acquire(kHero, kTraining);
    AGI_EXPECT(t.status == AcquireStatus::RequirementNotMet && t.requirement.kind == RequirementKind::TotalPractice && t.has == 0.0f && t.needs == 50.0f);
    for (u32 i = 0; i < 5; ++i) {
        w.result(kFlame, 1.0f, 0, i);
    }
    t = p.acquire(kHero, kTraining);
    AGI_EXPECT(t.status == AcquireStatus::Granted && t.applied[0] == 1.0f && t.applied[1] == 5.0f && t.uses == 1u && t.maxUses == 3u);
    t = p.acquire(kHero, kTraining);
    AGI_EXPECT(t.status == AcquireStatus::RequirementNotMet && t.has == 50.0f && t.needs == 100.0f);
    for (u32 i = 0; i < 10; ++i) {
        w.result(kFlame, 1.0f, 0, 100u + i);
    }
    AGI_EXPECT(p.acquire(kHero, kTraining).status == AcquireStatus::Granted && p.acquire(kHero, kTraining).status == AcquireStatus::Granted);
    AGI_EXPECT(p.acquire(kHero, kTraining).status == AcquireStatus::Exhausted);
    AGI_EXPECT(p.permanent(kHero, Stat::Will) == 13.0f && p.growth(kHero, Stat::MaxMana) == 30.0f);

    // A unique capability: once from its source, and not a second time from another that gives the same.
    AGI_EXPECT(!p.hasUnlock(kHero, kEcho));
    AGI_EXPECT(p.acquire(kHero, kVestige).status == AcquireStatus::Granted && p.hasUnlock(kHero, kEcho));
    AGI_EXPECT(p.acquire(kHero, kVestige).status == AcquireStatus::Exhausted);
    const AcquireResult twin = p.acquire(kHero, kVestigeTwin);
    AGI_EXPECT(twin.status == AcquireStatus::NothingNew && twin.uses == 0u && p.sourceUses(kHero, kVestigeTwin) == 0u);
    AGI_EXPECT(std::popcount(p.get(kHero)->unlocks) == 1 && !p.hasUnlock(kHero, kSpare));

    // A lesson with a requirement of control, and one that needs another known first.
    AGI_EXPECT(p.acquire(kHero, kLessonEconomy).status == AcquireStatus::RequirementNotMet);
    AGI_EXPECT(p.acquire(kHero, kLesson).status == AcquireStatus::Granted && p.knows(kHero, kVortex)); // Flame is level 1 by now
    AGI_EXPECT(p.acquire(kHero, kLessonEconomy).status == AcquireStatus::Granted && p.knows(kHero, kEconomy));
    World novice;
    const AcquireResult refused = novice.world.acquire(kHero, kLesson);
    AGI_EXPECT(refused.status == AcquireStatus::RequirementNotMet && refused.requirement.kind == RequirementKind::SkillLevel &&
               refused.requirement.subject == kFlame && refused.has == 0.0f && refused.needs == 1.0f && !novice.world.knows(kHero, kVortex));

    // Taught practice: points no practice earned, a limited number of times, and not counted as practice.
    const f64 practised = p.get(kHero)->totalPractice;
    AGI_EXPECT(p.acquire(kHero, kTutor).applied[0] == 80.0f && p.acquire(kHero, kTutor).applied[0] == 80.0f && p.points(kHero, kBlade) == 160.0f);
    AGI_EXPECT(p.acquire(kHero, kTutor).status == AcquireStatus::Exhausted && p.get(kHero)->totalPractice == practised);
    AGI_EXPECT(novice.world.setOrigin(kHero, Stat::Strength, 9.0f) && novice.world.acquire(kHero, kTutor).status == AcquireStatus::RequirementNotMet);

    // Growth past the limit of a stat: given as far as it goes, and "nothing new" once there.
    World capped;
    AGI_EXPECT(capped.world.grow(kHero, Stat::MaxMana, 290.0f) == 290.0f);
    const AcquireResult partial = capped.world.acquire(kHero, kParcelA);
    AGI_EXPECT(partial.status == AcquireStatus::Granted && partial.applied[0] == 10.0f);
    const AcquireResult none = capped.world.acquire(kHero, kParcelB);
    AGI_EXPECT(none.status == AcquireStatus::NothingNew && capped.world.sourceUses(kHero, kParcelB) == 0u);
    report(std::format("\n== Sources: parcel once (+15), training 3 of 3 (Will {:.0f}), vestige once, its twin gives {} ==",
                       p.permanent(kHero, Stat::Will), acquireStatusName(twin.status)));
}

void testKnowledgeAndUse() {
    World w(unlimited());
    ProgressionWorld& p = w.world;
    // Not known: nothing else matters.
    UseCheck vortex = p.checkUse(kHero, kVortex);
    AGI_EXPECT(vortex.exists && !vortex.known && !vortex.usable() && vortex.minLevel == 1u && vortex.level == 0u);
    // Known, and not yet controlled.
    AGI_EXPECT(p.teach(kHero, kVortex) && !p.teach(kHero, kVortex));
    vortex = p.checkUse(kHero, kVortex);
    AGI_EXPECT(vortex.known && vortex.unlocked && !vortex.levelMet && !vortex.usable());
    for (u32 i = 0; i < 10; ++i) {
        w.result(kLift, 1.0f, 0, i);
    }
    vortex = p.checkUse(kHero, kVortex);
    AGI_EXPECT(vortex.level == 1u && vortex.levelMet && vortex.usable());
    // Known, and waiting for a capability.
    AGI_EXPECT(p.teach(kHero, kAnchor));
    UseCheck anchor = p.checkUse(kHero, kAnchor);
    AGI_EXPECT(anchor.known && !anchor.unlocked && anchor.unlock == kEcho && anchor.levelMet && !anchor.usable());
    AGI_EXPECT(p.unlock(kHero, kEcho) && !p.unlock(kHero, kEcho) && p.checkUse(kHero, kAnchor).usable());
    // A technique of no skill; a principle is not something to use; unknown ids.
    AGI_EXPECT(p.teach(kHero, kFree) && p.checkUse(kHero, kFree).usable());
    AGI_EXPECT(!p.checkUse(kHero, kEconomy).exists && !p.checkUse(kHero, 999u).exists && !p.checkUse(77, kVortex).usable());
    AGI_EXPECT(!p.teach(kHero, 999u) && !p.unlock(kHero, 999u) && !p.teach(77, kVortex) && !p.knows(kHero, 999u) && !p.hasUnlock(77, kEcho));
}

void testFactors() {
    World w;
    ProgressionWorld& p = w.world;
    AGI_EXPECT(p.factor(kHero, kLift, Aspect::Sustain) == 1.0f && p.factor(kHero, kLift, Aspect::Intensity) == 1.0f);
    AGI_EXPECT(p.factor(kHero, kLift, Aspect::Cost) == 1.0f); // an aspect the skill does not have
    AGI_EXPECT(p.factor(kHero, 999u, Aspect::Cost) == 1.0f && p.factor(77, kLift, Aspect::Sustain) == 1.0f);
    std::string line;
    for (u8 level = 0; level <= 10; ++level) {
        p.setPoints(kHero, kLift, p.pointsForLevel(level));
        p.setPoints(kHero, kFlame, p.pointsForLevel(level));
        p.setPoints(kHero, kRelic, p.pointsForLevel(level));
        AGI_EXPECT(near(p.factor(kHero, kLift, Aspect::Sustain), std::max(1.0f - 0.05f * static_cast<f32>(level), 0.5f), 1.0e-5f));
        AGI_EXPECT(near(p.factor(kHero, kLift, Aspect::Intensity), std::min(1.0f + 0.05f * static_cast<f32>(level), 1.5f), 1.0e-5f));
        AGI_EXPECT(near(p.factor(kHero, kFlame, Aspect::Cost), std::max(1.0f - 0.04f * static_cast<f32>(level), 0.6f), 1.0e-5f));
        AGI_EXPECT(near(p.factor(kHero, kRelic, Aspect::Capacity), std::min(1.0f + 0.08f * static_cast<f32>(level), 1.8f), 1.0e-5f));
        line += std::format(" {:.2f}", p.factor(kHero, kFlame, Aspect::Cost));
    }
    report("\n== Factors: cost of Flame by level 0..10:" + line + " ==");
    // A cost never becomes irrelevant: at the last level it is still 60%.
    AGI_EXPECT(p.factor(kHero, kFlame, Aspect::Cost) == 0.6f);
    // A principle adds to what practice gave, inside the same limit.
    p.setPoints(kHero, kLift, p.pointsForLevel(2));
    AGI_EXPECT(near(p.factor(kHero, kLift, Aspect::Sustain), 0.9f, 1.0e-5f) && p.teach(kHero, kEconomy));
    AGI_EXPECT(near(p.factor(kHero, kLift, Aspect::Sustain), 0.8f, 1.0e-5f) && near(p.factor(kHero, kLift, Aspect::Intensity), 1.1f, 1.0e-5f));
    p.setPoints(kHero, kLift, p.pointsForLevel(10));
    AGI_EXPECT(p.factor(kHero, kLift, Aspect::Sustain) == 0.5f);
}

// The character is not its combatant: the combatant may be destroyed and made
// again, and whoever is bound next has what the character has. Nothing a
// source gave is given again on the way.
void testIdentity() {
    World w(unlimited());
    ProgressionWorld& p = w.world;
    rpg::RpgWorld rpg;
    rpg::CombatantHandle body = rpg.create();
    AGI_EXPECT(p.bind(kHero, rpg, body) && p.acquire(kHero, kParcelA).status == AcquireStatus::Granted && p.acquire(kHero, kVestige).status == AcquireStatus::Granted);
    for (u32 i = 0; i < 12; ++i) {
        w.result(kBlade, 1.0f, 0, i);
    }
    AGI_EXPECT(p.level(kHero, kBlade) == 1u && rpg.resourceMax(body, Resource::Mana) == 115.0f);

    for (int round = 0; round < 5; ++round) {
        // Destroyed. What happens meanwhile is kept, and written to nobody.
        AGI_EXPECT(rpg.destroy(body) && p.grow(kHero, Stat::Vigor, 1.0f) == 1.0f && w.result(kBlade, 1.0f, 0, 50u + static_cast<u32>(round)).points > 0.0f);
        AGI_EXPECT(!p.bind(kHero, rpg, body)); // a handle of nobody is refused
        // Made again (a slot reused, another generation), and bound.
        const rpg::CombatantHandle next = rpg.create();
        AGI_EXPECT(next != body && p.bind(kHero, rpg, next));
        body = next;
        AGI_EXPECT(rpg.resourceMax(body, Resource::Mana) == 115.0f && rpg.stat(body, Stat::Vigor) == 11.0f + static_cast<f32>(round));
        // The sources remember the character, not the body it had.
        AGI_EXPECT(p.acquire(kHero, kParcelA).status == AcquireStatus::Exhausted && p.acquire(kHero, kVestige).status == AcquireStatus::Exhausted);
    }
    AGI_EXPECT(p.growth(kHero, Stat::MaxMana) == 15.0f && std::popcount(p.get(kHero)->unlocks) == 1 && p.sourceUses(kHero, kParcelA) == 1u);
    // The whole RPG world cleared (a scene reload), and a new one bound.
    rpg.clear();
    AGI_EXPECT(p.grow(kHero, Stat::Vigor, 1.0f) == 1.0f); // written to nobody, without harm
    body = rpg.create();
    AGI_EXPECT(p.bind(kHero, rpg, body) && rpg.stat(body, Stat::Vigor) == 16.0f && rpg.resourceMax(body, Resource::Mana) == 115.0f);

    // Two characters: nothing of one is the other's.
    AGI_EXPECT(p.createCharacter(2) && !p.createCharacter(2) && !p.createCharacter(kNoCharacter));
    const rpg::CombatantHandle second = rpg.create();
    AGI_EXPECT(p.bind(2, rpg, second) && p.acquire(2, kParcelA).status == AcquireStatus::Granted && p.level(2, kBlade) == 0u && !p.hasUnlock(2, kEcho));
    AGI_EXPECT(rpg.resourceMax(second, Resource::Mana) == 115.0f && rpg.stat(second, Stat::Vigor) == 10.0f);
    // Unbound: development goes on, the combatant is left as it was.
    p.unbind(2);
    AGI_EXPECT(p.grow(2, Stat::Vigor, 3.0f) == 3.0f && rpg.stat(second, Stat::Vigor) == 10.0f && p.combatantOf(2).isNull());
    AGI_EXPECT(p.removeCharacter(2) && !p.removeCharacter(2) && !p.exists(2) && p.exists(kHero) && p.count() == 1u);
    // A reset is the same character with nothing developed; who plays it stays.
    AGI_EXPECT(p.resetCharacter(kHero, rpg::defaultBaseStats()) && p.level(kHero, kBlade) == 0u && p.growth(kHero, Stat::MaxMana) == 0.0f &&
               !p.hasUnlock(kHero, kEcho) && rpg.resourceMax(body, Resource::Mana) == 100.0f && rpg.stat(body, Stat::Vigor) == 10.0f);
    AGI_EXPECT(p.acquire(kHero, kParcelA).status == AcquireStatus::Granted); // a new life of the bench, not a duplicate
    std::array<f32, rpg::kStatCount> bad = rpg::defaultBaseStats();
    bad[3] = kInf;
    AGI_EXPECT(!p.resetCharacter(kHero, bad) && !p.createCharacter(5, bad) && p.growth(kHero, Stat::MaxMana) == 15.0f);

    // The store is bounded, and says so.
    ProgressionWorld crowd;
    for (CharacterId id = 1; id <= kMaxCharacters; ++id) {
        AGI_EXPECT(crowd.createCharacter(id));
    }
    AGI_EXPECT(!crowd.createCharacter(kMaxCharacters + 1) && crowd.count() == kMaxCharacters && crowd.stats().characters == kMaxCharacters);
}

[[nodiscard]] bool sameState(const ProgressionWorld& a, const ProgressionWorld& b, CharacterId id) {
    const CharacterState* x = a.get(id);
    const CharacterState* y = b.get(id);
    if (x == nullptr || y == nullptr || x->origin != y->origin || x->growth != y->growth || x->attributeMeter != y->attributeMeter ||
        x->organicPoints != y->organicPoints || x->totalPractice != y->totalPractice) {
        return false;
    }
    for (const SkillDef& def : a.catalog().skills()) {
        if (a.points(id, def.id) != b.points(id, def.id)) return false;
    }
    for (const KnowledgeDef& def : a.catalog().knowledge()) {
        if (a.knows(id, def.id) != b.knows(id, def.id)) return false;
    }
    for (const UnlockDef& def : a.catalog().unlocks()) {
        if (a.hasUnlock(id, def.id) != b.hasUnlock(id, def.id)) return false;
    }
    for (const SourceDef& def : a.catalog().sources()) {
        if (a.sourceUses(id, def.id) != b.sourceUses(id, def.id)) return false;
    }
    return true;
}

// A character with something in every part of its state.
void develop(World& w) {
    ProgressionWorld& p = w.world;
    for (u32 i = 0; i < 40; ++i) {
        w.world.advance(0.7f);
        w.result(kLift, 1.3f, 0, i % 5u);
        w.result(kFlame, 0.8f, 0, i % 3u);
    }
    w.result(kBlade, 2.0f, 77u, 1u);
    AGI_EXPECT(p.acquire(kHero, kParcelA).status == AcquireStatus::Granted && p.acquire(kHero, kTraining).status == AcquireStatus::Granted);
    AGI_EXPECT(p.acquire(kHero, kVestige).status == AcquireStatus::Granted && p.acquire(kHero, kLesson).status == AcquireStatus::Granted);
    AGI_EXPECT(p.acquire(kHero, kLessonEconomy).status == AcquireStatus::Granted && p.acquire(kHero, kTutor).status == AcquireStatus::Granted);
    AGI_EXPECT(p.setOrigin(kHero, Stat::Strength, 14.0f) && p.setOrigin(kHero, Stat::Armor, 25.0f) && p.grow(kHero, Stat::Constitution, 2.0f) == 2.0f);
}

void testPersistence() {
    World w;
    develop(w);
    ProgressionWorld& p = w.world;
    std::vector<u8> bytes;
    AGI_EXPECT(p.save(kHero, bytes) && !bytes.empty());
    std::vector<u8> none{1, 2, 3};
    AGI_EXPECT(!p.save(99, none) && none.empty());

    // Into a world that never saw the character: the same character.
    World fresh;
    AGI_EXPECT(fresh.world.removeCharacter(kHero));
    const RestoreResult made = fresh.world.restore(bytes);
    AGI_EXPECT(made.status == RestoreStatus::Ok && made.character == kHero && sameState(p, fresh.world, kHero));
    // Saved again, the bytes are the same bytes.
    std::vector<u8> again;
    AGI_EXPECT(fresh.world.save(kHero, again) && again == bytes);

    // Into a world whose catalog was registered in another order: definitions
    // are named by their ids, not by where they sit.
    World reordered({}, true);
    AGI_EXPECT(reordered.world.catalog().skillIndex(kLift) != p.catalog().skillIndex(kLift));
    AGI_EXPECT(reordered.world.restore(bytes).status == RestoreStatus::Ok && sameState(p, reordered.world, kHero));
    AGI_EXPECT(reordered.world.factor(kHero, kLift, Aspect::Sustain) == p.factor(kHero, kLift, Aspect::Sustain) &&
               reordered.world.checkUse(kHero, kVortex).usable() == p.checkUse(kHero, kVortex).usable());

    // Over a character that went on living: it is replaced whole, and whoever plays it gets the saved values.
    rpg::RpgWorld rpg;
    const rpg::CombatantHandle body = rpg.create();
    AGI_EXPECT(p.bind(kHero, rpg, body));
    const f32 manaMax = rpg.resourceMax(body, Resource::Mana);
    AGI_EXPECT(p.acquire(kHero, kParcelB).status == AcquireStatus::Granted && p.grow(kHero, Stat::Will, 4.0f) == 4.0f && p.unlock(kHero, kSpare));
    w.result(kRelic, 3.0f, 0, 9u);
    AGI_EXPECT(rpg.resourceMax(body, Resource::Mana) == manaMax + 15.0f && !sameState(p, fresh.world, kHero));
    AGI_EXPECT(p.restore(bytes).status == RestoreStatus::Ok && sameState(p, fresh.world, kHero));
    AGI_EXPECT(rpg.resourceMax(body, Resource::Mana) == manaMax && !p.hasUnlock(kHero, kSpare) && p.points(kHero, kRelic) == 0.0f &&
               p.combatantOf(kHero) == body);
    // What a source gave before the save is still given; what it gave after is free to be acquired again.
    AGI_EXPECT(p.acquire(kHero, kParcelA).status == AcquireStatus::Exhausted && p.acquire(kHero, kVestige).status == AcquireStatus::Exhausted &&
               p.acquire(kHero, kParcelB).status == AcquireStatus::Granted);

    // What is of the moment is not saved: an action at its limit before, a new action after.
    World a;
    AGI_EXPECT(a.result(kLift, 4.0f, 5u).points == 30.0f && a.result(kLift, 4.0f, 5u).note == PracticeNote::Capped);
    std::vector<u8> mid;
    AGI_EXPECT(a.world.save(kHero, mid) && a.world.restore(mid).status == RestoreStatus::Ok && a.result(kLift, 4.0f, 5u).points > 0.0f);
    // Freshness is saved as it is at that moment, whatever the clock says on either side.
    ProgressionConfig alone{};
    alone.repeatFalloff = 1.0f;
    World b(alone);
    for (u32 i = 0; i < 15; ++i) {
        b.result(kFlame, 1.0f, 0, i);
    }
    b.world.advance(20.0f); // 30 points came back
    std::vector<u8> tired;
    AGI_EXPECT(b.world.save(kHero, tired));
    World c(alone);
    c.world.advance(5000.0f);
    AGI_EXPECT(c.world.restore(tired).status == RestoreStatus::Ok && near(c.world.get(kHero)->fresh[1], 30.0f, 1.0e-3f));
    AGI_EXPECT(near(c.result(kFlame, 4.0f, 0, 50u).points, 30.0f, 1.0e-3f) && near(c.result(kFlame, 1.0f, 0, 51u).points, 2.5f, 1.0e-3f));
    report(std::format("\n== Persistence: {} bytes for one character; round trip, another catalog order and a replaced character agree ==",
                       bytes.size()));
}

[[nodiscard]] u64 fnv(const std::vector<u8>& bytes, usize count) {
    u64 hash = 14695981039346656037ull;
    for (usize i = 0; i < count; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}
// Makes damaged bytes look whole again: what is tested then is the checking of values.
void reseal(std::vector<u8>& bytes) {
    const u64 sum = fnv(bytes, bytes.size() - 8);
    for (usize i = 0; i < 8; ++i) {
        bytes[bytes.size() - 8 + i] = static_cast<u8>(sum >> (8u * i));
    }
}
void putFloat(std::vector<u8>& bytes, usize at, f32 value) { std::memcpy(bytes.data() + at, &value, 4); }
void put16At(std::vector<u8>& bytes, usize at, u16 value) {
    bytes[at]     = static_cast<u8>(value);
    bytes[at + 1] = static_cast<u8>(value >> 8u);
}
void put32At(std::vector<u8>& bytes, usize at, u32 value) {
    for (usize i = 0; i < 4; ++i) {
        bytes[at + i] = static_cast<u8>(value >> (8u * i));
    }
}

void testCorruption() {
    World source;
    develop(source);
    std::vector<u8> good;
    AGI_EXPECT(source.world.save(kHero, good));

    // The world a bad save is offered to: it must come out exactly as it went in.
    World w;
    AGI_EXPECT(w.world.acquire(kHero, kParcelB).status == AcquireStatus::Granted);
    w.result(kBlade, 1.0f, 0, 1u);
    std::vector<u8> before;
    AGI_EXPECT(w.world.save(kHero, before));
    const auto unchanged = [&]() {
        std::vector<u8> now;
        return w.world.save(kHero, now) && now == before;
    };

    // Every length short of the whole.
    u32 accepted = 0;
    for (usize n = 0; n < good.size(); ++n) {
        accepted += w.world.restore(std::span<const u8>(good.data(), n)).status == RestoreStatus::Ok ? 1u : 0u;
    }
    AGI_EXPECT(accepted == 0u && unchanged());
    AGI_EXPECT(w.world.restore({}).status == RestoreStatus::TooShort);
    // Every single bit turned.
    for (usize i = 0; i < good.size(); ++i) {
        for (u32 bit = 0; bit < 8u; ++bit) {
            std::vector<u8> bad = good;
            bad[i] = static_cast<u8>(bad[i] ^ (1u << bit));
            accepted += w.world.restore(bad).status == RestoreStatus::Ok ? 1u : 0u;
        }
    }
    AGI_EXPECT(accepted == 0u && unchanged());
    report(std::format("\n== Corruption: {} truncations and {} single-bit errors of a {}-byte save, {} accepted ==", good.size(),
                       good.size() * 8u, good.size(), accepted));

    // Bytes that look whole (the sum is right) and say something impossible.
    constexpr usize kStats      = 26;                       // after the header and the count of stats
    constexpr usize kAttributes = kStats + 26 * 8 + 2;      // after the count of attributes
    constexpr usize kSkillCount = kAttributes + 7 * 5;
    constexpr usize kSkills     = kSkillCount + 2;
    const auto expect = [&](RestoreStatus wanted, const auto& damage) {
        std::vector<u8> bad = good;
        damage(bad);
        reseal(bad);
        const RestoreStatus got = w.world.restore(bad).status;
        if (got != wanted) {
            report(std::format("expected '{}', got '{}'", restoreStatusName(wanted), restoreStatusName(got)));
        }
        AGI_EXPECT(got == wanted && (wanted == RestoreStatus::Ok || unchanged()));
    };
    AGI_EXPECT(good.size() > kSkills + 4 * 12);
    expect(RestoreStatus::Ok, [](std::vector<u8>&) {}); // the helper itself: untouched bytes pass
    AGI_EXPECT(w.world.restore(before).status == RestoreStatus::Ok && unchanged());

    expect(RestoreStatus::BadMagic, [](std::vector<u8>& b) { b[0] = 'X'; });
    expect(RestoreStatus::BadVersion, [](std::vector<u8>& b) { put16At(b, 4, 2); });
    expect(RestoreStatus::BadLayout, [](std::vector<u8>& b) { put16At(b, 6, 1); });
    expect(RestoreStatus::BadCharacter, [](std::vector<u8>& b) { std::memset(b.data() + 8, 0, 8); });
    expect(RestoreStatus::InvalidValue, [](std::vector<u8>& b) { const f64 nan = std::numeric_limits<f64>::quiet_NaN(); std::memcpy(b.data() + 16, &nan, 8); });
    expect(RestoreStatus::BadLayout, [](std::vector<u8>& b) { put16At(b, 24, 25); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kStats, 500.0f); });          // an attribute above its scale
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kStats, kNaN); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kStats + 4, -1.0f); });        // negative growth
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kStats + 4, kInf); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kStats + 8 * 8 + 4, 1.0e9f); }); // a reserve past any limit
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kStats + 15 * 8 + 4, 0.1f); });  // sustain cost does not grow
    expect(RestoreStatus::BadLayout, [&](std::vector<u8>& b) { put16At(b, kAttributes - 2, 6); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kAttributes, -3.0f); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { b[kAttributes + 4] = 200; });               // more points than practice can give
    expect(RestoreStatus::BadLayout, [&](std::vector<u8>& b) { put16At(b, kSkillCount, 60000); });
    expect(RestoreStatus::UnknownDefinition, [&](std::vector<u8>& b) { put32At(b, kSkills, 9999u); });
    expect(RestoreStatus::Duplicate, [&](std::vector<u8>& b) { put32At(b, kSkills + 12, kLift); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kSkills + 4, 1.0e9f); });        // more points than the last level
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kSkills + 4, -kInf); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { putFloat(b, kSkills + 8, 151.0f); });        // fresher than fresh
    expect(RestoreStatus::BadLayout, [](std::vector<u8>& b) { b.insert(b.end() - 8, u8{0}); });               // a byte nobody asked for
    // The lists at the end: 2 known, 1 unlock, 6 sources used, in catalog order.
    const usize knowledge = kSkills + 4 * 12;
    const usize unlocks   = knowledge + 2 + 2 * 4;
    const usize sources   = unlocks + 2 + 1 * 4;
    AGI_EXPECT(good.size() == sources + 2 + 6 * 6 + 8);
    expect(RestoreStatus::UnknownDefinition, [&](std::vector<u8>& b) { put32At(b, knowledge + 2, 9999u); });
    expect(RestoreStatus::Duplicate, [&](std::vector<u8>& b) { put32At(b, knowledge + 2 + 4, kVortex); });
    expect(RestoreStatus::UnknownDefinition, [&](std::vector<u8>& b) { put32At(b, unlocks + 2, 9999u); });
    expect(RestoreStatus::BadLayout, [&](std::vector<u8>& b) { put16At(b, sources, 7); });                   // one more than there are bytes for
    expect(RestoreStatus::BadLayout, [&](std::vector<u8>& b) { put16At(b, sources, 5); });                   // one fewer: bytes left over
    expect(RestoreStatus::UnknownDefinition, [&](std::vector<u8>& b) { put32At(b, sources + 2, 9999u); });
    expect(RestoreStatus::Duplicate, [&](std::vector<u8>& b) { put32At(b, sources + 2 + 6, kParcelA); });
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { put16At(b, sources + 2 + 4, 2); });         // a parcel acquired twice
    expect(RestoreStatus::InvalidValue, [&](std::vector<u8>& b) { put16At(b, sources + 2 + 4, 0); });

    // A save of a configuration that allowed more than this one does.
    ProgressionConfig generous{};
    generous.maxLevel = 20;
    World rich(generous);
    rich.world.setPoints(kHero, kLift, rich.world.pointsForLevel(20));
    std::vector<u8> tooMuch;
    AGI_EXPECT(rich.world.save(kHero, tooMuch) && w.world.restore(tooMuch).status == RestoreStatus::InvalidValue && unchanged());
    // A full store refuses a character it does not have, and takes one it has.
    ProgressionWorld crowd;
    fillCatalog(crowd.catalog());
    for (CharacterId id = 2; id <= kMaxCharacters + 1; ++id) {
        AGI_EXPECT(crowd.createCharacter(id));
    }
    AGI_EXPECT(crowd.restore(good).status == RestoreStatus::StoreFull && crowd.count() == kMaxCharacters);
    AGI_EXPECT(crowd.removeCharacter(2) && crowd.restore(good).status == RestoreStatus::Ok && crowd.restore(good).status == RestoreStatus::Ok &&
               crowd.count() == kMaxCharacters);
}

void testRobustness() {
    World w;
    ProgressionWorld& p = w.world;
    // Numbers that are not numbers, in every place one is taken.
    for (const f32 bad : {kNaN, kInf, -kInf, -1.0f}) {
        AGI_EXPECT(w.result(kLift, bad).note == PracticeNote::Refused && w.result(kLift, 1.0f, 0, 0, bad).note == PracticeNote::Refused);
        p.advance(bad);
    }
    AGI_EXPECT(p.time() == 0.0 && p.points(kHero, kLift) == 0.0f && p.stats().awards == 0u && p.stats().reports == 8u);
    PracticeReport r{};
    r.character = kHero;
    r.skill     = kLift;
    r.stage     = static_cast<PracticeStage>(9);
    AGI_EXPECT(p.practice(r).note == PracticeNote::Refused);
    r.stage     = PracticeStage::Result;
    r.character = 77;
    AGI_EXPECT(p.practice(r).note == PracticeNote::Refused);
    r.character = kHero;
    r.skill     = 999u;
    AGI_EXPECT(p.practice(r).note == PracticeNote::Refused);
    AGI_EXPECT(w.result(kLift, 0.0f).note == PracticeNote::NoResult);
    AGI_EXPECT(p.setOrigin(kHero, Stat::Will, kNaN) == false && p.setOrigin(kHero, Stat::Will, 1.0e30f) && p.permanent(kHero, Stat::Will) == 100.0f);
    AGI_EXPECT(!p.setOrigin(kHero, static_cast<Stat>(200), 1.0f) && p.permanent(kHero, static_cast<Stat>(200)) == 0.0f &&
               p.grow(kHero, static_cast<Stat>(200), 1.0f) == 0.0f);

    // Saturation: the last level is the last, and says so.
    ProgressionConfig config = unlimited();
    World top(config);
    const f32 limit = top.world.pointsForLevel(10);
    u32 reports = 0;
    while (top.world.points(kHero, kFlame) < limit && reports < 100000u) {
        top.result(kFlame, 4.0f, 0, reports);
        ++reports;
    }
    const PracticeAward over = top.result(kFlame, 4.0f, 0, 1u);
    AGI_EXPECT(top.world.points(kHero, kFlame) == limit && top.world.level(kHero, kFlame) == 10u && over.note == PracticeNote::MaxLevel &&
               over.points == 0.0f && top.world.levelProgress(kHero, kFlame) == 1.0f);
    for (int i = 0; i < 1000; ++i) {
        top.result(kFlame, 4.0f, 0, 2u);
    }
    AGI_EXPECT(top.world.points(kHero, kFlame) == limit && std::isfinite(top.world.get(kHero)->totalPractice));
    report(std::format("\n== Saturation: level 10 at {:.0f} points after {} reports of the most one report gives; nothing after ==", limit, reports));

    // A configuration somebody broke does not break the arithmetic.
    ProgressionConfig broken{};
    broken.levelBase = kNaN; broken.levelGrowth = -kInf; broken.pointsPerEffort = kInf; broken.repeatFalloff = kNaN;
    broken.repeatMemory = kNaN; broken.freshBudget = -5.0f; broken.freshPerSecond = kNaN; broken.maxPointsPerAction = kInf;
    broken.attributePointCost = kNaN; broken.maxAttributeGrowth = kNaN; broken.challengeFloor = 7.0f; broken.maxLevel = 255;
    World odd(broken);
    for (u32 i = 0; i < 2000; ++i) {
        odd.world.advance(0.01f);
        odd.result(kLift, 1.0f, i % 7u, i % 3u);
    }
    AGI_EXPECT(std::isfinite(odd.world.points(kHero, kLift)) && std::isfinite(odd.world.factor(kHero, kLift, Aspect::Sustain)) &&
               std::isfinite(odd.world.permanent(kHero, Stat::Will)) && odd.world.level(kHero, kLift) <= kLevelLimit);

    // More actions at once than can be tracked: the extra ones get nothing, and it is counted.
    World busy;
    u32 full = 0;
    for (u64 action = 1; action <= ProgressionWorld::kMaxActions + 10; ++action) {
        full += busy.result(kLift, 0.01f, action, static_cast<u32>(action)).note == PracticeNote::ActionsFull ? 1u : 0u;
    }
    AGI_EXPECT(full == 10u && busy.world.stats().actionsRefused == 10u);
    // Those in progress are not displaced; once they fall silent their places are free again.
    AGI_EXPECT(busy.result(kLift, 0.01f, 1u, 1u).points > 0.0f);
    busy.world.advance(25.0f);
    AGI_EXPECT(busy.result(kLift, 0.01f, 999u, 999u).points > 0.0f);
    busy.world.clearTransient();
    AGI_EXPECT(busy.result(kLift, 0.01f, 1000u, 999u).repeatFactor == 1.0f);
}

void testSteadyState() {
    World w;
    rpg::RpgWorld rpg;
    const rpg::CombatantHandle body = rpg.create();
    AGI_EXPECT(w.world.bind(kHero, rpg, body));
    std::vector<u8> bytes;
    bytes.reserve(4096);
    w.world.save(kHero, bytes);
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    f32 sum = 0.0f;
    for (u32 i = 0; i < 200000u; ++i) {
        w.world.advance(1.0f / 120.0f);
        sum += w.result(i % 3u == 0u ? kLift : (i % 3u == 1u ? kFlame : kBlade), 0.02f, 1u + i % 60u, i % 9u, 0.7f).points;
        sum += w.world.factor(kHero, kLift, Aspect::Sustain) + static_cast<f32>(w.world.level(kHero, kFlame));
        if (i % 5000u == 0u) {
            sum += w.world.preview(kHero, kTraining).has + (w.world.checkUse(kHero, kVortex).usable() ? 1.0f : 0.0f);
            w.world.acquire(kHero, kTraining);
        }
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== 200000 reports, queries and acquisitions: {} allocations{} (checksum {:.1f}) ==", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)", sum));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
    AGI_EXPECT(sum > 0.0f && w.world.points(kHero, kLift) > 0.0f);
}

// `--bench`: what progression costs where the game calls it. A measurement of use.
void bench() {
    using Clock = std::chrono::steady_clock;
    World w;
    rpg::RpgWorld rpg;
    w.world.bind(kHero, rpg, rpg.create());
    w.world.teach(kHero, kEconomy);
    constexpr u32 kReports = 2000000;
    f32 sum = 0.0f;
    auto t0 = Clock::now();
    for (u32 i = 0; i < kReports; ++i) {
        w.world.advance(1.0f / 120.0f);
        sum += w.result(kLift, 0.004f, 1u + (i >> 10u), i >> 12u, 0.5f).points;
    }
    const f64 practiceNs = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / kReports;
    t0 = Clock::now();
    for (u32 i = 0; i < kReports; ++i) {
        sum += w.world.factor(kHero, kLift, Aspect::Sustain);
    }
    const f64 factorNs = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / kReports;
    t0 = Clock::now();
    for (u32 i = 0; i < kReports; ++i) {
        w.world.advance(1.0f / 120.0f);
    }
    const f64 advanceNs = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / kReports;
    std::vector<u8> bytes;
    t0 = Clock::now();
    for (u32 i = 0; i < 20000u; ++i) {
        w.world.save(kHero, bytes);
        sum += w.world.restore(bytes).status == RestoreStatus::Ok ? 1.0f : 0.0f;
    }
    const f64 roundTripNs = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / 20000.0;
    std::cout << std::format("progression bench: practice() {:.1f} ns, factor() {:.1f} ns, advance() {:.2f} ns, save+restore {:.0f} ns ({} bytes) [{:.0f}]\n",
                             practiceNs, factorNs, advanceNs, roundTripNs, bytes.size(), sum);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
        if (std::strcmp(argv[i], "--bench") == 0) {
            bench();
            return 0;
        }
    }
    testCatalog();
    testLevels();
    testStages();
    testRepetition();
    testActionLimit();
    testFreshness();
    testChallenge();
    testTickRate();
    testAttributesFromPractice();
    testPermanentAndTemporary();
    testResourceMaxima();
    testSources();
    testKnowledgeAndUse();
    testFactors();
    testIdentity();
    testPersistence();
    testCorruption();
    testRobustness();
    testSteadyState();
    if (g_failures == 0) {
        std::cout << "agi_progression_tests: all tests passed\n";
        return 0;
    }
    std::cerr << "agi_progression_tests: " << g_failures << " failure(s)\n";
    return 1;
}
