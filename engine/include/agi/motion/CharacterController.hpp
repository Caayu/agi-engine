#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace agi {

// Collision category of the bodies a CharacterController places in the
// PhysicsWorld to stand in for itself. Character queries never see it.
inline constexpr u32 kCharacterCollisionCategory = 0x80000000u;

// Tuning of one character. Distances in metres, speeds in m/s, times in
// seconds. Every value may be changed between updates.
struct CharacterConfig {
    // Capsule, measured from the feet: total height includes both caps.
    f32 radius{0.35f};
    f32 standingHeight{1.80f};
    f32 crouchingHeight{1.10f};
    f32 mass{80.0f};

    // Ground movement. Input magnitude scales the target speed.
    f32 walkSpeed{4.6f};
    f32 sprintSpeed{7.6f};
    f32 crouchSpeed{2.2f};
    f32 groundAcceleration{42.0f};
    f32 groundDeceleration{38.0f}; // braking without input, and reversing

    // Air movement: steering without input never brakes, and air control
    // never raises the horizontal speed above what the character already has
    // (or the ground speed limit, whichever is higher).
    f32 airAcceleration{14.0f};
    f32 terminalSpeed{60.0f};

    // Jump. The take-off speed is sqrt(2 * g * jumpHeight) for the reference
    // gravity (world gravity * gravityScale), so a weaker gravity field makes
    // the same jump go higher.
    f32 jumpHeight{1.15f};
    f32 jumpBufferTime{0.12f};     // a press this long before landing still jumps
    f32 coyoteTime{0.10f};         // a press this long after leaving the ground still jumps
    f32 jumpCutGravityScale{2.2f}; // extra gravity while rising with jump released

    // Gravity applied to the character: world gravity (or the override)
    // times this scale. 1.5 gives jumps that read well at human scale.
    f32 gravityScale{1.5f};

    // Ground rules.
    f32 maxSlopeAngle{math::radians(50.0f)}; // steeper surfaces are not ground
    f32 stepHeight{0.30f};                   // obstacles up to this height are climbed
    f32 groundSnapDistance{0.30f};           // stays on ground that drops less than this per tick

    // Grip (v0.6.2). The ground acceleration and braking are scaled by the
    // static friction of the body under the feet over slipperyFriction,
    // between minTraction and 1: full on anything from 0.25 up (every ordinary
    // material, so nothing changes there), a small share on ice (0.03). The
    // top speed is not touched: ice is slow to start on and slow to stop on.
    f32 slipperyFriction{0.25f};
    f32 minTraction{0.05f};

    // Interaction with dynamic bodies.
    f32  pushForce{1200.0f};       // N, largest force the character puts on a body it walks into
    bool applyWeight{true};        // press on the dynamic body under the feet
    bool collisionProxy{true};     // kinematic spheres so dynamic bodies collide with the character
    u32  collisionMask{0x7FFFFFFFu}; // categories the character collides with

    // Smoothing of the visual position over steps (1/s); 0 disables.
    f32 stepSmoothingRate{16.0f};

    // Gravity frame (v0.6.7B). The character's up is the opposite of the
    // gravity it feels, whatever gives it that gravity (the world, a field,
    // its own): a floor, a wall and a ceiling are the same thing to it. When
    // the direction of gravity changes the capsule turns to it as a body does
    // (v0.6.7C-R2): from rest, gathering speed by no more than
    // reorientAcceleration, never faster than reorientMaxRate, and slowing so
    // as to arrive at rest (math::stoppingSpeed of the angle left). The speed
    // it has is about an axis: a turn the other way starts from rest. A
    // quarter turn takes 0.25 s at the defaults, a half turn 0.41 s: it is
    // the fastest turn those two limits allow, so a body that has the time to
    // come down on its feet does (falling 1.4 m or more), and one that
    // touches down first is out of line for as little as it can be. That is
    // why nothing looks ahead for the ground: a turn begun earlier would be
    // gravity acting before it changed, and one made faster is these two
    // numbers. Until then the turn began at
    // its full rate in one tick and ended at a crawl: 540 deg/s at once, the
    // last six degrees at 60 deg/s, often on the ground.
    // The gravity that is FELT changes as fast as whatever changes it (a
    // field ends in one tick); it is the body that takes time to follow.
    // It pivots about the middle of the capsule in the air (its middle goes
    // on as gravity alone takes it), about the centre of its lower cap on the
    // ground, and about that centre too when the feet already rest on
    // something that holds its weight while the rest of it does not stand
    // yet (it gets up from where its feet are). A turn that would leave it
    // inside static geometry is not made (events().reorientBlocked): it is
    // tried again every tick. Off: up is only what setUpDirection() says.
    bool alignToGravity{true};
    f32  reorientMaxRate{math::radians(540.0f)};       // rad/s
    f32  reorientAcceleration{math::radians(7200.0f)}; // rad/s^2; 0: none (the full rate at once)
    // Under less gravity than this (m/s^2, after gravityScale) the character
    // has no weight: nothing is ground to it, it keeps the frame it had and
    // can push off what is under its feet within groundSnapDistance (a jump).
    f32 weightlessGravity{0.30f};

