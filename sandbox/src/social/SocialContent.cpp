#include "SocialContent.hpp"

namespace agi::sandbox {
namespace {

using identity::GroupId;
using social::Values;

// harm, property, care, law, loyalty
constexpr Values kGuardValues{1.0f, 1.0f, 0.8f, 1.2f, 0.8f};
constexpr Values kVillagerValues{1.0f, 1.0f, 1.0f, 0.5f, 0.5f};
constexpr Values kGossipValues{0.8f, 0.8f, 1.0f, 0.4f, 0.6f};
constexpr Values kOutlawValues{0.4f, 0.2f, 0.3f, -1.0f, 1.0f};
constexpr Values kSmithValues{0.8f, 1.6f, 0.8f, 0.6f, 0.5f};
constexpr Values kHealerValues{1.0f, 0.8f, 1.4f, 0.5f, 0.5f};
constexpr Values kInnkeeperValues{0.9f, 1.1f, 1.1f, 0.6f, 0.7f};
constexpr Values kScholarValues{1.0f, 0.8f, 1.0f, 0.8f, 0.4f};

constexpr PersonInfo kPeople[] = {
    {person::Ingrid, "social_person_ingrid", "Ingrid", "guarda", {group::Village, group::Guard}, kGuardValues, 18.0f, 10.0f, 1.0f},
    {person::Leif, "social_person_leif", "Leif", "aldeão", {group::Village, 0}, kVillagerValues, 18.0f, 10.0f, 1.0f},
    {person::Astrid, "social_person_astrid", "Astrid", "aldeã, fala com todos", {group::Village, 0}, kGossipValues, 18.0f, 10.0f, 1.0f},
    {person::Ulf, "social_person_ulf", "Ulf", "fora da lei", {group::Outlaws, 0}, kOutlawValues, 18.0f, 10.0f, 1.0f},
    {person::Bjorn, "social_person_bjorn", "Bjorn", "ferreiro, dono das mercadorias", {group::Village, 0}, kSmithValues, 18.0f, 10.0f, 1.0f},
    {person::Hilda, "social_person_hilda", "Hilda", "aldeã ferida", {group::Village, 0}, kHealerValues, 18.0f, 10.0f, 0.35f},
    {person::Sigrid, "social_person_sigrid", "Sigrid", "aldeã", {group::Village, 0}, kVillagerValues, 18.0f, 10.0f, 1.0f},
    {person::Tove, "social_person_tove", "Tove", "aldeã", {group::Village, 0}, kVillagerValues, 18.0f, 10.0f, 1.0f},
    // The village (First Playable). Torvald came back from the north road with a wound.
    {person::Eirik, "social_person_eirik", "Eirik", "ferreiro", {group::Village, 0}, kSmithValues, 18.0f, 10.0f, 1.0f},
    {person::Ragnhild, "social_person_ragnhild", "Ragnhild", "estalajadeira", {group::Village, 0}, kInnkeeperValues, 18.0f, 10.0f, 1.0f},
    {person::Torvald, "social_person_torvald", "Torvald", "guarda do Jarl", {group::Village, group::Guard}, kGuardValues, 18.0f, 10.0f, 0.6f},
    {person::Solveig, "social_person_solveig", "Solveig", "herbalista", {group::Village, 0}, kHealerValues, 18.0f, 10.0f, 1.0f},
    {person::Halvard, "social_person_halvard", "Halvard", "estudioso das runas", {group::Village, 0}, kScholarValues, 18.0f, 10.0f, 1.0f},
};

// Bjorn's goods: two in front of him, one behind his back.
constexpr OwnedObject kOwned[] = {
    {"item_iron_axe_2", person::Bjorn},
    {"item_dagger_2", person::Bjorn},
    {"item_iron_helm_2", person::Bjorn},
    // Eirik's work, laid out in front of the forge (First Playable). The anvil and
    // the ingots stay nobody's: they are the inventory bench's weights.
    {"item_iron_axe_1", person::Eirik},
    {"item_iron_mace_1", person::Eirik},
    {"item_iron_helm_1", person::Eirik},
    {"item_iron_cuirass_1", person::Eirik},
    {"item_iron_gauntlets_1", person::Eirik},
};

// Who talks to whom on the bench, in this order: what the witnesses saw
// reaches Astrid first, and from her the rest of the yard.
constexpr Conversation kConversations[] = {
    {person::Ingrid, person::Astrid}, {person::Leif, person::Astrid},  {person::Bjorn, person::Sigrid},
    {person::Tove, person::Astrid},   {person::Hilda, person::Astrid}, {person::Astrid, person::Hilda},
    {person::Astrid, person::Bjorn},  {person::Astrid, person::Tove},  {person::Sigrid, person::Ingrid},
    {person::Astrid, person::Leif},   {person::Ulf, person::Astrid},
};

} // namespace

std::span<const PersonInfo> socialPeople() noexcept { return kPeople; }

const PersonInfo* findPerson(identity::CharacterId id) noexcept {
    for (const PersonInfo& p : kPeople) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

std::span<const OwnedObject> socialOwnedObjects() noexcept { return kOwned; }
std::span<const Conversation> socialConversations() noexcept { return kConversations; }

social::RegionId regionAt(const math::Vec3&) noexcept { return kVillageRegion; }

bool registerSocialContent(identity::Registry& registry, social::SocialWorld& world, identity::CharacterId player) {
    bool ok = true;
    ok &= registry.defineGroup({group::Village, identity::GroupKind::Community, "vilarejo"});
    ok &= registry.defineGroup({group::Guard, identity::GroupKind::Authority, "guarda do Jarl"});
    ok &= registry.defineGroup({group::Outlaws, identity::GroupKind::Faction, "foras da lei"});
    identity::CharacterDesc you{};
    you.id   = player;
    you.name = "você";
    ok &= registry.add(you);
    for (const PersonInfo& p : kPeople) {
        identity::CharacterDesc d{};
        d.id        = p.id;
        d.name      = std::string(p.name);
        d.groups[0] = p.groups[0];
        d.groups[1] = p.groups[1];
        ok &= registry.add(d);
    }
    ok &= world.setGroupRegard(group::Outlaws, group::Village, -0.6f);
    ok &= world.setGroupRegard(group::Outlaws, group::Guard, -1.0f);

    // The law of the village. A blow is a crime unless it answers one, is
    // part of an agreed match, or falls on an outlaw; theft is a crime;
    // damage to what is somebody's is an offence.
    using social::LawRule;
    using social::Verdict;
    social::Jurisdiction law{};
    law.region    = kVillageRegion;
    law.name      = "lei do vilarejo";
    law.authority = group::Guard;
    const u8 answered = social::kCircSelfDefence | social::kCircDefenceOfOther | social::kCircSanctioned;
    law.rules.push_back(LawRule{social::kAssault, Verdict::Crime, 40.0f, 1.0f, answered, group::Outlaws});
    law.rules.push_back(LawRule{social::kKill, Verdict::Crime, 300.0f, 3.0f, social::kCircSelfDefence, group::Outlaws});
    law.rules.push_back(LawRule{social::kTheft, Verdict::Crime, 60.0f, 1.0f, 0u, 0u});
    law.rules.push_back(LawRule{social::kPropertyDamage, Verdict::Offence, 15.0f, 0.5f, 0u, 0u});
    ok &= world.defineJurisdiction(std::move(law));
    return ok;
}

} // namespace agi::sandbox
