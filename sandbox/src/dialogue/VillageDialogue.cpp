#include "VillageDialogue.hpp"

#include "../arcana/InventoryContent.hpp"

namespace agi::sandbox {
namespace {

[[nodiscard]] social::KindId kindOf(std::string_view word) noexcept {
    if (word == "roubo") return social::kTheft;
    if (word == "agressao") return social::kAssault;
    if (word == "morte") return social::kKill;
    if (word == "dano") return social::kPropertyDamage;
    if (word == "devolucao") return social::kPropertyReturn;
    if (word == "ajuda") return social::kHelp;
    return social::kNoKind;
}

} // namespace

bool VillageDialogue::load(const std::filesystem::path& villageAssetsDir, std::string* error) {
    DialogueBook book;
    if (!book.load(villageAssetsDir / kBookFile, error)) {
        return false;
    }
    m_session.close();
    m_book = std::move(book);
    return true;
}

bool VillageDialogue::available(identity::CharacterId who) const noexcept {
    return m_book.find(who) != nullptr && m_society->offerFor(who) != SocialAction::Refused;
}

bool VillageDialogue::open(identity::CharacterId who) {
    if (!available(who)) {
        return false;
    }
    return m_session.open(m_book, who, *this, m_memory);
}

bool VillageDialogue::choose(usize index) { return m_session.choose(index, *this); }

bool VillageDialogue::knowsPlayerDid(identity::CharacterId who, std::string_view kind) const {
    const social::KindId k        = kindOf(kind);
    const social::SocialWorld& w  = m_society->world();
    const identity::CharacterId p = m_society->player();
    for (const social::Knowledge& known : w.knowledge(who)) {
        const social::Event* ev = w.event(known.event);
        if (ev == nullptr || ev->kind != k) continue;
        const bool sure = known.belief == social::Belief::Confirmed || known.belief == social::Belief::Believed;
        if (sure && known.believed == p) return true;
    }
    return false;
}

bool VillageDialogue::hurt(identity::CharacterId who) const {
    const rpg::CombatantHandle c = m_society->combatantOf(who);
    const rpg::RpgWorld& rpg     = m_society->rpg();
    return rpg.isAlive(c) && rpg.resource(c, rpg::Resource::Health) < rpg.resourceMax(c, rpg::Resource::Health) - 0.5f;
}

bool VillageDialogue::playerHasCrimes() const {
    return m_society->world().lawStanding(kVillageRegion, m_society->player()).crimes > 0u;
}

f32 VillageDialogue::opinion(identity::CharacterId who) const { return m_society->world().opinion(who, m_society->player()); }

bool VillageDialogue::playerCarries(std::string_view itemKey) const {
    u32 count = 0;
    const std::string sceneName = std::string("item_") + std::string(itemKey);
    const inventory::DefId def  = itemOfSceneName(sceneName, count);
    return def != inventory::kNoDef && m_inventory->countOf(m_player, def) > 0u;
}

} // namespace agi::sandbox
