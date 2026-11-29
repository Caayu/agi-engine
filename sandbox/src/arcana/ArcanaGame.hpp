#pragma once

#include "agi/Engine.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace agi::sandbox {

// The playable side of Arcana, sword combat, the RPG core and Elements (v0.6,
// v0.6.1, v0.6.2): what the player can select, cast and swing, what it costs,
// what it does to whoever it reaches, and the fixtures of the experimentation
// yards (training targets, emitters, a levitator, puddles, ice). Logic only:
// it knows the physics world, ArcanaWorld, ElementWorld, SwordFighter and
// RpgWorld, never a window, a renderer or a device, so the headless tests
// drive exactly what the executable runs.
//
// This is where the engine systems meet, and the only place: combat and the
// RPG core know nobody; Elements knows physics; Arcana knows physics and
// Elements. Every consequence that matters (health, mana, stamina, the
// sword's charge, death) is decided here from results the systems hand back
// in the same tick (SwordFighter::hits, ArcanaWorld::slashContacts,
// elementContacts and guardOutcome, ElementWorld::exposures and electricHits,
// PhysicsWorld::impacts, RpgWorld::applyDamage). The bounded lists (Arcana's
// and Elements' events, Feedback) are read for messages and effects only:
// losing one changes nothing.
//
// Elements deals no damage and has no health: it reports how long a
// combatant's matter spent how far past a temperature, and how much charge
// reached it. What that takes from health is a rule of this game
// (CombatRules), asked of RpgWorld::applyDamage like every other hit.
//
// Names of abilities and swords are internal and provisional. Every number
// here is an experimental default to be judged by playing.

enum class Ability : u8 { Telekinesis, GravityField, EnergySlash, Enhancement, Fire, Frost, Lightning, Water, Wind };
inline constexpr u32 kAbilityCount          = 9;
inline constexpr u32 kFirstElementalAbility = 4; // Fire .. Wind (v0.6.2)

// What the yard's emitters fire at whoever stands in their lane (bench, v0.6.2).
enum class EmitterMode : u8 { Slash, Fire, Frost, Lightning, Water };
inline constexpr u32 kEmitterModeCount = 5;

enum class FieldVariant : u8 { Light, Heavy, Weightless, Inverted, Sideways, Attract, Repel };
inline constexpr u32 kFieldVariantCount = 7;

enum class Sword : u8 { Steel, Nullifier, Reflector, Absorber };
inline constexpr u32 kSwordCount = 4;

// What a fixture of the yard is to the RPG core.
enum class TargetProfile : u8 {
    Plain,      // a physical object that counts the blows it takes: it has no health to lose
    Common,     // health, nothing else
    Armoured,   // physical defence: takes less from blades and thrown things
    Warded,     // a magical ward against arcane damage (the nullifying sword removes it)
    Vulnerable, // takes twice as much from a cut
    Immune,     // takes nothing from arcane damage
    Emitter,    // a hostile fixture: it can be defeated, and then stops firing
    // v0.6.2, the Elements yard. The first three differ in how the RPG core
    // answers the damage, not in what heat, cold or charge do to their matter.
    Fireproof,  // resists most fire damage (it is heated all the same)
    FrostWeak,  // takes half as much again from frost
    Grounded,   // immune to electric damage (and still a conductor)
    Wooden      // a dummy of wood, not of flesh: it can catch fire, and passes no charge while dry
};

// Attribute sets to try on the player (test bench). They are combinations to
// feel the rules with, not classes.
enum class Build : u8 { Balanced, Physical, Arcane };
inline constexpr u32 kBuildCount = 3;

[[nodiscard]] std::string_view abilityName(Ability ability) noexcept;
[[nodiscard]] std::string_view fieldVariantName(FieldVariant variant) noexcept;
[[nodiscard]] std::string_view swordName(Sword sword) noexcept;
[[nodiscard]] std::string_view targetProfileName(TargetProfile profile) noexcept;
[[nodiscard]] std::string_view buildName(Build build) noexcept;
[[nodiscard]] std::string_view emitterModeName(EmitterMode mode) noexcept;
[[nodiscard]] arcana::ArtifactKind artifactOf(Sword sword) noexcept;

// What the player asked for in one fixed tick. The first two groups are edges:
// true in the one tick that consumes the press. The third group are levels.
struct PlayerCommands {
    bool cast{false};            // the selected ability
    bool endEffect{false};       // end what the selected ability has active
    bool throwObject{false};     // throw the held body
    bool nextAbility{false};
    bool nextElement{false};     // straight to the elemental abilities, then the next of them (v0.6.2)
    bool nextVariant{false};     // next kind of gravity field
    bool nextSword{false};
    bool lightAttack{false};
    bool heavyAttack{false};
    bool resetExperiment{false};

