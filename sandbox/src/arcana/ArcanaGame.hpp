#pragma once

#include "../dialogue/VillageDialogue.hpp"
#include "../social/VillageSociety.hpp"
#include "InventoryContent.hpp"
#include "ProgressionContent.hpp"
#include "agi/Engine.hpp"

#include <array>
#include <functional>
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
// Organic progression (v0.6.3) meets the others here too. The player is a
// character (progression::CharacterId) that the combatant of the moment only
// plays: a reload or a reset makes a new combatant and the character goes on.
// What the player does is reported as practice from the same authoritative
// results that decide damage, where they are resolved, never from an event;
// what practice, knowledge and sources give is read where an action is priced
// and cast (cost, sustain, intensity, duration), each of them applied once.
//
// Inventory and equipment (v0.6.4) meet the others here as well. What the
// player carries belongs to the character, as its progression does: a reload
// or a reset leaves it alone. The weapon in the hand is an item (its
// definition says what kind of damage a blow does, how much of the rules'
// damage and at what share of the rules' price, and which artifact it is, if
// any); armour reaches the combatant as worn effects of the RPG core, written
// by agi::inventory; an item lying in the world is a rigid body like any
// other (it falls, is pushed, is held by telekinesis) that the inventory
// knows by its BodyHandle.
//
// Identity & Karma (v0.6.5) meets the others through VillageSociety, which
// this game owns and only calls into: a hit resolved between two persons, a
// blade landing on somebody's object and an owned item taken are reported
// where they are decided (resolve, updateSword, takeAimedItem, after the take); E on a person
// is interact(). The rules are agi::social's, the words SocialText's, the
// bench's actions SocialBench's: none of them live here.
//
// Names of abilities and swords are internal and provisional. Every number
// here is an experimental default to be judged by playing.

// Who carries the player's things: the character, not the combatant of the moment.
inline constexpr inventory::HolderId kPlayerHolder = kPlayerCharacter;

enum class Ability : u8 {
    Telekinesis, GravityField, EnergySlash, Enhancement, Fire, Frost, Lightning, Water, Wind,
    // v0.6.3: techniques nobody starts with. They are learned or acquired.
    Singularity,  // gravity: a strong, short pull over a wide sphere, at a price a beginner's reserve cannot pay
    AnchoredZone, // a zone of fire or of cold where one looks, with no bolt (Z chooses which)
    // v0.6.7C: the player's own gravity turned to the surface under the
    // crosshair, for as long as it is sustained. Chosen from the menu: the
    // historical Tab of --arcana-demo goes round the eleven before it.
    Reorientation
};
inline constexpr u32 kAbilityCount          = 9;  // the abilities of v0.6 to v0.6.2: what the bench character knows from the start
inline constexpr u32 kAbilityTotal          = 12; // with the techniques of v0.6.3 and the reorientation of v0.6.7C
inline constexpr u32 kAbilityCycle          = 11; // what PlayerCommands::nextAbility goes round (v0.6 to v0.6.3)
inline constexpr u32 kFirstElementalAbility = 4;  // Fire .. Wind (v0.6.2)
inline constexpr u32 kElementalAbilityCount = 5;

