// AGI Identity & Karma (v0.6.5): agi::identity::Registry and
// agi::social::SocialWorld over a real PhysicsWorld.
//
// - Identity: ids are never reused, removal is final, one actor plays one character.
// - Events: validation, keys, merge windows, the same theft twice, a full record.
// - Witnesses: range, field of view, occlusion by a body, identification
//   distance, the victim attacked from behind, hearing (off by default).
// - No omniscience: who perceived nothing knows nothing and thinks nothing.
// - Reputation: the same deed judged in opposite ways by two minds; law and
//   morality apart; circumstances (self-defence, defence of another, sanctioned).
// - Rumours: decay, duplicates, circles, echoes of one source, independent
//   sources, chain length, contradiction, lies against what one saw; the
//   record of events never changes.
// - Limits, persistence (truncation, flipped bits, resealed nonsense), the
//   steady state without allocation, and `--bench`.
#include "agi/core/MemoryStats.hpp"
#include "agi/identity/Identity.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include "agi/social/Social.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::social;
using identity::LifeState;
using identity::Registry;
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

constexpr CharacterId kHero   = 1;  // no mind: the player
constexpr CharacterId kGuard  = 10; // lawful, of the authority
constexpr CharacterId kVictim = 11;
constexpr CharacterId kGossip = 12;
constexpr CharacterId kOutlaw = 13;
constexpr CharacterId kFar    = 14; // far away
constexpr CharacterId kBack   = 15; // looking the other way
constexpr CharacterId kWalled = 16; // behind a wall

constexpr GroupId kVillage = 1;
constexpr GroupId kWatch   = 2;
constexpr GroupId kBandits = 3;
constexpr RegionId kTown   = 1;

[[nodiscard]] f32 yawTo(const Vec3& from, const Vec3& to) { return std::atan2(to.x - from.x, to.z - from.z); }

// A small world: a ring of minds around the origin (where things happen),
// each a static box the spatial query finds, and a wall.
struct Fixture {
    Registry     registry;
    SocialWorld  social{registry};
    PhysicsWorld physics{};
    BodyHandle   wall{};
    BodyHandle   heroBody{};
    BodyHandle   victimBody{};

    BodyHandle box(const Vec3& at, const Vec3& half) {
        return physics.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial{}, at);
    }
    void person(CharacterId id, const char* name, std::initializer_list<GroupId> groups) {
        identity::CharacterDesc d{};
        d.id   = id;
        d.name = name;
        usize n = 0;
        for (const GroupId g : groups) {
            d.groups[n++] = g;
        }
        AGI_EXPECT(registry.add(d));
    }
    BodyHandle mind(CharacterId id, const Vec3& feet, f32 yaw, Values values = {}) {
        const BodyHandle body = box(feet + Vec3{0.0f, 0.9f, 0.0f}, {0.25f, 0.9f, 0.25f});
        MindDesc m{};
        m.id                 = id;
        m.values             = values;
        m.perception.body    = body;
        m.perception.eye     = feet + Vec3{0.0f, 1.6f, 0.0f};
        m.perception.forward = {std::sin(yaw), 0.0f, std::cos(yaw)};
        AGI_EXPECT(social.addMind(m));
        return body;
    }

    Fixture() {
        AGI_EXPECT(registry.defineGroup({kVillage, identity::GroupKind::Community, "vilarejo"}));
        AGI_EXPECT(registry.defineGroup({kWatch, identity::GroupKind::Authority, "guarda"}));
        AGI_EXPECT(registry.defineGroup({kBandits, identity::GroupKind::Faction, "bandidos"}));
        AGI_EXPECT(social.setGroupRegard(kBandits, kVillage, -0.8f));
        AGI_EXPECT(social.setGroupRegard(kBandits, kWatch, -1.0f));
        person(kHero, "Herói", {});
        person(kGuard, "Guarda", {kVillage, kWatch});
        person(kVictim, "Vítima", {kVillage});
        person(kGossip, "Fofoqueira", {kVillage});
        person(kOutlaw, "Fora da lei", {kBandits});
        person(kFar, "Distante", {kVillage});
        person(kBack, "De costas", {kVillage});
        person(kWalled, "Atrás do muro", {kVillage});

        const Vec3 origin{0.0f, 0.0f, 0.0f};
        Values lawful{};
        lawful.law = 1.0f;
        Values outlaw{};
        outlaw.law     = -1.0f;
        outlaw.harm    = 0.6f;
        outlaw.loyalty = 1.0f;
        const Vec3 guardAt{-5.0f, 0.0f, 0.0f}, victimAt{0.0f, 0.0f, 1.0f}, gossipAt{8.0f, 0.0f, 8.0f}, outlawAt{5.0f, 0.0f, -2.0f};
        const Vec3 farAt{0.0f, 0.0f, 40.0f}, backAt{0.0f, 0.0f, -6.0f}, walledAt{11.0f, 0.0f, 0.0f};
        mind(kGuard, guardAt, yawTo(guardAt, origin), lawful);
        victimBody = mind(kVictim, victimAt, yawTo(origin, victimAt) /* looks away from where the blow comes */);
        mind(kGossip, gossipAt, yawTo(origin, gossipAt) /* away: it sees nothing */);
        mind(kOutlaw, outlawAt, yawTo(outlawAt, origin), outlaw);
        mind(kFar, farAt, yawTo(farAt, origin));
        mind(kBack, backAt, yawTo(origin, backAt) + 0.0f /* faces -z, away from the origin */);
        mind(kWalled, walledAt, yawTo(walledAt, origin));
        wall     = box({9.0f, 1.5f, 0.0f}, {0.2f, 1.5f, 3.0f}); // between the walled one and everything at the origin
        heroBody = box({0.0f, 0.9f, -0.6f}, {0.3f, 0.9f, 0.3f});
        physics.updateBroadphase();
        social.attachPhysics(&physics);

        Jurisdiction town{};
        town.region    = kTown;
        town.name      = "vila";
        town.authority = kWatch;
        town.rules.push_back({kAssault, Verdict::Crime, 40.0f, 1.0f, kCircSelfDefence | kCircDefenceOfOther | kCircSanctioned, kBandits});
        town.rules.push_back({kKill, Verdict::Crime, 500.0f, 3.0f, kCircSelfDefence, kBandits});
        town.rules.push_back({kTheft, Verdict::Crime, 60.0f, 1.0f, 0, kNoGroup});
        AGI_EXPECT(social.defineJurisdiction(town));
    }

    // The hero strikes the victim from behind, at the origin.
    RecordResult assault(CharacterId actor = kHero, CharacterId subject = kVictim, u64 key = 0) {
        const BodyHandle involved[] = {heroBody, victimBody};
        EventDesc d{};
        d.kind       = kAssault;
        d.actor      = actor;
        d.subject    = subject;
        d.region     = kTown;
        d.position   = {0.0f, 1.2f, 0.6f};
        d.actorPoint = {0.0f, 1.4f, -0.6f};
        d.magnitude  = 12.0f;
        d.key        = key;
        d.involved   = involved;
        return social.record(d);
    }
};

