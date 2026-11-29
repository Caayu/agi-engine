#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/physics/RigidBody.hpp" // BodyHandle: the explicit link to a physical representation
#include <array>
#include <span>
#include <string_view>
#include <vector>

// AGI RPG Core (v0.6.1): what a participant of gameplay *is* and what happens
// to it. A combatant is a record (identity, life state, attributes, resources,
// resistances), never a class of a hierarchy: the player, a training target,
// an emitter and a future enemy or NPC are the same record with different
// numbers. Damage from every source goes through one pipeline
// (RpgWorld::applyDamage), temporary influences through one list of effects,
// and every result is returned to the caller in the call that produced it:
// nothing authoritative here travels through an event queue.
//
// Depends on core and on the BodyHandle type only. It knows no window,
// renderer, input device, scene file, Arcana or sword: those call it.
//
// Every number in RpgConfig is an experimental default to be judged by
// playing. Formulas, units and limits: docs/V0_6_1_RPG_CORE.md.
namespace agi::rpg {

struct CombatantTag;
struct EffectTag;
// Generational runtime identities (ADR 0003): a handle kept after its
// combatant was destroyed resolves to nothing, also when the slot was reused.
// Not a save identity.
using CombatantHandle = Handle<CombatantTag>;
using EffectHandle    = Handle<EffectTag>;

// The number an actor acts under in the systems that attribute by number.
// It is the same number as arcana::CasterId: RpgWorld issues one per
// combatant (and, on request, to fixtures that act without being combatants),
// counting up and never reusing one, so a number left behind in a manifestation
// by an actor that no longer exists resolves to nobody instead of to whoever
// came later. 0 is nobody.
using ActorId = u32;
inline constexpr ActorId kNoActor = 0u;

// ---------------------------------------------------------------------------
// Attributes, derived properties and resources
// ---------------------------------------------------------------------------
// Everything a combatant can be asked about is a Stat. The first seven are the
// fundamental attributes (an experimental proposal, not canon); the rest are
// derived from them and from what the combatant innately has.
//
// Attributes with a consequence in this version:
//   Strength      power of melee blows
//   Vigor         maximum stamina and how fast it comes back
//   Constitution  maximum health and its slow recovery
//   Intelligence  maximum mana and power of what is cast
//   Will          mana recovery and the price of sustaining an effect
// Dexterity and Perception are declared candidates with no rule yet: nothing
// reads them.
enum class Stat : u8 {
    Strength, Vigor, Constitution, Dexterity, Intelligence, Will, Perception,

    MaxHealth, MaxMana, MaxStamina,          // points
    HealthRegen, ManaRegen, StaminaRegen,    // points per second
    PhysicalPower,                           // multiplies the physical damage of the combatant's melee
    ArcanePower,                             // multiplies the intensity of what the combatant casts
    SustainCost,                             // multiplies the mana drained by effects it sustains
    Armor,                                   // physical defence, points (see RpgConfig::armorHalf)
    MoveSpeed, JumpHeight,                   // scales handed to the character controller
    ResistSlashing, ResistPiercing, ResistBlunt, ResistFire, ResistFrost, ResistElectric, ResistArcane
};
inline constexpr usize kStatCount      = 26;
inline constexpr usize kAttributeCount = 7;

enum class Resource : u8 { Health, Mana, Stamina };
inline constexpr usize kResourceCount = 3;

// Fire, frost and electric are what the elemental layer of v0.6.2 deals: heat
// and cold as exposure over time, electric as pulses (agi::elements reports
// the physics, the game turns it into requests).
enum class DamageType : u8 { Slashing, Piercing, Blunt, Fire, Frost, Electric, Arcane };
inline constexpr usize kDamageTypeCount = 7;

[[nodiscard]] constexpr bool isPhysical(DamageType type) noexcept {
    return type == DamageType::Slashing || type == DamageType::Piercing || type == DamageType::Blunt;
}
[[nodiscard]] constexpr u8 immunityBit(DamageType type) noexcept { return static_cast<u8>(1u << static_cast<u8>(type)); }
[[nodiscard]] constexpr Stat resistanceStat(DamageType type) noexcept {
    return static_cast<Stat>(static_cast<u8>(Stat::ResistSlashing) + static_cast<u8>(type));
}
[[nodiscard]] constexpr Stat maxStat(Resource resource) noexcept {
    return static_cast<Stat>(static_cast<u8>(Stat::MaxHealth) + static_cast<u8>(resource));
}
[[nodiscard]] constexpr Stat regenStat(Resource resource) noexcept {
    return static_cast<Stat>(static_cast<u8>(Stat::HealthRegen) + static_cast<u8>(resource));
}

[[nodiscard]] std::string_view statName(Stat stat) noexcept;
[[nodiscard]] std::string_view resourceName(Resource resource) noexcept;
[[nodiscard]] std::string_view damageTypeName(DamageType type) noexcept;

// Experimental rules. Units: points of health, mana and stamina; seconds.
struct RpgConfig {
    // Attributes are clamped to [0, kMaxAttribute]. At the reference value
    // (an ordinary adult) the powers and the sustain cost are exactly 1.
    f32 attributeReference{10.0f};

