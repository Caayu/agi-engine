// v0.6.5 Identity & Karma played in the real village, through the same game
// logic the executable runs (VillageYardHarness): the social yard of the
// .scene, blows of the real sword, items taken with the real command, E on a
// person, the laboratory's social actions, saves, reloads.
//
//   scene        the people, their minds, the house, Bjorn's goods
//   witnessed    A: a blow seen (and not seen) from every place in the yard
//   unwitnessed  B and C: a blow from behind, nobody sees; two blocked by the house
//   rumour       D: a round of conversation, and the next ones change nothing
//   contradiction E: a lie against what people know, a claim nobody can confirm
//   divergence   F: the same deed judged by the guard, the outlaw, the victim
//   theft        G: owned goods taken before the owner's eyes and behind his back, returned
//   help         H: a potion given to the hurt; protecting her from the outlaw; self-defence
//   death        the dead see nothing; the bench's reset brings them back
//   persistence  I: the social state saved, cleared, loaded; a reload of the scene
//   steady       idle ticks in the yard allocate nothing and do no social work
//
// `--report` prints the measurements, `--only NAME` runs one group, `--bench`
// times the game's tick standing in the yard.
#include "VillageYardHarness.hpp"

#include "../sandbox/src/social/SocialBench.hpp"
#include "../sandbox/src/social/SocialText.hpp"

#include <chrono>

namespace {

using identity::CharacterId;
using social::Belief;
using social::WitnessOutcome;

[[nodiscard]] VillageSociety& society(Yard& y) { return y.game.society(); }
[[nodiscard]] social::SocialWorld& social(Yard& y) { return y.game.society().world(); }
[[nodiscard]] const SocialPerson& personOf(Yard& y, CharacterId id) { return *society(y).person(id); }
[[nodiscard]] Vec3 feetOf(Yard& y, CharacterId id) { return y.body(personOf(y, id).body).position; }
[[nodiscard]] f32 healthOf(Yard& y, CharacterId id) { return y.game.rpg().resource(personOf(y, id).combatant, rpg::Resource::Health); }
[[nodiscard]] f32 opinionOf(Yard& y, CharacterId of) { return social(y).opinion(of, kPlayerCharacter); }

[[nodiscard]] WitnessOutcome outcomeOf(Yard& y, CharacterId who) {
    const SocialRecordView& last = society(y).lastRecord();
    for (u8 i = 0; i < last.witnessCount; ++i) {
        if (last.witnesses[i].who == who) {
            return last.witnesses[i].outcome;
        }
    }
    return WitnessOutcome::Inactive; // not even a candidate
}

void reportLast(Yard& y, const char* title) {
    char line[640];
    lastRecordLine(society(y), line, sizeof(line));
    report(std::format("{}: {}", title, line));
}

// Stands `distance` metres from the person along `side` (unit, horizontal) and looks at its chest.
void standBy(Yard& y, CharacterId id, const Vec3& side, f32 distance = 1.6f) {
    const Vec3 at = feetOf(y, id);
    y.stand({at.x + side.x * distance, 2.45f, at.z + side.z * distance});
    y.lookAt(at + Vec3{0.0f, 0.35f, 0.0f});
    y.tick(); // the game reads where the player looks in its tick
}
// In front of a person: where it looks.
void standBefore(Yard& y, CharacterId id, f32 distance = 1.6f) { standBy(y, id, personOf(y, id).forward, distance); }
// Behind it.
void standBehind(Yard& y, CharacterId id, f32 distance = 1.6f) { standBy(y, id, personOf(y, id).forward * -1.0f, distance); }

// One light blow, waited out.
void strike(Yard& y) {
    y.rest();
    y.press(&PlayerCommands::lightAttack);
    y.run(0.7f);
}

// The record of what happened, as bytes: to show that nothing but acts changes it.
[[nodiscard]] std::vector<social::Event> truth(Yard& y) { return {social(y).events().begin(), social(y).events().end()}; }
[[nodiscard]] bool sameTruth(const std::vector<social::Event>& a, std::span<const social::Event> b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(social::Event)) == 0);
}