[[nodiscard]] WitnessOutcome outcomeOf(const SocialWorld& s, CharacterId who) {
    for (const WitnessEntry& e : s.lastWitnesses()) {
        if (e.who == who) {
            return e.outcome;
        }
    }
    return WitnessOutcome::Inactive;
}
[[nodiscard]] bool listed(const SocialWorld& s, CharacterId who) {
    for (const WitnessEntry& e : s.lastWitnesses()) {
        if (e.who == who) {
            return true;
        }
    }
    return false;
}

void testIdentity() {
    Registry r;
    AGI_EXPECT(r.defineGroup({1, identity::GroupKind::Community, "a"}));
    AGI_EXPECT(!r.defineGroup({1, identity::GroupKind::Community, "again"}));
    AGI_EXPECT(!r.defineGroup({0, identity::GroupKind::Community, "zero"}));
    identity::CharacterDesc d{};
    d.id   = 5;
    d.name = "Cinco";
    d.groups[0] = 1;
    AGI_EXPECT(r.add(d));
    AGI_EXPECT(!r.add(d)); // the id is taken
    d.id        = 6;
    d.groups[0] = 9; // a group nobody defined
    AGI_EXPECT(!r.add(d));
    d.groups[0] = 0;
    d.name.clear();
    AGI_EXPECT(!r.add(d));
    d.name = "Seis";
    d.id   = identity::kNoCharacter;
    AGI_EXPECT(!r.add(d));
    d.id = 6;
    AGI_EXPECT(r.add(d));
    AGI_EXPECT(r.setActor(5, 77) && r.byActor(77) == 5);
    AGI_EXPECT(r.setActor(6, 77) && r.byActor(77) == 6 && r.find(5)->actor == 0u); // one actor, one character
    AGI_EXPECT(r.byActor(0) == identity::kNoCharacter && r.byActor(999) == identity::kNoCharacter);
    AGI_EXPECT(r.join(6, 1) && r.find(6)->inGroup(1) && r.leave(6, 1) && !r.find(6)->inGroup(1));
    AGI_EXPECT(r.setState(5, LifeState::Deceased) && !r.isActive(5) && r.setState(5, LifeState::Active));
    AGI_EXPECT(r.setState(5, LifeState::Removed));
    AGI_EXPECT(!r.setState(5, LifeState::Active) && !r.setState(5, LifeState::Deceased)); // a tombstone stays one
    AGI_EXPECT(r.find(5) != nullptr && r.nameOf(5) == "Cinco");                            // and still resolves
    AGI_EXPECT(!r.setActor(5, 12) && !r.join(5, 1));
    d.id = 5;
    AGI_EXPECT(!r.add(d)); // never issued again
    AGI_EXPECT(r.find(4242) == nullptr && r.nameOf(4242) == "alguém");
}