    // Test bench (v0.6.1): not gameplay, kept apart from it.
    bool benchHeal{false};       // some health back
    bool benchRestore{false};    // health, mana and stamina full (never a resurrection)
    bool benchDrain{false};      // mana and stamina to zero
    bool benchNextBuild{false};  // next set of attributes
    bool benchNextEffect{false}; // apply the next temporary effect of the list
    bool benchNextEmitterMode{false}; // what the emitters fire: slash, fire, frost, lightning, water (v0.6.2)

    bool guardHeld{false};
    f32  rotateYaw{0.0f};        // -1..1: turn the held body about the vertical
    f32  rotatePitch{0.0f};      // -1..1: tip it towards or away
    f32  distanceDelta{0.0f};    // metres to push the held body away (negative: closer)
};

// Where the player is and aims in this tick. `direction` goes from the eye to
// what the crosshair is on, so first and third person cast at the same thing.
struct AimFrame {
    math::Vec3 eye{};
    math::Vec3 direction{0.0f, 0.0f, 1.0f};
    math::Vec3 up{0.0f, 1.0f, 0.0f};
    f32        yaw{0.0f}; // of the view; a held body keeps its facing relative to it
};

// What actions cost and what hits do (v0.6.1). Points of stamina, mana and
// health; the rules they feed are RpgConfig's. Experimental, all of it.
struct CombatRules {
    // Stamina. Paid when the attack begins, once; an attack that cannot be
    // paid for does not begin.
    f32  lightAttackStamina{10.0f};
    f32  heavyAttackStamina{28.0f};
    // Running drains stamina; at zero it stops until sprintResumeStamina is back.
    f32  sprintStaminaPerSecond{6.0f};
    f32  sprintResumeStamina{15.0f};
    bool sprintCostsStamina{true};

    // Mana. Paid when the manifestation exists, once; nothing is cast that
    // cannot be paid for, and a refused cast costs nothing.
    f32 telekinesisMana{4.0f};           // to take a body
    f32 telekinesisManaPerSecond{2.0f};  // to go on holding anything
    f32 telekinesisManaPerLoad{6.0f};    // more per second at full effort (force asked / force available)
    f32 fieldMana{25.0f};
    f32 slashMana{12.0f};
    f32 enhancementMana{30.0f};

    // Health taken, before the target's defences.
    f32 lightDamage{12.0f};       // slashing
    f32 heavyDamage{30.0f};       // slashing
    f32 arcaneSwingDamage{8.0f};  // slashing: the blade of the swing that projects the cut
    f32 slashDamage{18.0f};       // arcane, per unit of the cut's intensity

    // A body that strikes a combatant, and a combatant's own fall: the energy
    // physics reports, turned into blunt damage by one bounded rule.
    rpg::ImpactDamage impact{};
    f32 impactMinStrikerSpeed{2.5f}; // m/s the other body itself has to be coming at: walking into a crate is not being hit by it
    f32 impactHitWindow{0.35f};      // s during which the same body does not hurt the same combatant again
    f32 fallSafeSpeed{10.0f};        // m/s of landing below which nothing is hurt (a jump lands at 5.8)
    f32 moverMemory{6.0f};           // s a body answers to whoever last threw or struck it

    // Elemental manifestations (v0.6.2): mana, paid when the manifestation exists.
    f32 fireMana{14.0f};
    f32 frostMana{14.0f};
    f32 lightningMana{16.0f};
    f32 waterMana{8.0f};
    f32 windMana{10.0f};
    // What matter does to a combatant, turned into health before its
    // defences. Elements reports physics (K*s past a threshold, units of
    // charge); these three numbers are the only place it becomes points.
    f32 heatDamagePerDegreeSecond{0.04f}; // fire: 4 s inside a blaze are about 700 K*s
    f32 coldDamagePerDegreeSecond{0.5f};  // frost: 4 s inside a magical cold are about 57 K*s
    f32 electricDamagePerCharge{0.25f};   // electric: a bolt carries 100
    // Effects of the same physics on what a combatant can do. Consequences,
    // not magic: the nullifying sword does not remove them.
    f32 chillSlow{0.5f};                  // share of speed lost at chillFullDepth below the chill threshold
    f32 chillFullDepth{20.0f};            // K
    f32 shockSlow{0.4f};                  // share of speed lost for shockSeconds after a pulse
    f32 shockSeconds{1.0f};
    // Fixtures of the Elements yard.
    f32 fireproofResistance{0.6f};        // fire damage x 0.4
    f32 frostWeakness{0.5f};              // frost damage x 1.5