    // Dodge (v0.6.7D): a short dash in a direction the caller chooses, from
    // the ground (or within coyoteTime of leaving it). It is at full speed in
    // the update that begins it (nothing ramps up), holds that speed for
    // dodgeBurst of its duration, eases down with no jerk to dodgeExitSpeed
    // and hands that speed to ordinary movement: a direction still held flows
    // on, letting go brakes as walking does. The speeds follow from distance
    // and duration, so on flat ground it covers dodgeDistance at any tick
    // rate (times speedScale: a chilled character dodges shorter). It moves
    // as walking does: slides along walls, climbs steps, pushes bodies within
    // pushForce, and goes on over an edge (the same distance across, gravity
    // takes the rest). Numbers to be judged by playing.
    f32 dodgeDistance{3.0f};
    f32 dodgeDuration{0.32f};
    f32 dodgeBurst{0.35f};     // share of the duration at full speed (12.2 m/s at the defaults)
    f32 dodgeExitSpeed{3.5f};  // m/s it ends at
    // A direction given this soon after the dodge began still aims it: a key
    // pressed a frame after the dodge key is what the player meant.
    f32 dodgeSteerTime{0.06f};
    // From this far into a dodge another may begin (chained).
    f32 dodgeChainTime{0.24f};
    // A change of velocity from outside (a blow, setVelocity) of more than
    // this in one update ends the dodge; less (wind) is ridden through.
    f32 dodgeInterruptSpeed{2.5f};
};

// Temporary scaling of what the character can do (v0.6): the handle effects
// such as an Arcana enhancement turn. It is kept apart from CharacterConfig on
// purpose: an effect never multiplies the tuning, so ending it is writing the
// identity back and nothing stale can be "restored". Values are sanitized
// (non-finite or negative reads as 1, at most kMaxScale).
struct CharacterModifiers {
    static constexpr f32 kMaxScale = 8.0f;
    f32 speedScale{1.0f};      // walk, sprint and crouch speeds
    f32 jumpHeightScale{1.0f}; // jump height

    friend constexpr bool operator==(const CharacterModifiers&, const CharacterModifiers&) noexcept = default;
};

// What the character is asked to do in one fixed tick. The controller knows
// nothing about devices or cameras: `move` is already in world space.
struct CharacterInput {
    math::Vec3 move{0.0f, 0.0f, 0.0f}; // desired direction, length in [0, 1]; the part along up is ignored
    bool       sprint{false};
    bool       crouch{false};
    bool       jumpPressed{false};     // jump requested in this tick (buffered by the controller)
    bool       jumpHeld{false};        // keeps the full jump height while rising
    // Where the character faces (v0.6.7B). It decides one thing only: which
    // way to turn over when gravity reverses exactly, where every way is as
    // short. The turn is then made about this direction, so what was ahead
    // stays ahead. Zero: any way.
    math::Vec3 facing{0.0f, 0.0f, 0.0f};
};

enum class CharacterMoveState : u8 {
    Idle,
    Walking,
    Sprinting,
    Crouching,
    CrouchWalking,
    Jumping, // rising after a jump
    Falling, // airborne otherwise
    Sliding, // airborne in contact with a slope too steep to stand on
    Dodging  // v0.6.7D: in a dodge, on the ground or over an edge
};