void testRecordValidation() {
    Fixture f;
    EventDesc d{};
    d.kind  = 200;
    d.actor = kHero;
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidKind);
    d.kind = kAssault;
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidSubject); // an assault on nobody
    d.subject = kHero;
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidSubject); // on oneself
    d.subject = kVictim;
    d.actor   = 9999;
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidActor);
    d.actor      = kHero;
    d.position.x = std::numeric_limits<f32>::quiet_NaN();
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidValue);
    d.position    = {};
    d.concealment = 1.0f;
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidValue);
    d.concealment = 0.0f;
    d.magnitude   = -1.0f;
    AGI_EXPECT(f.social.record(d).status == RecordStatus::InvalidValue);
    AGI_EXPECT(f.social.events().empty());

    // Keys: the same act told twice is one act.
    const RecordResult first = f.assault(kHero, kVictim, 0xABCDu);
    AGI_EXPECT(first.status == RecordStatus::Recorded);
    const RecordResult again = f.assault(kHero, kVictim, 0xABCDu);
    AGI_EXPECT(again.status == RecordStatus::Duplicate && again.event == first.event);
    // Merge window: more blows inside it are the same assault.
    f.social.advance(2.0);
    const RecordResult more = f.assault();
    AGI_EXPECT(more.status == RecordStatus::Merged && more.event == first.event);
    AGI_EXPECT(f.social.event(first.event)->count == 2u && f.social.event(first.event)->magnitude == 24.0f);
    f.social.advance(60.0);
    const RecordResult later = f.assault();
    AGI_EXPECT(later.status == RecordStatus::Recorded && later.event != first.event);
    AGI_EXPECT(f.social.events().size() == 2u);

    // The dead do not act; a removed subject is nobody.
    AGI_EXPECT(f.social.decease(kOutlaw));
    AGI_EXPECT(f.assault(kOutlaw, kVictim).status == RecordStatus::InvalidActor);
    AGI_EXPECT(f.social.revive(kOutlaw));
    AGI_EXPECT(f.social.retire(kFar));
    AGI_EXPECT(f.assault(kHero, kFar).status == RecordStatus::InvalidSubject);
    AGI_EXPECT(!f.social.revive(kFar));

    // A full record refuses, and says so: nothing is dropped silently.
    Registry r;
    identity::CharacterDesc a{};
    a.id   = 1;
    a.name = "a";
    r.add(a);
    a.id   = 2;
    a.name = "b";
    r.add(a);
    SocialConfig small{};
    small.maxEvents = 3;
    SocialWorld tiny{r, small};
    u32 refused = 0;
    for (int i = 0; i < 6; ++i) {
        EventDesc e{};
        e.kind    = kAssault;
        e.actor   = 1;
        e.subject = 2;
        e.key     = 100u + static_cast<u64>(i);
        tiny.advance(100.0); // outside the merge window: each one an event
        refused += tiny.record(e).status == RecordStatus::Full ? 1u : 0u;
    }
    AGI_EXPECT(tiny.events().size() == 3u && refused == 3u && tiny.stats().refusedFull == 3u);
}

void testWitnesses() {
    Fixture f;
    const RecordResult r = f.assault();
    AGI_EXPECT(r.recorded());
    report("\n== One assault at the origin ==");
    for (const WitnessEntry& e : f.social.lastWitnesses()) {
        report(std::format("  {:>14}: {} ({:.1f} m)", f.registry.nameOf(e.who), witnessOutcomeName(e.outcome), e.distance));
    }
    AGI_EXPECT(outcomeOf(f.social, kGuard) == WitnessOutcome::Identified);
    AGI_EXPECT(outcomeOf(f.social, kOutlaw) == WitnessOutcome::Identified);
    AGI_EXPECT(outcomeOf(f.social, kVictim) == WitnessOutcome::Felt);      // struck from behind: it does not know by whom
    AGI_EXPECT(outcomeOf(f.social, kGossip) == WitnessOutcome::OutOfView); // in range, looking away
    AGI_EXPECT(outcomeOf(f.social, kBack) == WitnessOutcome::OutOfView);
    AGI_EXPECT(outcomeOf(f.social, kWalled) == WitnessOutcome::Occluded);  // in range and looking, behind the wall
    AGI_EXPECT(!listed(f.social, kFar));                                   // never even a candidate: the query did not reach it
    AGI_EXPECT(r.learned == 3u && r.occluded == 1u);

    // No omniscience: only those who perceived it know of it, and only they think anything.
    AGI_EXPECT(f.social.knows(kGuard, r.event) != nullptr && f.social.knows(kGuard, r.event)->belief == Belief::Confirmed);
    AGI_EXPECT(f.social.knows(kVictim, r.event) != nullptr && f.social.knows(kVictim, r.event)->belief == Belief::Unknown);
    for (const CharacterId blind : {kGossip, kBack, kWalled, kFar}) {
        AGI_EXPECT(f.social.knows(blind, r.event) == nullptr);
        AGI_EXPECT(f.social.opinion(blind, kHero) == 0.0f && f.social.opinions(blind).empty());
    }
    AGI_EXPECT(f.social.opinion(kVictim, kHero) == 0.0f); // it knows it was hurt, not by whom: it blames nobody

    // Without the wall the walled one sees it.
    f.physics.removeBody(f.wall);
    f.physics.updateBroadphase();
    f.social.advance(100.0);
    AGI_EXPECT(f.assault().recorded() && outcomeOf(f.social, kWalled) == WitnessOutcome::Identified);

    // Far enough to see the act and not the face.
    Perception p = *f.social.perception(kWalled);
    p.identifyRange = 3.0f;
    AGI_EXPECT(f.social.setPerception(kWalled, p));
    f.social.advance(100.0);
    const RecordResult seen = f.assault();
    AGI_EXPECT(outcomeOf(f.social, kWalled) == WitnessOutcome::SawUnidentified);
    AGI_EXPECT(f.social.knows(kWalled, seen.event)->belief == Belief::Unknown);
    // A hood does the same to the guard.
    f.social.advance(100.0);
    const BodyHandle involved[] = {f.heroBody, f.victimBody};
    EventDesc hooded{};
    hooded.kind        = kAssault;
    hooded.actor       = kHero;
    hooded.subject     = kVictim;
    hooded.position    = {0.0f, 1.2f, 0.6f};
    hooded.actorPoint  = {0.0f, 1.4f, -0.6f};
    hooded.concealment = 0.9f;
    hooded.involved    = involved;
    f.social.record(hooded);
    AGI_EXPECT(outcomeOf(f.social, kGuard) == WitnessOutcome::SawUnidentified);

    // Hearing is prepared and off: switched on, the one looking away hears it, without a face.
    p = *f.social.perception(kBack);
    p.hearing = 1.0f;
    AGI_EXPECT(f.social.setPerception(kBack, p));
    f.social.advance(100.0);
    const RecordResult heard = f.assault();
    AGI_EXPECT(outcomeOf(f.social, kBack) == WitnessOutcome::Heard);
    AGI_EXPECT(f.social.knows(kBack, heard.event)->happened < 1.0f && f.social.knows(kBack, heard.event)->claimCount == 0u);

    // Without a physics world only the subject learns.
    Fixture g;
    g.social.attachPhysics(nullptr);
    const RecordResult alone = g.assault();
    AGI_EXPECT(alone.learned == 1u && g.social.knows(kVictim, alone.event) != nullptr && g.social.knows(kGuard, alone.event) == nullptr);
}