void testScene() {
    Yard y;
    y.run(0.5f);
    AGI_EXPECT(society(y).contentValid());
    AGI_EXPECT(society(y).people().size() == socialPeople().size());
    for (const PersonInfo& p : socialPeople()) {
        const SocialPerson* person = society(y).person(p.id);
        AGI_EXPECT(person != nullptr && y.game.rpg().isAlive(person->combatant) && social(y).hasMind(p.id));
        AGI_EXPECT(society(y).characterOf(person->combatant) == p.id && society(y).combatantOf(p.id) == person->combatant);
        AGI_EXPECT(y.game.inventory().exists(p.id)); // a holder: things can be given back to them
        report(std::format("  {:>6} ({}) at ({:.1f}, {:.1f}) looking ({:+.2f}, {:+.2f}), health {:.0f}", p.name, p.role, person->eye.x,
                           person->eye.z, person->forward.x, person->forward.z, healthOf(y, p.id)));
    }
    AGI_EXPECT(near(healthOf(y, person::Hilda), 35.0f, 0.01f) && healthOf(y, person::Leif) == 100.0f);
    // The player is a character of the registry, the same id as its progression and its bag.
    AGI_EXPECT(society(y).registry().isActive(kPlayerCharacter) && kPlayerHolder == kPlayerCharacter);
    AGI_EXPECT(society(y).characterOf(y.game.player()) == kPlayerCharacter);
    AGI_EXPECT(!social(y).hasMind(kPlayerCharacter)); // the player's knowledge is the player's
    // Bjorn's goods.
    u32 owned = 0;
    for (const char* name : {"item_iron_axe_2", "item_dagger_2", "item_iron_helm_2"}) {
        const inventory::LooseItem* lying = y.game.inventory().looseOfBody(y.find(name));
        AGI_EXPECT(lying != nullptr && social(y).ownerOf(lying->id) == person::Bjorn);
        owned += lying != nullptr ? 1u : 0u;
    }
    // Since the First Playable the smith of the village, Eirik, owns his five pieces at the forge.
    AGI_EXPECT(owned == 3u && social(y).properties().size() == 8u);
    AGI_EXPECT(social(y).events().empty());
    // Facing as the .scene says (a person's nose looks along its yaw).
    AGI_EXPECT(near(personOf(y, person::Leif).forward, Vec3{0.0f, 0.0f, 1.0f}, 0.01f));
    AGI_EXPECT(near(personOf(y, person::Sigrid).forward, Vec3{1.0f, 0.0f, 0.0f}, 0.01f));
}

void testWitnessed() {
    Yard y;
    y.run(0.5f);
    standBefore(y, person::Leif);
    strike(y);
    AGI_EXPECT(healthOf(y, person::Leif) < 100.0f);
    AGI_EXPECT(social(y).events().size() == 1u && social(y).events()[0].kind == social::kAssault);
    const social::Event& ev = social(y).events()[0];
    AGI_EXPECT(ev.actor == kPlayerCharacter && ev.subject == person::Leif);
    reportLast(y, "\n== A: Leif struck from the front");
    AGI_EXPECT(outcomeOf(y, person::Leif) == WitnessOutcome::Identified);
    AGI_EXPECT(outcomeOf(y, person::Ingrid) == WitnessOutcome::Identified);
    AGI_EXPECT(outcomeOf(y, person::Ulf) == WitnessOutcome::Identified);
    AGI_EXPECT(outcomeOf(y, person::Bjorn) == WitnessOutcome::SawUnidentified); // saw a fight, too far to tell who
    AGI_EXPECT(outcomeOf(y, person::Astrid) == WitnessOutcome::OutOfView);
    AGI_EXPECT(outcomeOf(y, person::Hilda) == WitnessOutcome::OutOfView);
    AGI_EXPECT(outcomeOf(y, person::Sigrid) == WitnessOutcome::OutOfView);
    // Nobody who did not perceive it knows of it.
    for (const CharacterId blind : {person::Astrid, person::Hilda, person::Sigrid, person::Tove}) {
        AGI_EXPECT(social(y).knows(blind, ev.id) == nullptr && opinionOf(y, blind) == 0.0f);
    }
    AGI_EXPECT(social(y).knows(person::Bjorn, ev.id)->belief == Belief::Unknown && opinionOf(y, person::Bjorn) == 0.0f);
    // More blows inside the window are the same assault.
    strike(y);
    AGI_EXPECT(social(y).events().size() == 1u && social(y).events()[0].count >= 2u);
    // The law knows what its guard saw.
    const social::LawStanding law = social(y).lawStanding(kVillageRegion, kPlayerCharacter);
    AGI_EXPECT(law.crimes == 1u && law.fines == 40.0f);
    const std::string said = greeting(society(y), person::Ingrid);
    report("Ingrid: " + said);
    AGI_EXPECT(said.find("crime") != std::string::npos && said.find("Eu vi você agredir Leif") != std::string::npos);
}