// How a menu of abilities would group them (v0.6.3: the contract for one, no
// menu yet). Provisional, as the abilities are.
enum class AbilityCategory : u8 { Motion, Body, Weapon, Elements };
inline constexpr u32 kAbilityCategoryCount = 4;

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
[[nodiscard]] std::string_view abilityCategoryName(AbilityCategory category) noexcept;
[[nodiscard]] AbilityCategory abilityCategory(Ability ability) noexcept;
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
    bool nextVariant{false};     // next kind of gravity field (with the anchored zone selected: fire or cold)
    bool nextSword{false};
    bool lightAttack{false};
    bool heavyAttack{false};
    bool resetExperiment{false};
    // v0.6.3. Use the progression station the crosshair is on: learn, train,
    // acquire. What a station stands for is experimental; using one is play.
    bool useStation{false};
    // v0.6.4. Pick up the loose item the crosshair is on.
    bool takeItem{false};
    // v0.6.5. E on the person the crosshair is on: give back what was taken
    // from them, give something that heals to one who is hurt, or talk.
    bool interact{false};
    // v0.6.7D. Dodge along dodgeDirection (below). The press is kept for
    // CombatRules::dodgeBuffer until a dodge can begin (in the air it waits
    // for the ground, inside a dodge for its chain point).
    bool dodge{false};
    // Select an ability directly, by its number (the path a menu, a favourite
    // or a shortcut would take). -1: none. One the player does not know is
    // refused, and says so.
    i32  selectAbility{-1};

    // Test bench (v0.6.1): not gameplay, kept apart from it.
    bool benchHeal{false};       // some health back
    bool benchRestore{false};    // health, mana and stamina full (never a resurrection)
    bool benchDrain{false};      // mana and stamina to zero
    bool benchNextBuild{false};  // next set of attributes
    bool benchNextEffect{false}; // apply the next temporary effect of the list
    bool benchNextEmitterMode{false}; // what the emitters fire: slash, fire, frost, lightning, water (v0.6.2)
    bool benchNextProfile{false};     // next starting point of progression: bench, novice, veteran (v0.6.3)

    bool guardHeld{false};
    f32  rotateYaw{0.0f};        // -1..1: turn the held body about the vertical
    f32  rotatePitch{0.0f};      // -1..1: tip it towards or away
    f32  distanceDelta{0.0f};    // metres to push the held body away (negative: closer)
    // v0.6.7D: where the movement keys point now, in the world (the
    // character's move input). Zero: no direction held, the dodge steps back.
    math::Vec3 dodgeDirection{};
};

// Where the player is and aims in this tick. `direction` goes from the eye to
// what the crosshair is on, so first and third person cast at the same thing.
struct AimFrame {
    math::Vec3 eye{};
    math::Vec3 direction{0.0f, 0.0f, 1.0f};
    math::Vec3 up{0.0f, 1.0f, 0.0f};
    f32        yaw{0.0f}; // of the view; a held body keeps its facing relative to it
    // The frame the yaw is an angle of (v0.6.7B): its Y axis is `up`. The
    // identity while the player stands upright in the world; on a wall or a
    // ceiling it is the view's own frame (CharacterCamera::frame).
    math::Quat frame{math::Quat::identity()};
    // Where the view points on the ground plane of the player, and the
    // orientation of something upright there that faces it.
    [[nodiscard]] math::Vec3 facing() const noexcept { return frame.rotate({std::sin(yaw), 0.0f, std::cos(yaw)}); }
    [[nodiscard]] math::Quat heading() const noexcept { return frame * math::Quat::fromAxisAngle(math::Vec3::unitY(), yaw); }
};

// What actions cost and what hits do (v0.6.1). Points of stamina, mana and
// health; the rules they feed are RpgConfig's. Experimental, all of it.
struct CombatRules {
    // Stamina. Paid when the attack begins, once; an attack that cannot be
    // paid for does not begin.
    f32  lightAttackStamina{10.0f};
    f32  heavyAttackStamina{28.0f};
    // With nothing in the hand (v0.6.4): a blow of the fist is blunt, takes
    // this share of a blade's damage and costs this share of its stamina.
    f32  unarmedDamageScale{0.35f};
    f32  unarmedStaminaScale{0.7f};
    // Running drains stamina; at zero it stops until sprintResumeStamina is back.
    f32  sprintStaminaPerSecond{6.0f};
    f32  sprintResumeStamina{15.0f};
    bool sprintCostsStamina{true};
    // v0.6.7D. A dodge is paid when it begins, once; one that cannot be paid
    // for does not begin (refused: the bar flashes). It breaks off a windup,
    // a cut or the guard. An attack asked for during a dodge begins once the
    // dodge is dodgeAttackAfter old (or over): the blow leaves from its last
    // stride, it is not lost. Provisional numbers.
    f32  dodgeStamina{15.0f};
    f32  dodgeBuffer{0.20f};     // s a press waits for the moment a dodge can begin
    f32  dodgeAttackAfter{0.20f};