void testReputation() {
    Fixture f;
    const RecordResult r = f.assault();
    // The same deed, seen by two minds: the guard condemns it, the outlaw
    // (who despises the village and the law) approves.
    const f32 guard  = f.social.opinion(kGuard, kHero);
    const f32 outlaw = f.social.opinion(kOutlaw, kHero);
    report(std::format("\n== Opinions of the hero after an assault on a villager: guard {:.1f}, outlaw {:+.1f} ==", guard, outlaw));
    AGI_EXPECT(guard < -20.0f && outlaw > 0.0f);
    AGI_EXPECT(f.social.judge(*f.social.event(r.event)).verdict == Verdict::Crime);
    const GroupStanding village = f.social.groupStanding(kVillage, kHero);
    AGI_EXPECT(village.aware == 1u && village.members == 6u && f.social.groupStanding(kBandits, kHero).mean > 0.0f);
    // The law knows what its members believe.
    AGI_EXPECT(f.social.lawStanding(kTown, kHero).crimes == 1u && f.social.lawStanding(kTown, kHero).fines == 40.0f);
    AGI_EXPECT(f.social.lawStanding(kTown, kOutlaw).crimes == 0u);
    AGI_EXPECT(f.social.lawStanding(99, kHero).crimes == 0u);

    // An assault on a bandit is lawful here; morality still has a say.
    f.social.advance(100.0);
    EventDesc onBandit{};
    onBandit.kind    = kAssault;
    onBandit.actor   = kHero;
    onBandit.subject = kOutlaw;
    onBandit.region  = kTown;
    onBandit.position = {5.0f, 1.2f, -2.0f};
    onBandit.actorPoint = {4.0f, 1.4f, -2.0f};
    const RecordResult b = f.social.record(onBandit);
    AGI_EXPECT(f.social.judge(*f.social.event(b.event)).verdict == Verdict::Lawful);
    AGI_EXPECT(f.social.lawStanding(kTown, kHero).crimes == 1u);
    AGI_EXPECT(f.social.opinion(kOutlaw, kHero) < outlaw); // the outlaw felt it, and saw who

    // Self-defence: the bandit strikes first, the answer is lawful and weighs little.
    Fixture g;
    EventDesc first{};
    first.kind     = kAssault;
    first.actor    = kOutlaw;
    first.subject  = kHero;
    first.region   = kTown;
    first.position = {0.0f, 1.2f, -0.6f};
    first.actorPoint = {5.0f, 1.4f, -2.0f};
    AGI_EXPECT(g.social.record(first).recorded());
    g.social.advance(2.0);
    EventDesc answer = first;
    answer.actor     = kHero;
    answer.subject   = kOutlaw;
    answer.position  = {5.0f, 1.2f, -2.0f};
    answer.actorPoint = {0.0f, 1.4f, -0.6f};
    const RecordResult back = g.social.record(answer);
    AGI_EXPECT((back.circumstances & kCircSelfDefence) != 0u);
    AGI_EXPECT(g.social.judge(*g.social.event(back.event)).verdict == Verdict::Lawful);
    // Defence of another: the bandit was beating the victim.
    Fixture h;
    EventDesc beating = first;
    beating.subject   = kVictim;
    beating.position  = {0.0f, 1.2f, 0.6f};
    AGI_EXPECT(h.social.record(beating).recorded());
    const f32 before = h.social.opinion(kGuard, kHero);
    EventDesc rescue = answer;
    const RecordResult saved = h.social.record(rescue);
    AGI_EXPECT((saved.circumstances & kCircDefenceOfOther) != 0u && saved.protectedOne == kVictim);
    AGI_EXPECT(h.social.judge(*h.social.event(saved.event)).verdict == Verdict::Lawful);
    AGI_EXPECT(std::fabs(h.social.opinion(kGuard, kHero) - before) < 10.0f); // hitting a bandit who beats a villager is hardly held against you

    // A legal act can still be condemned: the same blow, sanctioned (a
    // sparring match the town permits), is lawful and weighs little, but not nothing.
    Fixture s;
    const BodyHandle sparInvolved[] = {s.heroBody, s.victimBody};
    EventDesc spar{};
    spar.kind          = kAssault;
    spar.actor         = kHero;
    spar.subject       = kVictim;
    spar.region        = kTown;
    spar.position      = {0.0f, 1.2f, 0.6f};
    spar.actorPoint    = {0.0f, 1.4f, -0.6f};
    spar.circumstances = kCircSanctioned;
    spar.involved      = sparInvolved;
    const RecordResult sparred = s.social.record(spar);
    AGI_EXPECT(s.social.judge(*s.social.event(sparred.event)).verdict == Verdict::Lawful);
    AGI_EXPECT(s.social.opinion(kGuard, kHero) < 0.0f && s.social.opinion(kGuard, kHero) > guard * 0.25f);
    AGI_EXPECT(s.social.lawStanding(kTown, kHero).crimes == 0u);
    // And a positive act is recognised by those who saw it.
    Fixture k;
    EventDesc help{};
    help.kind       = kHelp;
    help.actor      = kHero;
    help.subject    = kVictim;
    help.position   = {0.0f, 1.2f, 0.6f};
    help.actorPoint = {0.0f, 1.4f, 0.0f};
    AGI_EXPECT(k.social.record(help).recorded());
    AGI_EXPECT(k.social.opinion(kGuard, kHero) > 0.0f && k.social.opinion(kVictim, kHero) == 0.0f); // helped from behind: it does not know by whom
    AGI_EXPECT(k.social.opinion(kOutlaw, kHero) < 0.0f); // help to a villager displeases who despises villagers
}

