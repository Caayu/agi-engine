#include "agi/social/Social.hpp"

#include "agi/physics/PhysicsWorld.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace agi::social {
namespace {

using math::Vec3;

[[nodiscard]] bool finite(f32 v) noexcept { return std::isfinite(v); }
[[nodiscard]] bool finite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
[[nodiscard]] f32 noisyOr(f32 a, f32 b) noexcept { return 1.0f - (1.0f - a) * (1.0f - b); }

template <usize N>
[[nodiscard]] bool contains(const std::array<CharacterId, N>& list, u8 count, CharacterId id) noexcept {
    for (u8 i = 0; i < count; ++i) {
        if (list[i] == id) {
            return true;
        }
    }
    return false;
}
// Adds `id` if it is not there and there is room. True if added.
template <usize N>
bool addUnique(std::array<CharacterId, N>& list, u8& count, CharacterId id) noexcept {
    if (id == kNoCharacter || contains(list, count, id) || count >= N) {
        return false;
    }
    list[count++] = id;
    return true;
}

// ---- Bytes ------------------------------------------------------------------------
struct Writer {
    std::vector<u8>& out;
    template <class T>
    void put(T value) {
        u8 bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        out.insert(out.end(), bytes, bytes + sizeof(T));
    }
};
struct Reader {
    std::span<const u8> data;
    usize               at{0};
    bool                ok{true};
    template <class T>
    T get() {
        T value{};
        if (at + sizeof(T) > data.size()) {
            ok = false;
            return value;
        }
        std::memcpy(&value, data.data() + at, sizeof(T));
        at += sizeof(T);
        return value;
    }
};
[[nodiscard]] u64 fnv(std::span<const u8> bytes) noexcept {
    u64 hash = 14695981039346656037ull;
    for (const u8 b : bytes) {
        hash ^= b;
        hash *= 1099511628211ull;
    }
    return hash;
}

} // namespace

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------
std::string_view recordStatusName(RecordStatus s) noexcept {
    switch (s) {
        case RecordStatus::Recorded: return "registrado";
        case RecordStatus::Merged: return "somado ao anterior";
        case RecordStatus::Duplicate: return "duplicado";
        case RecordStatus::InvalidKind: return "tipo inválido";
        case RecordStatus::InvalidActor: return "autor inválido";
        case RecordStatus::InvalidSubject: return "alvo inválido";
        case RecordStatus::InvalidValue: return "valor inválido";
        case RecordStatus::Full: return "registro cheio";
    }
    return "?";
}
std::string_view senseName(Sense s) noexcept {
    switch (s) {
        case Sense::Seen: return "viu";
        case Sense::Felt: return "sofreu";
        case Sense::Heard: return "ouviu";
        case Sense::Done: return "fez";
        case Sense::Told: return "soube por outros";
    }
    return "?";
}
std::string_view beliefName(Belief b) noexcept {
    switch (b) {
        case Belief::Confirmed: return "confirmado";
        case Belief::Believed: return "acredita";
        case Belief::Contested: return "versões em conflito";
        case Belief::Unconfirmed: return "não confirmado";
        case Belief::Unknown: return "autor desconhecido";
    }
    return "?";
}
std::string_view witnessOutcomeName(WitnessOutcome o) noexcept {
    switch (o) {
        case WitnessOutcome::Identified: return "viu e reconheceu";
        case WitnessOutcome::SawUnidentified: return "viu, sem reconhecer";
        case WitnessOutcome::Felt: return "sofreu, sem ver quem";
        case WitnessOutcome::Heard: return "ouviu";
        case WitnessOutcome::OutOfRange: return "longe demais";
        case WitnessOutcome::OutOfView: return "olhava para outro lado";
        case WitnessOutcome::Occluded: return "vista bloqueada";
        case WitnessOutcome::Inactive: return "fora do mundo";
    }
    return "?";
}
std::string_view tellStatusName(TellStatus s) noexcept {
    switch (s) {
        case TellStatus::Told: return "contado";
        case TellStatus::Reinforced: return "reforçado";
        case TellStatus::Echo: return "eco da mesma fonte";
        case TellStatus::Duplicate: return "já contado por este";
        case TellStatus::Circular: return "voltaria à origem";
        case TellStatus::TooWeak: return "fraco demais";
        case TellStatus::TooFar: return "longe demais da fonte";
        case TellStatus::NotKnown: return "quem conta não sabe";
        case TellStatus::UnknownEvent: return "acontecimento inexistente";
        case TellStatus::InvalidSpeaker: return "quem conta não pode";
        case TellStatus::InvalidListener: return "quem ouve não pode";
        case TellStatus::Full: return "memória cheia";
    }
    return "?";
}
std::string_view verdictName(Verdict v) noexcept {
    switch (v) {
        case Verdict::Lawful: return "lícito";
        case Verdict::Offence: return "infração";
        case Verdict::Crime: return "crime";
    }
    return "?";
}
std::string_view restoreStatusName(RestoreStatus s) noexcept {
    switch (s) {
        case RestoreStatus::Ok: return "ok";
        case RestoreStatus::TooShort: return "curto demais";
        case RestoreStatus::BadMagic: return "não é um save social";
        case RestoreStatus::BadVersion: return "versão desconhecida";
        case RestoreStatus::BadChecksum: return "soma de verificação errada";
        case RestoreStatus::BadLayout: return "estrutura inválida";
        case RestoreStatus::UnknownCharacter: return "personagem desconhecido";
        case RestoreStatus::UnknownKind: return "tipo de acontecimento desconhecido";
        case RestoreStatus::UnknownEvent: return "conhecimento de acontecimento inexistente";
        case RestoreStatus::Duplicate: return "identidade repetida ou fora de ordem";
        case RestoreStatus::InvalidValue: return "valor inválido";
    }
    return "?";
}

// ---------------------------------------------------------------------------
// Content
// ---------------------------------------------------------------------------
SocialWorld::SocialWorld(identity::Registry& registry, const SocialConfig& config) : m_registry(&registry), m_config(config) {
    const auto builtin = [&](KindId id, const char* name, MoralImpact impact, f32 visibility, f32 loudness, f32 merge, bool violent,
                             bool subject) {
        KindDef d{};
        d.id           = id;
        d.name         = name;
        d.impact       = impact;
        d.visibility   = visibility;
        d.loudness     = loudness;
        d.mergeWindow  = merge;
        d.violent      = violent;
        d.needsSubject = subject;
        defineKind(d);
    };
    builtin(kAssault, "agressão", {-1.0f, 0.0f, 0.0f}, 1.0f, 15.0f, 10.0f, true, true);
    builtin(kKill, "morte", {-3.0f, 0.0f, 0.0f}, 1.0f, 20.0f, 0.0f, true, true);
    builtin(kTheft, "roubo", {0.0f, -1.0f, 0.0f}, 0.7f, 0.0f, 0.0f, false, false);
    builtin(kHelp, "ajuda", {0.0f, 0.0f, 1.0f}, 1.0f, 0.0f, 30.0f, false, true);
    builtin(kProtection, "proteção", {0.0f, 0.0f, 1.5f}, 1.0f, 0.0f, 30.0f, false, true);
    builtin(kPropertyDamage, "dano à propriedade", {0.0f, -0.6f, 0.0f}, 1.0f, 12.0f, 15.0f, false, false);
    builtin(kPropertyReturn, "devolução", {0.0f, 0.8f, 0.0f}, 1.0f, 0.0f, 0.0f, false, false);
    m_witnesses.reserve(32);
    m_scratch.reserve(64);
    m_candidates.reserve(32);
}

bool SocialWorld::defineKind(const KindDef& def) {
    if (def.id == kNoKind || def.id >= kMaxKinds || m_kinds[def.id].id != kNoKind || def.name.empty() || !finite(def.impact.harm) ||
        !finite(def.impact.property) || !finite(def.impact.care) || !finite(def.visibility) || def.visibility < 0.0f ||
        !finite(def.loudness) || def.loudness < 0.0f || !finite(def.mergeWindow) || def.mergeWindow < 0.0f) {
        return false;
    }
    m_kinds[def.id] = def;
    return true;
}

const KindDef* SocialWorld::kind(KindId id) const noexcept {
    return id != kNoKind && id < kMaxKinds && m_kinds[id].id == id ? &m_kinds[id] : nullptr;
}