    // Mana. Paid when the manifestation exists, once; nothing is cast that
    // cannot be paid for, and a refused cast costs nothing.
    f32 telekinesisMana{4.0f};           // to take a body
    f32 telekinesisManaPerSecond{2.0f};  // to go on holding anything
    f32 telekinesisManaPerLoad{6.0f};    // more per second at full effort (force asked / force available)
    f32 fieldMana{25.0f};
    f32 slashMana{12.0f};
    f32 enhancementMana{30.0f};
    // v0.6.7C. Gravitational reorientation: paid once to turn one's own
    // gravity to a surface (again to turn it to another), and per second for
    // as long as it is kept. Provisional, like every number here.
    f32 reorientMana{18.0f};
    f32 reorientManaPerSecond{2.0f};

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

    // Techniques (v0.6.3): mana, paid when the manifestation exists. The
    // singularity asks more than the reserve of a character with attributes
    // at 10 holds (100): knowing it is not being able to cast it.
    f32 singularityMana{130.0f};
    f32 anchoredZoneMana{32.0f};

    // Test bench.
    f32 benchHealAmount{25.0f};
    f32 benchBlowDamage{30.0f}; // v0.6.4: the slashing blow the bench gives the player, to feel armour with
    f32 benchEffectDuration{20.0f};
    // Fixtures of the yard.
    f32 emitterHealth{60.0f};
    f32 armouredTargetArmor{150.0f};     // physical damage x 0.4
    f32 wardedTargetResistance{0.6f};    // arcane damage x 0.4 while the ward lasts
    f32 vulnerableTargetWeakness{1.0f};  // slashing damage x 2
};

// How results of the simulation are read as practice (v0.6.3). The rules that
// turn practice into proficiency are progression::ProgressionConfig's; these
// only say how much one thing done in this game is "effort" (1 is one
// ordinary effective use) and how hard it was ("challenge", 1 at the limit of
// what the character can do). Experimental, all of it.
struct PracticeRules {
    // Telekinesis: effort per second is the load of the hold (the force asked
    // of it over the force it has), and so is its challenge: a feather
    // teaches nothing, a barrel at the limit teaches most.
    f32 telekinesisEffortPerSecond{1.0f};
    // Gravity fields: the mass a field holds awake, sampled a moment after
    // the cast and then every period while the field lasts.
    f32 fieldMassReference{200.0f}; // kg that are effort 1, before the field's strength
    f32 fieldChallengeMass{400.0f}; // kg that are challenge 1
    f32 fieldFirstSample{0.4f};     // weight of the first sample
    f32 fieldSample{0.15f};         // and of each later one
    f32 fieldSampleDelay{0.25f};    // s after the cast
    f32 fieldSamplePeriod{1.0f};    // s
    // Damage dealt: points of health that are effort 1.
    f32 damageReference{12.0f};
    // Something struck that has no health: pushed, heated, wet.
    f32 objectEffort{0.5f};
    f32 objectChallenge{0.5f};
    // An elemental bolt on bare ground that still left something (a puddle, ice).
    f32 groundEffort{0.3f};
    f32 groundChallenge{0.3f};
    // Wind: per dynamic body in the column, and the mass that is challenge 1.
    f32 windEffortPerBody{0.35f};
    f32 windChallengeMass{300.0f};
    // Artifacts: per manifestation of somebody else nullified, reflected or
    // absorbed, and per one of the wielder's own.
    f32 artifactForeignEffort{1.2f};
    f32 artifactOwnEffort{0.3f};
    f32 artifactOwnChallenge{0.3f};
    // Running: stamina spent that is effort 1; how hard running and jumping are.
    f32 sprintStaminaPerEffort{60.0f};
    f32 athleticsChallenge{0.6f};
    f32 jumpEffort{0.1f};
    // While enhanced, this share of what the body does also practises the enhancement.
    f32 enhancedShare{0.5f};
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

    // v0.6.3. Singularity: an Attract field, wide, strong and short.
    f32 singularityRadius{6.5f};
    f32 singularityStrength{42.0f}; // m/s^2, under ArcanaConfig::maxRadialAcceleration
    f32 singularityDuration{5.0f};
    // v0.6.7C. Reorientation: how far the surface may be, the most it lasts
    // (practice of gravity lengthens it; 0: until ended or unpaid) and the
    // gravity it gives, in multiples of the world's.
    f32 reorientReach{40.0f};
    f32 reorientDuration{30.0f};
    f32 reorientScale{1.0f};
    // Anchored zone: how far it can be placed, and how long it lasts.
    f32 anchoredZoneReach{16.0f};
    f32 anchoredZoneDuration{6.0f};
    // How near a progression station has to be to be used.
    f32 stationReach{5.0f};
    // v0.6.4. How near a loose item has to be to be picked up, and how far
    // from the crosshair line it may lie and still be the one meant.
    f32 itemReach{3.4f};
    f32 itemAimRadius{0.28f};
    // The intensity of a cast is the caster's ArcanePower times what its
    // proficiency adds, never more than this: attributes and practice
    // together do not leave the range the manifestations were made for.
    f32 maxCastIntensity{4.0f};