    // Test bench.
    f32 benchHealAmount{25.0f};
    f32 benchEffectDuration{20.0f};
    // Fixtures of the yard.
    f32 emitterHealth{60.0f};
    f32 armouredTargetArmor{150.0f};     // physical damage x 0.4
    f32 wardedTargetResistance{0.6f};    // arcane damage x 0.4 while the ward lasts
    f32 vulnerableTargetWeakness{1.0f};  // slashing damage x 2
};

struct ArcanaGameConfig {
    // Telekinesis
    f32 holdMinDistance{1.6f};
    f32 holdMaxDistance{12.0f};
    f32 rotateSpeed{2.2f};        // rad/s at full input
    f32 aimAssistRadius{0.30f};   // a body this near the crosshair line is picked
    // Gravity fields
    f32 fieldRadius{4.0f};
    f32 fieldDuration{14.0f};
    f32 fieldReach{18.0f};        // how far the centre can be placed
    f32 lightScale{0.15f};
    f32 heavyScale{2.5f};
    f32 invertedScale{-0.6f};
    f32 attractStrength{16.0f};
    f32 repelStrength{22.0f};
    // Energy slash and enhancement, as cast by the player
    arcana::EnergySlashDesc slash{};
    arcana::EnhancementDesc enhancement{};
    // Absorbing sword. Releasing the charge is an experiment, not canon:
    // with allowDischarge, a heavy attack with at least dischargeMinimum
    // stored releases all of it as one energy slash of intensity
    // 1 + 2 * charge / capacity. The charge is never turned into mana.
    f32  absorberCapacity{100.0f};
    f32  dischargeMinimum{20.0f};
    bool allowDischarge{true};
    // Emitters fire at whoever stands in the lane in front of them.
    f32 emitterPeriod{2.4f};
    f32 emitterFirstShot{0.9f};
    f32 laneStart{2.5f};
    f32 laneLength{17.0f};
    f32 laneHalfWidth{1.7f};
    // The levitator holds its prop this far above where the prop was placed
    // and takes it up again this long after losing it.
    f32 levitatorHeight{2.2f};
    f32 levitatorRecast{5.0f};

    CombatRules rules{};
};

// A fixture that receives blows. With a combatant it has health and
// defences; without one it is a plain object that only counts what it takes.
struct TrainingTarget {
    BodyHandle           body{};
    std::string          name;                  // as in the .scene
    std::string          label;                 // as shown to the player
    TargetProfile        profile{TargetProfile::Plain};
    rpg::CombatantHandle combatant{};
    u32                  hits{0};
    f32                  lastImpulse{0.0f};     // N*s of the last blow (the nominal one for a target that cannot move)
    f32                  sinceHit{1000.0f};     // seconds
    std::string          lastBy;                // "ataque leve", "corte de energia", ...
    f32                  lastDamage{0.0f};      // health the last hit took
    rpg::DamageStatus    lastStatus{rpg::DamageStatus::NoDamage};
};

struct Emitter {
    BodyHandle           body{};
    std::string          name;
    arcana::CasterId     caster{arcana::kNoCaster};
    rpg::CombatantHandle combatant{};
    math::Vec3           muzzle{};
    math::Vec3           forward{0.0f, 0.0f, 1.0f};
    bool                 sealed{false}; // its slashes can only be nullified
    bool                 active{false}; // somebody alive is in its lane
    f32                  timer{0.0f};
    u32                  fired{0};
};

struct Levitator {
    BodyHandle                  body{};
    std::string                 name;
    arcana::CasterId            caster{arcana::kNoCaster};
    BodyHandle                  prop{};
    math::Vec3                  anchor{};
    math::Vec3                  holdPoint{};
    f32                         timer{0.0f};
    arcana::ManifestationHandle link{};
};

