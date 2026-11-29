#include "agi/rpg/RpgWorld.hpp"

#include <algorithm>
#include <cmath>

namespace agi::rpg {

namespace {

// Bounds that keep every product finite whatever is asked: a magnitude, a
// base value and a single hit are far below what f32 holds exactly enough.
constexpr f32 kMaxMagnitude     = 1.0e6f;
constexpr f32 kMaxDamage        = 1.0e9f;
constexpr f32 kMaxPercentFactor = 10.0f;  // the summed percents of one stat multiply it by at most this
constexpr f32 kLongAgo          = 1.0e6f; // seconds: "spent so long ago that recovery is not waiting"
constexpr f32 kNoDuration       = 1.0e9f; // effectRemaining() of an effect that does not expire

struct Limits {
    f32 lo;
    f32 hi;
};

// Limits of an effective value. Resistances are clamped again, to the
// configured caps, where they are used.
[[nodiscard]] constexpr Limits limitsOf(usize stat) noexcept {
    if (stat < kAttributeCount) {
        return {0.0f, kMaxAttribute};
    }
    switch (static_cast<Stat>(stat)) {
        case Stat::MaxHealth:
        case Stat::MaxMana:
        case Stat::MaxStamina:    return {1.0f, 1.0e5f};
        case Stat::HealthRegen:
        case Stat::ManaRegen:
        case Stat::StaminaRegen:  return {0.0f, 1.0e3f};
        case Stat::PhysicalPower:
        case Stat::ArcanePower:   return {0.25f, 4.0f};
        case Stat::SustainCost:   return {0.4f, 1.6f};
        case Stat::Armor:         return {0.0f, 1.0e4f};
        case Stat::MoveSpeed:
        case Stat::JumpHeight:    return {0.1f, 8.0f};
        default:                  return {-1.0f, 1.0f}; // resistances
    }
}

[[nodiscard]] bool validAmount(f32 amount) noexcept { return std::isfinite(amount) && amount >= 0.0f; }
[[nodiscard]] usize index(Stat s) noexcept { return static_cast<usize>(s); }
[[nodiscard]] usize index(Resource r) noexcept { return static_cast<usize>(r); }

} // namespace

std::string_view statName(Stat stat) noexcept {
    switch (stat) {
        case Stat::Strength:       return "Força";
        case Stat::Vigor:          return "Vigor";
        case Stat::Constitution:   return "Constituição";
        case Stat::Dexterity:      return "Destreza";
        case Stat::Intelligence:   return "Inteligência";
        case Stat::Will:           return "Vontade";
        case Stat::Perception:     return "Percepção";
        case Stat::MaxHealth:      return "vida máxima";
        case Stat::MaxMana:        return "mana máxima";
        case Stat::MaxStamina:     return "stamina máxima";
        case Stat::HealthRegen:    return "regeneração de vida";
        case Stat::ManaRegen:      return "regeneração de mana";
        case Stat::StaminaRegen:   return "regeneração de stamina";
        case Stat::PhysicalPower:  return "poder físico";
        case Stat::ArcanePower:    return "poder arcano";
        case Stat::SustainCost:    return "custo de sustentação";
        case Stat::Armor:          return "defesa física";
        case Stat::MoveSpeed:      return "velocidade";
        case Stat::JumpHeight:     return "salto";
        case Stat::ResistSlashing: return "resistência a corte";
        case Stat::ResistPiercing: return "resistência a perfuração";
        case Stat::ResistBlunt:    return "resistência a contusão";
        case Stat::ResistFire:     return "resistência a fogo";
        case Stat::ResistFrost:    return "resistência a frio";
        case Stat::ResistElectric: return "resistência a eletricidade";
        case Stat::ResistArcane:   return "resistência arcana";
    }
    return "?";
}

std::string_view resourceName(Resource resource) noexcept {
    switch (resource) {
        case Resource::Health:  return "vida";
        case Resource::Mana:    return "mana";
        case Resource::Stamina: return "stamina";
    }
    return "?";
}

std::string_view damageTypeName(DamageType type) noexcept {
    switch (type) {
        case DamageType::Slashing: return "cortante";
        case DamageType::Piercing: return "perfurante";
        case DamageType::Blunt:    return "contundente";
        case DamageType::Fire:     return "fogo";
        case DamageType::Frost:    return "frio";
        case DamageType::Electric: return "elétrico";
        case DamageType::Arcane:   return "arcano";
    }
    return "?";
}

std::string_view damageCauseName(DamageCause cause) noexcept {
    switch (cause) {
        case DamageCause::Melee:         return "golpe";
        case DamageCause::Manifestation: return "manifestação";
        case DamageCause::Impact:        return "impacto";
        case DamageCause::Fall:          return "queda";
        case DamageCause::Experiment:    return "bancada";
        case DamageCause::Exposure:      return "exposição";
        case DamageCause::Discharge:     return "descarga";
    }
    return "?";
}

std::string_view damageStatusName(DamageStatus status) noexcept {
    switch (status) {
        case DamageStatus::Applied:        return "aplicado";
        case DamageStatus::NoDamage:       return "sem dano";
        case DamageStatus::Immune:         return "imune";
        case DamageStatus::Duplicate:      return "já contado";
        case DamageStatus::TargetDead:     return "alvo derrotado";
        case DamageStatus::InvalidTarget:  return "alvo inválido";
        case DamageStatus::InvalidRequest: return "pedido inválido";
    }
    return "?";
}

f32 ImpactDamage::fromEnergy(f32 energyJoules) const noexcept {
    if (!std::isfinite(energyJoules) || !(energyJoules > minEnergy)) {
        return 0.0f;
    }
    const f32 damage = std::max(damagePerJoule, 0.0f) * (energyJoules - minEnergy);
    return std::isfinite(damage) ? std::min(damage, std::max(maxDamage, 0.0f)) : std::max(maxDamage, 0.0f);
}

RpgWorld::RpgWorld(const RpgConfig& config) : m_config(config) {
    m_combatants.reserve(32);
    m_effects.reserve(kMaxEffects);
    m_links.reserve(64);
    m_dirty.reserve(32);
    m_hitOverflow.reserve(64);
}

// ---------------------------------------------------------------------------
// Derivation: effective values from fundamental ones and the active effects
// ---------------------------------------------------------------------------
// Always from the base and the whole list of effects, never from the previous
// effective value: applying and removing an effect any number of times cannot
// drift. Called only when something that feeds it changed.
void RpgWorld::derive(Combatant& c, CombatantHandle handle) const noexcept {
    std::array<f32, kStatCount> flat{};
    std::array<f32, kStatCount> percent{};
    for (const ActiveEffect& effect : m_effects.dense()) {
        if (effect.desc.target == handle) {
            (effect.desc.op == ModifierOp::Flat ? flat : percent)[index(effect.desc.stat)] += effect.desc.magnitude;
        }
    }
    const auto finish = [&](usize i, f32 value) noexcept {
        const Limits limits = limitsOf(i);
        const f32 factor    = std::clamp(1.0f + percent[i], 0.0f, kMaxPercentFactor);
        const f32 result    = (value + flat[i]) * factor;
        c.stats[i]          = std::isfinite(result) ? std::clamp(result, limits.lo, limits.hi) : limits.lo;
    };

    for (usize i = 0; i < kAttributeCount; ++i) {
        finish(i, c.base[i]);
    }
    const f32 reference    = m_config.attributeReference;
    const f32 strength     = c.stat(Stat::Strength);
    const f32 vigor        = c.stat(Stat::Vigor);
    const f32 constitution = c.stat(Stat::Constitution);
    const f32 intelligence = c.stat(Stat::Intelligence);
    const f32 will         = c.stat(Stat::Will);

    std::array<f32, kStatCount> formula{};
    formula[index(Stat::MaxHealth)]     = m_config.healthBase + m_config.healthPerConstitution * constitution;
    formula[index(Stat::MaxMana)]       = m_config.manaBase + m_config.manaPerIntelligence * intelligence;
    formula[index(Stat::MaxStamina)]    = m_config.staminaBase + m_config.staminaPerVigor * vigor;
    formula[index(Stat::HealthRegen)]   = m_config.healthRegenPerConstitution * constitution;
    formula[index(Stat::ManaRegen)]     = m_config.manaRegenBase + m_config.manaRegenPerWill * will;
    formula[index(Stat::StaminaRegen)]  = m_config.staminaRegenBase + m_config.staminaRegenPerVigor * vigor;
    formula[index(Stat::PhysicalPower)] = 1.0f + m_config.powerPerStrength * (strength - reference);
    formula[index(Stat::ArcanePower)]   = 1.0f + m_config.powerPerIntelligence * (intelligence - reference);
    formula[index(Stat::SustainCost)]   = 1.0f - m_config.sustainPerWill * (will - reference);
    formula[index(Stat::MoveSpeed)]     = 1.0f;
    formula[index(Stat::JumpHeight)]    = 1.0f;
    for (usize i = kAttributeCount; i < kStatCount; ++i) {
        finish(i, formula[i] + c.base[i]);
    }

    // A maximum that changed: the amount stays, clamped. Nothing is healed.
    for (usize r = 0; r < kResourceCount; ++r) {
        c.current[r] = std::min(c.current[r], c.stats[index(Stat::MaxHealth) + r]);
    }
}

// ---------------------------------------------------------------------------
// Identity
// ---------------------------------------------------------------------------
CombatantHandle RpgWorld::create(const CombatantDesc& desc) {
    Combatant c{};
    for (usize i = 0; i < kStatCount; ++i) {
        if (!std::isfinite(desc.base[i])) {
            return {};
        }
        c.base[i] = i < kAttributeCount ? std::clamp(desc.base[i], 0.0f, kMaxAttribute)
                                        : std::clamp(desc.base[i], -kMaxMagnitude, kMaxMagnitude);
    }
    c.actor      = m_nextActor++;
    c.immunities = desc.immunities;
    c.sinceSpent.fill(kLongAgo);
    const CombatantHandle handle = m_combatants.insert(c);
    Combatant& stored            = *m_combatants.get(handle);
    stored.current.fill(1.0e9f); // derive() clamps them to the maxima: born full
    derive(stored, handle);
    return handle;
}

bool RpgWorld::destroy(CombatantHandle handle) {
    if (!m_combatants.contains(handle)) {
        return false;
    }
    removeEffectsWhere(handle, 0u, 0u);
    unlinkBodies(handle);
    forgetOverflowHits(handle);
    m_combatants.erase(handle);
    return true;
}

void RpgWorld::clear() {
    m_combatants.clear();
    m_effects.clear();
    m_links.clear();
    m_dirty.clear();
    m_hitOverflow.clear();
}

bool RpgWorld::isAlive(CombatantHandle handle) const noexcept {
    const Combatant* c = m_combatants.get(handle);
    return c != nullptr && c->alive;
}

ActorId RpgWorld::actorOf(CombatantHandle handle) const noexcept {
    const Combatant* c = m_combatants.get(handle);
    return c != nullptr ? c->actor : kNoActor;
}

CombatantHandle RpgWorld::findByActor(ActorId actor) const noexcept {
    if (actor == kNoActor) {
        return {};
    }
    const std::span<const Combatant> all = m_combatants.dense();
    for (usize i = 0; i < all.size(); ++i) {
        if (all[i].actor == actor) {
            return m_combatants.handleAt(i);
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// Physical representation
// ---------------------------------------------------------------------------
bool RpgWorld::linkBody(CombatantHandle handle, BodyHandle body) {
    if (!m_combatants.contains(handle) || body.isNull()) {
        return false;
    }
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_links.begin(), m_links.end(), bits,
                                      [](const BodyLink& link, u64 key) noexcept { return link.body < key; });
    if (it != m_links.end() && it->body == bits) {
        it->combatant = handle; // a body belongs to one combatant
    } else {
        m_links.insert(it, BodyLink{bits, handle});
    }
    return true;
}

void RpgWorld::unlinkBody(BodyHandle body) noexcept {
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_links.begin(), m_links.end(), bits,
                                      [](const BodyLink& link, u64 key) noexcept { return link.body < key; });
    if (it != m_links.end() && it->body == bits) {
        m_links.erase(it);
    }
}

void RpgWorld::unlinkBodies(CombatantHandle handle) noexcept {
    m_links.erase(std::remove_if(m_links.begin(), m_links.end(),
                                 [handle](const BodyLink& link) noexcept { return link.combatant == handle; }),
                  m_links.end());
}

CombatantHandle RpgWorld::combatantOfBody(BodyHandle body) const noexcept {
    if (body.isNull() || m_links.empty()) {
        return {};
    }
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_links.begin(), m_links.end(), bits,
                                      [](const BodyLink& link, u64 key) noexcept { return link.body < key; });
    return (it != m_links.end() && it->body == bits && m_combatants.contains(it->combatant)) ? it->combatant
                                                                                               : CombatantHandle{};
}

// ---------------------------------------------------------------------------
// Attributes and resources
// ---------------------------------------------------------------------------
bool RpgWorld::setBase(CombatantHandle handle, Stat stat, f32 value) {
    Combatant* c = m_combatants.get(handle);
    if (c == nullptr || !std::isfinite(value) || index(stat) >= kStatCount) {
        return false;
    }
    c->base[index(stat)] = index(stat) < kAttributeCount ? std::clamp(value, 0.0f, kMaxAttribute)
                                                         : std::clamp(value, -kMaxMagnitude, kMaxMagnitude);
    derive(*c, handle);
    return true;
}

bool RpgWorld::setBases(CombatantHandle handle, const std::array<f32, kStatCount>& values) {
    Combatant* c = m_combatants.get(handle);
    if (c == nullptr) {
        return false;
    }
    for (const f32 value : values) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    for (usize i = 0; i < kStatCount; ++i) {
        c->base[i] = i < kAttributeCount ? std::clamp(values[i], 0.0f, kMaxAttribute) : std::clamp(values[i], -kMaxMagnitude, kMaxMagnitude);
    }
    derive(*c, handle);
    return true;
}

bool RpgWorld::setImmunities(CombatantHandle handle, u8 immunities) noexcept {
    Combatant* c = m_combatants.get(handle);
    if (c == nullptr) {
        return false;
    }
    c->immunities = immunities;
    return true;
}

f32 RpgWorld::stat(CombatantHandle handle, Stat stat) const noexcept {
    const Combatant* c = m_combatants.get(handle);
    return (c != nullptr && index(stat) < kStatCount) ? c->stats[index(stat)] : 0.0f;
}

f32 RpgWorld::resource(CombatantHandle handle, Resource resource) const noexcept {
    const Combatant* c = m_combatants.get(handle);
    return c != nullptr ? c->current[index(resource)] : 0.0f;
}

f32 RpgWorld::resourceMax(CombatantHandle handle, Resource resource) const noexcept {
    const Combatant* c = m_combatants.get(handle);
    return c != nullptr ? c->resourceMax(resource) : 0.0f;
}

bool RpgWorld::canSpend(CombatantHandle handle, Resource resource, f32 amount) const noexcept {
    const Combatant* c = m_combatants.get(handle);
    return c != nullptr && c->alive && resource != Resource::Health && validAmount(amount) &&
           c->current[index(resource)] >= amount;
}

bool RpgWorld::spend(CombatantHandle handle, Resource resource, f32 amount) noexcept {
    if (!canSpend(handle, resource, amount)) {
        return false;
    }
    Combatant& c = *m_combatants.get(handle);
    if (amount > 0.0f) {
        c.current[index(resource)]   -= amount; // canSpend: it was all there, so this stays >= 0
        c.sinceSpent[index(resource)] = 0.0f;
    }
    return true;
}

f32 RpgWorld::drain(CombatantHandle handle, Resource resource, f32 amount) noexcept {
    Combatant* c = m_combatants.get(handle);
    if (c == nullptr || !c->alive || resource == Resource::Health || !validAmount(amount) || amount == 0.0f) {
        return 0.0f;
    }
    f32& value      = c->current[index(resource)];
    const f32 taken = std::min(amount, value);
    value          -= taken;
    c->sinceSpent[index(resource)] = 0.0f; // also when nothing was left: an effort that found it empty still delays recovery
    return taken;
}

f32 RpgWorld::restore(CombatantHandle handle, Resource resource, f32 amount) noexcept {
    Combatant* c = m_combatants.get(handle);
    if (c == nullptr || !c->alive || !validAmount(amount)) {
        return 0.0f; // the dead are not healed
    }
    f32& value      = c->current[index(resource)];
    const f32 given = std::min(amount, std::max(c->resourceMax(resource) - value, 0.0f));
    value          += given;
    return given;
}

// ---------------------------------------------------------------------------
// Damage
// ---------------------------------------------------------------------------
// True when the hit is new (and now remembered); false when the target has
// already answered it. A remembered hit is never displaced: until v0.6.1 the
// combatant's kRecentHits slots were all there was, and the ninth source to
// strike inside a window took the place of the one closest to being forgotten,
// which could then be answered a second time. A hit that finds every slot
// still in use now goes to a list RpgWorld keeps, for as long as its window.
bool RpgWorld::rememberHit(CombatantHandle handle, Combatant& c, u64 key, f32 window) {
    if (key == 0u || !std::isfinite(window) || window <= 0.0f) {
        return true;
    }
    usize free = Combatant::kRecentHits;
    for (usize i = 0; i < Combatant::kRecentHits; ++i) {
        const Combatant::RecentHit& hit = c.recentHits[i];
        if (hit.remaining > 0.0f) {
            if (hit.key == key) {
                return false;
            }
        } else if (free == Combatant::kRecentHits) {
            free = i;
        }
    }
    if (c.overflowHits > 0u) {
        for (const OverflowHit& hit : m_hitOverflow) {
            if (hit.key == key && hit.target == handle && hit.remaining > 0.0f) {
                return false;
            }
        }
    }
    const f32 remembered = std::min(window, kMaxHitWindow);
    if (free < Combatant::kRecentHits) {
        c.recentHits[free] = {key, remembered};
    } else {
        // Grows only while more distinct hits are live than were ever live
        // before: bounded by what the sources of the game can have in flight.
        m_hitOverflow.push_back({handle, key, remembered});
        if (c.overflowHits < 0xFFFFu) {
            ++c.overflowHits;
        }
    }
    c.hasRecentHits = true;
    return true;
}

void RpgWorld::forgetOverflowHits(CombatantHandle handle) noexcept {
    m_hitOverflow.erase(std::remove_if(m_hitOverflow.begin(), m_hitOverflow.end(),
                                       [handle](const OverflowHit& hit) noexcept { return hit.target == handle; }),
                        m_hitOverflow.end());
    if (Combatant* c = m_combatants.get(handle)) {
        c->overflowHits = 0;
    }
}

void RpgWorld::kill(CombatantHandle handle, Combatant& c) noexcept {
    c.alive                             = false;
    c.current[index(Resource::Health)] = 0.0f;
    ++c.deaths;
    // No influence outlives its bearer: every effect on the dead ends here.
    // What it wears is not an influence: it stays on.
    if (removeEffectsWhere(handle, 0u, 0u, kEffectWorn) == 0u) {
        return;
    }
    derive(*m_combatants.get(handle), handle);
}

DamageResult RpgWorld::applyDamage(const DamageRequest& request) {
    DamageResult result{};

    // 1. Validation.
    Combatant* target = m_combatants.get(request.target);
    if (target == nullptr) {
        result.status = DamageStatus::InvalidTarget;
        return result;
    }
    result.healthAfter = target->current[index(Resource::Health)];
    if (request.componentCount == 0u || request.componentCount > DamageRequest::kMaxComponents ||
        !validAmount(request.scale) || !validAmount(request.guardCostScale)) {
        return result; // InvalidRequest
    }
    f32 largest = -1.0f;
    for (usize i = 0; i < request.componentCount; ++i) {
        const DamageComponent& part = request.components[i];
        if (!validAmount(part.amount) || static_cast<usize>(part.type) >= kDamageTypeCount) {
            result.asked = 0.0f;
            return result; // InvalidRequest
        }
        result.asked += part.amount;
        if (part.amount > largest) {
            largest     = part.amount;
            result.type = part.type;
        }
    }
    if (!target->alive) {
        result.status = DamageStatus::TargetDead;
        return result;
    }
    if (!rememberHit(request.target, *target, request.hitKey, request.hitWindow)) {
        result.status = DamageStatus::Duplicate;
        return result;
    }

    // 2. Offence. The power is read when the blow lands; what a manifestation
    // carries was folded into its intensity when it was cast.
    Combatant* instigator   = m_combatants.get(request.instigator);
    const f32 physicalPower = (request.cause == DamageCause::Melee && instigator != nullptr)
        ? instigator->stat(Stat::PhysicalPower) : 1.0f;
    std::array<f32, DamageRequest::kMaxComponents> parts{};
    for (usize i = 0; i < request.componentCount; ++i) {
        const DamageComponent& part = request.components[i];
        const f32 scaled = part.amount * request.scale * (isPhysical(part.type) ? physicalPower : 1.0f);
        parts[i]         = std::isfinite(scaled) ? std::min(scaled, kMaxDamage) : kMaxDamage;
        result.offense  += parts[i];
    }

    // 3. Active guard.
    if (request.guarded) {
        std::array<f32, DamageRequest::kMaxComponents> stopped{};
        f32 stoppable = 0.0f;
        for (usize i = 0; i < request.componentCount; ++i) {
            const f32 efficiency = std::clamp(m_config.blockEfficiency[static_cast<usize>(request.components[i].type)], 0.0f, 1.0f);
            stopped[i]           = parts[i] * efficiency;
            stoppable           += stopped[i];
        }
        if (stoppable > 0.0f) {
            f32& stamina   = target->current[index(Resource::Stamina)];
            const f32 cost = std::max(m_config.blockStaminaPerDamage, 0.0f) * std::clamp(request.guardCostScale, 0.25f, 4.0f) * stoppable;
            f32 share      = 1.0f;
            if (cost > stamina) {
                share              = stamina / cost; // cost > stamina >= 0, so cost > 0
                result.guardBroken = true;
            }
            const f32 paid = std::min(cost * share, stamina);
            if (paid > 0.0f) {
                stamina -= paid;
                target->sinceSpent[index(Resource::Stamina)] = 0.0f;
            }
            result.staminaSpent = paid;
            for (usize i = 0; i < request.componentCount; ++i) {
                const f32 taken = stopped[i] * share;
                parts[i]       -= taken;
                result.blocked += taken;
            }
        }
    }

    // 4 and 5. Armour on what is physical, then the resistance of each type.
    const f32 armorFactor = physicalFactor(request.target);
    const f32 lowest      = -std::max(m_config.maxVulnerability, 0.0f);
    const f32 highest     = std::clamp(m_config.maxResistance, 0.0f, 1.0f);
    f32  total            = 0.0f;
    bool allImmune        = true;
    for (usize i = 0; i < request.componentCount; ++i) {
        const DamageType type = request.components[i].type;
        if ((target->immunities & immunityBit(type)) != 0u) {
            continue; // nothing of this component gets through
        }
        allImmune = false;
        f32 part  = parts[i];
        if (isPhysical(type)) {
            part *= armorFactor;
        }
        part  *= 1.0f - std::clamp(target->stat(resistanceStat(type)), lowest, highest);
        total += part;
    }
    if (!std::isfinite(total) || total < 0.0f) {
        total = 0.0f; // nothing above can produce it; a negative total must never heal
    }
    result.mitigated = result.offense - result.blocked - total; // negative: a vulnerability added to the hit

    // 6. Health.
    f32& health    = target->current[index(Resource::Health)];
    result.applied = std::min(total, health);
    health        -= result.applied;
    if (result.applied > 0.0f) {
        target->sinceSpent[index(Resource::Health)] = 0.0f;
        target->damageTaken += result.applied;
        if (instigator != nullptr) {
            instigator->damageDealt += result.applied;
        }
        target->lastDamage = DamageRecord{request.instigator, request.origin, result.applied, result.type,
                                          static_cast<u8>(request.cause), request.reflections, false};
    }
    result.healthAfter = health;
    result.status      = result.applied > 0.0f ? DamageStatus::Applied
                       : (allImmune && result.offense > 0.0f) ? DamageStatus::Immune : DamageStatus::NoDamage;

    // 7. Death, once.
    if (result.applied > 0.0f && health <= 0.0f) {
        result.killed             = true;
        target->lastDamage.lethal = true;
        if (instigator != nullptr && instigator != target) {
            ++instigator->kills;
        }
        kill(request.target, *target);
    }
    return result;
}

// ---------------------------------------------------------------------------
// Effects
// ---------------------------------------------------------------------------
EffectHandle RpgWorld::addEffect(const EffectDesc& in) {
    Combatant* target = m_combatants.get(in.target);
    if (target == nullptr || (!target->alive && (in.flags & kEffectWorn) == 0u) || in.group == 0u || index(in.stat) >= kStatCount ||
        !std::isfinite(in.magnitude) || !std::isfinite(in.duration)) {
        return {};
    }
    EffectDesc desc = in;
    desc.magnitude  = std::clamp(desc.magnitude, -kMaxMagnitude, kMaxMagnitude);
    desc.maxStacks  = std::max<u8>(desc.maxStacks, 1u);

    // What the target already has of this same effect on this same stat.
    u32          instances = 0;
    EffectHandle oldest{};
    u32          oldestSerial = 0;
    const std::span<const ActiveEffect> all = m_effects.dense();
    for (usize i = 0; i < all.size(); ++i) {
        const ActiveEffect& e = all[i];
        if (e.desc.target == desc.target && e.desc.group == desc.group && e.desc.stat == desc.stat && e.desc.op == desc.op) {
            ++instances;
            if (oldest.isNull() || e.serial < oldestSerial) {
                oldest       = m_effects.handleAt(i);
                oldestSerial = e.serial;
            }
        }
    }
    if (instances > 0u) {
        ActiveEffect& existing = *m_effects.get(oldest);
        switch (desc.rule) {
            case StackRule::Replace:
                existing.desc      = desc;
                existing.remaining = desc.duration;
                derive(*target, desc.target);
                return oldest;
            case StackRule::Refresh:
                existing.desc.duration = desc.duration;
                existing.remaining     = desc.duration;
                return oldest;
            case StackRule::Stack:
                if (instances >= desc.maxStacks) {
                    existing.desc.duration = desc.duration;
                    existing.remaining     = desc.duration;
                    return oldest;
                }
                break;
        }
    }
    if (m_effects.size() >= kMaxEffects) {
        return {};
    }
    const EffectHandle handle = m_effects.insert(ActiveEffect{desc, desc.duration, m_nextEffectSerial++});
    derive(*target, desc.target);
    return handle;
}

bool RpgWorld::removeEffect(EffectHandle handle) {
    const ActiveEffect* effect = m_effects.get(handle);
    if (effect == nullptr) {
        return false;
    }
    const CombatantHandle target = effect->desc.target;
    m_effects.erase(handle);
    if (Combatant* c = m_combatants.get(target)) {
        derive(*c, target);
    }
    return true;
}

// Ends the effects on `target` of `group` (0: any group) that carry every bit
// of `requiredFlags` and none of `keptFlags`. Does not derive: the callers do, once.
u32 RpgWorld::removeEffectsWhere(CombatantHandle target, u32 group, u8 requiredFlags, u8 keptFlags) {
    u32 removed = 0;
    for (usize i = 0; i < m_effects.size();) {
        const ActiveEffect& e = m_effects.atDense(i);
        if (e.desc.target == target && (group == 0u || e.desc.group == group) &&
            (e.desc.flags & requiredFlags) == requiredFlags && (e.desc.flags & keptFlags) == 0u) {
            m_effects.erase(m_effects.handleAt(i)); // the last one takes this place
            ++removed;
        } else {
            ++i;
        }
    }
    return removed;
}

u32 RpgWorld::removeEffects(CombatantHandle target, u32 group) {
    Combatant* c = m_combatants.get(target);
    if (c == nullptr || group == 0u) {
        return 0;
    }
    const u32 removed = removeEffectsWhere(target, group, 0u);
    if (removed > 0u) {
        derive(*c, target);
    }
    return removed;
}

u32 RpgWorld::dispel(CombatantHandle target) {
    Combatant* c = m_combatants.get(target);
    if (c == nullptr) {
        return 0;
    }
    const u32 removed = removeEffectsWhere(target, 0u, kEffectMagical);
    if (removed > 0u) {
        derive(*c, target);
    }
    return removed;
}

f32 RpgWorld::physicalFactor(CombatantHandle handle) const noexcept {
    const Combatant* c  = m_combatants.get(handle);
    const f32 armorHalf = m_config.armorHalf;
    return (c != nullptr && armorHalf > 0.0f) ? armorHalf / (armorHalf + std::max(c->stat(Stat::Armor), 0.0f)) : 1.0f;
}

bool RpgWorld::hasEffect(CombatantHandle target, u32 group) const noexcept {
    for (const ActiveEffect& e : m_effects.dense()) {
        if (e.desc.target == target && e.desc.group == group) {
            return true;
        }
    }
    return false;
}

f32 RpgWorld::effectRemaining(CombatantHandle target, u32 group) const noexcept {
    f32 longest = 0.0f;
    for (const ActiveEffect& e : m_effects.dense()) {
        if (e.desc.target == target && e.desc.group == group) {
            longest = std::max(longest, e.desc.duration > 0.0f ? e.remaining : kNoDuration);
        }
    }
    return longest;
}

// ---------------------------------------------------------------------------
// Life cycle and time
// ---------------------------------------------------------------------------
bool RpgWorld::reset(CombatantHandle handle) {
    Combatant* c = m_combatants.get(handle);
    if (c == nullptr) {
        return false;
    }
    removeEffectsWhere(handle, 0u, 0u, kEffectWorn); // what it wears stays on
    c->alive       = true;
    c->deaths      = 0;
    c->kills       = 0;
    c->damageTaken = 0.0f;
    c->damageDealt = 0.0f;
    c->lastDamage  = {};
    c->recentHits  = {};
    c->hasRecentHits = false;
    forgetOverflowHits(handle);
    c->sinceSpent.fill(kLongAgo);
    c->current.fill(1.0e9f); // clamped to the maxima by derive()
    derive(*c, handle);
    return true;
}

void RpgWorld::update(f32 dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }

    // 1. Effects that run out. Their targets are derived once, afterwards.
    m_dirty.clear();
    for (usize i = 0; i < m_effects.size();) {
        ActiveEffect& e = m_effects.atDense(i);
        if (e.desc.duration > 0.0f) {
            e.remaining -= dt;
            if (e.remaining <= 0.0f) {
                const CombatantHandle target = e.desc.target;
                if (std::find(m_dirty.begin(), m_dirty.end(), target) == m_dirty.end()) {
                    m_dirty.push_back(target);
                }
                m_effects.erase(m_effects.handleAt(i));
                continue;
            }
        }
        ++i;
    }
    for (const CombatantHandle handle : m_dirty) {
        if (Combatant* c = m_combatants.get(handle)) {
            derive(*c, handle);
        }
    }

    // 2. The memory of answered hits: the ones kept here first, so that each
    // combatant then knows how many of its own are left.
    for (usize i = 0; i < m_hitOverflow.size();) {
        OverflowHit& hit = m_hitOverflow[i];
        hit.remaining   -= dt;
        if (hit.remaining > 0.0f) {
            ++i;
            continue;
        }
        if (Combatant* c = m_combatants.get(hit.target); c != nullptr && c->overflowHits > 0u) {
            --c->overflowHits;
        }
        m_hitOverflow[i] = m_hitOverflow.back();
        m_hitOverflow.pop_back();
    }

    // 3. Recovery.
    for (Combatant& c : m_combatants.dense()) {
        if (c.hasRecentHits) {
            bool any = c.overflowHits > 0u;
            for (Combatant::RecentHit& hit : c.recentHits) {
                if (hit.remaining > 0.0f) {
                    hit.remaining -= dt;
                    any           |= hit.remaining > 0.0f;
                }
            }
            c.hasRecentHits = any;
        }
        if (!c.alive) {
            continue; // the dead recover nothing
        }
        for (usize r = 0; r < kResourceCount; ++r) {
            const f32 before = c.sinceSpent[r];
            c.sinceSpent[r]  = std::min(before + dt, kLongAgo);
            const f32 maximum = c.stats[index(Stat::MaxHealth) + r];
            if (!(c.current[r] < maximum)) {
                continue;
            }
            // Only the part of this tick that lies after the delay recovers:
            // the total over any sequence of ticks is the same.
            const f32 active = std::min(dt, before + dt - std::max(m_config.regenDelay[r], 0.0f));
            if (active > 0.0f) {
                c.current[r] = std::min(maximum, c.current[r] + c.stats[index(Stat::HealthRegen) + r] * active);
            }
        }
    }
}

} // namespace agi::rpg