void testRumours() {
    Fixture f;
    const RecordResult r = f.assault();
    const std::vector<Event> truth(f.social.events().begin(), f.social.events().end());
    // The guard tells the gossip.
    AGI_EXPECT(f.social.tell(kGuard, kGossip, r.event) == TellStatus::Told);
    const Knowledge* g = f.social.knows(kGossip, r.event);
    AGI_EXPECT(g != nullptr && g->sense == Sense::Told && g->hops == 1u && g->claimCount == 1u && g->claims[0].actor == kHero);
    AGI_EXPECT(g->claims[0].support < 1.0f && !g->claims[0].direct);
    report(std::format("\n== Rumour: the gossip believes it with support {:.2f} ({}) and thinks {:.1f} of the hero ==", g->claims[0].support,
                       beliefName(g->belief), f.social.opinion(kGossip, kHero)));
    AGI_EXPECT(g->belief == Belief::Believed && f.social.opinion(kGossip, kHero) < 0.0f);
    AGI_EXPECT(f.social.opinion(kGossip, kHero) > f.social.opinion(kGuard, kHero)); // hearsay weighs less than what one saw
    AGI_EXPECT(f.social.tell(kGuard, kGossip, r.event) == TellStatus::Duplicate);
    AGI_EXPECT(f.social.tell(kGossip, kGuard, r.event) == TellStatus::Circular); // back to where it came from
    // The same source through another mouth is an echo; an independent witness reinforces.
    AGI_EXPECT(f.social.tell(kGossip, kBack, r.event) == TellStatus::Told);
    const f32 once = f.social.knows(kBack, r.event)->claims[0].support;
    AGI_EXPECT(f.social.tell(kGuard, kBack, r.event) == TellStatus::Echo);
    AGI_EXPECT(f.social.knows(kBack, r.event)->claims[0].support == once);
    AGI_EXPECT(f.social.tell(kOutlaw, kBack, r.event) == TellStatus::Reinforced);
    AGI_EXPECT(f.social.knows(kBack, r.event)->claims[0].support > once);
    // A circle of three: back to the root is refused.
    AGI_EXPECT(f.social.tell(kBack, kGuard, r.event) == TellStatus::Circular);
    // The chain has a length.
    AGI_EXPECT(f.social.tell(kBack, kWalled, r.event) == TellStatus::Told);       // hop 2
    AGI_EXPECT(f.social.tell(kWalled, kFar, r.event) == TellStatus::Told);        // hop 3
    SocialConfig cfg = f.social.config();
    AGI_EXPECT(f.social.knows(kFar, r.event)->hops == cfg.maxHops);
    // The far one has nobody left to tell but the victim, at hop 4.
    AGI_EXPECT(f.social.tell(kFar, kVictim, r.event) == TellStatus::TooFar);
    // Telling everybody everything, round after round, ends: nothing grows.
    const CharacterId all[] = {kGuard, kVictim, kGossip, kOutlaw, kFar, kBack, kWalled};
    usize pieces = 0;
    for (int round = 0; round < 6; ++round) {
        for (const CharacterId a : all) {
            for (const CharacterId b : all) {
                if (a != b) {
                    f.social.share(a, b);
                }
            }
        }
        usize now = 0;
        for (const CharacterId a : all) {
            now += f.social.knowledge(a).size();
        }
        if (round >= 3) {
            AGI_EXPECT(now == pieces); // converged
        }
        pieces = now;
    }
    // Rumours never change what happened.
    AGI_EXPECT(f.social.events().size() == truth.size());
    for (usize i = 0; i < truth.size(); ++i) {
        AGI_EXPECT(std::memcmp(&truth[i], &f.social.events()[i], sizeof(Event)) == 0);
    }

    // Contradiction: the victim, who never saw who, says it was the guard (a
    // mistake, as trusted as the guard's own word). A witness keeps what it saw.
    Fixture c;
    const RecordResult e = c.assault();
    AGI_EXPECT(c.social.tell(kGuard, kGossip, e.event) == TellStatus::Told);
    AGI_EXPECT(c.social.assertClaim(kVictim, kGossip, e.event, kGuard, 1.0f) == TellStatus::Reinforced);
    const Knowledge* torn = c.social.knows(kGossip, e.event);
    report(std::format("== A lie against the guard's account: the gossip's belief is '{}' ==", beliefName(torn->belief)));
    AGI_EXPECT(torn->claimCount == 2u && torn->belief == Belief::Contested);
    AGI_EXPECT(c.social.opinion(kGossip, kHero) == 0.0f); // contested: nobody is blamed
    AGI_EXPECT(c.social.assertClaim(kOutlaw, kVictim, e.event, kGuard, 0.6f) == TellStatus::Reinforced);
    AGI_EXPECT(c.social.knows(kVictim, e.event)->belief == Belief::Unconfirmed); // a weak word from a distrusted mouth
    AGI_EXPECT(c.social.opinion(kVictim, kGuard) == 0.0f);
    AGI_EXPECT(c.social.assertClaim(kOutlaw, kGuard, e.event, kGossip, 1.0f) == TellStatus::Reinforced);
    AGI_EXPECT(c.social.knows(kGuard, e.event)->belief == Belief::Confirmed && c.social.knows(kGuard, e.event)->believed == kHero);
    AGI_EXPECT(c.social.events()[0].actor == kHero);
    // What the law knows is what its members believe, true or not. A hooded
    // blow: the guard saw it and not who. A word from a distrusted bandit
    // stays unconfirmed; the same mistake from a trusted villager is believed,
    // and the one it names answers for it.
    Fixture l;
    const BodyHandle hoodInvolved[] = {l.heroBody, l.victimBody};
    EventDesc hooded{};
    hooded.kind        = kAssault;
    hooded.actor       = kHero;
    hooded.subject     = kVictim;
    hooded.region      = kTown;
    hooded.position    = {0.0f, 1.2f, 0.6f};
    hooded.actorPoint  = {0.0f, 1.4f, -0.6f};
    hooded.concealment = 0.9f;
    hooded.involved    = hoodInvolved;
    const RecordResult unseen = l.social.record(hooded);
    AGI_EXPECT(l.social.knows(kGuard, unseen.event)->belief == Belief::Unknown);
    AGI_EXPECT(l.social.assertClaim(kOutlaw, kGuard, unseen.event, kGossip, 1.0f) == TellStatus::Reinforced);
    AGI_EXPECT(l.social.knows(kGuard, unseen.event)->belief == Belief::Unconfirmed && l.social.lawStanding(kTown, kGossip).crimes == 0u);
    AGI_EXPECT(l.social.assertClaim(kGossip, kGuard, unseen.event, kOutlaw, 1.0f) == TellStatus::Reinforced);
    const Knowledge* mistaken = l.social.knows(kGuard, unseen.event);
    report(std::format("== A trusted mistake: the guard '{}' it was {} ==", beliefName(mistaken->belief), l.registry.nameOf(mistaken->believed)));
    AGI_EXPECT(mistaken->belief == Belief::Believed && mistaken->believed == kOutlaw);
    AGI_EXPECT(l.social.lawStanding(kTown, kOutlaw).crimes == 1u && l.social.lawStanding(kTown, kHero).crimes == 0u);
    AGI_EXPECT(l.social.events()[0].actor == kHero); // and what happened is still what happened
    AGI_EXPECT(l.social.tell(kVictim, kWalled, unseen.event) == TellStatus::Told);
    AGI_EXPECT(l.social.knows(kWalled, unseen.event)->belief == Belief::Unknown); // the victim never knew who
    // Invalid speakers and listeners.
    AGI_EXPECT(f.social.tell(kHero, kGossip, r.event) == TellStatus::InvalidSpeaker); // no mind
    AGI_EXPECT(f.social.tell(kGossip, kGossip, r.event) == TellStatus::InvalidListener);
    AGI_EXPECT(f.social.tell(kGossip, kGuard, 999) == TellStatus::UnknownEvent);
    AGI_EXPECT(f.social.decease(kGossip) && f.social.tell(kGossip, kWalled, r.event) == TellStatus::InvalidSpeaker);
    AGI_EXPECT(f.social.tell(kGuard, kGossip, r.event) == TellStatus::InvalidListener);
    AGI_EXPECT(f.social.revive(kGossip));
}