// Something worth showing, produced by the ticks of a frame and drawn by
// whoever reads it. Presentation only: the list is bounded, and neither Arcana
// nor combat nor the RPG core depends on it being read.
struct Feedback {
    enum class Kind : u8 {
        MeleeHit, SlashImpact, PlayerHit, Blocked, Nullified, Reflected, Absorbed, Refused, Discharge, Thrown,
        Damage,     // a combatant lost health (magnitude: points)
        Defeated,   // a combatant died
        GuardBreak, // the guard could not pay for what it would have stopped
        Dispelled,  // magical effects were removed from a combatant
        // v0.6.2, from what matter did:
        Flame,      // something caught fire, or a bolt of fire landed
        Smoke,      // a fire went out
        Frost,      // water froze, or a bolt of frost landed
        Splash,     // water landed, or ice thawed
        Arc         // charge jumped: from position along direction (its full length)
    };
    Kind       kind{Kind::MeleeHit};
    math::Vec3 position{};
    math::Vec3 direction{};
    f32        magnitude{0.0f};
};

// The last hit given or taken, in words the HUD can show.
struct HitReport {
    f32               amount{0.0f};  // health taken
    f32               blocked{0.0f};
    rpg::DamageType   type{rpg::DamageType::Slashing};
    rpg::DamageStatus status{rpg::DamageStatus::NoDamage};
    rpg::DamageCause  cause{rpg::DamageCause::Melee};
    bool              killed{false};
    bool              guardBroken{false};
    std::string       who;           // dealt: the target; taken: what did it
    f32               age{1000.0f};  // seconds
};

class ArcanaGame {
public:
    explicit ArcanaGame(PhysicsWorld& world, const ArcanaGameConfig& config = {});

    // After a scene is loaded into the world (and before the first tick):
    // ends everything, forgets the old fixtures and combatants and finds the
    // new ones by name. `arcana_target_*` are training targets (the scene's
    // 1 to 5 are armoured, common, warded, vulnerable and immune; a dynamic
    // one is a plain object), `element_target_*` the targets of the Elements
    // yard (1 and 6 common, 2 fireproof, 3 weak to frost, 4 immune to
    // electric damage, 5 a wooden dummy), `arcana_emitter_*` emitters
    // (`arcana_emitter_sealed*` fire what only the nullifier ends),
    // `arcana_levitator_N` holds the prop `arcana_levitated_N`, and every
    // dynamic body named `arcana_*`, `arcane_*` or `element_*` is a prop
    // that resetExperiment() puts back. `waters` are the scene's puddles and
    // sheets of ice. The player is a new combatant, rested.
    void bind(std::span<const SceneBodyInfo> bodies, std::span<const SceneWaterDesc> waters = {});

    // One fixed tick: before CharacterController::update and
    // PhysicsWorld::stepFixed. It first answers for what the previous step
    // did (impacts, a landing), then takes the commands.
    void tick(const PlayerCommands& commands, const AimFrame& aim, CharacterController& character, f32 dt);

    // Ends every manifestation, puts the yard's props back where the scene
    // placed them, revives and rests every combatant (the player too), clears
    // effects, counters and the sword's charge, and brings matter back to
    // rest (fires out, burnt and melted things whole, the ground dry, the
    // scene's puddles and ice as placed). The player stays where it is and
    // keeps its attributes. A scene reload does the same through bind().
    void resetExperiment();

    // ---- The player as a combatant ---------------------------------------------
    [[nodiscard]] rpg::RpgWorld& rpg() noexcept { return m_rpg; }
    [[nodiscard]] const rpg::RpgWorld& rpg() const noexcept { return m_rpg; }
    [[nodiscard]] rpg::CombatantHandle player() const noexcept { return m_player; }
    // The number the player casts under (arcana::CasterId), issued by the RPG core.
    [[nodiscard]] arcana::CasterId playerCaster() const noexcept { return m_playerCaster; }
    [[nodiscard]] bool isDefeated() const noexcept { return !m_rpg.isAlive(m_player); }
    // False while the player is out of stamina to run (or defeated): the
    // application masks the sprint input with it.
    [[nodiscard]] bool canSprint() const noexcept { return !m_sprintSpent && !isDefeated(); }
    [[nodiscard]] Build build() const noexcept { return m_build; }
    [[nodiscard]] const HitReport& lastDealt() const noexcept { return m_lastDealt; }
    [[nodiscard]] const HitReport& lastTaken() const noexcept { return m_lastTaken; }
    // Seconds since an action was refused for want of this resource.
    [[nodiscard]] f32 refusalAge(rpg::Resource resource) const noexcept { return m_refusalAge[static_cast<usize>(resource)]; }