void testUnwitnessed() {
    Yard y;
    y.run(0.5f);
    standBehind(y, person::Tove, 1.4f);
    strike(y);
    AGI_EXPECT(healthOf(y, person::Tove) < 100.0f && social(y).events().size() == 1u);
    reportLast(y, "\n== B and C: Tove struck from behind, past the house");
    AGI_EXPECT(outcomeOf(y, person::Tove) == WitnessOutcome::Felt);       // she knows she was struck, not by whom
    AGI_EXPECT(outcomeOf(y, person::Sigrid) == WitnessOutcome::Occluded); // in range, looking that way: the house
    AGI_EXPECT(outcomeOf(y, person::Astrid) == WitnessOutcome::Occluded);
    for (const PersonInfo& p : socialPeople()) {
        AGI_EXPECT(opinionOf(y, p.id) == 0.0f); // nobody holds it against the player
        if (p.id != person::Tove) {
            AGI_EXPECT(social(y).knowledge(p.id).empty());
        }
    }
    AGI_EXPECT(social(y).lawStanding(kVillageRegion, kPlayerCharacter).crimes == 0u);
    AGI_EXPECT(greeting(society(y), person::Tove).find("pelas costas") != std::string::npos);
    // What she tells others is that it happened, and nothing about who.
    AGI_EXPECT(social(y).tell(person::Tove, person::Astrid, social(y).events()[0].id) == social::TellStatus::Told);
    AGI_EXPECT(social(y).knows(person::Astrid, social(y).events()[0].id)->belief == Belief::Unknown && opinionOf(y, person::Astrid) == 0.0f);
}

void testRumour() {
    Yard y;
    y.run(0.5f);
    standBefore(y, person::Leif);
    strike(y);
    const std::vector<social::Event> before = truth(y);
    const social::EventId ev = before[0].id;
    const f32 guard          = opinionOf(y, person::Ingrid);
    std::string said         = benchConversationRound(society(y));
    report("\n== D: " + said);
    const social::Knowledge* astrid = social(y).knows(person::Astrid, ev);
    AGI_EXPECT(astrid != nullptr && astrid->sense == social::Sense::Told && astrid->believed == kPlayerCharacter);
    AGI_EXPECT(opinionOf(y, person::Astrid) < 0.0f && opinionOf(y, person::Astrid) > guard); // hearsay weighs less than one's eyes
    // From Astrid, the rest of the yard.
    AGI_EXPECT(social(y).knows(person::Hilda, ev) != nullptr && social(y).knows(person::Tove, ev) != nullptr);
    AGI_EXPECT(social(y).knows(person::Bjorn, ev)->believed == kPlayerCharacter); // what Bjorn saw now has a face, from Astrid
    report(std::format("   opinion of the player: Ingrid {:+.1f}  Astrid {:+.1f}  Hilda {:+.1f}  Bjorn {:+.1f}  Tove {:+.1f}  Ulf {:+.1f}",
                       opinionOf(y, person::Ingrid), opinionOf(y, person::Astrid), opinionOf(y, person::Hilda), opinionOf(y, person::Bjorn),
                       opinionOf(y, person::Tove), opinionOf(y, person::Ulf)));
    // Rounds after that bring nothing new: no story grows by being retold.
    usize pieces = 0;
    for (int round = 0; round < 4; ++round) {
        said = benchConversationRound(society(y));
        usize now = 0;
        for (const PersonInfo& p : socialPeople()) {
            now += social(y).knowledge(p.id).size();
        }
        if (round > 1) {
            AGI_EXPECT(now == pieces && said.find(" 0 novidades contadas, 0 reforçadas") != std::string::npos);
        }
        pieces = now;
    }
    AGI_EXPECT(sameTruth(before, social(y).events()));
}