    // Maximum = base + perPoint * attribute. 100 at the reference.
    f32 healthBase{40.0f};
    f32 healthPerConstitution{6.0f};
    f32 manaBase{40.0f};
    f32 manaPerIntelligence{6.0f};
    f32 staminaBase{40.0f};
    f32 staminaPerVigor{6.0f};

    // Recovery, points per second = base + perPoint * attribute.
    f32 healthRegenPerConstitution{0.1f}; // 1/s at the reference: slow on purpose
    f32 manaRegenBase{2.0f};
    f32 manaRegenPerWill{0.3f};           // 5/s at the reference
    f32 staminaRegenBase{10.0f};
    f32 staminaRegenPerVigor{1.0f};       // 20/s at the reference
    // Seconds a resource waits after being spent (health: after being
    // damaged) before it starts to come back. Health, mana, stamina.
    std::array<f32, kResourceCount> regenDelay{5.0f, 1.5f, 0.8f};

    // Power = 1 + perPoint * (attribute - reference), clamped to [0.25, 4].
    f32 powerPerStrength{0.03f};
    f32 powerPerIntelligence{0.03f};
    // SustainCost = 1 - perPoint * (Will - reference), clamped to [0.4, 1.6].
    f32 sustainPerWill{0.02f};

    // Armor: physical damage is multiplied by armorHalf / (armorHalf + Armor).
    // Armor equal to armorHalf halves it; no amount of armour makes it zero.
    f32 armorHalf{100.0f};
    // Resistance per type is a fraction: damage is multiplied by (1 - R), R
    // clamped to [-maxVulnerability, maxResistance]. Negative is a
    // vulnerability. Taking nothing at all is an explicit immunity, never a
    // resistance that reached 1.
    f32 maxResistance{0.9f};
    f32 maxVulnerability{1.0f};

    // Active guard. Share of each type of damage a raised blade stops when it
    // faces the attack (the caller decides that it does), and the stamina the
    // guard pays per point stopped. Without the stamina for all of it the
    // guard stops only the share it can pay for and is reported as broken.
    // A blade stops no heat, cold or current (v0.6.2): those three are 0. What
    // answers an elemental manifestation is an artifact acting on it.
    std::array<f32, kDamageTypeCount> blockEfficiency{0.8f, 0.8f, 0.5f, 0.0f, 0.0f, 0.0f, 0.75f};
    f32 blockStaminaPerDamage{1.2f};
};

inline constexpr f32 kMaxAttribute = 100.0f;

// Fundamental values of a new combatant: attributes at 10, nothing innate.
[[nodiscard]] constexpr std::array<f32, kStatCount> defaultBaseStats() noexcept {
    std::array<f32, kStatCount> base{};
    for (usize i = 0; i < kAttributeCount; ++i) {
        base[i] = 10.0f;
    }
    return base;
}

struct CombatantDesc {
    // For the seven attributes: the fundamental value. For a derived
    // property: what the combatant innately has on top of the formula (a
    // target's own armour, a creature's resistance to a type). Effects never
    // write here.
    std::array<f32, kStatCount> base{defaultBaseStats()};
    u8                          immunities{0}; // immunityBit() of each type it takes nothing from
};

// What was last done to a combatant, kept for feedback and for whoever will
// later answer "who did this" (experience, consequences).
struct DamageRecord {
    CombatantHandle instigator{};          // answered for it when it landed
    CombatantHandle origin{};              // authored it
    f32             amount{0.0f};          // taken from health
    DamageType      type{DamageType::Slashing}; // of its largest component
    u8              cause{0};              // DamageCause
    u8              reflections{0};
    bool            lethal{false};
};

// One participant of gameplay. Read through RpgWorld::get(); edit through
// RpgWorld. Plain data.
struct Combatant {
    ActorId                         actor{kNoActor};
    bool                            alive{true};
    u8                              immunities{0};
    std::array<f32, kStatCount>     base{};       // fundamental and innate values
    std::array<f32, kStatCount>     stats{};      // effective values: derived, never edited
    std::array<f32, kResourceCount> current{};    // health, mana, stamina
    std::array<f32, kResourceCount> sinceSpent{}; // seconds since each was last spent or damaged
    u32                             deaths{0};
    f32                             damageTaken{0.0f}; // totals since created or reset
    f32                             damageDealt{0.0f};
    u32                             kills{0};
    DamageRecord                    lastDamage{};