bool SocialWorld::defineJurisdiction(Jurisdiction j) {
    if (j.region == kNoRegion || jurisdiction(j.region) != nullptr) {
        return false;
    }
    for (const LawRule& r : j.rules) {
        if (kind(r.kind) == nullptr || !finite(r.fine) || r.fine < 0.0f || !finite(r.severity) || r.severity < 0.0f) {
            return false;
        }
    }
    const auto at = std::lower_bound(m_jurisdictions.begin(), m_jurisdictions.end(), j.region,
                                     [](const Jurisdiction& a, RegionId r) noexcept { return a.region < r; });
    m_jurisdictions.insert(at, std::move(j));
    return true;
}

const Jurisdiction* SocialWorld::jurisdiction(RegionId region) const noexcept {
    const auto at = std::lower_bound(m_jurisdictions.begin(), m_jurisdictions.end(), region,
                                     [](const Jurisdiction& a, RegionId r) noexcept { return a.region < r; });
    return at != m_jurisdictions.end() && at->region == region && region != kNoRegion ? &*at : nullptr;
}

bool SocialWorld::setGroupRegard(GroupId a, GroupId b, f32 regard) {
    if (a == kNoGroup || b == kNoGroup || a == b || !finite(regard) || m_registry->group(a) == nullptr || m_registry->group(b) == nullptr) {
        return false;
    }
    if (a > b) {
        std::swap(a, b);
    }
    regard = std::clamp(regard, -1.0f, 1.0f);
    for (Regard& r : m_regards) {
        if (r.a == a && r.b == b) {
            r.value = regard;
            return true;
        }
    }
    m_regards.push_back({a, b, regard});
    return true;
}

f32 SocialWorld::groupRegard(GroupId a, GroupId b) const noexcept {
    if (a > b) {
        std::swap(a, b);
    }
    for (const Regard& r : m_regards) {
        if (r.a == a && r.b == b) {
            return r.value;
        }
    }
    return 0.0f;
}

// ---------------------------------------------------------------------------
// Minds
// ---------------------------------------------------------------------------
SocialWorld::Mind* SocialWorld::mindMut(CharacterId id) noexcept { return const_cast<Mind*>(static_cast<const SocialWorld*>(this)->mind(id)); }

const SocialWorld::Mind* SocialWorld::mind(CharacterId id) const noexcept {
    const auto at = std::lower_bound(m_minds.begin(), m_minds.end(), id, [](const Mind& m, CharacterId v) noexcept { return m.id < v; });
    return at != m_minds.end() && at->id == id && id != kNoCharacter ? &*at : nullptr;
}

namespace {
[[nodiscard]] bool validPerception(Perception& p) noexcept {
    if (!finite(p.eye) || !finite(p.forward) || !finite(p.sightRange) || p.sightRange < 0.0f || !finite(p.fovCos) ||
        !finite(p.identifyRange) || p.identifyRange < 0.0f || !finite(p.hearing) || p.hearing < 0.0f) {
        return false;
    }
    p.fovCos  = std::clamp(p.fovCos, -1.0f, 1.0f);
    p.forward = p.forward.lengthSquared() > 1.0e-8f ? p.forward.normalized() : Vec3{0.0f, 0.0f, 1.0f};
    return true;
}
} // namespace

bool SocialWorld::addMind(const MindDesc& desc) {
    const identity::Character* c = m_registry->find(desc.id);
    Perception p                 = desc.perception;
    if (c == nullptr || c->state == identity::LifeState::Removed || mind(desc.id) != nullptr || !validPerception(p)) {
        return false;
    }
    Mind m{};
    m.id         = desc.id;
    m.values     = desc.values;
    m.perception = p;
    const auto at = std::lower_bound(m_minds.begin(), m_minds.end(), desc.id, [](const Mind& a, CharacterId v) noexcept { return a.id < v; });
    m_minds.insert(at, std::move(m));
    reindexBodies();
    return true;
}

bool SocialWorld::setPerception(CharacterId id, const Perception& perception) {
    Mind* m      = mindMut(id);
    Perception p = perception;
    if (m == nullptr || !validPerception(p)) {
        return false;
    }
    const bool bodyChanged = m->perception.body != p.body;
    m->perception          = p;
    if (bodyChanged) {
        reindexBodies();
    } else {
        m_maxSight   = 0.0f;
        m_maxHearing = 0.0f;
        for (const Mind& other : m_minds) {
            m_maxSight   = std::max(m_maxSight, other.perception.sightRange);
            m_maxHearing = std::max(m_maxHearing, other.perception.hearing);
        }
    }
    return true;
}

void SocialWorld::reindexBodies() {
    m_bodies.clear();
    m_maxSight   = 0.0f;
    m_maxHearing = 0.0f;
    for (usize i = 0; i < m_minds.size(); ++i) {
        const Perception& p = m_minds[i].perception;
        m_maxSight          = std::max(m_maxSight, p.sightRange);
        m_maxHearing        = std::max(m_maxHearing, p.hearing);
        if (!p.body.isNull()) {
            m_bodies.push_back({p.body.bits(), static_cast<u32>(i)});
        }
    }
    std::sort(m_bodies.begin(), m_bodies.end(), [](const BodyIndex& a, const BodyIndex& b) noexcept { return a.body < b.body; });
}

const Perception* SocialWorld::perception(CharacterId id) const noexcept {
    const Mind* m = mind(id);
    return m != nullptr ? &m->perception : nullptr;
}

const Values* SocialWorld::values(CharacterId id) const noexcept {
    const Mind* m = mind(id);
    return m != nullptr ? &m->values : nullptr;
}

bool SocialWorld::decease(CharacterId id) {
    const identity::Character* c = m_registry->find(id);
    return c != nullptr && c->state != identity::LifeState::Removed && m_registry->setState(id, identity::LifeState::Deceased);
}

bool SocialWorld::revive(CharacterId id) {
    const identity::Character* c = m_registry->find(id);
    return c != nullptr && c->state == identity::LifeState::Deceased && m_registry->setState(id, identity::LifeState::Active);
}