void testContradiction() {
    Yard y;
    y.run(0.5f);
    standBefore(y, person::Leif);
    strike(y);
    (void)benchConversationRound(society(y));
    const std::vector<social::Event> before = truth(y);
    const social::EventId ev = before[0].id;
    const std::string said   = benchFalseRumour(society(y));
    report("\n== E: " + said);
    // Ingrid saw it: what Ulf says changes nothing for her.
    AGI_EXPECT(social(y).knows(person::Ingrid, ev)->belief == Belief::Confirmed && social(y).knows(person::Ingrid, ev)->believed == kPlayerCharacter);
    // Hilda heard two versions: Astrid's (the player) and Ulf's (Bjorn).
    const social::Knowledge* hilda = social(y).knows(person::Hilda, ev);
    AGI_EXPECT(hilda->claimCount == 2u);
    report(std::format("   Hilda: '{}' ({}); Sigrid: '{}' ({})", social::beliefName(hilda->belief), greeting(society(y), person::Hilda),
                       social::beliefName(social(y).knows(person::Sigrid, ev)->belief), greeting(society(y), person::Sigrid)));
    // Astrid had heard Ulf already: one speaker, one story.
    AGI_EXPECT(social(y).assertClaim(person::Ulf, person::Astrid, ev, person::Bjorn, 1.0f) == social::TellStatus::Duplicate);
    // Sigrid only ever heard that it happened (from Bjorn, who did not see
    // who) and now one word from a distrusted outlaw: unconfirmed, nobody blamed.
    AGI_EXPECT(social(y).knows(person::Sigrid, ev)->belief == Belief::Unconfirmed);
    AGI_EXPECT(social(y).opinion(person::Sigrid, person::Bjorn) == 0.0f);
    AGI_EXPECT(sameTruth(before, social(y).events())); // the rumour changed what people know, never what happened
    AGI_EXPECT(social(y).lawStanding(kVillageRegion, person::Bjorn).crimes == 0u); // the guard did not believe it
    AGI_EXPECT(greeting(society(y), person::Sigrid).find("boato") != std::string::npos);
}

void testDivergence() {
    Yard y;
    y.run(0.5f);
    standBefore(y, person::Leif);
    strike(y);
    // The same blow: the guard condemns it, Leif (who took it) more, the
    // outlaw (who despises the village and its law) approves.
    const f32 ingrid = opinionOf(y, person::Ingrid), leif = opinionOf(y, person::Leif), ulf = opinionOf(y, person::Ulf);
    report(std::format("\n== F: one blow on Leif — Ingrid {:+.1f}, Leif {:+.1f}, Ulf {:+.1f}; village mean {:+.1f} ({} aware), outlaws {:+.1f}", ingrid,
                       leif, ulf, social(y).groupStanding(group::Village, kPlayerCharacter).mean,
                       social(y).groupStanding(group::Village, kPlayerCharacter).aware, social(y).groupStanding(group::Outlaws, kPlayerCharacter).mean));
    AGI_EXPECT(ingrid < -20.0f && leif < ingrid && ulf > 0.0f);
    AGI_EXPECT(attitudeWord(ingrid) == std::string_view{"desconfiado"} || attitudeWord(ingrid) == std::string_view{"hostil"});
    AGI_EXPECT(social(y).groupStanding(group::Village, kPlayerCharacter).mean < 0.0f);
    AGI_EXPECT(social(y).groupStanding(group::Outlaws, kPlayerCharacter).mean > 0.0f);
    // Legal and moral apart: hitting the outlaw is lawful here, and Ulf hates it.
    y.run(12.0f); // out of the merge window, out of provocation
    standBefore(y, person::Ulf);
    const f32 ulfBefore = opinionOf(y, person::Ulf);
    strike(y);
    const social::Event& onUlf = social(y).events().back();
    AGI_EXPECT(onUlf.subject == person::Ulf && social(y).judge(onUlf).verdict == social::Verdict::Lawful);
    AGI_EXPECT(opinionOf(y, person::Ulf) < ulfBefore);
    AGI_EXPECT(social(y).lawStanding(kVillageRegion, kPlayerCharacter).crimes == 1u); // still only the blow on Leif
    // The karma tally is the designer's: it counts both blows, and no mind reads it.
    const social::KarmaTally karma = social::tallyKarma(social(y), kPlayerCharacter);
    report(std::format("   karma (experimental, nobody knows it): harm {:+.2f}, deeds {}, crimes {}", karma.harm, karma.deeds, karma.crimes));
    AGI_EXPECT(karma.deeds == 2u && karma.crimes == 1u && karma.harm < 0.0f);
}