[[nodiscard]] constexpr std::string_view characterMoveStateName(CharacterMoveState state) noexcept {
    switch (state) {
        case CharacterMoveState::Idle:          return "parado";
        case CharacterMoveState::Walking:       return "andando";
        case CharacterMoveState::Sprinting:     return "correndo";
        case CharacterMoveState::Crouching:     return "agachado";
        case CharacterMoveState::CrouchWalking: return "agachado andando";
        case CharacterMoveState::Jumping:       return "saltando";
        case CharacterMoveState::Falling:       return "caindo";
        case CharacterMoveState::Sliding:       return "deslizando";
        case CharacterMoveState::Dodging:       return "esquivando";
    }
    return "?";
}

// Things that happened in the last update(), for cameras, audio and tools.
struct CharacterEvents {
    bool jumped{false};
    bool landed{false};
    f32  landingSpeed{0.0f}; // speed into the ground at landing, m/s
    bool steppedUp{false};
    bool leftGround{false};  // walked or was thrown off (not a jump)
    bool crushed{false};     // penetration that depenetration could not resolve
    bool teleported{false};  // teleport() since the previous update
    bool reoriented{false};      // up turned towards a new gravity in this update (v0.6.7B)
    bool reorientBlocked{false}; // it had to turn and there was no room: it stays as it was
    bool dodged{false};           // a dodge began in this update (v0.6.7D)
    bool dodgeEnded{false};       // a dodge ended in this update: ran its course, or was cut short
    bool dodgeInterrupted{false}; // cut short: a jump, a blow, a teleport, the weight lost
};

// Result of a capsule sweep or ground probe of the character.
struct CharacterContact {
    enum class Kind : u8 { Wall, Ground, Steep, Ceiling, Dynamic, Step };
    math::Vec3 point{};
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    Kind       kind{Kind::Wall};
    BodyHandle body{}; // what was touched (v0.5.3): lets a debug view name the collider in the way
};

// Queries and contacts of the last update(), for debug drawing.
struct CharacterDebugInfo {
    static constexpr usize kMaxContacts = 16;
    std::array<CharacterContact, kMaxContacts> contacts{};
    u32        contactCount{0};
    bool       groundHit{false};
    bool       groundEdge{false};       // standing on the rim of a surface
    math::Vec3 groundPoint{};
    math::Vec3 groundNormal{0.0f, 1.0f, 0.0f};
    f32        groundDistance{0.0f};
    u32        sweeps{0};               // shape casts issued
    u32        depenetrationIterations{0};
    f32        penetration{0.0f};       // deepest overlap found before depenetration
};

// Kinematic capsule character moved by shape casts (v0.5).
//
// The controller owns no rigid body that the solver moves. Each update() it
// reads the world through spatial queries, resolves its own motion (collide
// and slide, steps, ground adhesion, moving ground) and acts on dynamic
// bodies only through explicit, bounded impulses and forces. Dynamic bodies
// act on the character through kinematic proxy spheres placed inside the
// capsule, which the solver treats like any kinematic body.
//
// Call order per fixed tick: move kinematic bodies (set their velocities),
// update() every character, then PhysicsWorld::stepFixed(dt). The character
// moves with the ground it stands on by the displacement that ground will
// have in the step, so both arrive together.
//
// Nothing here assumes gravity is vertical or constant: the capsule axis is
// `up()` and gravity is any vector (world gravity scaled, or an override).
//
// Gravity frame (v0.6.7B). Gravity comes in three layers, the first that is
// set: the character's own (setPersonalGravity), where it is (the override a
// field writes), the world's. Whatever the layer, up() turns to the opposite
// of the gravity felt (CharacterConfig::alignToGravity), so there is one rule
// for a floor, a wall and a ceiling and no orientation is a special case:
//   - ground is what carries the character's weight: a surface walkable for
//     the capsule and, while the capsule is still turning, for gravity too;
//   - a change of gravity changes the acceleration and nothing else: position
//     and velocity are whatever they were (no teleport, no snap);
//   - without weight there is no ground and no frame to follow: the character
//     drifts, steers as in the air and pushes off what its feet reach;
//   - the jump takes off along up() with the speed of the world's gravity
//     (the legs do not change), so its height changes with the gravity felt.
// With the world's gravity along -up nothing of this runs: the results are,
// bit for bit, those of v0.6.7A (agi_gravity_frame_tests compares a walk).
// The world must outlive the controller. Main thread only.
class CharacterController final : public NonCopyable {
public:
    explicit CharacterController(PhysicsWorld& world, const CharacterConfig& config = {});
    ~CharacterController();