void testPropertyAndKarma() {
    Fixture f;
    AGI_EXPECT(f.social.setOwner(5001, kVictim) && f.social.ownerOf(5001) == kVictim && !f.social.setOwner(0, kVictim));
    EventDesc theft{};
    theft.kind       = kTheft;
    theft.actor      = kHero;
    theft.object     = 5001;
    theft.region     = kTown;
    theft.position   = {-2.0f, 0.5f, -3.0f};
    theft.actorPoint = {-2.0f, 1.4f, -3.0f};
    const RecordResult t = f.social.record(theft);
    AGI_EXPECT(t.recorded() && f.social.event(t.event)->owner == kVictim);
    AGI_EXPECT(f.social.property(5001)->takenBy == kHero && f.social.property(5001)->theft == t.event);
    AGI_EXPECT(f.social.record(theft).status == RecordStatus::Duplicate); // dropped and taken again: one theft
    AGI_EXPECT(f.social.opinion(kGuard, kHero) < 0.0f && f.social.opinion(kOutlaw, kHero) > 0.0f);
    EventDesc back = theft;
    back.kind = kPropertyReturn;
    back.subject = kVictim;
    const RecordResult ret = f.social.record(back);
    AGI_EXPECT(ret.recorded() && f.social.event(ret.event)->related == t.event && f.social.property(5001)->takenBy == kNoCharacter);
    const KarmaTally karma = tallyKarma(f.social, kHero);
    AGI_EXPECT(karma.deeds == 2u && karma.crimes == 1u && karma.property < 0.0f);
    // Karma is the designer's: a mind's opinion does not move when it is asked.
    const f32 before = f.social.opinion(kGuard, kHero);
    (void)tallyKarma(f.social, kHero);
    AGI_EXPECT(f.social.opinion(kGuard, kHero) == before);
    AGI_EXPECT(f.social.retainProperty([](u64) { return false; }) == 1u && f.social.properties().empty());
}