bool SocialWorld::retire(CharacterId id) {
    if (!m_registry->setState(id, identity::LifeState::Removed)) {
        return false;
    }
    if (Mind* m = mindMut(id)) {
        m->knowledge.clear();
        m->opinions.clear();
        m->perception.body = {};
        reindexBodies();
    }
    for (Property& p : m_property) {
        if (p.takenBy == id) {
            p.takenBy = kNoCharacter; // whatever it held is nobody's taking any more
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
const Event* SocialWorld::event(EventId id) const noexcept {
    const auto at = std::lower_bound(m_events.begin(), m_events.end(), id, [](const Event& e, EventId v) noexcept { return e.id < v; });
    return at != m_events.end() && at->id == id && id != kNoEvent ? &*at : nullptr;
}

Event* SocialWorld::eventMut(EventId id) noexcept { return const_cast<Event*>(static_cast<const SocialWorld*>(this)->event(id)); }

void SocialWorld::findCircumstances(const EventDesc& desc, u8& circumstances, CharacterId& protectedOne) const noexcept {
    // The most recent violent acts first, as far back as provocation counts.
    // Bounded: a provocation is something recent, and the record is in order of creation.
    constexpr usize kLookBack = 256;
    usize looked              = 0;
    for (auto it = m_events.rbegin(); it != m_events.rend() && looked < kLookBack; ++it, ++looked) {
        const Event& ev = *it;
        const KindDef* kd = kind(ev.kind);
        if (kd == nullptr || !kd->violent || ev.actor != desc.subject || m_now - ev.lastTime > m_config.provocationWindow) {
            continue;
        }
        if (ev.subject == desc.actor) {
            circumstances |= kCircSelfDefence;
        } else if (ev.subject != kNoCharacter && (circumstances & kCircDefenceOfOther) == 0u) {
            circumstances |= kCircDefenceOfOther;
            protectedOne = ev.subject;
        }
    }
}

RecordResult SocialWorld::record(const EventDesc& desc) {
    RecordResult result{};
    m_witnesses.clear();
    const KindDef* kd = kind(desc.kind);
    if (kd == nullptr) {
        result.status = RecordStatus::InvalidKind;
        return result;
    }
    if (!finite(desc.position) || !finite(desc.actorPoint) || !finite(desc.magnitude) || desc.magnitude < 0.0f || !finite(desc.concealment) ||
        desc.concealment < 0.0f || desc.concealment >= 1.0f) {
        result.status = RecordStatus::InvalidValue;
        return result;
    }
    if (!m_registry->isActive(desc.actor)) {
        result.status = RecordStatus::InvalidActor;
        return result;
    }
    const auto present = [&](CharacterId id) {
        const identity::Character* c = m_registry->find(id);
        return c != nullptr && c->state != identity::LifeState::Removed;
    };
    if ((kd->needsSubject && desc.subject == kNoCharacter) || desc.subject == desc.actor ||
        (desc.subject != kNoCharacter && !present(desc.subject)) || (desc.owner != kNoCharacter && !present(desc.owner))) {
        result.status = RecordStatus::InvalidSubject;
        return result;
    }
    // The same act, told twice, is one act.
    if (desc.key != 0u) {
        const auto at = std::lower_bound(m_keys.begin(), m_keys.end(), desc.key, [](const KeyIndex& k, u64 v) noexcept { return k.key < v; });
        if (at != m_keys.end() && at->key == desc.key) {
            result.status = RecordStatus::Duplicate;
            result.event  = at->event;
            return result;
        }
    }
    Property* prop = nullptr;
    if (desc.object != 0u) {
        const auto at = std::lower_bound(m_property.begin(), m_property.end(), desc.object,
                                         [](const Property& p, u64 v) noexcept { return p.object < v; });
        prop = at != m_property.end() && at->object == desc.object ? &*at : nullptr;
    }
    if (desc.kind == kTheft && prop != nullptr && prop->takenBy == desc.actor) {
        result.status = RecordStatus::Duplicate; // dropped and picked up again by the one who took it: still the same theft
        result.event  = prop->theft;
        return result;
    }
    // One more occurrence of the same act, inside its window: the same event.
    if (kd->mergeWindow > 0.0f) {
        constexpr usize kLookBack = 64;
        usize looked              = 0;
        for (auto it = m_events.rbegin(); it != m_events.rend() && looked < kLookBack; ++it, ++looked) {
            Event& ev = *it;
            if (ev.kind == desc.kind && ev.actor == desc.actor && ev.subject == desc.subject && ev.owner == desc.owner &&
                ev.object == desc.object && m_now - ev.lastTime <= kd->mergeWindow) {
                ev.count += 1u;
                ev.magnitude += desc.magnitude;
                ev.lastTime          = m_now;
                result.status        = RecordStatus::Merged;
                result.event         = ev.id;
                result.circumstances = ev.circumstances;
                result.protectedOne  = ev.protectedOne;
                perceive(ev, desc, result); // whoever turned round in the meantime sees it now
                return result;
            }
        }
    }
    if (m_events.size() >= m_config.maxEvents) {
        ++m_stats.refusedFull;
        result.status = RecordStatus::Full;
        return result;
    }
    Event ev{};
    ev.id            = m_nextEvent++;
    ev.kind          = desc.kind;
    ev.circumstances = static_cast<u8>(desc.circumstances & kCircSanctioned);
    ev.region        = desc.region;
    ev.actor         = desc.actor;
    ev.subject       = desc.subject;
    ev.owner         = desc.owner != kNoCharacter ? desc.owner : (prop != nullptr ? prop->owner : kNoCharacter);
    ev.object        = desc.object;
    ev.key           = desc.key;
    ev.position      = desc.position;
    ev.time          = m_now;
    ev.lastTime      = m_now;
    ev.magnitude     = desc.magnitude;
    if (kd->violent) {
        findCircumstances(desc, ev.circumstances, ev.protectedOne);
    }
    if (prop != nullptr && desc.kind == kTheft) {
        prop->takenBy = desc.actor;
        prop->theft   = ev.id;
    } else if (prop != nullptr && desc.kind == kPropertyReturn) {
        ev.related    = prop->theft;
        prop->takenBy = kNoCharacter;
        prop->theft   = kNoEvent;
    }
    m_events.push_back(ev);
    if (desc.key != 0u) {
        const auto at = std::lower_bound(m_keys.begin(), m_keys.end(), desc.key, [](const KeyIndex& k, u64 v) noexcept { return k.key < v; });
        m_keys.insert(at, {desc.key, ev.id});
    }
    result.status        = RecordStatus::Recorded;
    result.event         = ev.id;
    result.circumstances = ev.circumstances;
    result.protectedOne  = ev.protectedOne;
    perceive(m_events.back(), desc, result);
    return result;
}

bool SocialWorld::lineOfSight(const Vec3& from, const Vec3& to, BodyHandle self, std::span<const BodyHandle> involved) const noexcept {
    if (m_physics == nullptr) {
        return true;
    }
    const Vec3 d    = to - from;
    const f32  dist = d.length();
    if (dist < 1.0e-3f) {
        return true;
    }
    QueryFilter filter{};
    filter.ignoreBody     = self;
    const RaycastHit hit = m_physics->raycast(from, d / dist, dist, filter);
    if (!hit.hit || hit.distance >= dist - m_config.sightTolerance) {
        return true;
    }
    for (const BodyHandle b : involved) {
        if (b == hit.body) {
            return true; // what it hit is part of the act itself
        }
    }
    return false;
}

void SocialWorld::perceive(const Event& evIn, const EventDesc& desc, RecordResult& result) {
    const Event ev    = evIn; // a copy: nothing below touches the record, and the reference stays out of the loops
    const KindDef* kd = kind(ev.kind);
    m_witnesses.clear();
    m_candidates.clear();
    // The actor knows what it did, if it is a mind.
    if (Mind* self = mindMut(ev.actor)) {
        learnFirstHand(*self, ev, Sense::Done, 1.0f, ev.actor);
    }
    // Candidates: minds whose body is near enough to have noticed, from one
    // spatial query, and the subject, who feels it wherever its body is.
    if (m_physics != nullptr && !m_bodies.empty()) {
        const f32 radius = std::max(m_maxSight * kd->visibility, m_maxHearing * kd->loudness);
        if (radius > 0.0f) {
            m_physics->overlapSphere(desc.position, radius, m_scratch);
            for (const BodyHandle b : m_scratch) {
                const auto at = std::lower_bound(m_bodies.begin(), m_bodies.end(), b.bits(),
                                                 [](const BodyIndex& e, u64 v) noexcept { return e.body < v; });
                if (at != m_bodies.end() && at->body == b.bits()) {
                    m_candidates.push_back(at->mind);
                }
            }
        }
    }
    if (ev.subject != kNoCharacter) {
        const auto at = std::lower_bound(m_minds.begin(), m_minds.end(), ev.subject,
                                         [](const Mind& m, CharacterId v) noexcept { return m.id < v; });
        if (at != m_minds.end() && at->id == ev.subject) {
            m_candidates.push_back(static_cast<u32>(at - m_minds.begin()));
        }
    }
    std::sort(m_candidates.begin(), m_candidates.end());
    m_candidates.erase(std::unique(m_candidates.begin(), m_candidates.end()), m_candidates.end());

    const auto inView = [](const Perception& p, const Vec3& to, f32 dist) {
        return dist < 0.75f || Vec3::dot(p.forward, to / dist) >= p.fovCos;
    };
    for (const u32 index : m_candidates) {
        Mind& m = m_minds[index];
        if (m.id == ev.actor) {
            continue;
        }
        WitnessEntry entry{};
        entry.who = m.id;
        if (!m_registry->isActive(m.id)) {
            entry.outcome = WitnessOutcome::Inactive;
            m_witnesses.push_back(entry);
            continue;
        }
        const Perception& p = m.perception;
        const Vec3 to       = desc.position - p.eye;
        const f32  dist     = to.length();
        entry.distance      = dist;
        const bool felt     = m.id == ev.subject;
        const bool inRange  = felt || dist <= p.sightRange * kd->visibility;
        const bool looking  = felt || inView(p, to, dist);
        const bool clear    = felt || (inRange && looking && lineOfSight(p.eye, desc.position, p.body, desc.involved));
        const bool seen     = inRange && looking && clear;
        bool identified     = false;
        if (seen) {
            const Vec3 ta = desc.actorPoint - p.eye;
            const f32  da = ta.length();
            identified    = da <= p.identifyRange * (1.0f - desc.concealment) && inView(p, ta, da) &&
                         lineOfSight(p.eye, desc.actorPoint, p.body, desc.involved);
        }
        bool learned = false;
        if (felt) {
            entry.outcome = identified ? WitnessOutcome::Identified : WitnessOutcome::Felt;
            learned       = learnFirstHand(m, ev, Sense::Felt, 1.0f, identified ? ev.actor : kNoCharacter);
        } else if (seen) {
            entry.outcome = identified ? WitnessOutcome::Identified : WitnessOutcome::SawUnidentified;
            learned       = learnFirstHand(m, ev, Sense::Seen, 1.0f, identified ? ev.actor : kNoCharacter);
        } else if (p.hearing > 0.0f && dist <= kd->loudness * p.hearing) {
            entry.outcome = WitnessOutcome::Heard; // a sound carries no face (prepared: no acoustics, no occlusion)
            learned       = learnFirstHand(m, ev, Sense::Heard, m_config.heardConfidence, kNoCharacter);
        } else {
            entry.outcome = !inRange ? WitnessOutcome::OutOfRange : !looking ? WitnessOutcome::OutOfView : WitnessOutcome::Occluded;
            if (entry.outcome == WitnessOutcome::Occluded) {
                ++result.occluded;
            }
        }
        if (learned) {
            ++result.learned;
        }
        m_witnesses.push_back(entry);
    }
}

// ---------------------------------------------------------------------------
// Knowledge
// ---------------------------------------------------------------------------
Knowledge* SocialWorld::knowledgeMut(Mind& m, EventId event) noexcept {
    const auto at = std::lower_bound(m.knowledge.begin(), m.knowledge.end(), event,
                                     [](const Knowledge& k, EventId v) noexcept { return k.event < v; });
    return at != m.knowledge.end() && at->event == event ? &*at : nullptr;
}

namespace {
// How much a piece is worth keeping: certainty that it happened, plus who did it.
[[nodiscard]] f32 strengthOf(const Knowledge& k) noexcept {
    f32 best = 0.0f;
    for (u8 i = 0; i < k.claimCount; ++i) {
        best = std::max(best, k.claims[i].direct ? 2.0f : k.claims[i].support);
    }
    return k.happened + best + (k.hops == 0 ? 2.0f : 0.0f); // what one saw is not pushed out by hearsay
}
} // namespace

bool SocialWorld::makeRoom(Mind& m, f32 strength) {
    if (m.knowledge.size() < m_config.maxKnowledge) {
        return true;
    }
    usize weakest = m.knowledge.size();
    f32   lowest  = strength;
    for (usize i = 0; i < m.knowledge.size(); ++i) {
        const f32 s = strengthOf(m.knowledge[i]);
        if (s < lowest) {
            lowest  = s;
            weakest = i;
        }
    }
    if (weakest == m.knowledge.size()) {
        return false;
    }
    const CharacterId was = m.knowledge[weakest].contributedTo;
    m.knowledge.erase(m.knowledge.begin() + static_cast<std::ptrdiff_t>(weakest));
    ++m_stats.knowledgeEvicted;
    if (was != kNoCharacter) {
        refreshOpinion(m, was);
    }
    return true;
}

Knowledge& SocialWorld::insertKnowledge(Mind& m, EventId event) {
    const auto at = std::lower_bound(m.knowledge.begin(), m.knowledge.end(), event,
                                     [](const Knowledge& k, EventId v) noexcept { return k.event < v; });
    Knowledge k{};
    k.event       = event;
    k.learnedAt   = m_now;
    return *m.knowledge.insert(at, k);
}

bool SocialWorld::learnFirstHand(Mind& m, const Event& ev, Sense sense, f32 happened, CharacterId identified) {
    Knowledge* k      = knowledgeMut(m, ev.id);
    const bool isNew  = k == nullptr;
    if (isNew) {
        if (!makeRoom(m, happened + (identified != kNoCharacter ? 2.0f : 0.0f) + 2.0f)) {
            ++m_stats.knowledgeRefused;
            return false;
        }
        k        = &insertKnowledge(m, ev.id);
        k->sense = sense;
    } else if (k->hops > 0) {
        k->sense = sense; // it was told; now it has seen for itself
    }
    k->hops     = 0;
    k->happened = std::max(k->happened, happened);
    addUnique(k->origins, k->originCount, m.id);
    if (identified != kNoCharacter) {
        Claim* own = nullptr;
        for (u8 i = 0; i < k->claimCount; ++i) {
            if (k->claims[i].actor == identified) {
                own = &k->claims[i];
            }
        }
        if (own == nullptr) {
            if (k->claimCount < kMaxClaims) {
                own = &k->claims[k->claimCount++];
            } else {
                own = &k->claims[0];
                for (u8 i = 1; i < k->claimCount; ++i) {
                    if (!k->claims[i].direct && k->claims[i].support < own->support) {
                        own = &k->claims[i];
                    }
                }
                *own = {};
            }
            own->actor = identified;
        }
        own->support = 1.0f;
        own->direct  = true;
        addUnique(own->origins, own->originCount, m.id);
    }
    deriveBelief(m, *k);
    return isNew;
}

TellStatus SocialWorld::hear(Mind& listener, CharacterId speaker, const Event& ev, f32 happened, u8 hops,
                             std::span<const CharacterId> origins, CharacterId actor, f32 support,
                             std::span<const CharacterId> claimOrigins) {
    if (hops > m_config.maxHops) {
        return TellStatus::TooFar;
    }
    if (happened < m_config.minConfidence) {
        return TellStatus::TooWeak;
    }
    for (const CharacterId o : origins) {
        if (o == listener.id) {
            return TellStatus::Circular; // the story would only come back to where it started
        }
    }
    Knowledge* k = knowledgeMut(listener, ev.id);
    if (k != nullptr && contains(k->informants, k->informantCount, speaker)) {
        return TellStatus::Duplicate;
    }
    const bool told = actor != kNoCharacter && actor != listener.id && support >= m_config.minConfidence;
    if (k == nullptr) {
        if (!makeRoom(listener, happened + (told ? support : 0.0f))) {
            ++m_stats.knowledgeRefused;
            return TellStatus::Full;
        }
        k        = &insertKnowledge(listener, ev.id);
        k->sense = Sense::Told;
        k->hops  = hops;
        k->happened = happened;
        addUnique(k->informants, k->informantCount, speaker);
        for (const CharacterId o : origins) {
            addUnique(k->origins, k->originCount, o);
        }
        if (told) {
            Claim& c  = k->claims[k->claimCount++];
            c.actor   = actor;
            c.support = support;
            for (const CharacterId o : claimOrigins) {
                addUnique(c.origins, c.originCount, o);
            }
        }
        deriveBelief(listener, *k);
        return TellStatus::Told;
    }
    // It knew. What counts is a first-hand source it did not have: the same
    // source heard through another mouth is an echo.
    addUnique(k->informants, k->informantCount, speaker);
    bool changed = false;
    bool fresh   = false;
    for (const CharacterId o : origins) {
        fresh |= o != kNoCharacter && !contains(k->origins, k->originCount, o) && k->originCount < kMaxSources;
    }
    if (fresh) {
        k->happened = noisyOr(k->happened, happened);
        for (const CharacterId o : origins) {
            addUnique(k->origins, k->originCount, o);
        }
        changed = true;
    }
    k->hops = std::min(k->hops, hops);
    if (told) {
        Claim* c = nullptr;
        for (u8 i = 0; i < k->claimCount; ++i) {
            if (k->claims[i].actor == actor) {
                c = &k->claims[i];
            }
        }
        if (c != nullptr) {
            bool freshClaim = false;
            for (const CharacterId o : claimOrigins) {
                freshClaim |= o != kNoCharacter && !contains(c->origins, c->originCount, o) && c->originCount < kMaxSources;
            }
            if (freshClaim && !c->direct) {
                c->support = noisyOr(c->support, support);
                for (const CharacterId o : claimOrigins) {
                    addUnique(c->origins, c->originCount, o);
                }
                changed = true;
            }
        } else {
            Claim* slot = nullptr;
            if (k->claimCount < kMaxClaims) {
                slot = &k->claims[k->claimCount++];
            } else {
                for (u8 i = 0; i < k->claimCount; ++i) {
                    if (!k->claims[i].direct && k->claims[i].support < support && (slot == nullptr || k->claims[i].support < slot->support)) {
                        slot = &k->claims[i];
                    }
                }
            }
            if (slot != nullptr) {
                *slot         = {};
                slot->actor   = actor;
                slot->support = support;
                for (const CharacterId o : claimOrigins) {
                    addUnique(slot->origins, slot->originCount, o);
                }
                changed = true;
            }
        }
    }
    if (changed) {
        deriveBelief(listener, *k);
        return TellStatus::Reinforced;
    }
    return TellStatus::Echo;
}

void SocialWorld::deriveBelief(Mind& m, Knowledge& k) {
    const Claim* best   = nullptr;
    const Claim* second = nullptr;
    for (u8 i = 0; i < k.claimCount; ++i) {
        const Claim& c = k.claims[i];
        const auto better = [&](const Claim* other) {
            return other == nullptr || c.direct > other->direct || (c.direct == other->direct && c.support > other->support) ||
                   (c.direct == other->direct && c.support == other->support && c.actor < other->actor);
        };
        if (better(best)) {
            second = best;
            best   = &c;
        } else if (better(second)) {
            second = &c;
        }
    }
    const f32 rival = second != nullptr ? second->support : 0.0f;
    f32 weight      = 0.0f;
    if (best == nullptr) {
        k.belief = Belief::Unknown;
    } else if (best->direct) {
        k.belief = Belief::Confirmed;
        weight   = 1.0f;
    } else if (best->support >= m_config.believeThreshold && best->support - rival >= m_config.contestMargin) {
        k.belief = Belief::Believed;
        weight   = best->support;
    } else if (rival >= m_config.contestFloor && best->support - rival < m_config.contestMargin) {
        k.belief = Belief::Contested;
    } else {
        k.belief = Belief::Unconfirmed;
    }
    k.believed = weight > 0.0f ? best->actor : kNoCharacter;

    f32 contribution   = 0.0f;
    CharacterId target = kNoCharacter;
    if (k.believed != kNoCharacter && k.believed != m.id) {
        if (const Event* ev = event(k.event)) {
            contribution = valuation(m, *ev) * weight;
            target       = k.believed;
        }
    }
    if (target == k.contributedTo && contribution == k.contribution) {
        return;
    }
    const CharacterId was = k.contributedTo;
    k.contribution        = contribution;
    k.contributedTo       = target;
    if (was != kNoCharacter && was != target) {
        refreshOpinion(m, was);
    }
    if (target != kNoCharacter && !refreshOpinion(m, target)) {
        k.contribution  = 0.0f; // no room for another opinion: this one stays unapplied, and counted
        k.contributedTo = kNoCharacter;
        ++m_stats.opinionsRefused;
    }
}

f32 SocialWorld::regardFor(const Mind& m, CharacterId other) const noexcept {
    f32 regard = std::clamp(opinion(m.id, other) / 100.0f, -1.0f, 1.0f);
    const identity::Character* a = m_registry->find(m.id);
    const identity::Character* b = m_registry->find(other);
    if (a != nullptr && b != nullptr) {
        for (const GroupId ga : a->groups) {
            for (const GroupId gb : b->groups) {
                if (ga == kNoGroup || gb == kNoGroup) {
                    continue;
                }
                regard += ga == gb ? 0.5f * m.values.loyalty : groupRegard(ga, gb);
            }
        }
    }
    return std::clamp(regard, -1.0f, 1.0f);
}

f32 SocialWorld::valuation(const Mind& m, const Event& ev) const noexcept {
    const KindDef* kd = kind(ev.kind);
    if (kd == nullptr) {
        return 0.0f;
    }
    f32 harmFactor = 1.0f;
    if ((ev.circumstances & kCircSelfDefence) != 0u) {
        harmFactor = m_config.selfDefenceFactor;
    } else if ((ev.circumstances & kCircDefenceOfOther) != 0u) {
        harmFactor = m_config.defenceOfOtherFactor;
    }
    if ((ev.circumstances & kCircSanctioned) != 0u) {
        harmFactor = std::min(harmFactor, m_config.sanctionedFactor);
    }
    // Who it was done to, and what that one is to this mind: a wrong done to
    // somebody it despises may please it.
    const CharacterId affected = ev.subject != kNoCharacter ? ev.subject : ev.owner;
    f32 sympathy               = 1.0f;
    if (affected == m.id) {
        sympathy = m_config.selfFactor;
    } else if (affected != kNoCharacter) {
        // Regard in [-1, 1] becomes sympathy in [-1, 2]: indifference is 1,
        // affection doubles the weight, contempt turns a wrong into a pleasure.
        const f32 regard = regardFor(m, affected);
        sympathy         = regard >= 0.0f ? 1.0f + regard : 1.0f + 2.0f * regard;
    }
    const Values& v  = m.values;
    const f32 moral  = (v.harm * kd->impact.harm * harmFactor + v.property * kd->impact.property + v.care * kd->impact.care) * sympathy;
    const Judgement j = judge(ev);
    const f32 legal  = j.verdict == Verdict::Lawful ? 0.0f : -v.law * j.severity * (j.verdict == Verdict::Offence ? 0.5f : 1.0f);
    return m_config.deedScale * moral + m_config.lawScale * legal;
}

bool SocialWorld::refreshOpinion(Mind& m, CharacterId about) {
    // The standing is always the sum of the contributions in knowledge order:
    // the same state gives the same number however it was reached (and a
    // restore rebuilds exactly the number that was saved).
    f32 standing = 0.0f;
    u16 deeds    = 0;
    for (const Knowledge& k : m.knowledge) {
        if (k.contributedTo == about) {
            standing += k.contribution;
            ++deeds;
        }
    }
    const auto at = std::lower_bound(m.opinions.begin(), m.opinions.end(), about,
                                     [](const Opinion& o, CharacterId v) noexcept { return o.about < v; });
    const bool found = at != m.opinions.end() && at->about == about;
    if (deeds == 0u) {
        if (found) {
            m.opinions.erase(at);
        }
        return true;
    }
    if (found) {
        at->standing = standing;
        at->deeds    = deeds;
        return true;
    }
    if (m.opinions.size() >= m_config.maxOpinions) {
        return false;
    }
    m.opinions.insert(at, {about, standing, deeds});
    return true;
}

void SocialWorld::rebuildOpinions(Mind& m) {
    m.opinions.clear();
    for (const Knowledge& k : m.knowledge) {
        if (k.contributedTo != kNoCharacter) {
            refreshOpinion(m, k.contributedTo);
        }
    }
}

std::span<const Knowledge> SocialWorld::knowledge(CharacterId id) const noexcept {
    const Mind* m = mind(id);
    return m != nullptr ? std::span<const Knowledge>{m->knowledge} : std::span<const Knowledge>{};
}

const Knowledge* SocialWorld::knows(CharacterId id, EventId event) const noexcept {
    const Mind* m = mind(id);
    if (m == nullptr) {
        return nullptr;
    }
    const auto at = std::lower_bound(m->knowledge.begin(), m->knowledge.end(), event,
                                     [](const Knowledge& k, EventId v) noexcept { return k.event < v; });
    return at != m->knowledge.end() && at->event == event ? &*at : nullptr;
}

std::span<const Opinion> SocialWorld::opinions(CharacterId id) const noexcept {
    const Mind* m = mind(id);
    return m != nullptr ? std::span<const Opinion>{m->opinions} : std::span<const Opinion>{};
}

f32 SocialWorld::opinion(CharacterId of, CharacterId about) const noexcept {
    const Mind* m = mind(of);
    if (m == nullptr) {
        return 0.0f;
    }
    const auto at = std::lower_bound(m->opinions.begin(), m->opinions.end(), about,
                                     [](const Opinion& o, CharacterId v) noexcept { return o.about < v; });
    return at != m->opinions.end() && at->about == about ? at->standing : 0.0f;
}

f32 SocialWorld::trust(CharacterId listener, CharacterId speaker) const noexcept {
    const Mind* m = mind(listener);
    if (m == nullptr) {
        return m_config.trustMin;
    }
    return std::clamp(m_config.trustBase + m_config.trustSpread * regardFor(*m, speaker), m_config.trustMin, 1.0f);
}

GroupStanding SocialWorld::groupStanding(GroupId group, CharacterId about) const noexcept {
    GroupStanding s{};
    f32 sum = 0.0f;
    for (const Mind& m : m_minds) {
        const identity::Character* c = m_registry->find(m.id);
        if (c == nullptr || !c->active() || !c->inGroup(group) || m.id == about) {
            continue;
        }
        ++s.members;
        const auto at = std::lower_bound(m.opinions.begin(), m.opinions.end(), about,
                                         [](const Opinion& o, CharacterId v) noexcept { return o.about < v; });
        if (at != m.opinions.end() && at->about == about) {
            ++s.aware;
            sum += at->standing;
        }
    }
    s.mean = s.aware > 0u ? sum / static_cast<f32>(s.aware) : 0.0f;
    return s;
}

// ---------------------------------------------------------------------------
// Rumours
// ---------------------------------------------------------------------------
TellStatus SocialWorld::tell(CharacterId speaker, CharacterId listener, EventId eventId) {
    const Mind* s = mind(speaker);
    if (s == nullptr || !m_registry->isActive(speaker)) {
        return TellStatus::InvalidSpeaker;
    }
    Mind* l = mindMut(listener);
    if (l == nullptr || listener == speaker || !m_registry->isActive(listener)) {
        return TellStatus::InvalidListener;
    }
    const Event* ev = event(eventId);
    if (ev == nullptr) {
        return TellStatus::UnknownEvent;
    }
    const Knowledge* k = knows(speaker, eventId);
    if (k == nullptr) {
        return TellStatus::NotKnown;
    }
    const Knowledge said = *k; // the listener's vector may move; the speaker's does not, but copy what is told
    const f32 factor     = trust(listener, speaker) * m_config.hopDecay;
    const Claim* best    = nullptr;
    for (u8 i = 0; i < said.claimCount; ++i) {
        const Claim& c = said.claims[i];
        if (best == nullptr || c.direct > best->direct || (c.direct == best->direct && c.support > best->support) ||
            (c.direct == best->direct && c.support == best->support && c.actor < best->actor)) {
            best = &c;
        }
    }
    const CharacterId actor = best != nullptr ? best->actor : kNoCharacter;
    const f32 support       = best != nullptr ? best->support * factor : 0.0f;
    const std::span<const CharacterId> claimOrigins =
        best != nullptr ? std::span<const CharacterId>{best->origins.data(), best->originCount} : std::span<const CharacterId>{};
    return hear(*l, speaker, *ev, said.happened * factor, static_cast<u8>(said.hops + 1u),
                std::span<const CharacterId>{said.origins.data(), said.originCount}, actor, support, claimOrigins);
}

ShareResult SocialWorld::share(CharacterId speaker, CharacterId listener, u32 limit) {
    ShareResult r{};
    const Mind* s = mind(speaker);
    if (s == nullptr) {
        return r;
    }
    // In event order: the same two minds talking give the same result. The
    // speaker's vector does not change while it speaks (only the listener learns).
    for (usize i = 0; i < s->knowledge.size() && static_cast<u32>(r.told + r.reinforced) < limit; ++i) {
        switch (tell(speaker, listener, s->knowledge[i].event)) {
            case TellStatus::Told: ++r.told; break;
            case TellStatus::Reinforced: ++r.reinforced; break;
            case TellStatus::Echo:
            case TellStatus::Duplicate:
            case TellStatus::Circular: ++r.unchanged; break;
            case TellStatus::TooWeak:
            case TellStatus::TooFar:
            case TellStatus::Full: ++r.refused; break;
            case TellStatus::NotKnown:
            case TellStatus::UnknownEvent:
            case TellStatus::InvalidSpeaker:
            case TellStatus::InvalidListener: return r;
        }
    }
    return r;
}

TellStatus SocialWorld::assertClaim(CharacterId speaker, CharacterId listener, EventId eventId, CharacterId actor, f32 confidence) {
    if (mind(speaker) == nullptr || !m_registry->isActive(speaker)) {
        return TellStatus::InvalidSpeaker;
    }
    Mind* l = mindMut(listener);
    if (l == nullptr || listener == speaker || !m_registry->isActive(listener)) {
        return TellStatus::InvalidListener;
    }
    const Event* ev = event(eventId);
    if (ev == nullptr || !finite(confidence)) {
        return TellStatus::UnknownEvent;
    }
    const identity::Character* named = m_registry->find(actor);
    if (named == nullptr || named->state == identity::LifeState::Removed) {
        return TellStatus::InvalidSpeaker; // nobody can be named who is not somebody
    }
    // The speaker is the root of what it asserts: the story starts with it.
    const f32 c                   = std::clamp(confidence, 0.0f, 1.0f) * trust(listener, speaker) * m_config.hopDecay;
    const CharacterId root[1]     = {speaker};
    const Knowledge* own          = knows(speaker, eventId);
    const u8 hops                 = own != nullptr ? static_cast<u8>(own->hops + 1u) : u8{1};
    return hear(*l, speaker, *ev, c, hops, root, actor, c, root);
}

// ---------------------------------------------------------------------------
// Law
// ---------------------------------------------------------------------------
Judgement SocialWorld::judge(const Event& ev) const noexcept {
    Judgement j{};
    j.where = jurisdiction(ev.region);
    if (j.where == nullptr) {
        return j;
    }
    for (const LawRule& rule : j.where->rules) {
        if (rule.kind != ev.kind) {
            continue;
        }
        if ((ev.circumstances & rule.lawfulWhen) != 0u) {
            return j; // the circumstances make it lawful here
        }
        if (rule.lawfulAgainst != kNoGroup) {
            const CharacterId affected = ev.subject != kNoCharacter ? ev.subject : ev.owner;
            const identity::Character* c = m_registry->find(affected);
            if (c != nullptr && c->inGroup(rule.lawfulAgainst)) {
                return j;
            }
        }
        j.verdict  = rule.verdict;
        j.fine     = rule.fine;
        j.severity = rule.severity;
        return j;
    }
    return j;
}

LawStanding SocialWorld::lawStanding(RegionId region, CharacterId offender) const noexcept {
    LawStanding s{};
    const Jurisdiction* j = jurisdiction(region);
    if (j == nullptr || j->authority == kNoGroup) {
        return s;
    }
    for (const Event& ev : m_events) {
        if (ev.region != region) {
            continue;
        }
        const Judgement verdict = judge(ev);
        if (verdict.verdict == Verdict::Lawful) {
            continue;
        }
        bool known = false;
        for (const Mind& m : m_minds) {
            const identity::Character* c = m_registry->find(m.id);
            if (c == nullptr || !c->active() || !c->inGroup(j->authority)) {
                continue;
            }
            const auto at = std::lower_bound(m.knowledge.begin(), m.knowledge.end(), ev.id,
                                             [](const Knowledge& k, EventId v) noexcept { return k.event < v; });
            if (at != m.knowledge.end() && at->event == ev.id && at->believed == offender) {
                known = true;
                break;
            }
        }
        if (known) {
            ++s.crimes;
            s.fines += verdict.fine;
        }
    }
    return s;
}

// ---------------------------------------------------------------------------
// Property
// ---------------------------------------------------------------------------
bool SocialWorld::setOwner(u64 object, CharacterId owner) {
    if (object == 0u) {
        return false;
    }
    const identity::Character* c = m_registry->find(owner);
    if (owner != kNoCharacter && (c == nullptr || c->state == identity::LifeState::Removed)) {
        return false;
    }
    const auto at = std::lower_bound(m_property.begin(), m_property.end(), object, [](const Property& p, u64 v) noexcept { return p.object < v; });
    const bool found = at != m_property.end() && at->object == object;
    if (owner == kNoCharacter) {
        if (found) {
            m_property.erase(at);
        }
        return true;
    }
    if (found) {
        if (at->owner != owner) {
            *at = {object, owner, kNoCharacter, kNoEvent};
        }
        return true;
    }
    m_property.insert(at, {object, owner, kNoCharacter, kNoEvent});
    return true;
}

const Property* SocialWorld::property(u64 object) const noexcept {
    const auto at = std::lower_bound(m_property.begin(), m_property.end(), object, [](const Property& p, u64 v) noexcept { return p.object < v; });
    return at != m_property.end() && at->object == object && object != 0u ? &*at : nullptr;
}

CharacterId SocialWorld::ownerOf(u64 object) const noexcept {
    const Property* p = property(object);
    return p != nullptr ? p->owner : kNoCharacter;
}

// ---------------------------------------------------------------------------
// Time and state
// ---------------------------------------------------------------------------
void SocialWorld::advance(f64 dt) noexcept {
    if (std::isfinite(dt) && dt > 0.0) {
        m_now += dt;
    }
}

void SocialWorld::clearRecord() noexcept {
    m_events.clear();
    m_keys.clear();
    m_witnesses.clear();
    for (Property& p : m_property) {
        p.takenBy = kNoCharacter;
        p.theft   = kNoEvent;
    }
    for (Mind& m : m_minds) {
        m.knowledge.clear();
        m.opinions.clear();
    }
}

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------
// Little-endian, field by field (see the order below), FNV-1a of everything
// before the last 8 bytes. Version 1.
void SocialWorld::save(std::vector<u8>& out) const {
    out.clear();
    Writer w{out};
    w.put<u32>(kSaveMagic);
    w.put<u16>(kSaveVersion);
    w.put<u16>(0);
    w.put<f64>(m_now);
    w.put<u32>(m_nextEvent);
    const std::span<const identity::Character> people = m_registry->characters();
    w.put<u32>(static_cast<u32>(people.size()));
    for (const identity::Character& c : people) {
        w.put<u64>(c.id);
        w.put<u8>(static_cast<u8>(c.state));
    }
    w.put<u32>(static_cast<u32>(m_events.size()));
    for (const Event& e : m_events) {
        w.put<u32>(e.id);
        w.put<u8>(e.kind);
        w.put<u8>(e.circumstances);
        w.put<u16>(e.region);
        w.put<u64>(e.actor);
        w.put<u64>(e.subject);
        w.put<u64>(e.owner);
        w.put<u64>(e.protectedOne);
        w.put<u64>(e.object);
        w.put<u64>(e.key);
        w.put<f32>(e.position.x);
        w.put<f32>(e.position.y);
        w.put<f32>(e.position.z);
        w.put<f64>(e.time);
        w.put<f64>(e.lastTime);
        w.put<f32>(e.magnitude);
        w.put<u32>(e.count);
        w.put<u32>(e.related);
    }
    w.put<u32>(static_cast<u32>(m_property.size()));
    for (const Property& p : m_property) {
        w.put<u64>(p.object);
        w.put<u64>(p.owner);
        w.put<u64>(p.takenBy);
        w.put<u32>(p.theft);
    }
    u32 minds = 0;
    for (const Mind& m : m_minds) {
        minds += m.knowledge.empty() ? 0u : 1u;
    }
    w.put<u32>(minds);
    for (const Mind& m : m_minds) {
        if (m.knowledge.empty()) {
            continue;
        }
        w.put<u64>(m.id);
        w.put<u32>(static_cast<u32>(m.knowledge.size()));
        for (const Knowledge& k : m.knowledge) {
            w.put<u32>(k.event);
            w.put<u8>(static_cast<u8>(k.sense));
            w.put<u8>(k.hops);
            w.put<u8>(k.claimCount);
            w.put<u8>(k.informantCount);
            w.put<u8>(k.originCount);
            w.put<u8>(static_cast<u8>(k.belief));
            w.put<f64>(k.learnedAt);
            w.put<f32>(k.happened);
            w.put<f32>(k.contribution);
            w.put<u64>(k.believed);
            w.put<u64>(k.contributedTo);
            for (u8 i = 0; i < k.informantCount; ++i) {
                w.put<u64>(k.informants[i]);
            }
            for (u8 i = 0; i < k.originCount; ++i) {
                w.put<u64>(k.origins[i]);
            }
            for (u8 i = 0; i < k.claimCount; ++i) {
                const Claim& c = k.claims[i];
                w.put<u64>(c.actor);
                w.put<f32>(c.support);
                w.put<u8>(c.direct ? 1u : 0u);
                w.put<u8>(c.originCount);
                for (u8 j = 0; j < c.originCount; ++j) {
                    w.put<u64>(c.origins[j]);
                }
            }
        }
    }
    const u64 sum = fnv(out);
    w.put<u64>(sum);
}

RestoreStatus SocialWorld::restore(std::span<const u8> data) {
    constexpr usize kHeader = 4 + 2 + 2 + 8 + 4;
    if (data.size() < kHeader + 8u) {
        return RestoreStatus::TooShort;
    }
    Reader r{data.first(data.size() - 8u)};
    if (r.get<u32>() != kSaveMagic) {
        return RestoreStatus::BadMagic;
    }
    if (r.get<u16>() != kSaveVersion) {
        return RestoreStatus::BadVersion;
    }
    u64 stored = 0;
    std::memcpy(&stored, data.data() + data.size() - 8u, 8u);
    if (fnv(data.first(data.size() - 8u)) != stored) {
        return RestoreStatus::BadChecksum;
    }
    if (r.get<u16>() != 0u) {
        return RestoreStatus::BadLayout;
    }
    const f64 now      = r.get<f64>();
    const u32 nextEvent = r.get<u32>();
    if (!std::isfinite(now) || now < 0.0 || nextEvent == 0u) {
        return RestoreStatus::InvalidValue;
    }
    const auto known = [&](CharacterId id) { return id == kNoCharacter || m_registry->find(id) != nullptr; };

    // Life states.
    const u32 people = r.get<u32>();
    if (!r.ok || people > identity::Registry::kMaxCharacters) {
        return RestoreStatus::BadLayout;
    }
    std::vector<std::pair<CharacterId, identity::LifeState>> states;
    states.reserve(people);
    for (u32 i = 0; i < people; ++i) {
        const CharacterId id = r.get<u64>();
        const u8 state       = r.get<u8>();
        if (!r.ok) {
            return RestoreStatus::TooShort;
        }
        if (id == kNoCharacter || m_registry->find(id) == nullptr) {
            return RestoreStatus::UnknownCharacter;
        }
        if (state > static_cast<u8>(identity::LifeState::Removed)) {
            return RestoreStatus::InvalidValue;
        }
        if (!states.empty() && states.back().first >= id) {
            return RestoreStatus::Duplicate;
        }
        // A tombstone stays one: a save cannot bring back what was removed.
        if (m_registry->find(id)->state == identity::LifeState::Removed && state != static_cast<u8>(identity::LifeState::Removed)) {
            return RestoreStatus::InvalidValue;
        }
        states.emplace_back(id, static_cast<identity::LifeState>(state));
    }

    // Events.
    const u32 eventCount = r.get<u32>();
    if (!r.ok || eventCount > m_config.maxEvents) {
        return RestoreStatus::BadLayout;
    }
    std::vector<Event> events;
    events.reserve(eventCount);
    for (u32 i = 0; i < eventCount; ++i) {
        Event e{};
        e.id            = r.get<u32>();
        e.kind          = r.get<u8>();
        e.circumstances = r.get<u8>();
        e.region        = r.get<u16>();
        e.actor         = r.get<u64>();
        e.subject       = r.get<u64>();
        e.owner         = r.get<u64>();
        e.protectedOne  = r.get<u64>();
        e.object        = r.get<u64>();
        e.key           = r.get<u64>();
        e.position.x    = r.get<f32>();
        e.position.y    = r.get<f32>();
        e.position.z    = r.get<f32>();
        e.time          = r.get<f64>();
        e.lastTime      = r.get<f64>();
        e.magnitude     = r.get<f32>();
        e.count         = r.get<u32>();
        e.related       = r.get<u32>();
        if (!r.ok) {
            return RestoreStatus::TooShort;
        }
        if (kind(e.kind) == nullptr) {
            return RestoreStatus::UnknownKind;
        }
        if (e.id == kNoEvent || e.id >= nextEvent || (!events.empty() && events.back().id >= e.id)) {
            return RestoreStatus::Duplicate;
        }
        if (e.actor == kNoCharacter || !known(e.actor) || !known(e.subject) || !known(e.owner) || !known(e.protectedOne)) {
            return RestoreStatus::UnknownCharacter;
        }
        if (!finite(e.position) || !std::isfinite(e.time) || !std::isfinite(e.lastTime) || e.lastTime < e.time || e.lastTime > now ||
            !finite(e.magnitude) || e.magnitude < 0.0f || e.count == 0u || e.related >= e.id ||
            (e.circumstances & ~(kCircSanctioned | kCircSelfDefence | kCircDefenceOfOther)) != 0u) {
            return RestoreStatus::InvalidValue;
        }
        events.push_back(e);
    }
    std::vector<KeyIndex> keys;
    for (const Event& e : events) {
        if (e.key != 0u) {
            keys.push_back({e.key, e.id});
        }
    }
    std::sort(keys.begin(), keys.end(), [](const KeyIndex& a, const KeyIndex& b) noexcept { return a.key < b.key; });
    for (usize i = 1; i < keys.size(); ++i) {
        if (keys[i].key == keys[i - 1].key) {
            return RestoreStatus::Duplicate;
        }
    }
    const auto eventExists = [&](EventId id) {
        const auto at = std::lower_bound(events.begin(), events.end(), id, [](const Event& e, EventId v) noexcept { return e.id < v; });
        return at != events.end() && at->id == id;
    };

    // Property.
    const u32 propertyCount = r.get<u32>();
    if (!r.ok || propertyCount > 65536u) {
        return RestoreStatus::BadLayout;
    }
    std::vector<Property> property;
    property.reserve(propertyCount);
    for (u32 i = 0; i < propertyCount; ++i) {
        Property p{};
        p.object  = r.get<u64>();
        p.owner   = r.get<u64>();
        p.takenBy = r.get<u64>();
        p.theft   = r.get<u32>();
        if (!r.ok) {
            return RestoreStatus::TooShort;
        }
        if (p.object == 0u || (!property.empty() && property.back().object >= p.object)) {
            return RestoreStatus::Duplicate;
        }
        if (p.owner == kNoCharacter || !known(p.owner) || !known(p.takenBy)) {
            return RestoreStatus::UnknownCharacter;
        }
        if (p.theft != kNoEvent && !eventExists(p.theft)) {
            return RestoreStatus::UnknownEvent;
        }
        if ((p.takenBy == kNoCharacter) != (p.theft == kNoEvent)) {
            return RestoreStatus::InvalidValue;
        }
        property.push_back(p);
    }

    // Knowledge.
    const u32 mindCount = r.get<u32>();
    if (!r.ok || mindCount > m_minds.size()) {
        return RestoreStatus::BadLayout;
    }
    std::vector<std::pair<CharacterId, std::vector<Knowledge>>> minds;
    minds.reserve(mindCount);
    for (u32 i = 0; i < mindCount; ++i) {
        const CharacterId id = r.get<u64>();
        const u32 count      = r.get<u32>();
        if (!r.ok) {
            return RestoreStatus::TooShort;
        }
        if (mind(id) == nullptr) {
            return RestoreStatus::UnknownCharacter;
        }
        if (!minds.empty() && minds.back().first >= id) {
            return RestoreStatus::Duplicate;
        }
        if (count == 0u || count > m_config.maxKnowledge) {
            return RestoreStatus::BadLayout;
        }
        std::vector<Knowledge> list;
        list.reserve(count);
        for (u32 n = 0; n < count; ++n) {
            Knowledge k{};
            k.event          = r.get<u32>();
            const u8 sense   = r.get<u8>();
            k.hops           = r.get<u8>();
            k.claimCount     = r.get<u8>();
            k.informantCount = r.get<u8>();
            k.originCount    = r.get<u8>();
            const u8 belief  = r.get<u8>();
            k.learnedAt      = r.get<f64>();
            k.happened       = r.get<f32>();
            k.contribution   = r.get<f32>();
            k.believed       = r.get<u64>();
            k.contributedTo  = r.get<u64>();
            if (!r.ok) {
                return RestoreStatus::TooShort;
            }
            if (k.claimCount > kMaxClaims || k.informantCount > kMaxSources || k.originCount > kMaxSources) {
                return RestoreStatus::BadLayout;
            }
            if (sense > static_cast<u8>(Sense::Told) || belief > static_cast<u8>(Belief::Unknown) || k.hops > m_config.maxHops ||
                !std::isfinite(k.learnedAt) || !finite(k.happened) || k.happened < 0.0f || k.happened > 1.0f || !finite(k.contribution)) {
                return RestoreStatus::InvalidValue;
            }
            k.sense  = static_cast<Sense>(sense);
            k.belief = static_cast<Belief>(belief);
            if (!eventExists(k.event)) {
                return RestoreStatus::UnknownEvent;
            }
            if (!list.empty() && list.back().event >= k.event) {
                return RestoreStatus::Duplicate;
            }
            if (!known(k.believed) || !known(k.contributedTo) || (k.contributedTo == kNoCharacter && k.contribution != 0.0f)) {
                return RestoreStatus::UnknownCharacter;
            }
            for (u8 j = 0; j < k.informantCount; ++j) {
                k.informants[j] = r.get<u64>();
                if (k.informants[j] == kNoCharacter || !known(k.informants[j])) {
                    return r.ok ? RestoreStatus::UnknownCharacter : RestoreStatus::TooShort;
                }
            }
            for (u8 j = 0; j < k.originCount; ++j) {
                k.origins[j] = r.get<u64>();
                if (k.origins[j] == kNoCharacter || !known(k.origins[j])) {
                    return r.ok ? RestoreStatus::UnknownCharacter : RestoreStatus::TooShort;
                }
            }
            for (u8 j = 0; j < k.claimCount; ++j) {
                Claim& c       = k.claims[j];
                c.actor        = r.get<u64>();
                c.support      = r.get<f32>();
                const u8 direct = r.get<u8>();
                c.originCount  = r.get<u8>();
                if (!r.ok) {
                    return RestoreStatus::TooShort;
                }
                if (c.originCount > kMaxSources) {
                    return RestoreStatus::BadLayout;
                }
                if (c.actor == kNoCharacter || !known(c.actor)) {
                    return RestoreStatus::UnknownCharacter;
                }
                if (direct > 1u || !finite(c.support) || c.support < 0.0f || c.support > 1.0f) {
                    return RestoreStatus::InvalidValue;
                }
                c.direct = direct != 0u;
                for (u8 o = 0; o < c.originCount; ++o) {
                    c.origins[o] = r.get<u64>();
                    if (c.origins[o] == kNoCharacter || !known(c.origins[o])) {
                        return r.ok ? RestoreStatus::UnknownCharacter : RestoreStatus::TooShort;
                    }
                }
            }
            // What the mind derived must be what its claims say: whom it
            // believes is one of them, and an opinion goes to whom it believes.
            bool believedClaimed = k.believed == kNoCharacter;
            for (u8 j = 0; j < k.claimCount; ++j) {
                believedClaimed |= k.claims[j].actor == k.believed;
            }
            const bool weighs = k.belief == Belief::Confirmed || k.belief == Belief::Believed;
            if (!believedClaimed || weighs != (k.believed != kNoCharacter) ||
                (k.contributedTo != kNoCharacter && k.contributedTo != k.believed)) {
                return RestoreStatus::InvalidValue;
            }
            list.push_back(k);
        }
        minds.emplace_back(id, std::move(list));
    }
    if (!r.ok) {
        return RestoreStatus::TooShort;
    }
    if (r.at != data.size() - 8u) {
        return RestoreStatus::BadLayout;
    }
    for (const Event& e : events) {
        if (e.related != kNoEvent && !eventExists(e.related)) {
            return RestoreStatus::UnknownEvent;
        }
    }

    // Everything checked: apply.
    for (const auto& [id, state] : states) {
        m_registry->setState(id, state);
    }
    m_now       = now;
    m_nextEvent = std::max(m_nextEvent, nextEvent); // never issue an id twice, even after loading an older save
    m_events    = std::move(events);
    m_keys      = std::move(keys);
    m_property  = std::move(property);
    m_witnesses.clear();
    usize next = 0;
    for (Mind& m : m_minds) {
        if (next < minds.size() && minds[next].first == m.id) {
            m.knowledge = std::move(minds[next].second);
            ++next;
        } else {
            m.knowledge.clear();
        }
        rebuildOpinions(m);
    }
    return RestoreStatus::Ok;
}

// ---------------------------------------------------------------------------
// Karma (experimental)
// ---------------------------------------------------------------------------
KarmaTally tallyKarma(const SocialWorld& world, CharacterId actor) noexcept {
    KarmaTally t{};
    const SocialConfig& cfg = world.config();
    for (const Event& ev : world.events()) {
        if (ev.actor != actor) {
            continue;
        }
        const KindDef* kd = world.kind(ev.kind);
        if (kd == nullptr) {
            continue;
        }
        f32 harm = 1.0f;
        if ((ev.circumstances & kCircSelfDefence) != 0u) {
            harm = cfg.selfDefenceFactor;
        } else if ((ev.circumstances & kCircDefenceOfOther) != 0u) {
            harm = cfg.defenceOfOtherFactor;
        }
        if ((ev.circumstances & kCircSanctioned) != 0u) {
            harm = std::min(harm, cfg.sanctionedFactor);
        }
        t.harm += kd->impact.harm * harm;
        t.property += kd->impact.property;
        t.care += kd->impact.care;
        ++t.deeds;
        if (world.judge(ev).verdict == Verdict::Crime) {
            ++t.crimes;
        }
    }
    return t;
}

} // namespace agi::social
