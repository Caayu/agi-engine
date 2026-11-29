#include "agi/progression/Progression.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace agi::progression {

namespace {

using rpg::kAttributeCount;
using rpg::kMaxAttribute;
using rpg::kStatCount;
using rpg::Stat;

// Bounds that keep every sum finite whatever is asked.
constexpr f32 kMaxMagnitude = 1.0e6f; // of an origin value that is not an attribute (RpgWorld's own bound)
constexpr f32 kMaxMeter     = 1.0e9f;
constexpr f32 kMaxHeat      = 64.0f;
constexpr f32 kMinFactor    = 0.25f;  // no aspect is ever scaled past these two
constexpr f32 kMaxFactor    = 4.0f;
constexpr f32 kPrincipleLow = 0.5f;   // limits of an aspect only principles speak of
constexpr f32 kPrincipleHigh = 2.0f;

[[nodiscard]] usize index(Stat stat) noexcept { return static_cast<usize>(stat); }
[[nodiscard]] bool validStat(Stat stat) noexcept { return index(stat) < kStatCount; }
[[nodiscard]] bool validAmount(f32 value) noexcept { return std::isfinite(value) && value >= 0.0f; }

template <typename Def>
[[nodiscard]] u32 indexOf(const std::vector<Def>& table, DefId id) noexcept {
    if (id == kNoDef) {
        return kNoIndex;
    }
    for (usize i = 0; i < table.size(); ++i) {
        if (table[i].id == id) {
            return static_cast<u32>(i);
        }
    }
    return kNoIndex;
}

// ---- Bytes of a save: little-endian, whatever the machine -------------------
void put8(std::vector<u8>& out, u8 value) { out.push_back(value); }
void put16(std::vector<u8>& out, u16 value) {
    out.push_back(static_cast<u8>(value));
    out.push_back(static_cast<u8>(value >> 8u));
}
void put32(std::vector<u8>& out, u32 value) {
    for (u32 shift = 0; shift < 32u; shift += 8u) {
        out.push_back(static_cast<u8>(value >> shift));
    }
}
void put64(std::vector<u8>& out, u64 value) {
    for (u32 shift = 0; shift < 64u; shift += 8u) {
        out.push_back(static_cast<u8>(value >> shift));
    }
}
void putF32(std::vector<u8>& out, f32 value) { put32(out, std::bit_cast<u32>(value)); }
void putF64(std::vector<u8>& out, f64 value) { put64(out, std::bit_cast<u64>(value)); }

struct Reader {
    std::span<const u8> data;
    usize               at{0};
    bool                ok{true};