void testLimits() {
    Registry r;
    identity::CharacterDesc d{};
    for (CharacterId id = 1; id <= 4; ++id) {
        d.id   = id;
        d.name = std::format("p{}", id);
        r.add(d);
    }
    SocialConfig cfg{};
    cfg.maxKnowledge = 4;
    cfg.maxOpinions  = 1;
    SocialWorld s{r, cfg};
    MindDesc m{};
    m.id = 2;
    s.addMind(m);
    m.id = 3;
    s.addMind(m);
    // Mind 2 is the victim of 4 assaults (first-hand), then hears of 4 more: hearsay pushes out no first-hand piece.
    for (int i = 0; i < 4; ++i) {
        EventDesc e{};
        e.kind    = kAssault;
        e.actor   = 1;
        e.subject = 2;
        e.key     = 10u + static_cast<u64>(i);
        s.advance(100.0);
        AGI_EXPECT(s.record(e).recorded());
    }
    AGI_EXPECT(s.knowledge(2).size() == 4u);
    for (int i = 0; i < 4; ++i) {
        EventDesc e{};
        e.kind    = kAssault;
        e.actor   = 1;
        e.subject = 3;
        e.key     = 20u + static_cast<u64>(i);
        s.advance(100.0);
        const RecordResult rr = s.record(e);
        AGI_EXPECT(s.tell(3, 2, rr.event) == TellStatus::Full);
    }
    AGI_EXPECT(s.knowledge(2).size() == 4u && s.stats().knowledgeRefused == 4u);
    for (const Knowledge& k : s.knowledge(2)) {
        AGI_EXPECT(k.hops == 0u);
    }
    // One opinion of room: a second person to blame is not applied, and counted.
    EventDesc other{};
    other.kind    = kAssault;
    other.actor   = 4;
    other.subject = 3;
    s.advance(100.0);
    (void)s.record(other);
    AGI_EXPECT(s.opinions(3).size() <= 1u);
    // Everything 3 learned it felt without a face: no opinion at all, nothing refused.
    AGI_EXPECT(s.stats().opinionsRefused == 0u);
}

std::vector<u8> saved(const SocialWorld& s) {
    std::vector<u8> out;
    s.save(out);
    return out;
}

void testPersistence() {
    Fixture f;
    const RecordResult a = f.assault();
    f.social.setOwner(77, kVictim);
    EventDesc theft{};
    theft.kind     = kTheft;
    theft.actor    = kHero;
    theft.object   = 77;
    theft.region   = kTown;
    theft.position   = {-2.0f, 0.5f, -3.0f};
    theft.actorPoint = {-2.0f, 1.4f, -3.0f};
    f.social.record(theft);
    f.social.tell(kGuard, kGossip, a.event);
    f.social.assertClaim(kOutlaw, kBack, a.event, kGossip, 0.9f);
    f.social.decease(kFar);
    f.social.advance(12.5);
    const std::vector<u8> bytes = saved(f.social);
    const f32 guard = f.social.opinion(kGuard, kHero), gossip = f.social.opinion(kGossip, kHero), back = f.social.opinion(kBack, kGossip);

    // Into a fresh world with the same content: the same state, to the byte.
    Fixture g;
    AGI_EXPECT(g.social.restore(bytes) == RestoreStatus::Ok);
    AGI_EXPECT(saved(g.social) == bytes);
    AGI_EXPECT(g.social.opinion(kGuard, kHero) == guard && g.social.opinion(kGossip, kHero) == gossip && g.social.opinion(kBack, kGossip) == back);
    AGI_EXPECT(g.social.property(77)->takenBy == kHero && !g.registry.isActive(kFar) && g.social.now() == f.social.now());
    AGI_EXPECT(g.social.record(theft).status == RecordStatus::Duplicate); // the theft is still the same theft
    // Ids issued after a load are new.
    g.social.advance(100.0);
    AGI_EXPECT(g.assault().event > f.social.events().back().id);
    report(std::format("\n== Social save: {} bytes ({} events, 1 property, {} minds with knowledge) ==", bytes.size(), f.social.events().size(), 4));

    // Damaged bytes are refused and change nothing.
    Fixture h;
    h.assault();
    const std::vector<u8> untouched = saved(h.social);
    u32 refused = 0, flips = 0;
    for (usize cut = 0; cut < bytes.size(); ++cut) {
        refused += h.social.restore(std::span<const u8>(bytes.data(), cut)) != RestoreStatus::Ok ? 1u : 0u;
    }
    for (usize i = 0; i < bytes.size(); ++i) {
        for (u32 bit = 0; bit < 8; bit += 3) {
            std::vector<u8> damaged = bytes;
            damaged[i] ^= static_cast<u8>(1u << bit);
            flips += h.social.restore(damaged) != RestoreStatus::Ok ? 1u : 0u;
        }
    }
    report(std::format("damaged saves: {} truncations and {} flipped bits refused", refused, flips));
    AGI_EXPECT(refused == bytes.size());
    AGI_EXPECT(flips == bytes.size() * 3u);
    AGI_EXPECT(saved(h.social) == untouched);

    // Well-formed bytes that say what cannot be (the checksum resealed).
    const auto resealed = [&](usize offset, std::initializer_list<u8> values) {
        std::vector<u8> b = bytes;
        usize at          = offset;
        for (const u8 v : values) {
            b[at++] = v;
        }
        u64 hash = 14695981039346656037ull;
        for (usize i = 0; i + 8u < b.size(); ++i) {
            hash ^= b[i];
            hash *= 1099511628211ull;
        }
        std::memcpy(b.data() + b.size() - 8u, &hash, 8u);
        return b;
    };
    constexpr usize kPeople = 4 + 2 + 2 + 8 + 4;     // the count of characters
    constexpr usize kFirstPerson = kPeople + 4;      // id (8) then state (1)
    AGI_EXPECT(h.social.restore(resealed(4, {9})) == RestoreStatus::BadVersion);
    AGI_EXPECT(h.social.restore(resealed(6, {1})) == RestoreStatus::BadLayout);
    AGI_EXPECT(h.social.restore(resealed(kFirstPerson, {0xEE})) == RestoreStatus::UnknownCharacter);
    AGI_EXPECT(h.social.restore(resealed(kFirstPerson + 8, {7})) == RestoreStatus::InvalidValue);
    const usize kFirstEvent = kFirstPerson + 9u * f.registry.characters().size() + 4u;
    AGI_EXPECT(h.social.restore(resealed(kFirstEvent + 4, {200})) == RestoreStatus::UnknownKind);
    AGI_EXPECT(h.social.restore(resealed(kFirstEvent, {0, 0, 0, 0})) == RestoreStatus::Duplicate);
    AGI_EXPECT(h.social.restore(resealed(kFirstEvent + 8, {0xEE})) == RestoreStatus::UnknownCharacter);
    // Knowledge whose belief names somebody no claim names (the first mind's
    // first piece, believed field): refused, not trusted.
    {
        const usize kFirstEventCount = kFirstEvent - 4u;
        u32 events = 0;
        std::memcpy(&events, bytes.data() + kFirstEventCount, 4u);
        usize at = kFirstEvent + events * (4u + 1u + 1u + 2u + 8u * 6u + 12u + 8u + 8u + 4u + 4u + 4u); // past the events
        u32 owned = 0;
        std::memcpy(&owned, bytes.data() + at, 4u);
        at += 4u + owned * (8u + 8u + 8u + 4u) + 4u; // past the property and the count of minds
        at += 8u + 4u;                               // the first mind's id and count
        const usize believed = at + 4u + 6u + 8u + 4u + 4u; // event, six bytes, learnedAt, happened, contribution
        AGI_EXPECT(h.social.restore(resealed(believed, {0x0E})) == RestoreStatus::InvalidValue);
    }
    AGI_EXPECT(saved(h.social) == untouched);
    AGI_EXPECT(h.social.restore({}) == RestoreStatus::TooShort);

    // A save cannot bring back a removed identity.
    Fixture t;
    AGI_EXPECT(t.social.retire(kFar));
    AGI_EXPECT(t.social.restore(bytes) == RestoreStatus::InvalidValue);
}