    // Hits already answered (see DamageRequest::hitKey). These slots are the
    // fast path, not the limit: a hit that finds them all still remembered is
    // kept by RpgWorld in a list of its own (v0.6.2), so no answered hit is
    // ever forgotten before its window has passed, however many sources
    // strike one combatant at once.
    static constexpr usize kRecentHits = 8;
    struct RecentHit {
        u64 key{0};
        f32 remaining{0.0f};
    };
    std::array<RecentHit, kRecentHits> recentHits{};
    u16                                overflowHits{0}; // of this combatant's answered hits that RpgWorld is keeping
    bool                               hasRecentHits{false};

    [[nodiscard]] f32 stat(Stat s) const noexcept { return stats[static_cast<usize>(s)]; }
    [[nodiscard]] f32 resource(Resource r) const noexcept { return current[static_cast<usize>(r)]; }
    [[nodiscard]] f32 resourceMax(Resource r) const noexcept { return stat(maxStat(r)); }
};

// ---------------------------------------------------------------------------
// Temporary effects
// ---------------------------------------------------------------------------
enum class ModifierOp : u8 {
    Flat,   // added to the value
    Percent // a fraction: 0.35 is +35%. The percents on one stat are summed, never multiplied together
};

// What happens when an effect is added to a target that already has one of the
// same group on the same stat with the same operation.
enum class StackRule : u8 {
    Replace, // the new one takes its place (magnitude, duration, source)
    Refresh, // the existing one keeps its magnitude and starts its duration again
    Stack    // another instance is added, up to maxStacks; beyond it the oldest is refreshed
};

inline constexpr u8 kEffectMagical = 1u << 0; // ended by RpgWorld::dispel (nullification)
// What a combatant wears or carries (v0.6.4): it is not an influence on its
// bearer but part of what the bearer has on. Death and reset() leave it where
// it is, and it may be put on the dead; only whoever put it there takes it off
// (removeEffect, removeEffects, destroy).
inline constexpr u8 kEffectWorn    = 1u << 1;

struct EffectDesc {
    CombatantHandle target{};
    CombatantHandle source{};       // who applied it; may be null, may cease to exist
    u32             group{0};       // what the game calls this effect; non-zero. Several stats may share a group
    Stat            stat{Stat::Strength};
    ModifierOp      op{ModifierOp::Flat};
    StackRule       rule{StackRule::Replace};
    u8              flags{0};
    u8              maxStacks{1};   // Stack only
    f32             magnitude{0.0f};
    f32             duration{0.0f}; // seconds; <= 0: until something removes it
};

struct ActiveEffect {
    EffectDesc desc{};
    f32        remaining{0.0f}; // seconds left (meaningless when desc.duration <= 0)
    u32        serial{0};       // order of application
};

// ---------------------------------------------------------------------------
// Damage
// ---------------------------------------------------------------------------
enum class DamageCause : u8 {
    Melee,         // a blow of the instigator's own weapon
    Manifestation, // something cast (an energy slash)
    Impact,        // a rigid body that struck the target
    Fall,          // the target's own landing
    Experiment,    // the test bench
    Exposure,      // heat or cold of the matter around the target, over time (v0.6.2)
    Discharge      // a pulse of electric charge that reached the target (v0.6.2)
};

[[nodiscard]] std::string_view damageCauseName(DamageCause cause) noexcept;

struct DamageComponent {
    DamageType type{DamageType::Slashing};
    f32        amount{0.0f}; // points, >= 0
};

// One hit, as its source describes it. Health points are a gameplay quantity:
// a source that starts from joules or newton-seconds converts them explicitly
// before it gets here (see ImpactDamage).
struct DamageRequest {
    static constexpr usize kMaxComponents = 4;