    CombatRules   rules{};
    PracticeRules practice{};
    // The rules of progression itself. Read when the game is created.
    progression::ProgressionConfig progression{};
    // The rules of carrying (capacity, the burden). Read when the game is created.
    inventory::InventoryConfig inventory{};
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

// A fixture that stands for a kind of source of progression (v0.6.3): a
// stone of the yard named progress_station_* in the .scene. The source is the
// definition (a stable id); this is only where it stands today.
struct Station {
    BodyHandle body{};
    u32        info{0};            // index into progressionStations()
    math::Vec3 top{};              // where its marker floats
    f32        sinceUse{1000.0f};  // seconds
    bool       lastGranted{false}; // the last use gave something
};

// One ability as a menu would list it (v0.6.3): whether the player knows it,
// what stands between knowing and using it, and what it costs now. The same
// answers casting gives.
struct AbilityEntry {
    Ability            ability{Ability::Telekinesis};
    AbilityCategory    category{AbilityCategory::Motion};
    std::string_view   name;
    progression::DefId skill{progression::kNoDef};     // what using it practises now
    progression::DefId knowledge{progression::kNoDef};
    u8   level{0};              // of that skill
    u8   minLevel{0};           // control it asks for
    bool known{false};
    bool unlocked{false};       // the capability it needs, if any, was acquired
    bool controlled{false};     // level >= minLevel
    f32  cost{0.0f};            // mana to cast it now, with what practice changed
    bool withinCapacity{false}; // the cost fits in the maximum of the reserve
    bool affordable{false};     // and in what is in it now
    [[nodiscard]] bool usable() const noexcept { return known && unlocked && controlled && withinCapacity; }
};

// The last thing practice gave, or did not give, and why (for the HUD).
struct ProgressGain {
    progression::DefId         skill{progression::kNoDef};
    f32                        points{0.0f}; // gathered over the reports of the last moments
    progression::PracticeNote  note{progression::PracticeNote::NoResult};
    progression::PracticeStage stage{progression::PracticeStage::Attempt};
    f32                        repeatFactor{1.0f};
    f32                        challengeFactor{1.0f};
    std::string_view           what;         // what was done (a literal)
    f32                        age{1000.0f}; // seconds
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
        Arc,        // charge jumped: from position along direction (its full length)
        // v0.6.3:
        Progress,   // a skill reached a new level (magnitude: the level)
        Acquired    // a source of progression gave something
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

// What an action on an item did (v0.6.4), for whoever shows it. `note` is a
// literal: what happened, or why it did not.
enum class ItemAction : u8 { Refused, Equipped, Unequipped, Used, Dropped, Taken, Studied };
struct ItemOutcome {
    ItemAction       action{ItemAction::Refused};
    std::string_view note;
    [[nodiscard]] bool done() const noexcept { return action != ItemAction::Refused; }
};

// An item about to lie in the world. Whoever owns the scene gives it a body
// (and something to be seen as); with no spawner set the game makes a plain box.
struct ItemDrop {
    inventory::ItemId item{inventory::kNoItem};
    inventory::DefId  def{inventory::kNoDef};
    u32               count{1};
    math::Vec3        position{};
    math::Quat        rotation{math::Quat::identity()};
};
using ItemSpawner = std::function<BodyHandle(const ItemDrop&)>;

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
    // v0.6.7A: the late half of the tick, after CharacterController::update
    // and PhysicsWorld::stepFixed. The solid sword is settled for the world
    // as it will be drawn: the wielder where it ended, every body where the
    // step left it (SwordFighter::settle). A tick without it is made up for
    // at the next tick(), a tick late.
    void lateTick(const CharacterController& character, f32 dt);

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
    [[nodiscard]] bool canSprint() const noexcept { return !m_sprintSpent && !isDefeated() && !m_inventory.burdened(kPlayerHolder); }
    // v0.6.7D: dodges paid for since the game began, and the attack waiting
    // for the end of the one under way (None if nothing waits).
    [[nodiscard]] u32 dodges() const noexcept { return m_dodges; }
    [[nodiscard]] combat::AttackKind heldAttack() const noexcept { return m_heldAttack; }
    [[nodiscard]] Build build() const noexcept { return m_build; }
    [[nodiscard]] const HitReport& lastDealt() const noexcept { return m_lastDealt; }
    [[nodiscard]] const HitReport& lastTaken() const noexcept { return m_lastTaken; }
    // Seconds since an action was refused for want of this resource.
    [[nodiscard]] f32 refusalAge(rpg::Resource resource) const noexcept { return m_refusalAge[static_cast<usize>(resource)]; }