    // ---- State for the HUD and the effects ------------------------------------
    [[nodiscard]] Ability ability() const noexcept { return m_ability; }
    [[nodiscard]] FieldVariant fieldVariant() const noexcept { return m_variant; }
    [[nodiscard]] Sword sword() const noexcept { return m_sword; }
    [[nodiscard]] f32 charge() const noexcept { return m_charge; }
    [[nodiscard]] bool isHolding() const noexcept { return m_arcana.isActive(m_hold); }
    [[nodiscard]] arcana::ManifestationHandle hold() const noexcept { return m_hold; }
    [[nodiscard]] f32 holdDistance() const noexcept { return m_holdDistance; }
    // The body telekinesis would pick now (null when holding or not selected).
    [[nodiscard]] BodyHandle aimedBody() const noexcept { return m_aimed; }
    // Where a gravity field would be centred now (valid while that ability is selected).
    [[nodiscard]] bool fieldPreview(math::Vec3& center, f32& radius) const noexcept;
    // Multiplier of the player's blows: its PhysicalPower (attributes and effects).
    [[nodiscard]] f32 strength() const noexcept { return m_strength; }
    [[nodiscard]] const AimFrame& aim() const noexcept { return m_aim; }

    [[nodiscard]] arcana::ArcanaWorld& arcana() noexcept { return m_arcana; }
    [[nodiscard]] const arcana::ArcanaWorld& arcana() const noexcept { return m_arcana; }
    // ---- Matter (v0.6.2) ---------------------------------------------------------
    [[nodiscard]] elements::ElementWorld& elements() noexcept { return m_elements; }
    [[nodiscard]] const elements::ElementWorld& elements() const noexcept { return m_elements; }
    // The player as matter: temperature, water on it.
    [[nodiscard]] elements::ObjectHandle playerMatter() const noexcept { return m_playerMatter; }
    [[nodiscard]] EmitterMode emitterMode() const noexcept { return m_emitterMode; }
    // What the scene called a body ("" for one it did not create).
    [[nodiscard]] std::string_view bodyName(BodyHandle body) const noexcept;
    // One line about the matter under the crosshair: substance, intrinsic
    // properties and present state of the body, or of the puddle or ice there.
    [[nodiscard]] std::string describeMatter(const PhysicsWorld& world) const;
    [[nodiscard]] combat::SwordFighter& fighter() noexcept { return m_fighter; }
    [[nodiscard]] const combat::SwordFighter& fighter() const noexcept { return m_fighter; }
    [[nodiscard]] std::span<const TrainingTarget> targets() const noexcept { return m_targets; }
    [[nodiscard]] std::span<const Emitter> emitters() const noexcept { return m_emitters; }
    [[nodiscard]] std::span<const Levitator> levitators() const noexcept { return m_levitators; }
    [[nodiscard]] usize propCount() const noexcept { return m_props.size(); }
    [[nodiscard]] ArcanaGameConfig& config() noexcept { return m_config; }
    [[nodiscard]] const ArcanaGameConfig& config() const noexcept { return m_config; }

    // Feedback of the ticks since the last clearFeedback() (bounded).
    [[nodiscard]] std::span<const Feedback> feedback() const noexcept { return m_feedback; }
    void clearFeedback() noexcept { m_feedback.clear(); }
    // The last thing worth telling the player, and for how long it has been shown.
    [[nodiscard]] const std::string& message() const noexcept { return m_message; }
    [[nodiscard]] f32 messageAge() const noexcept { return m_messageAge; }
    // Lines for the overlay: vitals, selection, what is active, the target
    // under the crosshair, the last hits and the last message.
    [[nodiscard]] std::string describe(const PhysicsWorld& world) const;
    // The target the crosshair is on (null if none within reach).
    [[nodiscard]] const TrainingTarget* aimedTarget(const PhysicsWorld& world) const;

    // The sword hand as update() used it, from where the player aims.
    [[nodiscard]] static combat::SwordFrame swordFrame(const AimFrame& aim) noexcept;

private:
    struct Prop {
        BodyHandle body{};
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
    };
    // Who last set a body in motion on purpose: who answers if it hurts somebody.
    struct Mover {
        BodyHandle           body{};
        rpg::CombatantHandle by{};
        f32                  remaining{0.0f};
    };
    static constexpr usize kMaxMovers = 8;