    [[nodiscard]] bool has(usize bytes) const noexcept { return ok && data.size() - at >= bytes; }
    u8 get8() noexcept {
        if (!has(1)) {
            ok = false;
            return 0;
        }
        return data[at++];
    }
    u16 get16() noexcept {
        if (!has(2)) {
            ok = false;
            return 0;
        }
        const u16 value = static_cast<u16>(static_cast<u16>(data[at]) | static_cast<u16>(static_cast<u16>(data[at + 1]) << 8u));
        at += 2;
        return value;
    }
    u32 get32() noexcept {
        if (!has(4)) {
            ok = false;
            return 0;
        }
        u32 value = 0;
        for (u32 i = 0; i < 4u; ++i) {
            value |= static_cast<u32>(data[at + i]) << (8u * i);
        }
        at += 4;
        return value;
    }
    u64 get64() noexcept {
        if (!has(8)) {
            ok = false;
            return 0;
        }
        u64 value = 0;
        for (u32 i = 0; i < 8u; ++i) {
            value |= static_cast<u64>(data[at + i]) << (8u * i);
        }
        at += 8;
        return value;
    }
    f32 getF32() noexcept { return std::bit_cast<f32>(get32()); }
    f64 getF64() noexcept { return std::bit_cast<f64>(get64()); }
};

// FNV-1a, 64 bits: catches truncation and accidental damage. It is not a
// signature: a save is trusted no further than its values are checked.
[[nodiscard]] u64 checksum(std::span<const u8> bytes) noexcept {
    u64 hash = 14695981039346656037ull;
    for (const u8 byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

[[nodiscard]] bool validOrigin(usize stat, f32 value) noexcept {
    if (!std::isfinite(value)) {
        return false;
    }
    return stat < kAttributeCount ? (value >= 0.0f && value <= kMaxAttribute) : std::fabs(value) <= kMaxMagnitude;
}

} // namespace

// ---------------------------------------------------------------------------
// Names and small builders
// ---------------------------------------------------------------------------
std::string_view aspectName(Aspect aspect) noexcept {
    switch (aspect) {
        case Aspect::Cost:      return "custo";
        case Aspect::Sustain:   return "sustentação";
        case Aspect::Intensity: return "intensidade";
        case Aspect::Duration:  return "duração";
        case Aspect::Capacity:  return "capacidade";
    }
    return "?";
}

std::string_view practiceStageName(PracticeStage stage) noexcept {
    switch (stage) {
        case PracticeStage::Attempt:   return "tentativa";
        case PracticeStage::Execution: return "execução";
        case PracticeStage::Result:    return "resultado";
    }
    return "?";
}

std::string_view practiceNoteName(PracticeNote note) noexcept {
    switch (note) {
        case PracticeNote::Granted:     return "integral";
        case PracticeNote::Repeated:    return "repetição";
        case PracticeNote::Tired:       return "cansaço";
        case PracticeNote::Capped:      return "limite por ação";
        case PracticeNote::NoResult:    return "sem resultado";
        case PracticeNote::MaxLevel:    return "grau máximo";
        case PracticeNote::ActionsFull: return "ações demais";
        case PracticeNote::Refused:     return "recusado";
    }
    return "?";
}

std::string_view acquireStatusName(AcquireStatus status) noexcept {
    switch (status) {
        case AcquireStatus::Granted:           return "adquirido";
        case AcquireStatus::Exhausted:         return "já adquirido";
        case AcquireStatus::RequirementNotMet: return "requisito não atendido";
        case AcquireStatus::NothingNew:        return "nada de novo";
        case AcquireStatus::UnknownSource:     return "fonte desconhecida";
        case AcquireStatus::UnknownCharacter:  return "personagem desconhecido";
    }
    return "?";
}

std::string_view sourceKindName(SourceKind kind) noexcept {
    switch (kind) {
        case SourceKind::Capacity:  return "capacidade";
        case SourceKind::Training:  return "treinamento";
        case SourceKind::Unique:    return "aquisição única";
        case SourceKind::Knowledge: return "conhecimento";
    }
    return "?";
}

std::string_view restoreStatusName(RestoreStatus status) noexcept {
    switch (status) {
        case RestoreStatus::Ok:                return "ok";
        case RestoreStatus::TooShort:          return "dados curtos demais";
        case RestoreStatus::BadMagic:          return "assinatura inválida";
        case RestoreStatus::BadVersion:        return "versão desconhecida";
        case RestoreStatus::BadChecksum:       return "soma de verificação inválida";
        case RestoreStatus::BadLayout:         return "formato incompatível";
        case RestoreStatus::BadCharacter:      return "personagem inválido";
        case RestoreStatus::UnknownDefinition: return "definição desconhecida";
        case RestoreStatus::Duplicate:         return "definição repetida";
        case RestoreStatus::InvalidValue:      return "valor inválido";
        case RestoreStatus::StoreFull:         return "sem espaço";
    }
    return "?";
}

Requirement requireLevel(DefId skill, u8 level) noexcept {
    return {RequirementKind::SkillLevel, skill, Stat::Strength, static_cast<f32>(level), 0.0f};
}
Requirement requirePermanent(Stat stat, f32 value) noexcept {
    return {RequirementKind::Permanent, kNoDef, stat, value, 0.0f};
}
Requirement requireKnowledge(DefId knowledge) noexcept {
    return {RequirementKind::Knowledge, knowledge, Stat::Strength, 1.0f, 0.0f};
}
Requirement requireUnlock(DefId unlock) noexcept { return {RequirementKind::Unlock, unlock, Stat::Strength, 1.0f, 0.0f}; }
Requirement requirePractice(f32 points, f32 perUse) noexcept {
    return {RequirementKind::TotalPractice, kNoDef, Stat::Strength, points, perUse};
}
Grant grantGrowth(Stat stat, f32 amount) noexcept { return {GrantKind::Growth, kNoDef, stat, amount}; }
Grant grantKnowledge(DefId knowledge) noexcept { return {GrantKind::Knowledge, knowledge, Stat::Strength, 1.0f}; }
Grant grantUnlock(DefId unlock) noexcept { return {GrantKind::Unlock, unlock, Stat::Strength, 1.0f}; }
Grant grantPractice(DefId skill, f32 points) noexcept { return {GrantKind::Practice, skill, Stat::Strength, points}; }

f32 ProgressionConfig::growthCap(Stat stat) const noexcept {
    f32 cap = 0.0f;
    if (index(stat) < kAttributeCount) {
        cap = maxAttributeGrowth;
    } else {
        switch (stat) {
            case Stat::MaxHealth:
            case Stat::MaxMana:
            case Stat::MaxStamina:   cap = maxResourceGrowth; break;
            case Stat::HealthRegen:
            case Stat::ManaRegen:
            case Stat::StaminaRegen: cap = maxRegenGrowth; break;
            case Stat::Armor:        cap = maxArmorGrowth; break;
            case Stat::PhysicalPower:
            case Stat::ArcanePower:
            case Stat::MoveSpeed:
            case Stat::JumpHeight:   cap = maxScaleGrowth; break;
            // A larger sustain cost is no development: it does not grow.
            case Stat::SustainCost:  cap = 0.0f; break;
            default:                 cap = maxResistGrowth; break; // resistances
        }
    }
    return std::isfinite(cap) ? std::max(cap, 0.0f) : 0.0f;
}

// ---------------------------------------------------------------------------
// Catalog
// ---------------------------------------------------------------------------
u32 Catalog::skillIndex(DefId id) const noexcept { return indexOf(m_skills, id); }
u32 Catalog::knowledgeIndex(DefId id) const noexcept { return indexOf(m_knowledge, id); }
u32 Catalog::unlockIndex(DefId id) const noexcept { return indexOf(m_unlocks, id); }
u32 Catalog::sourceIndex(DefId id) const noexcept { return indexOf(m_sources, id); }

const SkillDef* Catalog::skill(DefId id) const noexcept {
    const u32 i = skillIndex(id);
    return i == kNoIndex ? nullptr : &m_skills[i];
}
const KnowledgeDef* Catalog::knowledgeDef(DefId id) const noexcept {
    const u32 i = knowledgeIndex(id);
    return i == kNoIndex ? nullptr : &m_knowledge[i];
}
const UnlockDef* Catalog::unlock(DefId id) const noexcept {
    const u32 i = unlockIndex(id);
    return i == kNoIndex ? nullptr : &m_unlocks[i];
}
const SourceDef* Catalog::source(DefId id) const noexcept {
    const u32 i = sourceIndex(id);
    return i == kNoIndex ? nullptr : &m_sources[i];
}

bool Catalog::addSkill(const SkillDef& def) {
    if (def.id == kNoDef || skillIndex(def.id) != kNoIndex || m_skills.size() >= kMaxSkills ||
        def.aspectCount > SkillDef::kMaxAspects || !std::isfinite(def.attributeShare) || def.attributeShare < 0.0f ||
        def.attributeShare > 1.0f || (def.hasAttribute && index(def.attribute) >= kAttributeCount)) {
        return false;
    }
    for (usize i = 0; i < def.aspectCount; ++i) {
        const AspectRule& rule = def.aspects[i];
        if (static_cast<usize>(rule.aspect) >= kAspectCount || !std::isfinite(rule.perLevel) || !std::isfinite(rule.limit) ||
            rule.limit < kMinFactor || rule.limit > kMaxFactor) {
            return false;
        }
    }
    m_skills.push_back(def);
    return true;
}

bool Catalog::addUnlock(const UnlockDef& def) {
    if (def.id == kNoDef || unlockIndex(def.id) != kNoIndex || m_unlocks.size() >= kMaxUnlocks) {
        return false;
    }
    m_unlocks.push_back(def);
    return true;
}

bool Catalog::addKnowledge(const KnowledgeDef& def) {
    if (def.id == kNoDef || knowledgeIndex(def.id) != kNoIndex || m_knowledge.size() >= kMaxKnowledge ||
        def.minLevel > kLevelLimit || !std::isfinite(def.bonus) || std::fabs(def.bonus) > 1.0f ||
        static_cast<usize>(def.aspect) >= kAspectCount) {
        return false;
    }
    // A principle improves a skill, and control is the level of a skill: both
    // need one. A technique that asks no control may belong to none.
    const bool needsSkill = def.kind == KnowledgeKind::Principle || def.minLevel > 0u;
    if ((def.skill == kNoDef && needsSkill) || (def.skill != kNoDef && skillIndex(def.skill) == kNoIndex)) {
        return false;
    }
    if (def.unlock != kNoDef && unlockIndex(def.unlock) == kNoIndex) {
        return false;
    }
    m_knowledge.push_back(def);
    return true;
}

bool Catalog::addSource(const SourceDef& def) {
    if (def.id == kNoDef || sourceIndex(def.id) != kNoIndex || m_sources.size() >= kMaxSources || def.maxUses == 0u ||
        def.requirementCount > SourceDef::kMaxRequirements || def.grantCount > SourceDef::kMaxGrants || def.grantCount == 0u) {
        return false;
    }
    for (usize i = 0; i < def.requirementCount; ++i) {
        const Requirement& r = def.requirements[i];
        if (!validAmount(r.value) || !validAmount(r.perUse)) {
            return false;
        }
        switch (r.kind) {
            case RequirementKind::SkillLevel:
                if (skillIndex(r.subject) == kNoIndex) return false;
                break;
            case RequirementKind::Permanent:
                if (!validStat(r.stat)) return false;
                break;
            case RequirementKind::Knowledge:
                if (knowledgeIndex(r.subject) == kNoIndex) return false;
                break;
            case RequirementKind::Unlock:
                if (unlockIndex(r.subject) == kNoIndex) return false;
                break;
            case RequirementKind::TotalPractice:
                break;
            default:
                return false;
        }
    }
    for (usize i = 0; i < def.grantCount; ++i) {
        const Grant& g = def.grants[i];
        switch (g.kind) {
            case GrantKind::Growth:
                if (!validStat(g.stat) || !validAmount(g.amount) || g.amount <= 0.0f) return false;
                break;
            case GrantKind::Knowledge:
                if (knowledgeIndex(g.subject) == kNoIndex) return false;
                break;
            case GrantKind::Unlock:
                if (unlockIndex(g.subject) == kNoIndex) return false;
                break;
            case GrantKind::Practice:
                if (skillIndex(g.subject) == kNoIndex || !validAmount(g.amount) || g.amount <= 0.0f) return false;
                break;
            default:
                return false;
        }
    }
    m_sources.push_back(def);
    return true;
}

// ---------------------------------------------------------------------------
// Characters
// ---------------------------------------------------------------------------
ProgressionWorld::ProgressionWorld(const ProgressionConfig& config) : m_config(config) { m_records.reserve(4); }

ProgressionWorld::Record* ProgressionWorld::find(CharacterId id) noexcept {
    if (id == kNoCharacter) {
        return nullptr;
    }
    for (Record& record : m_records) {
        if (record.state.id == id) {
            return &record;
        }
    }
    return nullptr;
}

const ProgressionWorld::Record* ProgressionWorld::find(CharacterId id) const noexcept {
    if (id == kNoCharacter) {
        return nullptr;
    }
    for (const Record& record : m_records) {
        if (record.state.id == id) {
            return &record;
        }
    }
    return nullptr;
}

// A character as it is before anything happened to it: fresh in every skill.
void ProgressionWorld::initialize(Record& record, CharacterId id, const std::array<f32, kStatCount>& origin) const noexcept {
    record.state        = CharacterState{};
    record.state.id     = id;
    record.state.origin = origin;
    record.state.fresh.fill(std::max(m_config.freshBudget, 0.0f));
    record.freshStamp.fill(m_clock);
    record.actions = {};
    record.repeats = {};
}

bool ProgressionWorld::createCharacter(CharacterId id, const std::array<f32, kStatCount>& origin) {
    if (id == kNoCharacter || find(id) != nullptr || m_records.size() >= kMaxCharacters) {
        return false;
    }
    for (usize i = 0; i < kStatCount; ++i) {
        if (!validOrigin(i, origin[i])) {
            return false;
        }
    }
    Record& record = m_records.emplace_back();
    initialize(record, id, origin);
    m_stats.characters = static_cast<u32>(m_records.size());
    return true;
}

bool ProgressionWorld::removeCharacter(CharacterId id) {
    for (usize i = 0; i < m_records.size(); ++i) {
        if (m_records[i].state.id == id && id != kNoCharacter) {
            m_records[i] = m_records.back();
            m_records.pop_back();
            m_stats.characters = static_cast<u32>(m_records.size());
            return true;
        }
    }
    return false;
}

const CharacterState* ProgressionWorld::get(CharacterId id) const noexcept {
    const Record* record = find(id);
    return record != nullptr ? &record->state : nullptr;
}

bool ProgressionWorld::resetCharacter(CharacterId id, const std::array<f32, kStatCount>& origin) {
    Record* record = find(id);
    if (record == nullptr) {
        return false;
    }
    for (usize i = 0; i < kStatCount; ++i) {
        if (!validOrigin(i, origin[i])) {
            return false;
        }
    }
    initialize(*record, id, origin);
    sync(*record);
    return true;
}

void ProgressionWorld::clearTransient() noexcept {
    for (Record& record : m_records) {
        record.actions = {};
        record.repeats = {};
    }
}

void ProgressionWorld::advance(f32 dt) noexcept {
    if (std::isfinite(dt) && dt > 0.0f) {
        m_clock += static_cast<f64>(dt);
    }
}

// ---------------------------------------------------------------------------
// Capacity: the permanent values, and the combatant they are written to
// ---------------------------------------------------------------------------
f32 ProgressionWorld::permanentOf(const CharacterState& state, usize stat) const noexcept {
    const f32 value = state.origin[stat] + state.growth[stat];
    return stat < kAttributeCount ? std::clamp(value, 0.0f, kMaxAttribute) : std::clamp(value, -kMaxMagnitude, kMaxMagnitude);
}

// How much more a stat can still grow: its configured limit and, for an
// attribute, the top of the scale.
f32 ProgressionWorld::growthRoom(const CharacterState& state, usize stat) const noexcept {
    f32 room = m_config.growthCap(static_cast<Stat>(stat)) - state.growth[stat];
    if (stat < kAttributeCount) {
        room = std::min(room, kMaxAttribute - (state.origin[stat] + state.growth[stat]));
    }
    return std::max(room, 0.0f);
}

// The permanent values, written to the combatant's base, all of them, from
// origin and growth and from nothing else. An effective value is never read:
// what an effect adds for a while cannot find its way in here.
void ProgressionWorld::sync(Record& record) const {
    if (record.world == nullptr || record.combatant.isNull()) {
        return;
    }
    std::array<f32, kStatCount> base{};
    for (usize i = 0; i < kStatCount; ++i) {
        base[i] = permanentOf(record.state, i);
    }
    record.world->setBases(record.combatant, base); // false for a combatant that is gone: the game binds the next one
}

bool ProgressionWorld::bind(CharacterId id, rpg::RpgWorld& world, rpg::CombatantHandle combatant) {
    Record* record = find(id);
    if (record == nullptr || !world.exists(combatant)) {
        return false;
    }
    record->world     = &world;
    record->combatant = combatant;
    sync(*record);
    return true;
}

void ProgressionWorld::unbind(CharacterId id) noexcept {
    if (Record* record = find(id)) {
        record->world     = nullptr;
        record->combatant = {};
    }
}

rpg::CombatantHandle ProgressionWorld::combatantOf(CharacterId id) const noexcept {
    const Record* record = find(id);
    return record != nullptr ? record->combatant : rpg::CombatantHandle{};
}

f32 ProgressionWorld::permanent(CharacterId id, Stat stat) const noexcept {
    const Record* record = find(id);
    return (record != nullptr && validStat(stat)) ? permanentOf(record->state, index(stat)) : 0.0f;
}

f32 ProgressionWorld::origin(CharacterId id, Stat stat) const noexcept {
    const Record* record = find(id);
    return (record != nullptr && validStat(stat)) ? record->state.origin[index(stat)] : 0.0f;
}

f32 ProgressionWorld::growth(CharacterId id, Stat stat) const noexcept {
    const Record* record = find(id);
    return (record != nullptr && validStat(stat)) ? record->state.growth[index(stat)] : 0.0f;
}

bool ProgressionWorld::setOrigin(CharacterId id, Stat stat, f32 value) {
    Record* record = find(id);
    if (record == nullptr || !validStat(stat) || !std::isfinite(value)) {
        return false;
    }
    record->state.origin[index(stat)] = index(stat) < kAttributeCount ? std::clamp(value, 0.0f, kMaxAttribute)
                                                                      : std::clamp(value, -kMaxMagnitude, kMaxMagnitude);
    sync(*record);
    return true;
}

f32 ProgressionWorld::grow(CharacterId id, Stat stat, f32 amount) {
    Record* record = find(id);
    if (record == nullptr || !validStat(stat) || !validAmount(amount) || amount == 0.0f) {
        return 0.0f;
    }
    const f32 applied = std::min(amount, growthRoom(record->state, index(stat)));
    if (applied <= 0.0f) {
        return 0.0f;
    }
    record->state.growth[index(stat)] += applied;
    sync(*record);
    return applied;
}

// ---------------------------------------------------------------------------
// Proficiency
// ---------------------------------------------------------------------------
f32 ProgressionWorld::pointsForLevel(u8 level) const noexcept {
    const u8 top     = std::min(std::min(level, m_config.maxLevel), kLevelLimit);
    const f32 growth = std::isfinite(m_config.levelGrowth) ? std::clamp(m_config.levelGrowth, 1.0f, 4.0f) : 1.0f;
    f32 need         = std::isfinite(m_config.levelBase) ? std::max(m_config.levelBase, 1.0f) : 1.0f;
    f32 total        = 0.0f;
    for (u8 i = 0; i < top; ++i) {
        total += need;
        need  *= growth;
    }
    return total;
}

u8 ProgressionWorld::levelForPoints(f32 points) const noexcept {
    if (!(points > 0.0f)) {
        return 0;
    }
    const u8 top     = std::min(m_config.maxLevel, kLevelLimit);
    const f32 growth = std::isfinite(m_config.levelGrowth) ? std::clamp(m_config.levelGrowth, 1.0f, 4.0f) : 1.0f;
    f32 need         = std::isfinite(m_config.levelBase) ? std::max(m_config.levelBase, 1.0f) : 1.0f;
    f32 total        = 0.0f;
    u8 level         = 0;
    while (level < top && points >= total + need) {
        total += need;
        need  *= growth;
        ++level;
    }
    return level;
}

f32 ProgressionWorld::points(CharacterId id, DefId skill) const noexcept {
    const Record* record = find(id);
    const u32 s          = m_catalog.skillIndex(skill);
    return (record != nullptr && s != kNoIndex) ? record->state.points[s] : 0.0f;
}

u8 ProgressionWorld::level(CharacterId id, DefId skill) const noexcept { return levelForPoints(points(id, skill)); }

f32 ProgressionWorld::levelProgress(CharacterId id, DefId skill) const noexcept {
    const f32 have = points(id, skill);
    const u8 now   = levelForPoints(have);
    if (now >= std::min(m_config.maxLevel, kLevelLimit)) {
        return 1.0f;
    }
    const f32 from = pointsForLevel(now);
    const f32 to   = pointsForLevel(static_cast<u8>(now + 1u));
    return to > from ? std::clamp((have - from) / (to - from), 0.0f, 1.0f) : 1.0f;
}

bool ProgressionWorld::setPoints(CharacterId id, DefId skill, f32 points) {
    Record* record = find(id);
    const u32 s    = m_catalog.skillIndex(skill);
    if (record == nullptr || s == kNoIndex || !std::isfinite(points)) {
        return false;
    }
    record->state.points[s] = std::clamp(points, 0.0f, pointsForLevel(m_config.maxLevel));
    return true;
}

f32 ProgressionWorld::factor(CharacterId id, DefId skill, Aspect aspect) const noexcept {
    const Record* record = find(id);
    const u32 s          = m_catalog.skillIndex(skill);
    if (record == nullptr || s == kNoIndex) {
        return 1.0f;
    }
    const SkillDef& def = m_catalog.skills()[s];
    f32 value           = 1.0f;
    f32 low             = kPrincipleLow;
    f32 high            = kPrincipleHigh;
    for (usize i = 0; i < def.aspectCount; ++i) {
        if (def.aspects[i].aspect == aspect) {
            value += def.aspects[i].perLevel * static_cast<f32>(levelForPoints(record->state.points[s]));
            low    = std::min(def.aspects[i].limit, 1.0f);
            high   = std::max(def.aspects[i].limit, 1.0f);
            break;
        }
    }
    // What is understood about the skill adds to what practice gave, inside
    // the same limit: knowledge does not stack past it.
    if (record->state.knowledge != 0u) {
        const std::span<const KnowledgeDef> all = m_catalog.knowledge();
        for (usize i = 0; i < all.size(); ++i) {
            if ((record->state.knowledge >> i & 1u) != 0u && all[i].kind == KnowledgeKind::Principle && all[i].skill == skill &&
                all[i].aspect == aspect) {
                value += all[i].bonus;
            }
        }
    }
    value = std::clamp(value, low, high);
    return std::isfinite(value) ? std::clamp(value, kMinFactor, kMaxFactor) : 1.0f;
}

// How fresh this kind of situation is for the character, then counts it once
// more. The first time is worth 1; each one after it, repeatFalloff of the
// one before while the memory of them lasts.
f32 ProgressionWorld::touchRepeat(Record& record, u32 skill, u32 context) noexcept {
    const f32 falloff = std::isfinite(m_config.repeatFalloff) ? std::clamp(m_config.repeatFalloff, 0.01f, 1.0f) : 1.0f;
    const f32 floor   = std::isfinite(m_config.repeatFloor) ? std::clamp(m_config.repeatFloor, 0.0f, 1.0f) : 1.0f;
    Repeat* place     = &record.repeats[0];
    for (Repeat& slot : record.repeats) {
        if (slot.skill == skill && slot.context == context) {
            const f64 elapsed = std::max(m_clock - slot.stamp, 0.0);
            const f32 memory  = m_config.repeatMemory;
            const f32 decay   = (std::isfinite(memory) && memory > 0.0f) ? static_cast<f32>(std::exp(-elapsed / static_cast<f64>(memory))) : 0.0f;
            const f32 heat    = slot.heat * decay;
            slot.heat         = std::min(heat + 1.0f, kMaxHeat);
            slot.stamp        = m_clock;
            return std::max(floor, std::pow(falloff, heat));
        }
        // A place for a kind not seen lately: a free one, or the one longest ago.
        if (place->skill != kNoIndex && (slot.skill == kNoIndex || slot.stamp < place->stamp)) {
            place = &slot;
        }
    }
    *place = Repeat{context, skill, 1.0f, m_clock};
    return 1.0f;
}

ProgressionWorld::Action* ProgressionWorld::findAction(Record& record, u64 key, u32 skill) noexcept {
    const f64 memory = static_cast<f64>(std::max(m_config.actionMemory, 0.0f));
    for (Action& action : record.actions) {
        if (action.key == key && action.skill == skill) {
            if (m_clock - action.stamp > memory) {
                action = Action{}; // long silent: whatever reports under this number now is a new action
                return nullptr;
            }
            return &action;
        }
    }
    return nullptr;
}

ProgressionWorld::Action* ProgressionWorld::newAction(Record& record, u64 key, u32 skill, f32 repeat) noexcept {
    const f64 memory = static_cast<f64>(std::max(m_config.actionMemory, 0.0f));
    for (Action& action : record.actions) {
        if (action.key == 0u || m_clock - action.stamp > memory) {
            action = Action{key, skill, 0.0f, repeat, m_clock};
            return &action;
        }
    }
    return nullptr; // every slot holds an action still being reported: nothing is displaced
}

// Practice of a skill also develops the attribute the skill leans on, far
// more slowly: a permanent point at a time, a limited number of them.
void ProgressionWorld::feedAttribute(Record& record, Stat attribute, f32 amount, PracticeAward& award) {
    const usize a = index(attribute);
    if (a >= kAttributeCount || !(amount > 0.0f)) {
        return;
    }
    CharacterState& state = record.state;
    const f32 base        = std::isfinite(m_config.attributePointCost) ? std::max(m_config.attributePointCost, 1.0f) : 1.0f;
    const f32 growth      = std::isfinite(m_config.attributeCostGrowth) ? std::clamp(m_config.attributeCostGrowth, 1.0f, 4.0f) : 1.0f;
    state.attributeMeter[a] = std::min(state.attributeMeter[a] + amount, kMaxMeter);
    for (;;) {
        const f32 cost = base * std::pow(growth, static_cast<f32>(state.organicPoints[a]));
        if (state.organicPoints[a] >= m_config.maxOrganicPoints || growthRoom(state, a) < 1.0f) {
            state.attributeMeter[a] = std::min(state.attributeMeter[a], cost); // nowhere to go: it does not pile up
            return;
        }
        if (state.attributeMeter[a] < cost) {
            return;
        }
        state.attributeMeter[a] -= cost;
        state.growth[a]         += 1.0f;
        ++state.organicPoints[a];
        award.attributeGained = true;
        award.attribute       = attribute;
        sync(record);
    }
}

PracticeAward ProgressionWorld::practice(const PracticeReport& report) {
    PracticeAward award{};
    ++m_stats.reports;
    Record* record = find(report.character);
    const u32 s    = m_catalog.skillIndex(report.skill);
    if (record == nullptr || s == kNoIndex || static_cast<usize>(report.stage) >= m_config.stageWeight.size() ||
        !validAmount(report.effort) || !validAmount(report.challenge)) {
        return award; // Refused
    }
    f32& points       = record->state.points[s];
    const f32 top     = pointsForLevel(m_config.maxLevel);
    award.levelBefore = levelForPoints(points);
    award.levelAfter  = award.levelBefore;

    const f32 weight = m_config.stageWeight[static_cast<usize>(report.stage)];
    const f32 effort = std::min(report.effort, std::max(m_config.maxEffort, 0.0f));
    award.asked      = effort * (std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f) * std::max(m_config.pointsPerEffort, 0.0f);
    if (!std::isfinite(award.asked) || !(award.asked > 0.0f)) {
        award.asked = 0.0f;
        award.note  = PracticeNote::NoResult;
        return award;
    }
    if (points >= top) {
        award.note = PracticeNote::MaxLevel;
        return award;
    }

    // Challenge: what was asked of the character over what it can do.
    const f32 floor       = std::clamp(m_config.challengeFloor, 0.0f, 1.0f);
    const f32 ceiling     = std::max(m_config.challengeCeiling, floor);
    award.challengeFactor = std::clamp(floor + (1.0f - floor) * report.challenge, floor, ceiling);

    // The action this report belongs to. A new one is worth less if the same
    // kind of thing was done lately; the reports that follow share its worth.
    Action* action = nullptr;
    if (report.action != 0u) {
        action = findAction(*record, report.action, s);
        if (action == nullptr) {
            action = newAction(*record, report.action, s, 1.0f);
            if (action == nullptr) {
                ++m_stats.actionsRefused;
                award.note = PracticeNote::ActionsFull;
                return award;
            }
            action->repeat = touchRepeat(*record, s, report.context);
        }
        action->stamp      = m_clock;
        award.repeatFactor = action->repeat;
    } else {
        award.repeatFactor = touchRepeat(*record, s, report.context);
    }

    // One action gives no more than one action can, however long it lasts.
    f32 want       = award.asked * award.challengeFactor * award.repeatFactor;
    const f32 room = std::max(std::max(m_config.maxPointsPerAction, 0.0f) - (action != nullptr ? action->granted : 0.0f), 0.0f);
    if (want > room) {
        want         = room;
        award.capped = true;
    }
    if (!(want > 0.0f)) {
        award.note = PracticeNote::Capped;
        return award;
    }
    if (action != nullptr) {
        action->granted += want;
    }

    // Freshness: what comes back with time counts in full, the rest for less.
    f32& fresh       = record->state.fresh[s];
    const f32 budget = std::max(m_config.freshBudget, 0.0f);
    const f64 rested = std::max(m_clock - record->freshStamp[s], 0.0) * static_cast<f64>(std::max(m_config.freshPerSecond, 0.0f));
    fresh            = static_cast<f32>(std::min(static_cast<f64>(budget), static_cast<f64>(fresh) + rested));
    record->freshStamp[s] = m_clock;
    const f32 full   = std::min(want, fresh);
    fresh           -= full;
    award.freshShare = full / want;
    f32 gain         = full + (want - full) * std::clamp(m_config.tiredFactor, 0.0f, 1.0f);

    gain         = std::min(gain, top - points);
    points      += gain;
    award.points = gain;
    record->state.totalPractice += static_cast<f64>(gain);
    award.levelAfter = levelForPoints(points);
    award.note       = award.capped ? PracticeNote::Capped
                     : award.freshShare < 0.999f ? PracticeNote::Tired
                     : award.repeatFactor < 0.999f ? PracticeNote::Repeated : PracticeNote::Granted;
    ++m_stats.awards;

    const SkillDef& def = m_catalog.skills()[s];
    if (def.hasAttribute && def.attributeShare > 0.0f) {
        feedAttribute(*record, def.attribute, gain * def.attributeShare, award);
    }
    return award;
}

// ---------------------------------------------------------------------------
// Knowledge and unlocks
// ---------------------------------------------------------------------------
bool ProgressionWorld::knows(CharacterId id, DefId knowledge) const noexcept {
    const Record* record = find(id);
    const u32 k          = m_catalog.knowledgeIndex(knowledge);
    return record != nullptr && k != kNoIndex && (record->state.knowledge >> k & 1u) != 0u;
}

bool ProgressionWorld::hasUnlock(CharacterId id, DefId unlock) const noexcept {
    const Record* record = find(id);
    const u32 u          = m_catalog.unlockIndex(unlock);
    return record != nullptr && u != kNoIndex && (record->state.unlocks >> u & 1u) != 0u;
}

UseCheck ProgressionWorld::checkUse(CharacterId id, DefId technique) const noexcept {
    UseCheck check{};
    const KnowledgeDef* def = m_catalog.knowledgeDef(technique);
    if (def == nullptr || def->kind != KnowledgeKind::Technique) {
        return check;
    }
    check.exists   = true;
    check.known    = knows(id, technique);
    check.unlock   = def->unlock;
    check.unlocked = def->unlock == kNoDef || hasUnlock(id, def->unlock);
    check.minLevel = def->minLevel;
    check.level    = def->skill != kNoDef ? level(id, def->skill) : u8{0};
    check.levelMet = check.level >= check.minLevel;
    return check;
}

bool ProgressionWorld::teach(CharacterId id, DefId knowledge) {
    Record* record = find(id);
    const u32 k    = m_catalog.knowledgeIndex(knowledge);
    if (record == nullptr || k == kNoIndex || (record->state.knowledge >> k & 1u) != 0u) {
        return false;
    }
    record->state.knowledge |= u64{1} << k;
    return true;
}

bool ProgressionWorld::unlock(CharacterId id, DefId unlock) {
    Record* record = find(id);
    const u32 u    = m_catalog.unlockIndex(unlock);
    if (record == nullptr || u == kNoIndex || (record->state.unlocks >> u & 1u) != 0u) {
        return false;
    }
    record->state.unlocks |= u64{1} << u;
    return true;
}

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------
// What the source would do for this character now. In order: its uses, its
// requirements, and whether anything it gives is still new.
AcquireResult ProgressionWorld::evaluate(const Record& record, u32 sourceIndex) const {
    AcquireResult result{};
    const SourceDef& def        = m_catalog.sources()[sourceIndex];
    const CharacterState& state = record.state;
    result.maxUses    = def.maxUses;
    result.uses       = state.sourceUses[sourceIndex];
    result.grantCount = def.grantCount;
    if (result.uses >= def.maxUses) {
        result.status = AcquireStatus::Exhausted;
        return result;
    }
    for (usize i = 0; i < def.requirementCount; ++i) {
        const Requirement& r = def.requirements[i];
        f32 has   = 0.0f;
        f32 needs = r.value;
        switch (r.kind) {
            case RequirementKind::SkillLevel: {
                const u32 s = m_catalog.skillIndex(r.subject);
                has         = s != kNoIndex ? static_cast<f32>(levelForPoints(state.points[s])) : 0.0f;
                break;
            }
            case RequirementKind::Permanent:
                has = permanentOf(state, index(r.stat));
                break;
            case RequirementKind::Knowledge: {
                const u32 k = m_catalog.knowledgeIndex(r.subject);
                has         = (k != kNoIndex && (state.knowledge >> k & 1u) != 0u) ? 1.0f : 0.0f;
                needs       = 1.0f;
                break;
            }
            case RequirementKind::Unlock: {
                const u32 u = m_catalog.unlockIndex(r.subject);
                has         = (u != kNoIndex && (state.unlocks >> u & 1u) != 0u) ? 1.0f : 0.0f;
                needs       = 1.0f;
                break;
            }
            case RequirementKind::TotalPractice:
                has   = static_cast<f32>(state.totalPractice);
                needs = r.value + r.perUse * static_cast<f32>(result.uses);
                break;
        }
        if (!(has >= needs)) {
            result.status      = AcquireStatus::RequirementNotMet;
            result.requirement = r;
            result.has         = has;
            result.needs       = needs;
            return result;
        }
    }
    bool anything = false;
    for (usize i = 0; i < def.grantCount; ++i) {
        const Grant& g = def.grants[i];
        f32 would      = 0.0f;
        switch (g.kind) {
            case GrantKind::Growth:
                would = std::min(g.amount, growthRoom(state, index(g.stat)));
                break;
            case GrantKind::Knowledge: {
                const u32 k = m_catalog.knowledgeIndex(g.subject);
                would       = (k != kNoIndex && (state.knowledge >> k & 1u) == 0u) ? 1.0f : 0.0f;
                break;
            }
            case GrantKind::Unlock: {
                const u32 u = m_catalog.unlockIndex(g.subject);
                would       = (u != kNoIndex && (state.unlocks >> u & 1u) == 0u) ? 1.0f : 0.0f;
                break;
            }
            case GrantKind::Practice: {
                const u32 s = m_catalog.skillIndex(g.subject);
                would       = s != kNoIndex ? std::min(g.amount, std::max(pointsForLevel(m_config.maxLevel) - state.points[s], 0.0f)) : 0.0f;
                break;
            }
        }
        result.applied[i] = would;
        anything          = anything || would > 0.0f;
    }
    result.status = anything ? AcquireStatus::Granted : AcquireStatus::NothingNew;
    return result;
}

AcquireResult ProgressionWorld::preview(CharacterId id, DefId source) const {
    AcquireResult result{};
    const u32 index = m_catalog.sourceIndex(source);
    if (index == kNoIndex) {
        return result; // UnknownSource
    }
    const Record* record = find(id);
    if (record == nullptr) {
        result.status = AcquireStatus::UnknownCharacter;
        return result;
    }
    return evaluate(*record, index);
}

AcquireResult ProgressionWorld::acquire(CharacterId id, DefId source) {
    AcquireResult result{};
    const u32 sourceIndex = m_catalog.sourceIndex(source);
    if (sourceIndex == kNoIndex) {
        return result; // UnknownSource
    }
    Record* record = find(id);
    if (record == nullptr) {
        result.status = AcquireStatus::UnknownCharacter;
        return result;
    }
    result = evaluate(*record, sourceIndex);
    if (result.status != AcquireStatus::Granted) {
        return result;
    }
    const SourceDef& def  = m_catalog.sources()[sourceIndex];
    CharacterState& state = record->state;
    for (usize i = 0; i < def.grantCount; ++i) {
        const Grant& g = def.grants[i];
        f32 applied    = 0.0f;
        switch (g.kind) {
            case GrantKind::Growth:
                applied = std::min(g.amount, growthRoom(state, index(g.stat)));
                state.growth[index(g.stat)] += applied;
                break;
            case GrantKind::Knowledge: {
                const u64 bit = u64{1} << m_catalog.knowledgeIndex(g.subject);
                applied       = (state.knowledge & bit) == 0u ? 1.0f : 0.0f;
                state.knowledge |= bit;
                break;
            }
            case GrantKind::Unlock: {
                const u64 bit = u64{1} << m_catalog.unlockIndex(g.subject);
                applied       = (state.unlocks & bit) == 0u ? 1.0f : 0.0f;
                state.unlocks |= bit;
                break;
            }
            case GrantKind::Practice: {
                // A lesson: points that no practice earned. They do not count
                // as practice for a requirement that asks for it.
                f32& points = state.points[m_catalog.skillIndex(g.subject)];
                applied     = std::min(g.amount, std::max(pointsForLevel(m_config.maxLevel) - points, 0.0f));
                points     += applied;
                break;
            }
        }
        result.applied[i] = applied;
    }
    ++state.sourceUses[sourceIndex];
    result.uses = state.sourceUses[sourceIndex];
    sync(*record);
    return result;
}

u16 ProgressionWorld::sourceUses(CharacterId id, DefId source) const noexcept {
    const Record* record = find(id);
    const u32 index      = m_catalog.sourceIndex(source);
    return (record != nullptr && index != kNoIndex) ? record->state.sourceUses[index] : u16{0};
}

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------
// Layout, little-endian (version 1):
//   u32 magic, u16 version, u16 reserved (0), u64 character, f64 totalPractice
//   u16 stats        then per stat: f32 origin, f32 growth
//   u16 attributes   then per attribute: f32 meter, u8 organic points
//   u16 skills       then per skill with anything in it: u32 id, f32 points, f32 fresh
//   u16 knowledge    then per known item: u32 id
//   u16 unlocks      then per unlock: u32 id
//   u16 sources      then per source used: u32 id, u16 uses
//   u64 FNV-1a of everything before it
// Definitions are named by their stable ids, never by their position: the
// catalog may grow and be reordered between a save and a load.
bool ProgressionWorld::save(CharacterId id, std::vector<u8>& out) const {
    out.clear();
    const Record* record = find(id);
    if (record == nullptr) {
        return false;
    }
    const CharacterState& state = record->state;
    put32(out, kSaveMagic);
    put16(out, kSaveVersion);
    put16(out, 0u);
    put64(out, state.id);
    putF64(out, state.totalPractice);

    put16(out, static_cast<u16>(kStatCount));
    for (usize i = 0; i < kStatCount; ++i) {
        putF32(out, state.origin[i]);
        putF32(out, state.growth[i]);
    }
    put16(out, static_cast<u16>(kAttributeCount));
    for (usize i = 0; i < kAttributeCount; ++i) {
        putF32(out, state.attributeMeter[i]);
        put8(out, state.organicPoints[i]);
    }

    // A skill's freshness is written as it is now: time that passed since its
    // last use counts before the save, not after the load.
    const std::span<const SkillDef> skills = m_catalog.skills();
    const f32 budget                       = std::max(m_config.freshBudget, 0.0f);
    put16(out, static_cast<u16>(skills.size()));
    for (usize i = 0; i < skills.size(); ++i) {
        const f64 rested = std::max(m_clock - record->freshStamp[i], 0.0) * static_cast<f64>(std::max(m_config.freshPerSecond, 0.0f));
        put32(out, skills[i].id);
        putF32(out, state.points[i]);
        putF32(out, static_cast<f32>(std::min(static_cast<f64>(budget), static_cast<f64>(state.fresh[i]) + rested)));
    }

    const std::span<const KnowledgeDef> knowledge = m_catalog.knowledge();
    put16(out, static_cast<u16>(std::popcount(state.knowledge)));
    for (usize i = 0; i < knowledge.size(); ++i) {
        if ((state.knowledge >> i & 1u) != 0u) {
            put32(out, knowledge[i].id);
        }
    }
    const std::span<const UnlockDef> unlocks = m_catalog.unlocks();
    put16(out, static_cast<u16>(std::popcount(state.unlocks)));
    for (usize i = 0; i < unlocks.size(); ++i) {
        if ((state.unlocks >> i & 1u) != 0u) {
            put32(out, unlocks[i].id);
        }
    }
    const std::span<const SourceDef> sources = m_catalog.sources();
    u16 used = 0;
    for (usize i = 0; i < sources.size(); ++i) {
        used = static_cast<u16>(used + (state.sourceUses[i] > 0u ? 1u : 0u));
    }
    put16(out, used);
    for (usize i = 0; i < sources.size(); ++i) {
        if (state.sourceUses[i] > 0u) {
            put32(out, sources[i].id);
            put16(out, state.sourceUses[i]);
        }
    }
    put64(out, checksum(out));
    return true;
}

RestoreResult ProgressionWorld::restore(std::span<const u8> data) {
    RestoreResult result{};
    constexpr usize kHeader = 4 + 2 + 2 + 8 + 8;
    if (data.size() < kHeader + 8) {
        return result; // TooShort
    }
    Reader in{data.first(data.size() - 8)};
    if (in.get32() != kSaveMagic) {
        result.status = RestoreStatus::BadMagic;
        return result;
    }
    if (in.get16() != kSaveVersion) {
        result.status = RestoreStatus::BadVersion;
        return result;
    }
    Reader tail{data.last(8)};
    if (tail.get64() != checksum(data.first(data.size() - 8))) {
        result.status = RestoreStatus::BadChecksum;
        return result;
    }
    const auto fail = [&result](RestoreStatus status) {
        result.status = status;
        return result;
    };

    // Everything is read into a state of its own and checked; the world is
    // touched only once all of it stood.
    CharacterState state{};
    const u16 reserved  = in.get16();
    state.id            = in.get64();
    state.totalPractice = in.getF64();
    if (reserved != 0u) {
        return fail(RestoreStatus::BadLayout);
    }
    if (state.id == kNoCharacter) {
        return fail(RestoreStatus::BadCharacter);
    }
    if (!std::isfinite(state.totalPractice) || state.totalPractice < 0.0) {
        return fail(RestoreStatus::InvalidValue);
    }

    if (in.get16() != kStatCount || !in.has(kStatCount * 8u)) {
        return fail(RestoreStatus::BadLayout);
    }
    for (usize i = 0; i < kStatCount; ++i) {
        state.origin[i] = in.getF32();
        state.growth[i] = in.getF32();
        if (!validOrigin(i, state.origin[i]) || !validAmount(state.growth[i]) ||
            state.growth[i] > m_config.growthCap(static_cast<Stat>(i))) {
            return fail(RestoreStatus::InvalidValue);
        }
    }
    if (in.get16() != kAttributeCount || !in.has(kAttributeCount * 5u)) {
        return fail(RestoreStatus::BadLayout);
    }
    for (usize i = 0; i < kAttributeCount; ++i) {
        state.attributeMeter[i] = in.getF32();
        state.organicPoints[i]  = in.get8();
        if (!validAmount(state.attributeMeter[i]) || state.attributeMeter[i] > kMaxMeter ||
            state.organicPoints[i] > m_config.maxOrganicPoints) {
            return fail(RestoreStatus::InvalidValue);
        }
    }

    const f32 top    = pointsForLevel(m_config.maxLevel);
    const f32 budget = std::max(m_config.freshBudget, 0.0f);
    state.fresh.fill(budget); // a skill the save does not speak of is as new
    const u16 skillCount = in.get16();
    if (!in.ok || skillCount > kMaxSkills || !in.has(static_cast<usize>(skillCount) * 12u)) {
        return fail(RestoreStatus::BadLayout);
    }
    u32 seenSkills = 0;
    for (u16 i = 0; i < skillCount; ++i) {
        const u32 s      = m_catalog.skillIndex(in.get32());
        const f32 points = in.getF32();
        const f32 fresh  = in.getF32();
        if (s == kNoIndex) {
            return fail(RestoreStatus::UnknownDefinition);
        }
        if ((seenSkills >> s & 1u) != 0u) {
            return fail(RestoreStatus::Duplicate);
        }
        seenSkills |= 1u << s;
        if (!validAmount(points) || points > top || !validAmount(fresh) || fresh > budget) {
            return fail(RestoreStatus::InvalidValue);
        }
        state.points[s] = points;
        state.fresh[s]  = fresh;
    }

    const u16 knowledgeCount = in.get16();
    if (!in.ok || knowledgeCount > kMaxKnowledge || !in.has(static_cast<usize>(knowledgeCount) * 4u)) {
        return fail(RestoreStatus::BadLayout);
    }
    for (u16 i = 0; i < knowledgeCount; ++i) {
        const u32 k = m_catalog.knowledgeIndex(in.get32());
        if (k == kNoIndex) {
            return fail(RestoreStatus::UnknownDefinition);
        }
        if ((state.knowledge >> k & 1u) != 0u) {
            return fail(RestoreStatus::Duplicate);
        }
        state.knowledge |= u64{1} << k;
    }
    const u16 unlockCount = in.get16();
    if (!in.ok || unlockCount > kMaxUnlocks || !in.has(static_cast<usize>(unlockCount) * 4u)) {
        return fail(RestoreStatus::BadLayout);
    }
    for (u16 i = 0; i < unlockCount; ++i) {
        const u32 u = m_catalog.unlockIndex(in.get32());
        if (u == kNoIndex) {
            return fail(RestoreStatus::UnknownDefinition);
        }
        if ((state.unlocks >> u & 1u) != 0u) {
            return fail(RestoreStatus::Duplicate);
        }
        state.unlocks |= u64{1} << u;
    }
    const u16 sourceCount = in.get16();
    if (!in.ok || sourceCount > kMaxSources || !in.has(static_cast<usize>(sourceCount) * 6u)) {
        return fail(RestoreStatus::BadLayout);
    }
    for (u16 i = 0; i < sourceCount; ++i) {
        const u32 index = m_catalog.sourceIndex(in.get32());
        const u16 uses  = in.get16();
        if (index == kNoIndex) {
            return fail(RestoreStatus::UnknownDefinition);
        }
        if (state.sourceUses[index] != 0u) {
            return fail(RestoreStatus::Duplicate);
        }
        if (uses == 0u || uses > m_catalog.sources()[index].maxUses) {
            return fail(RestoreStatus::InvalidValue);
        }
        state.sourceUses[index] = uses;
    }
    if (!in.ok || in.at != in.data.size()) {
        return fail(RestoreStatus::BadLayout); // bytes left over, or fewer than the counts promised
    }

    // It stood. The character it names takes it, keeping only who plays it.
    Record* record = find(state.id);
    if (record == nullptr) {
        if (m_records.size() >= kMaxCharacters) {
            return fail(RestoreStatus::StoreFull);
        }
        record             = &m_records.emplace_back();
        m_stats.characters = static_cast<u32>(m_records.size());
    }
    record->state = state;
    record->freshStamp.fill(m_clock);
    record->actions = {};
    record->repeats = {};
    sync(*record);
    result.status    = RestoreStatus::Ok;
    result.character = state.id;
    return result;
}

} // namespace agi::progression
