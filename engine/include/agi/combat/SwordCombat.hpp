#pragma once

#include "agi/combat/BladeResolver.hpp"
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

    // v0.6.7A: the sword as an object. What is drawn and what collides are
    // both made from these and from gripDistance and reach (the blade is
    // reach - gripDistance long, always: holding the sword closer moves the
    // guard, it does not shorten the steel).
    f32 bladeHalfWidth{0.036f};
    f32 bladeHalfThickness{0.008f};
    f32 hiltLength{0.238f};
    f32 guardHalfWidth{0.085f};
    f32 guardHalfThickness{0.016f};
    // How the sword's solid volume is kept out of the world (BladeResolver).
    BladeTuning solid{};
    // False: the blade goes where the clock says, through anything, as until
    // v0.6.6. Kept to measure against and for the tests of what the striking
    // volume alone does. The game leaves it on; the laboratory's bench can
    // turn it off to compare, and says so.
    bool solidBlade{true};

    [[nodiscard]] BladeShape bladeShape() const noexcept {
        return {reach - gripDistance, bladeHalfWidth, bladeHalfThickness, hiltLength, guardHalfWidth, guardHalfThickness};
    }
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
    // The wielder's own body (v0.6.7C-R1): a capsule from `feet` along
    // `up`. Where the sword is withdrawn to when no pose in the hand is clear
    // (BladeRequest::bodyFeet). A height of 0: the wielder has none to offer.
    math::Vec3 feet{};
    f32        bodyHeight{0.0f};
    f32        bodyRadius{0.0f};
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
    // v0.6.7A: the cut met something solid in this tick and ended there: the
    // active window gave way to a recovery that starts from the pose of
    // contact. bladeContact says what was met, where and how fast.
    bool         bladeStopped{false};
    BladeContact bladeContact{};
    // v0.6.7C-R1: there is no room for the sword (it is withdrawn against
    // the body, or has nowhere to be). An attack that was in its active
    // window ended without striking (bladeWithdrawn); a command that reached
    // its moment was refused for that reason (commandRefused and noRoom).
    bool         bladeWithdrawn{false};
    bool         noRoom{false};
    AttackKind attack{AttackKind::None}; // the attack the flags above refer to
    AttackKind refused{AttackKind::None}; // the attack commandRefused refers to
};

// Direction of the blade and how far the guard is held out, relative to
// where the wielder aims (SwordFrame). The blade's length does not depend on
// extend (v0.6.7A).
struct SwordPose {
    f32 yaw{0.0f};
    f32 pitch{0.0f};
    f32 extend{1.0f}; // 1: arm's length; below: the guard drawn back towards the body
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

    // v0.6.7A: where the solid sword ends this tick. update() calls it itself
    // with the frame it was given, which is all a fighter whose owner does
    // nothing else needs. An owner that moves the wielder and steps the
    // physics after update() says so once (setDeferredSettle) and calls
    // settle() after both, with the frame the wielder has then: the pose kept
    // is then valid for the world as it is drawn (the wielder where it ended,
    // every body where the step left it), and the path to it was swept
    // against both as they moved. A deferred settle that was never called is
    // made up for at the next update().
    void setDeferredSettle(bool deferred) noexcept { m_deferred = deferred; }
    void settle(const SwordFrame& frame, const PhysicsWorld& world, const QueryFilter& filter, f32 dt);

    // Back to Idle with nothing remembered (respawn, scene reload).
    void reset() noexcept;
    // v0.6.7D: the wielder broke off what the sword was doing (a dodge). An
    // attack in its windup or its active window gives way to its recovery,
    // from the pose the clock had it at (as a cut stopped by something solid
    // does: the solid sword is carried from where it is, never placed); the
    // guard drops; a recovery goes on. Nothing remembered is kept. True if an
    // attack or the guard was broken off. Call it before update().
    bool interrupt() noexcept;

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

    // The pose the phase asks for now (the clock's; what the world allows is solidPose()).
    [[nodiscard]] SwordPose pose() const noexcept;
    // The blade as it is: where the solid sword was kept (v0.6.7A), as the
    // volume that strikes (from the guard to the tip, bladeRadius). Before the
    // first update(), or with solidBlade off, the pose asked for in the frame given.
    [[nodiscard]] Capsule blade(const SwordFrame& frame) const noexcept;
    // The volume that strikes for given angles: the geometry update() sweeps.
    [[nodiscard]] Capsule bladeAt(const SwordFrame& frame, f32 yaw, f32 pitch, f32 extend = 1.0f) const noexcept;

    // ---- The solid sword (v0.6.7A) -----------------------------------------
    // What resolves it: status, contact, statistics, the poses asked for and kept.
    [[nodiscard]] const BladeResolver& solid() const noexcept { return m_resolver; }
    // The pose of the solid sword in the world, at the end of the last tick.
    [[nodiscard]] const BladePose& solidPose() const noexcept { return m_resolver.pose(); }
    // The pose to draw a fraction alpha into the frame after the last tick:
    // on the path that was swept. Valid once hasSolidPose().
    [[nodiscard]] BladePose renderPose(f32 alpha) const noexcept { return m_resolver.poseAt(alpha); }
    [[nodiscard]] bool hasSolidPose() const noexcept { return m_config.solidBlade && m_resolver.valid(); }
    // The sword can strike (v0.6.7C-R1): it is in the hand. False while it is
    // withdrawn against the body or has nowhere to be; always true without the solid sword.
    [[nodiscard]] bool canStrike() const noexcept { return !hasSolidPose() || m_resolver.inHand(); }
    // A pose relative to the aim, in the world; and back.
    [[nodiscard]] BladePose worldPose(const SwordFrame& frame, const SwordPose& pose) const noexcept;
    [[nodiscard]] SwordPose relativePose(const SwordFrame& frame, const BladePose& pose) const noexcept;

    [[nodiscard]] SwordConfig& config() noexcept { return m_config; }
    [[nodiscard]] const SwordConfig& config() const noexcept { return m_config; }

    static constexpr usize kMaxStruck = 24;

private:
    [[nodiscard]] const AttackConfig& attackConfig(AttackKind kind) const noexcept;
    void startAttack();
    bool startOrRefuse(const SwordInput& input);
    void enter(SwordPhase phase) noexcept;
    [[nodiscard]] f32 sweep(f32 fromTime, f32 toTime, const SwordFrame& frame, PhysicsWorld& world, const QueryFilter& filter,
                            f32 strength, f32 dt);
    void stopCut(const SwordPose& at, const BladeContact& contact) noexcept;
    void syncResolver() noexcept;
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

    // v0.6.7A.
    BladeResolver m_resolver{};
    SwordPose     m_recoverFrom{}; // where the recovery in progress starts from: the end of the arc, or the pose of contact
    bool          m_onPath{true};  // the solid sword ended the last tick at the pose asked for
    bool          m_stopPending{false}; // a cut was stopped after update() (by settle()): the next update() ends it
    bool          m_deferred{false};
    bool          m_settled{true};

    std::array<BodyHandle, kMaxStruck> m_struck{};
    u32                                m_struckCount{0};
    std::vector<MeleeHit>              m_hits;
    std::vector<Capsule>               m_sweeps;
    std::vector<BodyHandle>            m_scratch;
};

} // namespace agi::combat