void testSteadyState() {
    Fixture f;
    const RecordResult r = f.assault();
    f.social.tell(kGuard, kGossip, r.event);
    f.social.advance(1.0);
    for (int i = 0; i < 50; ++i) {
        f.social.advance(0.1);
        (void)f.assault(); // merged blows: warms the scratch lists
    }
    f32 sink = 0.0f;
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int i = 0; i < 6000; ++i) {
        f.social.advance(1.0 / 120.0); // the idle tick: the clock and nothing else
        sink += f.social.opinion(kGuard, kHero) + f.social.trust(kGossip, kGuard);
        sink += static_cast<f32>(f.social.knowledge(kGossip).size());
        if ((i % 60) == 0) {
            (void)f.assault(); // a blow now and then, merged into the same assault
        }
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n6000 idle ticks with queries and 100 merged blows seen by witnesses: {} allocations{} (sink {:.0f})", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)", sink));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

void bench() {
    Fixture f;
    constexpr int kRounds = 20000;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; ++i) {
        f.social.advance(100.0); // each one a new event: witnesses, rays, learning
        (void)f.assault(kHero, kVictim, static_cast<u64>(i + 1));
        if (f.social.events().size() >= f.social.config().maxEvents) {
            break;
        }
    }
    const usize recorded = f.social.events().size();
    const f64 recordUs   = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count() / static_cast<f64>(recorded);
    Fixture g;
    const RecordResult r = g.assault();
    t0                   = std::chrono::steady_clock::now();
    u32 sink             = 0;
    for (int i = 0; i < kRounds; ++i) {
        g.social.advance(0.5);
        sink += g.assault().learned; // a merged blow
    }
    const f64 mergeUs = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count() / kRounds;
    t0                = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; ++i) {
        sink += static_cast<u32>(g.social.tell(kGuard, kGossip, r.event));
    }
    const f64 tellNs = std::chrono::duration<f64, std::nano>(std::chrono::steady_clock::now() - t0).count() / kRounds;
    std::cout << std::format("record (7 minds, 4 candidates, rays) {:.2f} us over {} events; merged blow {:.2f} us; tell (duplicate) {:.0f} ns (sink {})\n",
                             recordUs, recorded, mergeUs, tellNs, sink);
}

} // namespace

int main(int argc, char** argv) {
    bool benchOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        } else if (std::strcmp(argv[i], "--bench") == 0) {
            benchOnly = true;
        }
    }
    if (benchOnly) {
        bench();
        return 0;
    }
    testIdentity();
    testRecordValidation();
    testWitnesses();
    testReputation();
    testRumours();
    testPropertyAndKarma();
    testLimits();
    testPersistence();
    testSteadyState();
    if (g_failures != 0) {
        std::cerr << g_failures << " social test failure(s)\n";
        return 1;
    }
    std::cout << "All social tests passed.\n";
    return 0;
}