    // ---- Progression (v0.6.3) -----------------------------------------------------
    [[nodiscard]] progression::ProgressionWorld& progression() noexcept { return m_progression; }
    [[nodiscard]] const progression::ProgressionWorld& progression() const noexcept { return m_progression; }
    [[nodiscard]] Profile profile() const noexcept { return m_profile; }
    // Puts the player's progression at one of the bench's starting points
    // (the command benchNextProfile cycles through them).
    void setProfile(Profile profile);
    // Every ability the game has, in menu order, as the player stands to it
    // now: what a future menu of abilities is built on. Selection is the
    // command PlayerCommands::selectAbility.
    [[nodiscard]] std::array<AbilityEntry, kAbilityTotal> repertoire() const;
    [[nodiscard]] AbilityEntry abilityEntry(Ability ability) const;
    // Presentation-only selection: valid while paused; never casts or advances time.
    // Variants: Gravity 0..6, AnchoredZone 0 fire / 1 frost, otherwise 0.
    bool equipAbility(Ability ability, u8 variant = 0);
    // The sword has to be carried (v0.6.4: it is an item of the inventory).
    bool equipSword(Sword sword);
    [[nodiscard]] AbilityEntry abilityEntry(Ability ability, u8 variant) const;
    [[nodiscard]] f32 holdManaPerSecond(f32 load) const noexcept;
    // ---- Gravitational reorientation (v0.6.7C) --------------------------------------
    // The player's gravity shift, if one lives (null otherwise), and what
    // keeping it costs now. endReorientation() ends it as its caster would
    // (false: there was none); the bench uses it before taking the player's
    // gravity for itself.
    [[nodiscard]] arcana::ManifestationHandle reorientation() const noexcept {
        return m_arcana.find(m_playerCaster, arcana::ManifestationKind::GravityShift);
    }
    [[nodiscard]] bool isReoriented() const noexcept { return !reorientation().isNull(); }
    [[nodiscard]] f32 reorientManaPerSecond() const noexcept;
    bool endReorientation();
    [[nodiscard]] f32 abilityDuration(Ability ability) const noexcept;
    [[nodiscard]] f32 abilityReach(Ability ability) const noexcept;
    // The skill that using the ability practises now (the anchored zone: fire or cold, as chosen).
    [[nodiscard]] progression::DefId skillOf(Ability ability) const noexcept;
    [[nodiscard]] arcana::Element zoneElement() const noexcept { return m_zoneElement; }
    // What the absorbing sword holds in this wielder's hands: the configured
    // capacity, scaled by its mastery of artifacts.
    [[nodiscard]] f32 absorberCapacity() const noexcept;
    [[nodiscard]] std::span<const Station> stations() const noexcept { return m_stations; }
    // The station the crosshair is on, near enough to be used (null if none).
    [[nodiscard]] const Station* aimedStation() const;
    [[nodiscard]] const ProgressGain& lastGain() const noexcept { return m_lastGain; }
    // The player's whole progression as bytes, and back. A restore that is
    // refused changes nothing and says why. This is the state of progression
    // only: not the world, not a save of the game.
    bool saveProgression(std::vector<u8>& out) const;
    progression::RestoreStatus loadProgression(std::span<const u8> bytes);
    // Lines for the overlay about progression (also part of describe()).
    [[nodiscard]] std::string describeProgression() const;

