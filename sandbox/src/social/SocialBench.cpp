#include "SocialBench.hpp"

#include "SocialText.hpp"
#include "VillageSociety.hpp"

#include <format>

namespace agi::sandbox {

std::string benchConversationRound(VillageSociety& society) {
    social::ShareResult total{};
    for (const Conversation& c : socialConversations()) {
        const social::ShareResult r = society.world().share(c.speaker, c.listener);
        total.told       = static_cast<u16>(total.told + r.told);
        total.reinforced = static_cast<u16>(total.reinforced + r.reinforced);
        total.unchanged  = static_cast<u16>(total.unchanged + r.unchanged);
        total.refused    = static_cast<u16>(total.refused + r.refused);
    }
    return std::format("bancada: rodada de conversas — {} novidades contadas, {} reforçadas, {} sem novidade, {} recusadas (fracas ou longe demais)",
                       total.told, total.reinforced, total.unchanged, total.refused);
}

std::string benchFalseRumour(VillageSociety& society) {
    social::SocialWorld& w = society.world();
    const social::Event* last = nullptr;
    for (const social::Event& ev : w.events()) {
        if (ev.actor == society.player() && (ev.kind == social::kAssault || ev.kind == social::kKill || ev.kind == social::kTheft)) {
            last = &ev;
        }
    }
    if (last == nullptr) {
        return "bancada: você não fez nada que Ulf possa atribuir a outro";
    }
    const identity::CharacterId affected = last->subject != identity::kNoCharacter ? last->subject : last->owner;
    const identity::CharacterId scapegoat = affected == person::Bjorn ? person::Leif : person::Bjorn;
    std::string said;
    // Not to Astrid: Ulf told her what he saw in the round of conversation, and one speaker tells one story once.
    for (const identity::CharacterId listener : {person::Hilda, person::Sigrid, person::Ingrid}) {
        const social::TellStatus status = w.assertClaim(person::Ulf, listener, last->id, scapegoat, 1.0f);
        said += std::format("{}{}: {}", said.empty() ? "" : ", ", society.registry().nameOf(listener), social::tellStatusName(status));
    }
    return std::format("bancada: Ulf diz que foi {} ({} contra {}) — {}", society.registry().nameOf(scapegoat), kindWord(w, last->kind),
                       society.registry().nameOf(affected), said);
}

std::string benchOutlawStrikes(VillageSociety& society, identity::CharacterId target) {
    const rpg::CombatantHandle ulf    = society.combatantOf(person::Ulf);
    const rpg::CombatantHandle victim = society.combatantOf(target);
    if (!society.rpg().isAlive(ulf) || !society.rpg().isAlive(victim)) {
        return "bancada: Ulf não pode atacar agora (alguém está caído ou fora do cenário)";
    }
    rpg::DamageRequest blow{};
    blow.target     = victim;
    blow.instigator = ulf;
    blow.origin     = ulf;
    blow.cause      = rpg::DamageCause::Melee;
    blow.add(rpg::DamageType::Blunt, 8.0f);
    const rpg::DamageResult result = society.rpg().applyDamage(blow);
    // Where the blow lands: on the one struck, below the eyes.
    society.onDamage(blow, result, society.eyeOf(target) - math::Vec3{0.0f, 0.5f, 0.0f});
    return std::format("bancada: Ulf atacou {}: {:.0f} de dano ({})", society.registry().nameOf(target), result.applied,
                       rpg::damageStatusName(result.status));
}

std::string benchClearRecord(VillageSociety& society) {
    society.world().clearRecord();
    return "bancada: estado social apagado — acontecimentos, conhecimento e opiniões (os donos continuam donos)";
}

} // namespace agi::sandbox
