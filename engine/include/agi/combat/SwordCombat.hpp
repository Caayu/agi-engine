#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace agi::combat {

// Melee with a one-handed sword (v0.6): light attack, heavy attack, a third
// swing that releases something from the blade (an Arcana energy slash), and
// guard. A foundation to try combat with, not a combat system: there is no
// health, stamina, animation or equipment here. What a blow does is physical
// (an impulse on what it hits) and reported (MeleeHit); deciding what a hit
// means belongs to the game.
//
// Everything is timed in seconds on the fixed tick and carried across tick
// boundaries, so an attack takes the same time and sweeps the same arc at any
// tick or frame rate. Depends on physics only.

enum class AttackKind : u8 { None, Light, Heavy, Arcane };
enum class SwordPhase : u8 {
    Idle,
    Guard,    // blade raised; isGuarding() once guardRaise has passed
    Windup,   // preparing: committed, nothing is hit yet
    Active,   // the blade sweeps its arc and hits
    Recovery  // returning; may be cut short by the next command (see AttackConfig)
};

[[nodiscard]] std::string_view attackKindName(AttackKind kind) noexcept;
[[nodiscard]] std::string_view swordPhaseName(SwordPhase phase) noexcept;

// One attack: its timing and the arc the blade sweeps during the active
// window. Angles are those of the blade about the wielder's shoulder,
// relative to where the wielder aims: yaw to the right, pitch upwards.
struct AttackConfig {
    f32 windup{0.10f};
    f32 active{0.12f};
    f32 recovery{0.24f};
    f32 attackCancel{0.10f}; // seconds into recovery from which a buffered attack starts
    f32 guardCancel{0.0f};   // seconds into recovery from which guard may be raised
    f32 impulse{110.0f};     // N*s given to what the blade hits
    f32 yawStart{0.0f};
    f32 yawEnd{0.0f};
    f32 pitchStart{0.0f};
    f32 pitchEnd{0.0f};
};

// Experimental design parameters: a starting point to be judged by playing.
struct SwordConfig {
    // Light: a quick level cut, right to left (the next one in a chain comes back).
    AttackConfig light{0.10f, 0.12f, 0.24f, 0.10f, 0.00f, 110.0f,
                       math::radians(62.0f), math::radians(-62.0f), math::radians(10.0f), math::radians(-12.0f)};
    // Heavy: an overhead chop. Slower to start and to recover, three times the blow.
    AttackConfig heavy{0.30f, 0.16f, 0.44f, 0.26f, 0.14f, 320.0f,
                       math::radians(14.0f), math::radians(-14.0f), math::radians(78.0f), math::radians(-42.0f)};
    // Arcane: the swing that projects from the blade. The game releases the
    // manifestation when its active window opens (events().activeStarted).
    AttackConfig arcane{0.08f, 0.12f, 0.22f, 0.10f, 0.00f, 80.0f,
                        math::radians(-50.0f), math::radians(50.0f), math::radians(18.0f), math::radians(-6.0f)};

    f32 guardRaise{0.07f};   // seconds from the command until the guard holds
    // One command is remembered while the sword is busy and starts at the
    // first moment the rules allow. It is dropped only if this long passes
    // first: a press during a light attack always chains, one at the start of
    // a heavy attack does not queue behind the whole of it.
    f32 inputBuffer{0.35f};
    f32 gripDistance{0.45f}; // from the shoulder to where the blade begins
    f32 reach{1.80f};        // from the shoulder to the tip
    f32 bladeRadius{0.11f};
    f32 maxHitSpeed{6.0f};   // a blow never gives a body more than this, m/s
    // v0.6.6: what stops the blade besides static geometry. A kinematic or
    // dynamic body with one of these categories between the wielder and a
    // target (from the shoulder to the point struck, or along the blade from
    // its base to that point) keeps the target from being struck. 0: only
    // static geometry, as until v0.6.5.
    u32 blockerCategories{kBarrierCollisionCategory};
};

// Commands of one tick. The *Pressed fields are edges: true in the tick the
// command was given (the game consumes its buffered press there).
//
// The *Allowed fields (v0.6.1) say whether the wielder can begin each attack
// right now: the game sets them from what the attack costs (stamina, mana).
// They are read at the moment an attack would begin, not when its command was
// given: a remembered command that arrives there and is not allowed is
// dropped and reported (SwordEvents::commandRefused), and the sword goes on
// as if it had not been given. At most one attack begins per update(), so
// what was allowed before the update is still affordable inside it.
struct SwordInput {
    bool lightPressed{false};
    bool heavyPressed{false};
    bool arcanePressed{false};
    bool guardHeld{false};
    bool lightAllowed{true};
    bool heavyAllowed{true};
    bool arcaneAllowed{true};
};

// Where the wielder stands and aims in this tick.
struct SwordFrame {
    math::Vec3 origin{};                    // the sword arm's shoulder
    math::Vec3 forward{0.0f, 0.0f, 1.0f};   // unit aim direction
    math::Vec3 up{0.0f, 1.0f, 0.0f};        // the wielder's up
};

struct MeleeHit {
    BodyHandle body{};
    BodyType   bodyType{BodyType::Static};
    AttackKind attack{AttackKind::None};
    u32        attackSerial{0}; // which attack of this fighter (see SwordFighter::attackSerial)
    math::Vec3 point{};      // on the body
    math::Vec3 direction{};  // of the blow
    f32        impulse{0.0f}; // N*s applied (0 for a body that cannot move)
};

