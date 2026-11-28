#pragma once

#include "agi/Engine.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace agi::sandbox {

// The playable side of Arcana and sword combat (v0.6): what the player can
// select, cast and swing, and the fixtures of the experimentation yard
// (training targets, emitters, a levitator). Logic only: it knows the physics
// world, ArcanaWorld and SwordFighter, never a window, a renderer or a device,
// so the headless tests drive exactly what the executable runs.
//
// Names of abilities and swords are internal and provisional. Every number
// here is an experimental default to be judged by playing.

enum class Ability : u8 { Telekinesis, GravityField, EnergySlash, Enhancement };
inline constexpr u32 kAbilityCount = 4;

enum class FieldVariant : u8 { Light, Heavy, Weightless, Inverted, Sideways, Attract, Repel };
inline constexpr u32 kFieldVariantCount = 7;

enum class Sword : u8 { Steel, Nullifier, Reflector, Absorber };
inline constexpr u32 kSwordCount = 4;

[[nodiscard]] std::string_view abilityName(Ability ability) noexcept;
[[nodiscard]] std::string_view fieldVariantName(FieldVariant variant) noexcept;
[[nodiscard]] std::string_view swordName(Sword sword) noexcept;
[[nodiscard]] arcana::ArtifactKind artifactOf(Sword sword) noexcept;

inline constexpr arcana::CasterId kPlayerCaster        = 1u;
inline constexpr arcana::CasterId kFirstEmitterCaster  = 10u;
inline constexpr arcana::CasterId kFirstLevitatorCaster = 100u;

// What the player asked for in one fixed tick. The first group are edges: true
// in the one tick that consumes the press. The second group are levels.
struct PlayerCommands {
    bool cast{false};            // the selected ability
    bool endEffect{false};       // end what the selected ability has active
    bool throwObject{false};     // throw the held body
    bool nextAbility{false};
    bool nextVariant{false};     // next kind of gravity field
    bool nextSword{false};
    bool lightAttack{false};
    bool heavyAttack{false};
    bool resetExperiment{false};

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
    // 1 + 2 * charge / capacity.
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
};

// Minimal receiver of impacts: enough to see that a blow landed and how hard.
// Health, damage and resistances belong to the RPG Core.
struct TrainingTarget {
    BodyHandle  body{};
    std::string name;
    u32         hits{0};
    f32         lastImpulse{0.0f}; // N*s of the last blow (the nominal one for a target that cannot move)
    f32         sinceHit{1000.0f}; // seconds
    std::string lastBy;            // "ataque leve", "corte de energia", ...
};

struct Emitter {
    BodyHandle       body{};
    std::string      name;
    arcana::CasterId caster{arcana::kNoCaster};
    math::Vec3       muzzle{};
    math::Vec3       forward{0.0f, 0.0f, 1.0f};
    bool             sealed{false}; // its slashes can only be nullified
    bool             active{false}; // somebody is in its lane
    f32              timer{0.0f};
    u32              fired{0};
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
// whoever reads it. Arcana and combat do not depend on it being read.
struct Feedback {
    enum class Kind : u8 { MeleeHit, SlashImpact, PlayerHit, Blocked, Nullified, Reflected, Absorbed, Refused, Discharge, Thrown };
    Kind       kind{Kind::MeleeHit};
    math::Vec3 position{};
    math::Vec3 direction{};
    f32        magnitude{0.0f};
};

class ArcanaGame {
public:
    explicit ArcanaGame(PhysicsWorld& world, const ArcanaGameConfig& config = {});

    // After a scene is loaded into the world (and before the first tick):
    // ends everything, forgets the old fixtures and finds the new ones by
    // name. `arcana_target_*` are training targets, `arcana_emitter_*`
    // emitters (`arcana_emitter_sealed*` fire slashes only the nullifier
    // ends), `arcana_levitator_N` holds the prop `arcana_levitated_N`, and
    // every dynamic body named `arcana_*` or `arcane_*` is a prop that
    // resetExperiment() puts back.
    void bind(std::span<const SceneBodyInfo> bodies);

    // One fixed tick: before CharacterController::update and
    // PhysicsWorld::stepFixed.
    void tick(const PlayerCommands& commands, const AimFrame& aim, CharacterController& character, f32 dt);

    // Ends every manifestation, puts the yard's props back where the scene
    // placed them, clears counters and the sword's charge. The player stays
    // where it is. A scene reload does the same through bind().
    void resetExperiment();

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
    [[nodiscard]] f32 strength() const noexcept { return m_strength; } // of blows, with the enhancement
    [[nodiscard]] const AimFrame& aim() const noexcept { return m_aim; }

    [[nodiscard]] arcana::ArcanaWorld& arcana() noexcept { return m_arcana; }
    [[nodiscard]] const arcana::ArcanaWorld& arcana() const noexcept { return m_arcana; }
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
    // Two lines for the overlay: selection and what is active.
    [[nodiscard]] std::string describe(const PhysicsWorld& world) const;

    // The sword hand as update() used it, from where the player aims.
    [[nodiscard]] static combat::SwordFrame swordFrame(const AimFrame& aim) noexcept;

private:
    struct Prop {
        BodyHandle body{};
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
    };

    void say(std::string text);
    void push(Feedback::Kind kind, const math::Vec3& position, const math::Vec3& direction, f32 magnitude);
    [[nodiscard]] TrainingTarget* targetOf(BodyHandle body) noexcept;
    [[nodiscard]] BodyHandle pickTelekinesisTarget(const AimFrame& aim, const CharacterController& character) const;
    [[nodiscard]] math::Vec3 fieldCenter(const AimFrame& aim, const CharacterController& character) const;
    [[nodiscard]] f32 absorbRoom() const noexcept;

    void castSelected(const AimFrame& aim, CharacterController& character);
    void endSelected();
    void updateHold(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, f32 dt);
    void updateSword(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, bool castSlash, f32 dt);
    void updateEmitters(const CharacterController& character, f32 dt);
    void updateLevitators(f32 dt);
    void readEvents();

    PhysicsWorld*        m_world;
    ArcanaGameConfig     m_config;
    arcana::ArcanaWorld  m_arcana;
    combat::SwordFighter m_fighter{};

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
