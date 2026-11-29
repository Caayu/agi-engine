#include "SocialText.hpp"

#include "VillageSociety.hpp"

#include <algorithm>
#include <cstdio>
#include <format>

namespace agi::sandbox {
namespace {

using identity::CharacterId;
using identity::kNoCharacter;
using social::Belief;
using social::Knowledge;

// The act as a verb: "agredir Leif", "roubar de Bjorn".
struct Verb {
    std::string_view infinitive;  // eu vi você ... Leif
    std::string_view past;        // dizem que você ... Leif
    std::string_view toMe;        // você me ...
    std::string_view preposition; // before the one it was done to ("" or "de ")
};
[[nodiscard]] Verb verbOf(social::KindId kind) noexcept {
    switch (kind) {
        case social::kAssault: return {"agredir", "agrediu", "agrediu", ""};
        case social::kKill: return {"matar", "matou", "matou", ""};
        case social::kTheft: return {"roubar", "roubou", "roubou", "de "};
        case social::kHelp: return {"ajudar", "ajudou", "ajudou", ""};
        case social::kProtection: return {"proteger", "protegeu", "protegeu", ""};
        case social::kPropertyDamage: return {"danificar o que é", "danificou o que é", "danificou o que é meu", "de "};
        case social::kPropertyReturn: return {"devolver o que era", "devolveu o que era", "devolveu o que era meu", "de "};
        default: return {"fazer algo a", "fez algo a", "fez algo", ""};
    }
}

[[nodiscard]] CharacterId affectedOf(const social::Event& ev) noexcept { return ev.subject != kNoCharacter ? ev.subject : ev.owner; }

[[nodiscard]] int clip(usize size) noexcept { return static_cast<int>(std::min<usize>(size, 0x7FFFFFFF)); }

template <class... Args>
usize put(char* out, usize size, const char* format, Args... args) noexcept {
    if (size == 0u) {
        return 0;
    }
    const int n = std::snprintf(out, size, format, args...);
    return n < 0 ? 0u : std::min<usize>(static_cast<usize>(n), size - 1u);
}

// The claim a mind gives most weight to (the same order the module derives beliefs by).
[[nodiscard]] const social::Claim* bestClaim(const Knowledge& k) noexcept {
    const social::Claim* best = nullptr;
    for (u8 i = 0; i < k.claimCount; ++i) {
        const social::Claim& c = k.claims[i];
        if (best == nullptr || c.direct > best->direct || (c.direct == best->direct && c.support > best->support) ||
            (c.direct == best->direct && c.support == best->support && c.actor < best->actor)) {
            best = &c;
        }
    }
    return best;
}

} // namespace

std::string_view attitudeWord(f32 standing) noexcept {
    if (standing <= -40.0f) {
        return "hostil";
    }
    if (standing <= -10.0f) {
        return "desconfiado";
    }
    if (standing < 10.0f) {
        return "neutro";
    }
    if (standing < 40.0f) {
        return "amistoso";
    }
    return "grato";
}

std::string_view kindWord(const social::SocialWorld& world, social::KindId kind) noexcept {
    const social::KindDef* def = world.kind(kind);
    return def != nullptr ? std::string_view{def->name} : std::string_view{"?"};
}

usize knowledgeLine(const VillageSociety& society, const Knowledge& k, char* out, usize size) noexcept {
    const social::SocialWorld& w = society.world();
    const social::Event* ev      = w.event(k.event);
    if (ev == nullptr) {
        return put(out, size, "%s", "?");
    }
    const std::string_view what   = kindWord(w, ev->kind);
    const std::string_view to     = society.registry().nameOf(affectedOf(*ev));
    const std::string_view how    = social::senseName(k.sense);
    const std::string_view belief = social::beliefName(k.belief);
    const social::Claim* best     = bestClaim(k);
    const std::string_view by     = best != nullptr ? society.registry().nameOf(best->actor) : std::string_view{"?"};
    if (k.belief == Belief::Unknown || best == nullptr) {
        return put(out, size, "%.*s contra %.*s · %.*s · autor desconhecido", clip(what.size()), what.data(), clip(to.size()), to.data(),
                   clip(how.size()), how.data());
    }
    return put(out, size, "%.*s contra %.*s · %.*s · %.*s: %.*s (%.0f%%)", clip(what.size()), what.data(), clip(to.size()), to.data(),
               clip(how.size()), how.data(), clip(belief.size()), belief.data(), clip(by.size()), by.data(), best->support * 100.0f);
}

usize lastRecordLine(const VillageSociety& society, char* out, usize size) noexcept {
    const SocialRecordView& last = society.lastRecord();
    const social::Event* ev      = society.world().event(last.event);
    if (ev == nullptr) {
        return put(out, size, "%s", "Nenhum acontecimento registrado nesta sessão.");
    }
    const std::string_view what = kindWord(society.world(), ev->kind);
    const std::string_view to   = society.registry().nameOf(affectedOf(*ev));
    usize n = put(out, size, "Último: %.*s contra %.*s (x%u).", clip(what.size()), what.data(), clip(to.size()), to.data(), ev->count);
    if (last.witnessCount == 0u) {
        n += put(out + n, size - n, "%s", " Ninguém por perto.");
    }
    for (u8 i = 0; i < last.witnessCount && n + 1u < size; ++i) {
        const social::WitnessEntry& e  = last.witnesses[i];
        const std::string_view who     = society.registry().nameOf(e.who);
        const std::string_view outcome = social::witnessOutcomeName(e.outcome);
        n += put(out + n, size - n, " %.*s: %.*s.", clip(who.size()), who.data(), clip(outcome.size()), outcome.data());
    }
    return n;
}

std::string greeting(const VillageSociety& society, CharacterId who) {
    const social::SocialWorld& w = society.world();
    const CharacterId you        = society.player();
    const std::string_view name  = society.registry().nameOf(who);
    const f32 standing           = w.opinion(who, you);
    std::string line             = std::format("{}: ", name);

    // The law, for one of its authority.
    const identity::Character* self = society.registry().find(who);
    if (self != nullptr && self->inGroup(group::Guard)) {
        const social::LawStanding law = w.lawStanding(kVillageRegion, you);
        if (law.crimes > 0u) {
            line += std::format("Pela lei do vilarejo você responde por {} crime(s): {:.0f} de multa. ", law.crimes, law.fines);
        }
    }
    // The most recent thing it holds about the player, as it holds it; failing
    // that, the most recent story it has about anybody.
    const Knowledge* about   = nullptr;
    const Knowledge* story   = nullptr;
    const Knowledge* unknown = nullptr;
    for (const Knowledge& k : w.knowledge(who)) {
        bool mentionsYou = false;
        for (u8 i = 0; i < k.claimCount; ++i) {
            mentionsYou |= k.claims[i].actor == you;
        }
        if (mentionsYou) {
            about = &k;
        } else if (k.claimCount > 0u) {
            story = &k;
        } else if (k.sense == social::Sense::Felt) {
            unknown = &k;
        }
    }
    const Knowledge* told = about != nullptr ? about : story;
    if (told != nullptr) {
        const social::Event* ev   = w.event(told->event);
        const Verb verb           = verbOf(ev->kind);
        const CharacterId hurt    = affectedOf(*ev);
        const std::string_view to = society.registry().nameOf(hurt);
        const social::Claim* best = bestClaim(*told);
        const CharacterId named   = best != nullptr ? best->actor : kNoCharacter;
        const auto nameOf         = [&](CharacterId id) { return id == you ? std::string_view{"você"} : society.registry().nameOf(id); };
        CharacterId other         = kNoCharacter;
        for (u8 i = 0; i < told->claimCount; ++i) {
            if (told->claims[i].actor != named) {
                other = told->claims[i].actor;
            }
        }
        switch (told->belief) {
            case Belief::Confirmed:
                line += hurt == who && named == you ? std::format("Você me {}. Eu vi.", verb.toMe)
                                                    : std::format("Eu vi {} {} {}{}.", nameOf(named), verb.infinitive, verb.preposition, to);
                break;
            case Belief::Believed:
                line += std::format("Dizem que {} {} {}{}.", nameOf(named), verb.past, verb.preposition, to);
                break;
            case Belief::Contested:
                line += std::format("Uns dizem que foi {}, outros que foi {}, quem fez aquilo a {}. Não sei em quem acreditar.", nameOf(named),
                                    nameOf(other), to);
                break;
            case Belief::Unconfirmed:
                line += std::format("Ouvi um boato de que {} {} {}{}, mas não sei se é verdade.", nameOf(named), verb.past, verb.preposition, to);
                break;
            case Belief::Unknown:
                break;
        }
    } else if (unknown != nullptr) {
        line += "Alguém me atacou pelas costas. Não vi quem foi.";
    } else if (w.knowledge(who).empty()) {
        line += "Não sei nada de você.";
    } else {
        line += "Coisas acontecem por aqui. Nada que eu saiba de você.";
    }
    line += std::format("  [{} · opinião {:+.0f}]", attitudeWord(standing), standing);
    return line;
}

std::string describeTheftForBench(const VillageSociety& society, CharacterId owner) {
    const SocialRecordView& last = society.lastRecord();
    std::string seen;
    for (u8 i = 0; i < last.witnessCount; ++i) {
        if (last.witnesses[i].outcome == social::WitnessOutcome::Identified) {
            seen += seen.empty() ? "" : ", ";
            seen += society.registry().nameOf(last.witnesses[i].who);
        }
    }
    return std::format("pertence a {} — roubo{}", society.registry().nameOf(owner),
                       seen.empty() ? std::string(" (bancada: ninguém viu quem foi)") : std::format(" (bancada: visto por {})", seen));
}

std::string describeSociety(const VillageSociety& society) {
    const social::SocialWorld& w = society.world();
    std::string text             = std::format("Social: {} acontecimentos, {} pessoas", w.events().size(), society.people().size());
    const social::LawStanding law = w.lawStanding(kVillageRegion, society.player());
    if (law.crimes > 0u) {
        text += std::format(" · a guarda sabe de {} crime(s) seu(s), {:.0f} de multa", law.crimes, law.fines);
    }
    text += "\n";
    char buf[512];
    lastRecordLine(society, buf, sizeof(buf));
    text += buf;
    text += "\n";
    return text;
}

} // namespace agi::sandbox