    void say(std::string text);
    void refuse(rpg::Resource resource, std::string text);
    void push(Feedback::Kind kind, const math::Vec3& position, const math::Vec3& direction, f32 magnitude);
    [[nodiscard]] TrainingTarget* targetOf(BodyHandle body) noexcept;
    [[nodiscard]] TrainingTarget* targetOf(rpg::CombatantHandle combatant) noexcept;
    [[nodiscard]] std::string nameOf(rpg::CombatantHandle combatant) const;
    [[nodiscard]] BodyHandle pickTelekinesisTarget(const AimFrame& aim, const CharacterController& character) const;
    [[nodiscard]] math::Vec3 fieldCenter(const AimFrame& aim, const CharacterController& character) const;
    [[nodiscard]] f32 absorbRoom() const noexcept;
    [[nodiscard]] bool canPay(rpg::Resource resource, f32 amount) const noexcept { return m_rpg.canSpend(m_player, resource, amount); }

    void setUpCombatants();
    void applyBuild();
    void applyWards();
    void linkPlayerBodies(CharacterController& character);
    void noteMover(BodyHandle body, rpg::CombatantHandle by) noexcept;
    [[nodiscard]] rpg::CombatantHandle moverOf(BodyHandle body) const noexcept;

    // The one place a hit becomes damage, and damage becomes feedback.
    rpg::DamageResult resolve(const rpg::DamageRequest& request, const math::Vec3& position, const math::Vec3& direction,
                              std::string_view what);
    void resolveImpacts(const CharacterController& character);
    void resolveFall(const CharacterController& character);
    void resolveSlashContacts();
    void resolveElementContacts();
    void resolveElements();
    void readElementEvents();
    void bindMatter(BodyHandle body, rpg::CombatantHandle combatant);
    void castElement(const AimFrame& aim);
    void takeCharge(f32 energy) noexcept;
    void onPlayerDefeated();

    void benchCommands(const PlayerCommands& commands);
    void castSelected(const AimFrame& aim, CharacterController& character);
    void endSelected();
    void updateHold(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, f32 dt);
    void sustainHold(f32 dt);
    void syncEnhancement();
    void updateSword(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, bool castSlash, f32 dt);
    void updateEmitters(const CharacterController& character, f32 dt);
    void updateLevitators(f32 dt);
    void updateSprint(const CharacterController& character, f32 dt);
    void readEvents();

    struct NamedBody {
        u64         body{0};
        std::string name;
    };

    PhysicsWorld*          m_world;
    ArcanaGameConfig       m_config;
    elements::ElementWorld m_elements; // before m_arcana: Arcana keeps a pointer to it
    arcana::ArcanaWorld    m_arcana;
    combat::SwordFighter m_fighter{};
    rpg::RpgWorld        m_rpg{};

    rpg::CombatantHandle m_player{};
    arcana::CasterId     m_playerCaster{arcana::kNoCaster};
    Build                m_build{Build::Balanced};
    u32                  m_benchEffect{0};        // next test effect to apply
    bool                 m_wasAlive{true};
    bool                 m_sprintSpent{false};
    bool                 m_enhanced{false};       // the enhancement's effects are on the player
    u32                  m_enhancedSerial{0};     // of the manifestation they came from
    std::array<BodyHandle, 4>          m_playerBodies{};
    std::array<Mover, kMaxMovers>      m_movers{};
    std::array<f32, rpg::kResourceCount> m_refusalAge{1000.0f, 1000.0f, 1000.0f};
    HitReport            m_lastDealt{};
    HitReport            m_lastTaken{};

    elements::ObjectHandle m_playerMatter{};
    EmitterMode            m_emitterMode{EmitterMode::Slash};
    std::vector<NamedBody> m_names; // sorted by body bits

    Ability      m_ability{Ability::Telekinesis};
    FieldVariant m_variant{FieldVariant::Light};
    Sword        m_sword{Sword::Steel};
    bool         m_swordPending{false}; // a change asked during a blow waits for it to end
    f32          m_charge{0.0f};
    f32          m_strength{1.0f};

    arcana::ManifestationHandle m_hold{};
    f32                         m_holdDistance{3.0f};
    math::Quat                  m_holdLocal{math::Quat::identity()};  // the body's rotation in the view's yaw frame when taken
    math::Quat                  m_holdManual{math::Quat::identity()}; // what the player turned it by since
    BodyHandle                  m_aimed{};
    math::Vec3                  m_fieldPreview{};
    AimFrame                    m_aim{};
    f32                         m_time{0.0f};

    std::vector<TrainingTarget> m_targets;
    std::vector<Emitter>        m_emitters;
    std::vector<Levitator>      m_levitators;
    std::vector<Prop>           m_props;
    std::vector<Feedback>       m_feedback;
    std::string                 m_message;
    f32                         m_messageAge{1000.0f};
};

} // namespace agi::sandbox