    // ---- Inventory & equipment (v0.6.4) ---------------------------------------------
    [[nodiscard]] inventory::InventoryWorld& inventory() noexcept { return m_inventory; }
    [[nodiscard]] const inventory::InventoryWorld& inventory() const noexcept { return m_inventory; }
    // The loose item the crosshair is on, near enough to be taken (kNoItem: none).
    [[nodiscard]] inventory::ItemId aimedItem() const noexcept { return m_aimedItem; }
    // False with nothing in the hand: blows are of the fist.
    [[nodiscard]] bool armed() const noexcept { return m_armed; }
    // What a blow does and costs with what is in the hand now.
    [[nodiscard]] const inventory::WeaponProps& weapon() const noexcept { return m_weapon; }
    // Health a blow of that weapon asks for, before the wielder's power and
    // the target's defences, and the stamina it costs this wielder: the same
    // numbers the blow itself uses.
    [[nodiscard]] f32 blowDamage(const inventory::WeaponProps& weapon, bool heavy) const noexcept;
    [[nodiscard]] f32 blowStamina(const inventory::WeaponProps& weapon, bool heavy) const noexcept;
    // The actions of the inventory. Like equipAbility, they are valid while
    // paused and advance no time. The primary action of an item: equipment is
    // put on, or taken off if it is on; a consumable is used.
    ItemOutcome activateItem(inventory::ItemId item);
    // Puts `count` of a carried record on the ground in front of the player.
    ItemOutcome dropItem(inventory::ItemId item, u32 count = 1);
    ItemOutcome takeAimedItem();
    // Test bench, standing in for an investigation that does not exist: the
    // character learns the next fact of the first carried object that still
    // has one to be learned.
    ItemOutcome studyLegacy();
    // Test bench: one of every thing that is worn or held and two of every
    // thing that is used, straight into the bag (what only weighs stays in the world).
    void giveBenchKit();
    // Test bench: a physical (slashing) blow on the player, through the one
    // path of damage, and what the player's defence made of it in words. The
    // yard's emitters deal arcane and elemental damage, which armour does not
    // touch: this is what there is to try armour against.
    void benchBlow();
    // Who gives a dropped item its body. Unset: a plain box.
    void setItemSpawner(ItemSpawner spawner) { m_itemSpawner = std::move(spawner); }
    // What the player carries, wears and knows of its objects, as bytes, and
    // back. A restore that is refused changes nothing. Not a save of the game:
    // what lies in the world is not in it.
    bool saveInventory(std::vector<u8>& out) const;
    inventory::RestoreStatus loadInventory(std::span<const u8> bytes);
    [[nodiscard]] std::string describeInventory() const;

    // ---- Identity & Karma (v0.6.5) ----------------------------------------------------
    [[nodiscard]] VillageSociety& society() noexcept { return m_society; }
    [[nodiscard]] const VillageSociety& society() const noexcept { return m_society; }
    // The person the crosshair is on, within reach (kNoCharacter: none). A ray: ask it when it is needed.
    [[nodiscard]] identity::CharacterId aimedPerson() const noexcept { return m_society.aimedPerson(m_aim.eye, m_aim.direction); }

    // ---- Conversations (First Playable) --------------------------------------------
    // The book is loaded by whoever knows the assets (VillageApp, tests). Talking
    // reads the society and the inventory and changes neither.
    [[nodiscard]] VillageDialogue& dialogue() noexcept { return m_dialogue; }
    [[nodiscard]] const VillageDialogue& dialogue() const noexcept { return m_dialogue; }
    // Opens a conversation with that person (VillageApp, on E). False: nobody to talk to.
    bool openDialogue(identity::CharacterId who) { return !isDefeated() && m_dialogue.open(who); }
    // Takes a choice of the open conversation. One that hands something over
    // does it through the society first (give back, else heal: what E did
    // before v0.7.1), so the next line already knows. False: no such choice.
    bool chooseDialogue(usize index);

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
    [[nodiscard]] const std::string& progressNotice() const noexcept { return m_progressNotice; }
    [[nodiscard]] f32 progressNoticeAge() const noexcept { return m_progressNoticeAge; }
    // Lines for the overlay: vitals, selection, what is active, the target
    // under the crosshair, the last hits and the last message.
    [[nodiscard]] std::string describe(const PhysicsWorld& world) const;
    // The target the crosshair is on (null if none within reach).
    [[nodiscard]] const TrainingTarget* aimedTarget(const PhysicsWorld& world) const;