    CombatantHandle target{};
    CombatantHandle instigator{}; // who answers for it now (the reflector of a reflected cut); may be null
    CombatantHandle origin{};     // who authored it; never changes; may be null
    DamageCause     cause{DamageCause::Melee};
    u8              componentCount{0};
    std::array<DamageComponent, kMaxComponents> components{};
    // Intensity of the source (a manifestation's intensity, the strength of an
    // impact already folded into the amounts is 1). Applied once, to every
    // component.
    f32  scale{1.0f};
    // The target's guard was up and faced this attack. Whether it did is
    // geometry, decided by whoever knows positions; what the guard then stops
    // and what it costs is decided here.
    bool guarded{false};
    // What the target's own skill makes of the price of its guard (v0.6.3):
    // multiplies RpgConfig::blockStaminaPerDamage for this hit, inside
    // [0.25, 4]. Given by whoever knows how practised the target is; what the
    // guard stops is unchanged. 1: the configured price.
    f32  guardCostScale{1.0f};
    u8   reflections{0};
    // Identity of the hit, for the rule "one hit, one damage": while a key is
    // remembered by the target (hitWindow seconds), another request with the
    // same key is refused as Duplicate. That is what makes a blow count once
    // on a combatant made of several bodies, a body pressed against a target
    // not hurt it again every tick, and a pulse that reaches one target by
    // two paths count once. Every key is remembered for its whole window,
    // whatever the number of sources (v0.6.2). 0: not tracked. A window is at
    // most kMaxHitWindow seconds.
    u64  hitKey{0};
    f32  hitWindow{0.0f};

    void add(DamageType type, f32 amount) noexcept {
        if (componentCount < kMaxComponents) {
            components[componentCount++] = {type, amount};
        }
    }
};

enum class DamageStatus : u8 {
    Applied,        // health was taken
    NoDamage,       // valid, but nothing got through (fully blocked or mitigated, or zero asked)
    Immune,         // every component met an immunity
    Duplicate,      // this hit was already answered (hitKey)
    TargetDead,     // the dead take no damage and die once
    InvalidTarget,  // null, stale or destroyed
    InvalidRequest  // no component, or a non-finite or negative number
};

[[nodiscard]] std::string_view damageStatusName(DamageStatus status) noexcept;

// What the hit did. Authoritative: the target's state already reflects it.
struct DamageResult {
    DamageStatus status{DamageStatus::InvalidRequest};
    DamageType   type{DamageType::Slashing}; // of the largest component asked
    f32          asked{0.0f};        // sum of the components as given
    f32          offense{0.0f};      // after the source's scale and the instigator's power
    f32          blocked{0.0f};      // stopped by the guard
    f32          mitigated{0.0f};    // stopped by armour, resistances and immunities
    f32          applied{0.0f};      // taken from health
    f32          healthAfter{0.0f};
    f32          staminaSpent{0.0f}; // by the guard
    bool         guardBroken{false}; // the guard could not pay for all it would have stopped
    bool         killed{false};      // this hit took the target from alive to dead
};

// Health points for the kinetic energy a collision had available: the
// explicit, bounded transformation between physics and gameplay.
//   damage = min(maxDamage, damagePerJoule * max(energy - minEnergy, 0))
// `energy` (J) is 0.5 * effective mass * (closing speed along the contact
// normal)^2 for a body that struck a combatant, or 0.5 * mass * (v^2 -
// safeSpeed^2) for a combatant's own fall. Non-finite or negative energy
// gives 0.
struct ImpactDamage {
    f32 minEnergy{60.0f};        // J below which a bump is not an injury
    f32 damagePerJoule{0.005f};  // 200 J per point
    f32 maxDamage{80.0f};        // no single impact takes more than this
    [[nodiscard]] f32 fromEnergy(f32 energyJoules) const noexcept;
};

// ---------------------------------------------------------------------------
// The world of combatants
// ---------------------------------------------------------------------------
// Owns the combatants and the effects on them. Main thread only. Per fixed
// tick: the systems that act call spend/applyDamage/addEffect as things
// happen, and update(dt) is called once (expiry, recovery).
class RpgWorld final : public NonCopyable {
public:
    explicit RpgWorld(const RpgConfig& config = {});