[[nodiscard]] inventory::ItemId lyingId(Yard& y, std::string_view name) {
    const inventory::LooseItem* lying = y.game.inventory().looseOfBody(y.find(name));
    return lying != nullptr ? lying->id : inventory::kNoItem;
}
bool takeItem(Yard& y, std::string_view name) {
    const BodyHandle body = y.find(name);
    const Vec3 at         = y.body(body).position;
    const Vec3 from       = feetOf(y, person::Bjorn);
    Vec3 away             = Vec3{at.x - from.x, 0.0f, at.z - from.z};
    away                  = away.lengthSquared() > 1.0e-6f ? away.normalized() : Vec3{1.0f, 0.0f, 0.0f};
    // Beside the item, on the side away from Bjorn, looking at it.
    y.stand({at.x + away.x * 1.3f + 0.4f, 2.45f, at.z + away.z * 1.3f});
    y.lookAt(at);
    y.run(0.1f);
    const inventory::ItemId id = lyingId(y, name);
    y.press(&PlayerCommands::takeItem);
    return id != inventory::kNoItem && y.game.inventory().item(kPlayerHolder, id) != nullptr;
}

void testTheft() {
    Yard y;
    y.run(1.0f);
    const inventory::ItemId axe  = lyingId(y, "item_iron_axe_2");
    const inventory::ItemId helm = lyingId(y, "item_iron_helm_2");
    AGI_EXPECT(takeItem(y, "item_iron_axe_2"));
    reportLast(y, "\n== G: the axe, before Bjorn's eyes");
    AGI_EXPECT(social(y).events().size() == 1u && social(y).events()[0].kind == social::kTheft && social(y).events()[0].owner == person::Bjorn);
    AGI_EXPECT(outcomeOf(y, person::Bjorn) == WitnessOutcome::Identified);
    AGI_EXPECT(social(y).property(axe)->takenBy == kPlayerCharacter);
    AGI_EXPECT(y.game.message().find("roubo") != std::string::npos && y.game.message().find("Bjorn") != std::string::npos);
    const f32 robbed = opinionOf(y, person::Bjorn);
    AGI_EXPECT(robbed < -20.0f);
    // Behind his back: nobody sees who.
    AGI_EXPECT(takeItem(y, "item_iron_helm_2"));
    reportLast(y, "   the helm, behind his back");
    AGI_EXPECT(social(y).events().size() == 2u);
    for (u8 i = 0; i < society(y).lastRecord().witnessCount; ++i) {
        AGI_EXPECT(society(y).lastRecord().witnesses[i].outcome != WitnessOutcome::Identified);
    }
    AGI_EXPECT(opinionOf(y, person::Bjorn) == robbed);
    AGI_EXPECT(y.game.message().find("ninguém viu") != std::string::npos);
    // Dropped and taken again: the same theft.
    AGI_EXPECT(y.game.dropItem(axe).done());
    y.run(1.0f);
    y.lookAt(y.world.getBody(y.game.inventory().loose(axe)->body)->position);
    y.run(0.1f);
    y.press(&PlayerCommands::takeItem);
    AGI_EXPECT(y.game.inventory().item(kPlayerHolder, axe) != nullptr && social(y).events().size() == 2u);
    // Given back, the axe and the helm: the same individuals, in Bjorn's bag now.
    AGI_EXPECT(y.game.activateItem(axe).done()); // in the hand: giving it away takes it out
    standBefore(y, person::Bjorn);
    AGI_EXPECT(y.game.aimedPerson() == person::Bjorn);
    y.press(&PlayerCommands::interact);
    report("   " + y.game.message());
    AGI_EXPECT(y.game.message().find("devolveu") != std::string::npos);
    y.press(&PlayerCommands::interact);
    AGI_EXPECT(y.game.inventory().item(person::Bjorn, axe) != nullptr && y.game.inventory().item(person::Bjorn, helm) != nullptr);
    AGI_EXPECT(y.game.inventory().item(kPlayerHolder, axe) == nullptr && y.game.inventory().equipped(kPlayerHolder, inventory::EquipSlot::MainHand) == inventory::kNoItem);
    AGI_EXPECT(!y.game.armed()); // the weapon was re-read: the fist
    AGI_EXPECT(social(y).property(axe)->takenBy == identity::kNoCharacter && social(y).property(helm)->takenBy == identity::kNoCharacter);
    usize returns = 0;
    for (const social::Event& e : social(y).events()) {
        returns += e.kind == social::kPropertyReturn ? 1u : 0u;
    }
    AGI_EXPECT(returns == 2u && opinionOf(y, person::Bjorn) > robbed);
    report(std::format("   Bjorn's opinion: {:+.1f} after the theft he saw, {:+.1f} after both returns", robbed, opinionOf(y, person::Bjorn)));
    // The law: a theft Bjorn saw, but the guard did not (nobody told her yet).
    AGI_EXPECT(social(y).lawStanding(kVillageRegion, kPlayerCharacter).crimes == 0u);

    // A bag that cannot take one more record takes nothing, and nothing is stolen.
    Yard full;
    full.run(1.0f);
    (void)full.game.inventory().add(kPlayerHolder, item::Dagger, inventory::InventoryWorld::kMaxEntries);
    AGI_EXPECT(!takeItem(full, "item_iron_axe_2"));
    AGI_EXPECT(social(full).events().empty() && full.game.message().find("carregar mais") != std::string::npos);
}