    // Advances the character by one fixed tick. Non-finite or non-positive dt is ignored.
    void update(const CharacterInput& input, f32 dt);

    // Places the feet at `feetPosition`. The next update depenetrates if the
    // spot is occupied and reports events().teleported.
    void teleport(const math::Vec3& feetPosition, bool resetVelocity = true);

    // ---- External influences (spells, explosions, wind, fields) -------------
    // All take effect in the next update(). A velocity change away from the
    // ground lifts the character off it.
    void addForce(const math::Vec3& force) noexcept { m_pendingForce += force; }       // N, for one tick
    void addImpulse(const math::Vec3& impulse) noexcept;                               // N*s
    void addVelocity(const math::Vec3& deltaVelocity) noexcept { m_pendingVelocity += deltaVelocity; }
    void setVelocity(const math::Vec3& velocity) noexcept;                             // replaces the world velocity
    // Gravity acting on this character instead of the world's (still scaled
    // by config().gravityScale). Zero suspends it.
    void setGravityOverride(const math::Vec3& gravity) noexcept { m_gravityOverride = gravity; m_hasGravityOverride = true; }
    void clearGravityOverride() noexcept { m_hasGravityOverride = false; }
    // The character's own gravity (v0.6.7B), in m/s^2 before gravityScale: it
    // takes the place of the world's and of the override for this character
    // alone, in any direction and of any strength (zero: weightless). The
    // override above is where it is (a field: whoever owns the region writes
    // it); this is whose it is (a reorientation of the character itself), so
    // the two never share a writer. Clearing it gives back what is left: the
    // override if one is set, or the world's.
    void setPersonalGravity(const math::Vec3& gravity) noexcept;
    void clearPersonalGravity() noexcept { m_hasPersonalGravity = false; }
    [[nodiscard]] bool hasPersonalGravity() const noexcept { return m_hasPersonalGravity; }
    // What was last given as the character's own gravity (meaningful while hasPersonalGravity()).
    [[nodiscard]] const math::Vec3& personalGravity() const noexcept { return m_personalGravity; }
    // What acts on the character now (scaled by config().gravityScale), and
    // what would without a gravity of its own.
    [[nodiscard]] math::Vec3 gravity() const noexcept;
    [[nodiscard]] math::Vec3 ambientGravity() const noexcept;
    // Capsule axis and the direction slopes are measured against. The capsule
    // pivots about its centre; the next update depenetrates. With
    // config().alignToGravity the axis then turns back to the gravity felt:
    // to keep an up, change the gravity (setPersonalGravity).
    void setUpDirection(const math::Vec3& up) noexcept;
    // As of the last update(): no weight (see weightlessGravity); and up
    // exactly opposite to gravity, which is false while turning, while a turn
    // is blocked and with no weight.
    [[nodiscard]] bool isWeightless() const noexcept { return m_weightless; }
    [[nodiscard]] bool isAlignedToGravity() const noexcept { return m_aligned; }
    // How fast the capsule is turning towards its gravity, rad/s (v0.6.7C-R2).
    [[nodiscard]] f32 turnSpeed() const noexcept { return m_turnSpeed; }
    // Scales speeds and jump height until replaced (v0.6). The default
    // CharacterModifiers{} is the identity. The jump still takes off with the
    // speed that reaches the (scaled) height under the world's gravity, so a
    // local gravity field changes how high the same jump goes.
    void setModifiers(const CharacterModifiers& modifiers) noexcept;
    [[nodiscard]] const CharacterModifiers& modifiers() const noexcept { return m_modifiers; }