    // The sword hand as update() used it, from where the player aims.
    [[nodiscard]] static combat::SwordFrame swordFrame(const AimFrame& aim) noexcept;
    // The same with the wielder's own body: where its sword is withdrawn to
    // when there is no room for it in the hand (v0.6.7C-R1).
    [[nodiscard]] static combat::SwordFrame swordFrame(const AimFrame& aim, const CharacterController& character) noexcept;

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
        progression::DefId   skill{progression::kNoDef}; // what set it in motion, for whoever counts practice (v0.6.3)
    };
    // A gravity field of the player whose effect is being read as practice.
    struct FieldWatch {
        arcana::ManifestationHandle handle{};
        u32                         serial{0};
        f32                         timer{0.0f};
        f32                         strength{1.0f};
        bool                        sampled{false};
    };
    static constexpr usize kMaxFieldWatches = 8;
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
    void noteMover(BodyHandle body, rpg::CombatantHandle by, progression::DefId skillId = progression::kNoDef) noexcept;
    [[nodiscard]] rpg::CombatantHandle moverOf(BodyHandle body) const noexcept;
    [[nodiscard]] progression::DefId moverSkill(BodyHandle body) const noexcept;

    // ---- Progression (v0.6.3) ---------------------------------------------------
    [[nodiscard]] bool knows(Ability ability) const noexcept;
    [[nodiscard]] f32 factor(progression::DefId skillId, progression::Aspect aspect) const noexcept;
    [[nodiscard]] f32 castIntensity(Ability ability) const noexcept;
    [[nodiscard]] f32 abilityCost(Ability ability) const noexcept;
    [[nodiscard]] bool mayUse(Ability ability);
    [[nodiscard]] bool affordable(Ability ability, f32 cost);
    void selectFirstKnown() noexcept;
    progression::PracticeAward practise(progression::DefId skillId, progression::PracticeStage stage, f32 effort, f32 challenge,
                                        u64 action, u32 context, std::string_view what);
    void practiseHit(progression::DefId skillId, const rpg::DamageRequest& request, const rpg::DamageResult& result, u64 action,
                     u32 context, std::string_view what);
    void practiseArtifact(const arcana::ArtifactOutcome& outcome);
    void practiseBolt(const arcana::ElementContact& contact);
    void practiseBody(const CharacterController& character);
    void watchField(arcana::ManifestationHandle handle, f32 strength) noexcept;
    void practiseFields(f32 dt);
    [[nodiscard]] math::Vec3 zoneCenter(const AimFrame& aim) const;
    void castSingularity(const AimFrame& aim, const CharacterController& character);
    void castAnchoredZone(const AimFrame& aim);
    [[nodiscard]] i32 stationAt(const AimFrame& aim) const;
    void useStation(const AimFrame& aim);
    [[nodiscard]] std::string describeSource(progression::DefId sourceId) const;
    [[nodiscard]] std::string describeRequirement(const progression::AcquireResult& why) const;
    [[nodiscard]] std::string describeAspects(progression::DefId skillId) const;
    [[nodiscard]] std::string describeStation(const Station& station) const;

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

    // ---- Inventory & equipment (v0.6.4) -------------------------------------------
    void refreshWeapon() noexcept;
    void bindItems(std::span<const SceneBodyInfo> bodies);
    void weighItemBody(BodyHandle body, f32 kilograms) noexcept;
    [[nodiscard]] inventory::ItemId pickItem(const AimFrame& aim) const;
    [[nodiscard]] BodyHandle spawnItemBody(const ItemDrop& drop);
    void noteBurden(bool wasBurdened);