void testHelp() {
    Yard y;
    y.run(1.0f);
    y.game.giveBenchKit(); // two healing potions among the rest
    standBefore(y, person::Hilda);
    AGI_EXPECT(y.game.aimedPerson() == person::Hilda);
    const f32 hurt = healthOf(y, person::Hilda);
    y.press(&PlayerCommands::interact);
    report("\n== H: " + y.game.message());
    AGI_EXPECT(healthOf(y, person::Hilda) > hurt && y.game.message().find("Você deu") != std::string::npos);
    AGI_EXPECT(social(y).events().back().kind == social::kHelp && opinionOf(y, person::Hilda) > 20.0f);
    y.press(&PlayerCommands::interact); // healed above the line: now she talks
    AGI_EXPECT(y.game.message().find("Você me ajudou") != std::string::npos);
    report("   " + y.game.message());

    // Protection: Ulf beats Hilda; the player strikes Ulf.
    std::string said = benchOutlawStrikes(society(y), person::Hilda);
    report("   " + said);
    const social::Event beating = social(y).events().back();
    AGI_EXPECT(beating.actor == person::Ulf && beating.subject == person::Hilda);
    standBefore(y, person::Ulf);
    strike(y);
    bool protectedHer = false;
    for (const social::Event& e : social(y).events()) {
        if (e.kind == social::kAssault && e.subject == person::Ulf) {
            AGI_EXPECT((e.circumstances & social::kCircDefenceOfOther) != 0u && social(y).judge(e).verdict == social::Verdict::Lawful);
        }
        protectedHer |= e.kind == social::kProtection && e.subject == person::Hilda && e.actor == kPlayerCharacter;
    }
    AGI_EXPECT(protectedHer);
    AGI_EXPECT(social(y).lawStanding(kVillageRegion, kPlayerCharacter).crimes == 0u);
    reportLast(y, "   protection");

    // Self-defence: Ulf strikes the player first.
    Yard z;
    z.run(1.0f);
    standBefore(z, person::Ulf);
    said = benchOutlawStrikes(society(z), kPlayerCharacter);
    AGI_EXPECT(social(z).events().size() == 1u && social(z).events()[0].actor == person::Ulf);
    strike(z);
    const social::Event& answer = social(z).events().back();
    AGI_EXPECT(answer.actor == kPlayerCharacter && (answer.circumstances & social::kCircSelfDefence) != 0u);
    AGI_EXPECT(social(z).lawStanding(kVillageRegion, kPlayerCharacter).crimes == 0u);
    // Ingrid saw a fight start, too far to tell who began it.
    AGI_EXPECT(social(z).knows(person::Ingrid, social(z).events()[0].id) != nullptr);
}