    // ---- Identity ---------------------------------------------------------------
    // A new combatant, alive, with every resource full. Null if a number in
    // the description is not finite.
    CombatantHandle create(const CombatantDesc& desc = {});
    // Removes the combatant, its effects and its body links. Hits and effects
    // it authored keep a handle that now resolves to nothing.
    bool destroy(CombatantHandle handle);
    // Removes everything. Actor numbers are still never issued twice.
    void clear();
    // A number for something that acts without being a combatant.
    [[nodiscard]] ActorId issueActor() noexcept { return m_nextActor++; }

    [[nodiscard]] const Combatant* get(CombatantHandle handle) const noexcept { return m_combatants.get(handle); }
    [[nodiscard]] bool exists(CombatantHandle handle) const noexcept { return m_combatants.contains(handle); }
    // Exists and is not dead.
    [[nodiscard]] bool isAlive(CombatantHandle handle) const noexcept;
    [[nodiscard]] ActorId actorOf(CombatantHandle handle) const noexcept;
    // Null for kNoActor, for a number that was never a combatant's and for one
    // whose combatant is gone.
    [[nodiscard]] CombatantHandle findByActor(ActorId actor) const noexcept;
    [[nodiscard]] usize count() const noexcept { return m_combatants.size(); }
    [[nodiscard]] std::span<const Combatant> combatants() const noexcept { return m_combatants.dense(); }
    [[nodiscard]] CombatantHandle handleAt(usize denseIndex) const noexcept { return m_combatants.handleAt(denseIndex); }

    // ---- Physical representation ----------------------------------------------
    // A combatant does not need a body, and may have several (the proxies of a
    // character, the parts of a creature). A body belongs to one combatant.
    bool linkBody(CombatantHandle handle, BodyHandle body);
    void unlinkBody(BodyHandle body) noexcept;
    void unlinkBodies(CombatantHandle handle) noexcept;
    // Null for a body nobody is linked to (a crate needs no health to be hit).
    [[nodiscard]] CombatantHandle combatantOfBody(BodyHandle body) const noexcept;

    // ---- Attributes ---------------------------------------------------------------
    // Sets a fundamental or innate value (clamped to the stat's limits) and
    // derives the effective ones again. False for a stale handle or a
    // non-finite value.
    bool setBase(CombatantHandle handle, Stat stat, f32 value);
    // Every fundamental and innate value at once, derived once (v0.6.3): how
    // whatever owns a combatant's permanent values writes them. False, and
    // nothing changes, for a stale handle or any non-finite value.
    bool setBases(CombatantHandle handle, const std::array<f32, kStatCount>& values);
    bool setImmunities(CombatantHandle handle, u8 immunities) noexcept;
    // Effective value; 0 for a stale handle.
    [[nodiscard]] f32 stat(CombatantHandle handle, Stat stat) const noexcept;
    // What the combatant's armour leaves of a physical component (step 4 of
    // applyDamage): armorHalf / (armorHalf + Armor), in (0, 1]. 1 for a stale
    // handle. Armour does nothing to fire, frost, electric or arcane damage.
    [[nodiscard]] f32 physicalFactor(CombatantHandle handle) const noexcept;

    // ---- Resources ----------------------------------------------------------------
    // Always 0 <= current <= maximum. When a maximum changes the current
    // value keeps its amount and is clamped to the new maximum: a larger
    // maximum heals nothing. The dead spend nothing and recover nothing.
    // Amounts must be finite and >= 0, or the call does nothing. Health is not
    // spent or drained: only applyDamage takes it, so zero health is always a
    // death.
    [[nodiscard]] f32 resource(CombatantHandle handle, Resource resource) const noexcept;
    [[nodiscard]] f32 resourceMax(CombatantHandle handle, Resource resource) const noexcept;
    [[nodiscard]] bool canSpend(CombatantHandle handle, Resource resource, f32 amount) const noexcept;
    // All or nothing: false, and nothing changes, if it is not all there.
    bool spend(CombatantHandle handle, Resource resource, f32 amount) noexcept;
    // Takes up to `amount` and returns what it took (a sustained cost: less
    // than asked means the resource ran out in this tick).
    f32 drain(CombatantHandle handle, Resource resource, f32 amount) noexcept;
    // Gives back up to `amount` (healing, for health) and returns what was given.
    f32 restore(CombatantHandle handle, Resource resource, f32 amount) noexcept;