    // ---- Dodge (v0.6.7D) -----------------------------------------------------
    // Asks for a dodge along `direction` (world space; the part along up is
    // dropped) in the next update(). Accepted when canDodge() and the
    // direction lies across up: it then begins in that update, whatever else
    // happens before it (a jump pressed with it cuts it short, as any jump
    // does). Refused otherwise, and nothing is remembered: whether to ask
    // again is the caller's (a buffered press).
    bool dodge(const math::Vec3& direction) noexcept;
    // With weight, on the ground or within coyoteTime of it, no dodge asked
    // for yet, and not in the first dodgeChainTime of another dodge.
    [[nodiscard]] bool canDodge() const noexcept;
    [[nodiscard]] bool isDodging() const noexcept { return m_dodging; }
    [[nodiscard]] f32  dodgeTime() const noexcept { return m_dodging ? m_dodgeTime : 0.0f; } // s into the dodge
    [[nodiscard]] f32  dodgeProgress() const noexcept; // 0..1 through it; 0 when not dodging
    [[nodiscard]] const math::Vec3& dodgeDirection() const noexcept { return m_dodgeDir; }
    // Ends a dodge in progress (or asked for) where it is; the velocity it
    // has is kept, as after any move. Reported as interrupted.
    void cancelDodge() noexcept;
    // How far a dodge has gone after `t` seconds, on flat ground, before
    // speedScale: the profile, from the config.
    [[nodiscard]] f32 dodgeDistanceAt(f32 t) const noexcept;
    [[nodiscard]] f32 dodgePeakSpeed() const noexcept;

    // ---- State ----------------------------------------------------------------
    [[nodiscard]] const math::Vec3& position() const noexcept { return m_position; }   // feet
    [[nodiscard]] math::Vec3 center() const noexcept { return m_position + m_up * (0.5f * m_height); }
    [[nodiscard]] const math::Vec3& up() const noexcept { return m_up; }
    [[nodiscard]] f32 height() const noexcept { return m_height; }
    [[nodiscard]] f32 radius() const noexcept { return m_config.radius; }
    // World velocity: own motion plus the ground the character stands on.
    [[nodiscard]] math::Vec3 velocity() const noexcept { return m_velocity + m_baseVelocity; }
    // Velocity relative to the ground while grounded; world velocity in the air.
    [[nodiscard]] const math::Vec3& relativeVelocity() const noexcept { return m_velocity; }
    [[nodiscard]] const math::Vec3& groundVelocity() const noexcept { return m_baseVelocity; }
    [[nodiscard]] bool isGrounded() const noexcept { return m_grounded; }
    [[nodiscard]] bool isCrouching() const noexcept { return m_crouching; }
    [[nodiscard]] const math::Vec3& groundNormal() const noexcept { return m_groundNormal; }
    [[nodiscard]] BodyHandle groundBody() const noexcept { return m_groundBody; }
    // Share of its ground acceleration and braking the character had in the
    // last update (1 in the air and on ordinary ground; see slipperyFriction).
    [[nodiscard]] f32 groundTraction() const noexcept { return m_grounded ? m_traction : 1.0f; }
    [[nodiscard]] CharacterMoveState moveState() const noexcept { return m_moveState; }
    [[nodiscard]] const CharacterEvents& events() const noexcept { return m_events; }
    [[nodiscard]] const CharacterDebugInfo& debugInfo() const noexcept { return m_debug; }
    // Rotation about up() the ground applied in the last update (radians):
    // add it to the view yaw to turn with a rotating platform.
    [[nodiscard]] f32 groundYawDelta() const noexcept { return m_groundYawDelta; }
    // Offset along up() to add to position() for drawing and cameras: steps
    // move the feet at once, this eases the visible height over a few frames.
    [[nodiscard]] f32 stepSmoothingOffset() const noexcept { return m_stepOffset; }
    [[nodiscard]] Capsule capsule() const noexcept { return capsuleAt(m_position, m_height); }
    // The kinematic bodies that stand for the character in the PhysicsWorld
    // (v0.6.1): what a contact or an impact names when it is the character
    // that was touched. Null handles before the first update() and with
    // config().collisionProxy off; recreated (new handles) after the world is
    // cleared.
    [[nodiscard]] std::span<const BodyHandle> proxyBodies() const noexcept { return m_proxies; }

    [[nodiscard]] CharacterConfig& config() noexcept { return m_config; }
    [[nodiscard]] const CharacterConfig& config() const noexcept { return m_config; }
    [[nodiscard]] PhysicsWorld& world() noexcept { return *m_world; }
    [[nodiscard]] const PhysicsWorld& world() const noexcept { return *m_world; }
    // Filter of the character's own queries (everything in collisionMask but characters).
    [[nodiscard]] QueryFilter queryFilter(u8 bodyTypes = kQueryAllBodies) const noexcept;