void testDeath() {
    Yard y;
    y.run(0.5f);
    // The bench brings Leif near death (a wound from nobody), then one blow.
    rpg::DamageRequest wound{};
    wound.target = personOf(y, person::Leif).combatant;
    wound.cause  = rpg::DamageCause::Fall;
    wound.add(rpg::DamageType::Blunt, 95.0f);
    (void)y.game.rpg().applyDamage(wound);
    AGI_EXPECT(social(y).events().empty()); // a wound from nobody is no social fact
    standBefore(y, person::Leif);
    strike(y);
    AGI_EXPECT(!y.game.rpg().isAlive(personOf(y, person::Leif).combatant));
    AGI_EXPECT(social(y).events().back().kind == social::kKill && !society(y).registry().isActive(person::Leif));
    AGI_EXPECT(opinionOf(y, person::Ingrid) < -60.0f);
    AGI_EXPECT(social(y).lawStanding(kVillageRegion, kPlayerCharacter).fines >= 300.0f);
    // The dead perceive nothing: a blow on Tove, from the front, now.
    standBefore(y, person::Tove);
    strike(y);
    AGI_EXPECT(outcomeOf(y, person::Leif) == WitnessOutcome::Inactive);
    AGI_EXPECT(y.game.society().interact(person::Leif).text.find("caído") != std::string::npos);
    // The bench's reset: alive again, and what happened still happened.
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(y.game.rpg().isAlive(personOf(y, person::Leif).combatant) && society(y).registry().isActive(person::Leif));
    AGI_EXPECT(near(healthOf(y, person::Hilda), 35.0f, 0.01f)); // and Hilda hurt, as the experiment starts
    AGI_EXPECT(social(y).events().size() >= 2u);
}

// Two saves of the same state: equal but for the counter of event ids, which
// never goes back (an id is never issued twice, also after loading), and the checksum.
[[nodiscard]] bool sameState(std::vector<u8> a, std::vector<u8> b) {
    if (a.size() != b.size() || a.size() < 28u) {
        return false;
    }
    for (usize i = 16; i < 20; ++i) {
        a[i] = b[i] = 0u;
    }
    a.resize(a.size() - 8u);
    b.resize(b.size() - 8u);
    return a == b;
}

void testPersistence() {
    Yard y;
    y.run(1.0f);
    standBefore(y, person::Leif);
    strike(y);
    (void)benchConversationRound(society(y));
    AGI_EXPECT(takeItem(y, "item_iron_axe_2"));
    std::vector<u8> socialBytes, bagBytes;
    society(y).save(socialBytes);
    AGI_EXPECT(y.game.saveInventory(bagBytes));
    const f32 ingrid = opinionOf(y, person::Ingrid), astrid = opinionOf(y, person::Astrid), bjorn = opinionOf(y, person::Bjorn);
    const inventory::ItemId axe = [&] {
        for (const social::Property& p : social(y).properties()) {
            if (p.takenBy == kPlayerCharacter) return static_cast<inventory::ItemId>(p.object);
        }
        return inventory::kNoItem;
    }();
    AGI_EXPECT(axe != inventory::kNoItem);
    report(std::format("\n== I: social save {} bytes, {} events", socialBytes.size(), social(y).events().size()));

    // Give the axe back, forget everything, load: as it was saved.
    standBefore(y, person::Bjorn);
    y.press(&PlayerCommands::interact);
    AGI_EXPECT(y.game.inventory().item(person::Bjorn, axe) != nullptr);
    report("   " + benchClearRecord(society(y)));
    AGI_EXPECT(social(y).events().empty() && opinionOf(y, person::Ingrid) == 0.0f);
    AGI_EXPECT(society(y).load(socialBytes) == social::RestoreStatus::Ok);
    AGI_EXPECT(y.game.loadInventory(bagBytes) == inventory::RestoreStatus::Ok);
    AGI_EXPECT(opinionOf(y, person::Ingrid) == ingrid && opinionOf(y, person::Astrid) == astrid && opinionOf(y, person::Bjorn) == bjorn);
    AGI_EXPECT(y.game.inventory().item(kPlayerHolder, axe) != nullptr && y.game.inventory().item(person::Bjorn, axe) == nullptr); // in one bag
    AGI_EXPECT(social(y).property(axe)->takenBy == kPlayerCharacter);
    std::vector<u8> again;
    society(y).save(again);
    AGI_EXPECT(sameState(again, socialBytes));
    // Damaged bytes change nothing.
    std::vector<u8> damaged = socialBytes;
    damaged[damaged.size() / 2] ^= 0x10u;
    AGI_EXPECT(society(y).load(damaged) != social::RestoreStatus::Ok);
    std::vector<u8> after;
    society(y).save(after);
    AGI_EXPECT(after == again);

    // A reload of the scene: new bodies and combatants, the same people,
    // knowing and thinking what they did. The axe the player carries is still Bjorn's.
    const rpg::CombatantHandle oldLeif = personOf(y, person::Leif).combatant;
    y.load();
    y.run(0.5f);
    AGI_EXPECT(personOf(y, person::Leif).combatant != oldLeif && society(y).characterOf(personOf(y, person::Leif).combatant) == person::Leif);
    AGI_EXPECT(opinionOf(y, person::Ingrid) == ingrid && social(y).events().size() >= 2u);
    AGI_EXPECT(social(y).ownerOf(axe) == person::Bjorn && social(y).property(axe)->takenBy == kPlayerCharacter);
    AGI_EXPECT(social(y).properties().size() == 9u); // the axe carried, and the scene's eight new records (Bjorn's three, Eirik's five)
    AGI_EXPECT(near(healthOf(y, person::Hilda), 35.0f, 0.01f));
    // The new combatants answer for what they do: a blow is still the player's, on Leif.
    standBefore(y, person::Leif);
    y.run(12.0f);
    strike(y);
    AGI_EXPECT(social(y).events().back().actor == kPlayerCharacter && social(y).events().back().subject == person::Leif);
}