    void benchCommands(const PlayerCommands& commands);
    void castSelected(const AimFrame& aim, CharacterController& character);
    void endSelected();
    void updateHold(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, f32 dt);
    void sustainHold(f32 dt);
    void castReorientation(const AimFrame& aim, const CharacterController& character);
    void sustainReorientation(const CharacterController& character, f32 dt);
    void syncEnhancement();
    void updateSword(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, bool castSlash, f32 dt);
    void updateEmitters(const CharacterController& character, f32 dt);
    void updateLevitators(f32 dt);
    void updateSprint(const CharacterController& character, f32 dt);
    // v0.6.7D: begins the dodge a press asked for when it can, and keeps the
    // attacks and the guard of the commands off the sword while one is under
    // way. Returns what the sword is given in this tick.
    PlayerCommands updateDodge(const PlayerCommands& commands, const AimFrame& aim, CharacterController& character, bool& castSlash,
                               f32 dt);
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
    f32                  m_eyeHeight{1.64f}; // of the eye the last tick aimed from, above the character's feet along its up
    rpg::RpgWorld        m_rpg{};
    progression::ProgressionWorld m_progression; // after m_rpg: it writes the player's permanent values there
    inventory::InventoryWorld     m_inventory;   // after m_rpg: it writes what the player wears there
    VillageSociety                m_society;     // after m_rpg and m_inventory: it plays persons there and hands things over
    VillageDialogue               m_dialogue{m_society, m_inventory, kPlayerHolder}; // after m_society: it reads it (First Playable)

    // Inventory & equipment (v0.6.4)
    ItemSpawner             m_itemSpawner;
    inventory::ItemId       m_aimedItem{inventory::kNoItem};
    inventory::WeaponProps  m_weapon{};           // of what is in the hand (the fist's, with nothing in it)
    bool                    m_armed{true};
    u32                     m_dropsSinceTick{0};  // things dropped while no tick ran are not put inside one another
    u32                     m_itemScanTick{0};    // ticks since the item under the crosshair was last looked for
    static constexpr u32    kItemScanPeriod = 6;  // ticks: 20 times a second at 120 Hz
    std::vector<BodyHandle> m_displaced;          // reused by loadInventory

    rpg::CombatantHandle m_player{};
    arcana::CasterId     m_playerCaster{arcana::kNoCaster};
    Build                m_build{Build::Balanced};
    u32                  m_benchEffect{0};        // next test effect to apply
    bool                 m_wasAlive{true};
    bool                 m_sprintSpent{false};
    // v0.6.7D: a dodge press waiting (seconds left), where it pointed, the
    // attack asked for during a dodge (it begins at its last stride), and
    // how many dodges were paid for.
    f32                  m_dodgeWait{0.0f};
    math::Vec3           m_dodgeAsk{};
    combat::AttackKind   m_heldAttack{combat::AttackKind::None};
    u32                  m_dodges{0};
    bool                 m_enhanced{false};       // the enhancement's effects are on the player
    u32                  m_shiftSerial{0};        // v0.6.7C: the reorientation being sustained
    bool                 m_shiftSeen{false};      // one was alive at the last tick (its end is said once)
    bool                 m_shiftStood{false};     // its bearer has stood on the surface it chose (practice, once)
    u32                  m_enhancedSerial{0};     // of the manifestation they came from
    std::array<BodyHandle, 4>          m_playerBodies{};
    std::array<Mover, kMaxMovers>      m_movers{};
    std::array<f32, rpg::kResourceCount> m_refusalAge{1000.0f, 1000.0f, 1000.0f};
    HitReport            m_lastDealt{};
    HitReport            m_lastTaken{};

    elements::ObjectHandle m_playerMatter{};
    EmitterMode            m_emitterMode{EmitterMode::Slash};
    std::vector<NamedBody> m_names; // sorted by body bits

    // Progression (v0.6.3)
    Profile                 m_profile{Profile::Bench};
    arcana::Element         m_zoneElement{arcana::Element::Fire}; // what the anchored zone is made of
    ProgressGain            m_lastGain{};
    std::string             m_notice;                // a level or an attribute gained in this tick: said last
    std::vector<Station>    m_stations;
    std::array<FieldWatch, kMaxFieldWatches> m_fieldWatch{};
    std::vector<BodyHandle> m_queryScratch;          // reused: no allocation per query
    f32                     m_playerMass{80.0f};
    u32                     m_sprintBout{0};
    bool                    m_wasSprinting{false};
    u32                     m_artifactActions{0};
    std::array<u32, 4>      m_dischargeSerials{};    // cuts released from the absorbing sword's charge: the artifact's doing
    u32                     m_dischargeNext{0};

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
    std::string                 m_progressNotice;
    f32                         m_progressNoticeAge{1000};
    f32                         m_messageAge{1000.0f};
};

} // namespace agi::sandbox