    // True if a capsule of `height` fits with its feet at `feetPosition`
    // without overlapping static or kinematic bodies.
    [[nodiscard]] bool fits(const math::Vec3& feetPosition, f32 height) const;

private:
    struct SweepHit {
        bool       hit{false};
        f32        distance{0.0f};
        math::Vec3 point{};
        math::Vec3 normal{0.0f, 1.0f, 0.0f};
        BodyHandle body{};
        BodyType   bodyType{BodyType::Static};
    };
    struct GroundProbe {
        bool       hit{false};
        bool       walkable{false};
        bool       edge{false};
        f32        distance{0.0f};          // drop until the capsule rests on it (negative: inside)
        math::Vec3 point{};
        math::Vec3 normal{0.0f, 1.0f, 0.0f}; // surface normal used for movement
        BodyHandle body{};
        BodyType   bodyType{BodyType::Static};
    };
    static constexpr usize kProxyCount = 4;
    static constexpr usize kMaxPlanes  = 5;
    struct SlideResult {
        math::Vec3 velocity{};
        bool       blocked{false};  // stopped or deflected by something it cannot walk on
        bool       landed{false};   // air move reached walkable ground
        f32        landingSpeed{0.0f};
        f32        supportImpact{0.0f}; // closing speed on ground-for-gravity met while turning to it
        math::Vec3 steepNormal{};   // last steep surface touched (zero if none)
        std::array<math::Vec3, kMaxPlanes> planes{}; // surfaces an air move slid along
        usize      planeCount{0};
    };

    [[nodiscard]] Capsule capsuleAt(const math::Vec3& feet, f32 height) const noexcept;
    [[nodiscard]] math::Vec3 horizontal(const math::Vec3& v) const noexcept { return v - m_up * math::Vec3::dot(v, m_up); }
    [[nodiscard]] bool isWalkableNormal(const math::Vec3& normal) const noexcept;

    // lsoIgnore: more bodies the cast passes through (the ground probe looks
    // past what it has already found it cannot stand on).
    bool sweep(const Capsule& capsule, const math::Vec3& direction, f32 maxDistance, SweepHit& out,
               BodyHandle ignore = {}, u8 bodyTypes = kQueryAllBodies,
               std::span<const BodyHandle> alsoIgnore = {}) const;
    f32 sweepMove(math::Vec3& feet, const math::Vec3& direction, f32 distance, SweepHit& hit, BodyHandle ignore = {}) const;
    [[nodiscard]] GroundProbe probeGround(const math::Vec3& feet, f32 maxDrop, f32 predictDt) const;
    struct Surface {
        bool       walkable{false};
        bool       edge{false};                 // the rim of a surface, not a face
        math::Vec3 normal{0.0f, 1.0f, 0.0f};    // normal to walk along
    };
    [[nodiscard]] Surface classifySurface(const SweepHit& hit) const;

    void updateShape(bool wantCrouch);
    void depenetrate();
    [[nodiscard]] math::Vec3 rawGravity() const noexcept;
    bool reorient(const CharacterInput& input, f32 dt);
    [[nodiscard]] bool supports(const math::Vec3& groundNormal) const noexcept;
    void rideGround(const GroundProbe& ground, f32 dt);
    void leaveGround(bool jumped);
    void land(const GroundProbe& ground, f32 impactSpeed);
    void jump();
    void applyExternalVelocity(f32 dt);
    void updateGroundVelocity(const CharacterInput& input, f32 dt);
    [[nodiscard]] math::Vec3 updateAirVelocity(const CharacterInput& input, f32 dt);
    // v0.6.7D: the velocity across up a dodge gives in this tick (its average
    // over the tick, so the distance does not depend on the tick rate).
    [[nodiscard]] math::Vec3 dodgeVelocity(const CharacterInput& input, f32 dt);
    void endDodge(bool interrupted) noexcept;
    SlideResult slideGround(math::Vec3& feet, const math::Vec3& velocity, const math::Vec3& groundNormal, f32 dt, bool push);
    SlideResult slideAir(math::Vec3& feet, const math::Vec3& velocity, f32 dt);
    bool tryStepUp(const math::Vec3& startFeet, const math::Vec3& plainFeet, const math::Vec3& velocity, f32 dt,
                   math::Vec3& outFeet, math::Vec3& outVelocity);
    bool pushDynamicBody(const SweepHit& hit, const math::Vec3& worldVelocity, f32 dt);
    [[nodiscard]] static math::Vec3 clipVelocity(const math::Vec3& velocity, const math::Vec3* planes, usize planeCount) noexcept;
    void applyGroundLoad();
    [[nodiscard]] math::Vec3 proxyPoint(usize index, const math::Vec3& feet, f32 height, const math::Vec3& up) const noexcept;
    void syncProxies(const math::Vec3& startFeet, f32 startHeight, const math::Vec3& startUp, f32 dt);
    void ensureProxies();
    void removeProxies() noexcept;
    void updateMoveState(const CharacterInput& input);
    void recordContact(const SweepHit& hit, CharacterContact::Kind kind) noexcept;