void testSteady() {
    Yard y;
    y.run(0.5f);
    standBefore(y, person::Leif);
    strike(y);
    (void)benchConversationRound(society(y));
    y.stand({56.0f, 2.45f, -41.0f});
    y.look({0.0f, 0.0f, -1.0f});
    y.run(1.0f);
    const usize events = social(y).events().size();
    usize sink         = 0;
    const auto frame   = [&](int i) {
        y.look({std::sin(0.01f * static_cast<f32>(i)), 0.0f, -1.0f});
        y.tick();
        sink += y.game.aimedPerson() != identity::kNoCharacter ? 1u : 0u; // what the HUD asks every frame
    };
    for (int i = 0; i < 600; ++i) {
        frame(i);
    }
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int i = 600; i < 3600; ++i) {
        frame(i);
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== 3000 idle ticks in the social yard: {} allocations{}, {} social events recorded meanwhile (sink {}) ==",
                       delta.allocations, MemoryTracker::isEnabled() ? "" : " (counter compiled out)", social(y).events().size() - events, sink));
    AGI_EXPECT(social(y).events().size() == events); // nothing happened: nothing was recorded
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

void bench() {
    Yard y;
    y.run(0.5f);
    standBefore(y, person::Leif);
    strike(y);
    (void)benchConversationRound(society(y));
    y.stand({56.0f, 2.45f, -41.0f});
    y.look({0.0f, 0.0f, -1.0f});
    y.run(1.0f);
    constexpr int kTicks = 20000;
    f64 gameUs           = 0.0;
    for (int i = 0; i < kTicks; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        y.game.tick({}, y.aim(), *y.character, y.dt);
        gameUs += std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count();
        y.character->update({}, y.dt);
        y.world.stepFixed(y.dt);
    }
    std::cout << std::format("ArcanaGame::tick in the social yard: {:.2f} us (mean of {} ticks, {} persons, {} events)\n", gameUs / kTicks,
                             kTicks, society(y).people().size(), social(y).events().size());
}

} // namespace

int main(int argc, char** argv) {
    std::string only;
    bool benchOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        } else if (std::strcmp(argv[i], "--bench") == 0) {
            benchOnly = true;
        } else if (std::strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            only = argv[++i];
        }
    }
    if (benchOnly) {
        bench();
        return 0;
    }
    struct Group {
        const char* name;
        void (*run)();
    };
    const Group groups[] = {{"scene", testScene},         {"witnessed", testWitnessed},   {"unwitnessed", testUnwitnessed},
                            {"rumour", testRumour},       {"contradiction", testContradiction}, {"divergence", testDivergence},
                            {"theft", testTheft},         {"help", testHelp},             {"death", testDeath},
                            {"persistence", testPersistence}, {"steady", testSteady}};
    for (const Group& group : groups) {
        if (only.empty() || only == group.name) {
            group.run();
        }
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " social village test failure(s)\n";
        return 1;
    }
    std::cout << "All social village tests passed.\n";
    return 0;
}