    // ---- Damage ---------------------------------------------------------------------
    // The one path by which health is taken. In order:
    //   1. validate target, numbers and the identity of the hit;
    //   2. offence: every component x scale, and physical components of a
    //      Melee hit x the instigator's PhysicalPower;
    //   3. active guard (if `guarded`): each component loses
    //      blockEfficiency[type] of itself, for blockStaminaPerDamage of the
    //      target's stamina per point; short of stamina, proportionally less;
    //   4. armour, on physical components;
    //   5. resistance or vulnerability of each type; immunity takes it whole;
    //   6. the sum is taken from health, never below zero;
    //   7. at zero the target dies, once: its effects end and it is recorded
    //      who answered for it.
    // No step runs twice and none is random: the same request on the same
    // state gives the same result.
    DamageResult applyDamage(const DamageRequest& request);

    // ---- Effects --------------------------------------------------------------------
    // Null when refused: stale or dead target (unless the effect is
    // kEffectWorn), group 0, a non-finite number, or the store is full
    // (kMaxEffects).
    EffectHandle addEffect(const EffectDesc& desc);
    bool removeEffect(EffectHandle handle);
    // Every effect of `group` on `target`. Returns how many ended.
    u32 removeEffects(CombatantHandle target, u32 group);
    // Nullification: ends every kEffectMagical effect on `target`. What the
    // effects already caused (damage taken, health restored) stays.
    u32 dispel(CombatantHandle target);
    [[nodiscard]] bool hasEffect(CombatantHandle target, u32 group) const noexcept;
    // Seconds left of the longest effect of `group` on `target` (0 if none; a
    // very large number for one without duration).
    [[nodiscard]] f32 effectRemaining(CombatantHandle target, u32 group) const noexcept;
    [[nodiscard]] std::span<const ActiveEffect> effects() const noexcept { return m_effects.dense(); }
    [[nodiscard]] usize effectCount() const noexcept { return m_effects.size(); }

    // ---- Life cycle -----------------------------------------------------------------
    // The explicit reset of the test bench (the only resurrection there is):
    // alive, every resource full, no effect but what it wears (kEffectWorn),
    // records and totals cleared.
    bool reset(CombatantHandle handle);

    // ---- Per tick ---------------------------------------------------------------------
    // Expires effects, forgets answered hits and recovers resources. A
    // resource recovers for exactly the time elapsed since its delay ran out,
    // so the amount does not depend on the length of the tick. Non-finite or
    // non-positive dt is ignored.
    void update(f32 dt);

    [[nodiscard]] RpgConfig& config() noexcept { return m_config; }
    [[nodiscard]] const RpgConfig& config() const noexcept { return m_config; }

    // Answered hits currently remembered outside the combatants' own slots
    // (0 unless more than Combatant::kRecentHits sources struck one combatant
    // inside a window).
    [[nodiscard]] usize overflowHitCount() const noexcept { return m_hitOverflow.size(); }

    static constexpr usize kMaxEffects   = 256;
    static constexpr f32   kMaxHitWindow = 3600.0f; // seconds a hit may be remembered for

private:
    struct BodyLink {
        u64             body{0};
        CombatantHandle combatant{};
    };
    struct OverflowHit {
        CombatantHandle target{};
        u64             key{0};
        f32             remaining{0.0f};
    };

    void derive(Combatant& c, CombatantHandle handle) const noexcept;
    void kill(CombatantHandle handle, Combatant& c) noexcept;
    u32  removeEffectsWhere(CombatantHandle target, u32 group, u8 requiredFlags, u8 keptFlags = 0);
    [[nodiscard]] bool rememberHit(CombatantHandle handle, Combatant& c, u64 key, f32 window);
    void forgetOverflowHits(CombatantHandle handle) noexcept;

    RpgConfig                               m_config;
    SlotMap<Combatant, CombatantTag>        m_combatants;
    SlotMap<ActiveEffect, EffectTag>        m_effects;
    std::vector<BodyLink>                   m_links;      // sorted by body bits
    std::vector<OverflowHit>                m_hitOverflow; // answered hits that found a combatant's slots all in use
    std::vector<CombatantHandle>            m_dirty;      // combatants to derive again at the end of update()
    ActorId                                 m_nextActor{1};
    u32                                     m_nextEffectSerial{1};
};

} // namespace agi::rpg