    PhysicsWorld*   m_world;
    CharacterConfig m_config;

    math::Vec3 m_position{0.0f, 0.0f, 0.0f}; // feet
    math::Vec3 m_up{0.0f, 1.0f, 0.0f};
    math::Vec3 m_velocity{};      // relative to the ground while grounded, world otherwise
    math::Vec3 m_baseVelocity{};  // velocity of the ground under the feet
    f32        m_height{1.80f};
    bool       m_crouching{false};

    bool       m_grounded{false};
    math::Vec3 m_groundNormal{0.0f, 1.0f, 0.0f};
    math::Vec3 m_groundPoint{};
    BodyHandle m_groundBody{};
    BodyType   m_groundBodyType{BodyType::Static};
    f32        m_groundYawDelta{0.0f};
    f32        m_traction{1.0f};
    math::Vec3 m_steepNormal{}; // steep surface touched in the last air move

    f32  m_jumpBufferTimer{0.0f};
    f32  m_coyoteTimer{0.0f};
    f32  m_stuckTimer{0.0f};
    bool m_jumping{false};      // rising from a jump (jump cut applies)
    f32  m_stepOffset{0.0f};

    math::Vec3 m_pendingForce{};
    math::Vec3 m_pendingVelocity{};
    bool       m_hasVelocityOverride{false};
    math::Vec3 m_velocityOverride{};
    bool       m_hasGravityOverride{false};
    math::Vec3 m_gravityOverride{};
    bool       m_hasPersonalGravity{false};
    math::Vec3 m_personalGravity{};
    bool       m_weightless{false};
    bool       m_aligned{true};
    bool       m_hasDown{false}; // m_down is of an update that had weight (v0.6.7C-R1)
    f32        m_gravityStill{10.0f}; // s since the direction of gravity last changed (v0.6.7C-R1)
    f32        m_turnSpeed{0.0f};     // rad/s the capsule is turning at (v0.6.7C-R2)
    math::Vec3 m_turnAxis{};          // and about what: a turn the other way starts from rest
    math::Vec3 m_down{0.0f, -1.0f, 0.0f}; // unit, of the gravity felt in this update (kept while weightless)
    bool       m_touchingBelow{false};    // something within reach under the feet (push-off without weight)
    f32        m_recentImpact{0.0f};      // closing speed on something that is ground for gravity, met before the capsule had turned to it
    f32        m_recentImpactAge{1.0e9f};
    CharacterModifiers m_modifiers{};
    // v0.6.7D: the dodge asked for (begins in the next update) and the one under way.
    bool       m_dodgeRequested{false};
    bool       m_dodging{false};
    bool       m_dodgeCutPending{false}; // cut short between updates (cancelDodge, teleport): told by the next one
    f32        m_dodgeTime{0.0f};
    math::Vec3 m_dodgeDir{};
    bool       m_teleported{true}; // first update places the proxies without sweeping them

    CharacterMoveState m_moveState{CharacterMoveState::Falling};
    CharacterEvents    m_events{};
    CharacterDebugInfo m_debug{};

    std::array<BodyHandle, kProxyCount> m_proxies{};
    mutable std::vector<BodyHandle>     m_scratch; // query results, reused
    mutable u32                         m_sweepCount{0};
};

} // namespace agi