struct SwordEvents {
    bool       attackStarted{false}; // an attack began its windup in this tick
    bool       activeStarted{false}; // an attack began to hit in this tick
    bool       attackEnded{false};   // an attack finished or was cut short
    bool       guardRaised{false};   // the guard began to hold in this tick
    bool       commandExpired{false}; // the remembered command was dropped (inputBuffer)
    bool       commandRefused{false}; // a command reached its moment and was not allowed (SwordInput::*Allowed)
    // v0.6.6: times in this tick the blade reached a body and something solid
    // was in the way (a body is tried again at every pose of the arc, so one
    // target behind a wall counts once per pose).
    u32        hitsBlocked{0};
    AttackKind attack{AttackKind::None}; // the attack the flags above refer to
    AttackKind refused{AttackKind::None}; // the attack commandRefused refers to
};

// Direction of the blade and how far it is held out, for drawing.
struct SwordPose {
    f32 yaw{0.0f};
    f32 pitch{0.0f};
    f32 extend{1.0f}; // 1: arm's length; below: drawn back towards the body
};

// The sword hand of one fighter.
class SwordFighter {
public:
    explicit SwordFighter(const SwordConfig& config = {});

    // Advances one fixed tick: takes the commands, moves through the phases
    // and, during an active window, sweeps the blade through `world`. `filter`
    // selects what the blade can hit (normally the wielder's own query filter,
    // which leaves the wielder out); a body behind static geometry as seen
    // from the shoulder is not hit. Each body is hit at most once per attack.
    // `strength` scales the impulse of blows (1 = the configured one).
    // Non-finite or non-positive dt is ignored.
    void update(const SwordInput& input, const SwordFrame& frame, PhysicsWorld& world, const QueryFilter& filter,
                f32 strength, f32 dt);

    // Back to Idle with nothing remembered (respawn, scene reload).
    void reset() noexcept;

    [[nodiscard]] SwordPhase phase() const noexcept { return m_phase; }
    [[nodiscard]] AttackKind attack() const noexcept { return m_attack; }
    [[nodiscard]] f32 phaseTime() const noexcept { return m_time; }
    // True while the guard holds (raised for at least guardRaise).
    [[nodiscard]] bool isGuarding() const noexcept;
    [[nodiscard]] AttackKind bufferedCommand() const noexcept { return m_buffered; }
    [[nodiscard]] const SwordEvents& events() const noexcept { return m_events; }
    // Bodies hit in the last update().
    [[nodiscard]] std::span<const MeleeHit> hits() const noexcept { return m_hits; }
    // Blade positions sampled in the last update() (empty outside an active
    // window): what an artifact blade touched in this tick.
    [[nodiscard]] std::span<const Capsule> sweeps() const noexcept { return m_sweeps; }
    // Bodies hit so far by the attack in progress.
    [[nodiscard]] u32 struckCount() const noexcept { return m_struckCount; }
    // Counts the attacks this fighter began (v0.6.1): 1 for the first, never
    // 0 while one is in progress and never reused. With the fighter's
    // identity it names one blow, so whoever resolves hits can count a blow
    // once per target however many bodies of the target it touched.
    [[nodiscard]] u32 attackSerial() const noexcept { return m_attackSerial; }

    // The blade as it is now, in any phase.
    [[nodiscard]] SwordPose pose() const noexcept;
    [[nodiscard]] Capsule blade(const SwordFrame& frame) const noexcept;
    // The blade for given angles: the geometry update() sweeps.
    [[nodiscard]] Capsule bladeAt(const SwordFrame& frame, f32 yaw, f32 pitch, f32 extend = 1.0f) const noexcept;

    [[nodiscard]] SwordConfig& config() noexcept { return m_config; }
    [[nodiscard]] const SwordConfig& config() const noexcept { return m_config; }

    static constexpr usize kMaxStruck = 24;

private:
    [[nodiscard]] const AttackConfig& attackConfig(AttackKind kind) const noexcept;
    void startAttack();
    bool startOrRefuse(const SwordInput& input);
    void enter(SwordPhase phase) noexcept;
    void sweep(f32 fromTime, f32 toTime, const SwordFrame& frame, PhysicsWorld& world, const QueryFilter& filter, f32 strength);
    [[nodiscard]] bool blockedFrom(const math::Vec3& from, const math::Vec3& point, BodyHandle target, const PhysicsWorld& world,
                                   const QueryFilter& filter) const noexcept;
    void strike(const Capsule& blade, const math::Vec3& direction, const SwordFrame& frame, PhysicsWorld& world,
                const QueryFilter& filter, f32 strength);
    void arcAngles(f32 u, f32& yaw, f32& pitch) const noexcept;

    SwordConfig m_config;
    SwordPhase  m_phase{SwordPhase::Idle};
    AttackKind  m_attack{AttackKind::None};
    AttackKind  m_buffered{AttackKind::None};
    f32         m_time{0.0f};       // seconds in the current phase
    f32         m_bufferAge{0.0f};
    u32         m_attackSerial{0};
    bool        m_mirrored{false};  // this light attack goes left to right (chained)
    bool        m_lastWasLight{false};
    SwordEvents m_events{};

    std::array<BodyHandle, kMaxStruck> m_struck{};
    u32                                m_struckCount{0};
    std::vector<MeleeHit>              m_hits;
    std::vector<Capsule>               m_sweeps;
    std::vector<BodyHandle>            m_scratch;
};

} // namespace agi::combat
