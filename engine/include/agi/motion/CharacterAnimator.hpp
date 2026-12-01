#pragma once

#include "agi/math/Affine3x4.hpp"
#include "agi/motion/ActionLayer.hpp"
#include "agi/motion/AnimationClip.hpp"
#include "agi/motion/AnimationTransition.hpp"
#include "agi/motion/PoseBlender.hpp"
#include "agi/motion/Skeleton.hpp"

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace agi::motion {

// ============================================================================
// AGI Motion — locomotion runtime of one character.
//
// Authority: gameplay (CharacterController) owns position, speed and every
// command. The animator only turns what it is given into a pose: it never
// moves the character, never delays or queues a command, and an action the
// gameplay starts (a dodge) shows on the same frame, driven by the gameplay's
// own clock (its progress), so a cancel allowed by the gameplay is a cancel
// on screen too.
//
// Feet: each gait clip is measured once (analyseGait): the speed at which its
// planted foot slides backwards in place is the ground speed the clip shows
// at rate 1, and the direction it slides is the direction the clip travels.
// The playback rate is speed / groundSpeed, so the planted foot stays planted
// at any speed in range. Clips share one normalised phase, aligned on the left
// foot's contact, so blending two clips never crosses their legs. One clip
// plays at a time: the animator changes clip when the speed crosses the point
// where both are equally far from their own cadence (the geometric mean of
// their ground speeds, with a little hysteresis) or when the travel direction
// is nearer another clip's, by a short crossfade in time. Clips with different
// stance timing slide their feet when mixed, so a mix is only ever a passage.
//
// M6 (natural locomotion, directions, contact):
//  - Direction. The travel direction relative to where the body faces
//    (AnimatorInput::moveAngle) picks the clip of the nearest direction
//    (forward always; backward and sideways while the facing is held by the
//    aim, AnimatorInput::strafe). What is left over, up to maxWarp, turns the
//    pelvis and the legs towards the travel and the spine back, so the chest
//    keeps facing where the body faces (orientation warping).
//  - Rest. The weight of the gait against the idle is smoothed (never a
//    step), the gait's phase is frozen as the speed reaches zero, and a start
//    from rest begins at the clip's push-off phase.
//  - Weight. The whole body leans about the feet with the acceleration it is
//    given (a critically damped response, bounded): forward when it speeds up,
//    back when it brakes, into a turn.
//  - Contact. A foot whose toe is down is locked where it touched, in the
//    character's frame moved back by the character's own motion and turned by
//    its turn; a two-bone IK (thigh, calf; the foot keeps its animated
//    orientation) holds it there until the toe lifts or the lock would
//    stretch, then lets go over a few frames. Ground heights under each foot
//    (AnimatorInput::groundLeft/Right, from the caller's queries) raise or
//    lower the foot and lower the pelvis so the lower foot reaches.
//
// M6 (air, dodge, terrain):
//  - Air. The controller's own state drives it, never a timer of the
//    animation: a jump (AnimatorInput::jumped) shows from its first frame the
//    end of the push-off of a captured jump, then its flight, read by the
//    vertical speed (rising, apex at zero, falling), so the apex is where the
//    controller's apex is at any jump height or gravity. A fall (off a ledge,
//    no jump) blends into the descending half of the flight after a short
//    delay. While airborne the pelvis keeps the take-off height (the capsule
//    carries the body) and no sole is drawn below the capsule's feet, so the
//    feet can only touch the ground when the controller does. Touch-down
//    (AnimatorInput::landed, or grounded again) begins the landing: the legs
//    take the gait again at once (the phase starts on the foot that lands) with
//    a compression scaled by the landing speed (pelvis down, the planted feet
//    held by the IK, the spine bends); from rest the captured landing of the
//    standing jump plays instead, and moving takes over at the gait's rate.
//  - Dodge. No capture fits a 0.32 s evasion (see the M6 document): the dodge
//    is procedural over the locomotion, driven by the gameplay's progress: the
//    legs run the directional gait, the body drops and leans into the push,
//    leans back to brake and rises; a cut dodge fades out from where it was.
//  - Terrain. The caller answers ground queries during update
//    (AnimatorInput::ground, GroundSampler) at this frame's toe and heel of
//    each foot, where the foot will be drawn. A foot stands on the highest of
//    the two (a stair edge), is pitched to the surface on a slope, is never
//    drawn below either point, and the pelvis goes down only as far as the
//    legs need to reach; a foot that cannot reach is let go.
//
// M7 (actions and equipment): ActionSet / ActionInput (agi/motion/ActionLayer.hpp)
// put the gameplay's actions over the locomotion's upper body, and a held piece
// of equipment (AnimatorInput::grip) brings the dominant hand to it, last. The
// order of the layers is written there.
//
// Shared data (LocomotionSet, ActionSet, clips, skeleton) is immutable and may
// serve any number of characters; a CharacterAnimator is one character's state.
// update() never allocates.
// ============================================================================

// Ground under a point of the body, asked by update() (contact layer) with
// the point in skeleton space as it will be drawn this frame. Returns the
// height of the walkable surface under it along the character's up, relative
// to the character's feet, or NaN when there is none within reach. The
// implementation is the caller's (world queries); it must not allocate.
class GroundSampler {
public:
    [[nodiscard]] virtual f32 groundHeight(const math::Vec3& skeletonPoint) const noexcept = 0;
protected:
    ~GroundSampler() = default;
};

// A captured jump, measured once: when its last foot leaves the ground and
// its first comes back. Times are seconds into the clip (not looping).
struct JumpAnalysis {
    bool ok{false};
    f32  takeoff{0.0f};          // s, first instant with both feet up
    f32  touchdown{0.0f};        // s, first instant after the flight with a foot down
    f32  pelvisTakeoff{0.0f};    // m, pelvis height (model +Y) at take-off
    f32  pelvisTouchdown{0.0f};  // m, at touch-down
    u8   takeoffFoot{0};         // 0 left, 1 right: the last on the ground
    u8   landingFoot{0};         // the first back on it
};

// Samples the clip in model space (skeletonRoot * model, +Y up). A foot is up
// while its toe is more than liftHeight over the clip's lowest toe; the flight
// is the longest stretch with both up. Allocates (load time).
[[nodiscard]] JumpAnalysis analyseJump(const Skeleton& skeleton, const AnimationClip& clip,
                                       const math::Affine3x4& skeletonRoot, u32 leftToe, u32 rightToe,
                                       u32 pelvis, u32 samples = 240, f32 liftHeight = 0.05f);

struct GaitAnalysis {
    bool ok{false};
    f32  groundSpeed{0.0f};   // m/s shown at playback rate 1
    f32  contactPhase{0.0f};  // [0,1): left foot furthest forward along the travel (heel strike)
    f32  strideLength{0.0f};  // m travelled per cycle at rate 1
    f32  footLift{0.0f};      // m, highest swing of the feet above their lowest point
    math::Vec3 forward{0.0f, 0.0f, 1.0f}; // model-space direction of travel, found from the clip itself
    f32  forwardAgreement{0.0f};          // |mean planted velocity| / mean |planted velocity| (1: one straight line)
    f32  startPhase{0.0f};    // [0,1) after contactPhase: left foot under the hips, the other about to swing
};

// Samples the clip `samples` times in model space (skeletonRoot * model) with
// +Y up. A foot is planted while it is within plantedHeight of its lowest
// point. The direction of travel is the opposite of the planted feet's mean
// horizontal velocity (an in-place gait slides its planted foot backwards),
// so the analysis does not assume where the model faces; groundSpeed is the
// median backward speed along it. Allocates (load-time analysis, not per frame).
[[nodiscard]] GaitAnalysis analyseGait(const Skeleton& skeleton, const AnimationClip& clip,
                                       const math::Affine3x4& skeletonRoot, u32 leftFoot, u32 rightFoot,
                                       u32 samples = 240, f32 plantedHeight = 0.03f,
                                       std::vector<math::Vec3>* traceLeft = nullptr,
                                       std::vector<math::Vec3>* traceRight = nullptr);

struct GaitClip {
    const AnimationClip* clip{nullptr};
    f32 groundSpeed{0.0f};
    f32 contactPhase{0.0f};
    f32 travelAngle{0.0f}; // rad, where the clip travels from the model's front: 0 forward, +pi/2 right, pi back
    f32 startPhase{0.0f};  // phase after contact to begin from rest
};

// The joints the procedural layers need (indices into the skeleton). Missing
// ones (-1) switch the layer that needs them off.
struct LocomotionRig {
    i32 root{-1};
    i32 pelvis{-1};
    std::array<i32, 3> spine{-1, -1, -1};
    std::array<i32, 2> thigh{-1, -1}, calf{-1, -1}, foot{-1, -1}, toe{-1, -1};
    f32 toeRestHeight{0.0f}; // m, height of the toe joints over the soles standing (skeleton space)
    f32 ankleRestHeight{0.0f}; // m, of the ankle joints (the heel's point of the sole is under it)
    // Skeleton space -> the character's frame (+Y up, +Z front, +X right).
    math::Quat skeletonToCharacter{math::Quat::identity()};

    [[nodiscard]] bool legs() const noexcept;
};

struct JumpClip {
    const AnimationClip* clip{nullptr};
    JumpAnalysis         at{};
    [[nodiscard]] bool valid() const noexcept { return clip && at.ok && at.touchdown > at.takeoff; }
};

struct LocomotionSet {
    const Skeleton*        skeleton{nullptr};
    const AnimationClip*   idle{nullptr};
    std::vector<GaitClip>  gaits;           // forward, ascending ground speed (walk, jog, run, sprint...)
    std::vector<GaitClip>  strafeGaits;     // other directions (any order); used while AnimatorInput::strafe
    const AnimationClip*   dodge{nullptr};  // optional: played by the gameplay's dodge progress
    LocomotionRig          rig{};
    f32 minGaitRate{0.55f};                 // below it the gait fades into idle instead of slowing further
    f32 maxGaitRate{1.6f};                  // above the fastest gait's speed
    f32 gaitHysteresis{0.06f};              // relative margin around each change point
    f32 gaitCrossfade{0.25f};               // s, one gait to the next
    f32 directionCrossfade{0.20f};          // s, one direction's clip to another's
    f32 directionHysteresis{0.17f};         // rad, a nearer direction must be this much nearer
    f32 deadBlendTime{0.15f};               // s, a pose frozen when a crossfade is interrupted fades out
    f32 maxWarp{0.87f};                     // rad (50 deg): legs turned towards the travel, spine back
    f32 moveWeightRise{0.10f};              // s, idle -> gait
    f32 moveWeightFall{0.22f};              // s, gait -> idle
    f32 dodgeBlendIn{0.12f};                // s, from whatever shows to the dodge (begins on its first frame)
    f32 dodgeBlendOut{0.18f};               // s, back to locomotion
    // Lean of the whole body about the feet (rad per m/s^2, bounded).
    f32 leanPerAccel{0.012f};
    f32 maxLean{0.16f};                     // rad (9 deg)
    f32 leanFrequency{9.0f};                // rad/s of the critically damped response
    // Foot contact.
    bool footLock{true};
    f32  lockHeight{0.035f};                // m over the toe's rest height: a toe this low is down
    f32  releaseHeight{0.06f};              // m: a locked toe this high has lifted
    f32  maxLockError{0.14f};               // m: a lock that would pull the toe further lets go
    f32  lockRelease{0.10f};                // s, locked -> animated
    f32  maxGroundOffset{0.45f};            // m, ground heights further than this are ignored
    f32  groundRate{1.6f};                  // m/s a lifted foot's ground may fall (a step edge is not a jump)
    f32  groundRiseRate{4.0f};              // m/s it may rise (fast: a raised step is met before the toe is down)
    f32  plantedGroundRate{6.0f};           // m/s for a foot that is down (it stands on what is there)
    f32  edgeStep{0.06f};                   // m: toe and heel grounds further apart are an edge, not a slope
    f32  maxFootPitch{0.35f};               // rad (20 deg) the foot follows a slope
    f32  maxPelvisDrop{0.30f};              // m, all of it (reach, landing, dodge)
    f32  maxReachDrop{0.12f};               // m for the legs to reach; a foot further down is let go (it lifts)
    f32  pelvisFrequency{14.0f};            // rad/s, critically damped pelvis height
    f32  reachLimit{0.97f};                 // of the leg's length, beyond what the animation already reaches
    // Air (M6). Captured jumps: from rest (two feet) and running (by take-off foot).
    JumpClip               jumpStand;
    std::array<JumpClip, 2> jumpRun;        // [0]: takes off from the left foot, [1]: from the right
    f32 jumpRunSpeed0{1.2f};                // m/s at take-off: standing jump below, running jump above
    f32 jumpRunSpeed1{3.0f};
    f32 jumpPushLead{0.05f};                // s of the clip before take-off shown as the body leaves
    f32 jumpBlendIn{0.12f};                 // s, gait -> jump pose
    f32 fallDelay{0.06f};                   // s off the ground (no jump) before the fall shows
    f32 fallBlendIn{0.22f};                 // s
    f32 fallSpeedRef{6.0f};                 // m/s down at which a fall shows the clip's touch-down reach
    f32 landBlendOut{0.14f};                // s, air pose -> gait after touch-down
    f32 landMinSpeed{1.5f};                 // m/s into the ground below which a landing does not compress
    f32 landDepthPerSpeed{0.02f};           // m of compression per m/s above it
    f32 maxLandDepth{0.12f};                // m
    f32 landTime{0.32f};                    // s, compression down and back
    f32 landSpineBend{1.6f};                // rad of spine flex per m of compression
    // Dodge (M6, procedural, when there is no dodge clip).
    f32 dodgeDrop{0.12f};                   // m, the body goes down in the push
    f32 dodgeLean{0.24f};                   // rad into the dodge at the push
    f32 dodgeBrakeLean{0.12f};              // rad back as it brakes
    f32 dodgeSpineBend{0.12f};              // rad, the trunk curls in the push
    f32 dodgeFade{0.12f};                   // s, out of the dodge's body layer (end or cut)
    f32 dodgeGaitRate{1.15f};               // the gait under a dodge steps at its clip's own cadence (times this)
    f32 dodgeBackLean{0.35f};               // of dodgeLean, forward, when the dodge goes back

    // Clips grouped by travel direction (forward first), each ascending in speed;
    // ids index gaits then strafeGaits.
    struct Group { f32 angle{0.0f}; std::vector<u32> ids; };
    std::vector<Group> groups;

    // Builds the direction groups (load time, allocates).
    void finalize();
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] const GaitClip& clip(u32 id) const noexcept {
        return id < gaits.size() ? gaits[id] : strafeGaits[id - gaits.size()];
    }
};

struct AnimatorInput {
    f32  dt{0.0f};             // s, this frame
    f32  speed{0.0f};          // m/s over the ground, from the controller
    bool grounded{true};
    bool dodging{false};
    f32  dodgeProgress{0.0f};  // [0,1], the gameplay's clock of the dodge
    // M6. All in the character's frame (+Z where the body faces, +X right).
    f32  moveAngle{0.0f};      // rad, travel direction from the facing (+ to the right)
    bool strafe{false};        // the facing is held (aim, guard): backward and sideways clips may play
    f32  accelForward{0.0f};   // m/s^2 of the character's velocity, along the facing
    f32  accelRight{0.0f};     // m/s^2, to the right (a turn's centripetal part included)
    f32  yawDelta{0.0f};       // rad the facing turned this frame (+ to the right), for planted feet
    bool resetContact{false};  // teleport or a cut: forget the planted feet
    // Ground under each foot relative to the character's feet (m along up);
    // NaN: unknown (no query, nothing under it).
    f32  groundLeft{0.0f};
    f32  groundRight{0.0f};
    // M6, preferred over groundLeft/Right when set: asked during update at
    // this frame's toe and heel of each foot.
    const GroundSampler* ground{nullptr};
    // M6, air: all from the controller (its events since the last update).
    f32  verticalSpeed{0.0f};  // m/s along up (+ rising)
    bool jumped{false};        // a jump took off
    bool landed{false};        // touched walkable ground after being airborne
    f32  landingSpeed{0.0f};   // m/s into the ground at that touch
    // M7: what the gameplay's action is now (null: none), and what the dominant
    // hand holds (null or inactive: nothing). Both need an ActionSet.
    const ActionInput* action{nullptr};
    const GripRequest* grip{nullptr};
};

enum class AnimatorState : u8 { Locomotion, Dodge };

// What the body shows of the air (diagnostics; the controller decides).
enum class AirPhase : u8 { Ground, Takeoff, Rising, Apex, Falling, Landing };

struct AnimatorDebug {
    AnimatorState state{AnimatorState::Locomotion};
    f32 phase{0.0f};          // shared gait phase [0,1)
    f32 idleWeight{1.0f};
    u32 gaitA{0}, gaitB{0};   // clip ids (LocomotionSet::clip)
    f32 gaitBlend{0.0f};      // weight of gaitB against gaitA
    f32 rate{0.0f};           // gait playback rate (cycles of gaitA's clip per its duration)
    bool transitioning{false};
    u32 failures{0};          // updates that kept the last valid pose
    f32 warp{0.0f};           // rad, legs turned towards the travel
    f32 leanForward{0.0f};    // rad
    f32 leanRight{0.0f};      // rad
    std::array<bool, 2> locked{false, false};
    std::array<f32, 2> lockError{0.0f, 0.0f}; // m, IK target vs animated toe (horizontal)
    f32 pelvisDrop{0.0f};     // m, pelvis lowered for the ground
    // M6.
    AirPhase air{AirPhase::Ground};
    bool airVoluntary{false};
    f32 airWeight{0.0f};      // of the jump/fall pose over the gait
    f32 airClipTime{0.0f};    // s into the standing jump's clip (diagnostic)
    f32 landDepth{0.0f};      // m, the landing's compression now
    f32 dodgeWeight{0.0f};
    std::array<f32, 2> footGround{0.0f, 0.0f};  // m, support under each foot (eased)
    std::array<f32, 2> footPitch{0.0f, 0.0f};   // rad
    std::array<f32, 2> footRaise{0.0f, 0.0f};   // m, lifted so no point of the sole is under the ground
    std::array<f32, 2> reachShort{0.0f, 0.0f};  // m, IK target not reached (leg at full stretch)
    // M7.
    u16 action{kNoAction};    // the action shown (kNoAction: none, also while one fades)
    ActionPhase actionPhase{ActionPhase::None};
    f32 actionTime{0.0f};     // s into its clip
    u32 actionInstance{0};
    f32 upperFade{0.0f};      // weight of the frozen upper body still fading out
    u32 actionChanges{0};     // times the action shown changed (each one froze the pose on screen)
    GripResult grip{};        // the dominant hand
    u32 gripFailures{0};      // updates where a grip was asked and could not be solved
};

class CharacterAnimator {
public:
    explicit CharacterAnimator(const LocomotionSet& set, const ActionSet* actions = nullptr);

    // Advances time and publishes a new pose. On any failure the last valid
    // pose stays published (never a half-written one) and failures counts it.
    bool update(const AnimatorInput& input) noexcept;

    // Evaluated pose (locals and models) of this frame.
    [[nodiscard]] const Pose& pose() const noexcept { return m_front == 0 ? m_output : m_scratch; }
    [[nodiscard]] const AnimatorDebug& debug() const noexcept { return m_debug; }
    [[nodiscard]] const ActionSet* actions() const noexcept { return m_actions; }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    struct FootContact {
        bool locked{false};
        math::Vec3 lock{};        // skeleton space, where the toe touched (moved with the character)
        math::Vec3 offset{};      // skeleton space, IK target - animated toe while letting go
        f32 release{0.0f};        // 1 -> 0 while letting go
        f32 ground{0.0f};         // m, eased ground height under the foot
    };
    struct Air {
        bool airborne{false};
        bool voluntary{false};    // a jump (not a fall)
        f32  time{0.0f};          // s since leaving the ground
        f32  v0{1.0f};            // m/s up at take-off
        f32  runMix{0.0f};        // standing (0) or running (1) jump
        u8   runFoot{0};          // take-off foot of the running jump
        f32  weight{0.0f};        // of the air pose
        f32  lastVertical{0.0f};  // m/s, last airborne update
    };
    struct Landing {
        f32 time{1.0e9f};         // s since touch-down
        f32 depth{0.0f};          // m, compression it reaches
        bool standClip{false};    // the standing jump's landing plays (from rest)
    };

    bool buildLocomotion(const AnimatorInput& in, f32 speed, f32 dt) noexcept;
    bool buildDodge(f32 progress) noexcept;
    u32  pickClip(const AnimatorInput& in, f32 speed) noexcept;
    bool warp(Pose& pose, f32 angle) noexcept;
    bool lean(Pose& pose, const AnimatorInput& in, f32 dt) noexcept;
    bool contact(Pose& pose, const AnimatorInput& in, f32 speed, f32 dt) noexcept;
    // M6.
    void updateAir(const AnimatorInput& in, f32 speed, f32 dt) noexcept;
    bool buildAir(const AnimatorInput& in, f32 dt) noexcept;
    bool sampleJump(const JumpClip& c, f32 time, const Pose& anchorPose, Pose& out) noexcept;
    bool movePelvis(Pose& pose, const math::Vec3& modelDelta) noexcept;
    bool landingStand(Pose& idle) noexcept;
    bool dodgeBody(Pose& pose, const AnimatorInput& in, f32 dt) noexcept;
    bool bendSpine(Pose& pose, f32 forward) noexcept;
    [[nodiscard]] f32 landCompression() const noexcept;
    // M7.
    bool applyAction(Pose& pose, const AnimatorInput& in, f32 dt) noexcept;
    bool applyGrip(Pose& pose, const AnimatorInput& in, f32 dt) noexcept;
    [[nodiscard]] u8 lowerFoot() const noexcept;

    const LocomotionSet* m_set;
    Pose                 m_idle;
    Pose                 m_gaitA;
    Pose                 m_gaitB;
    Pose                 m_locomotion;
    Pose                 m_dodge;
    Pose                 m_output;
    Pose                 m_scratch;
    u8                   m_front{0};           // which of m_output / m_scratch is published
    AnimationTransition  m_transition;
    f64                  m_idleTime{0.0};
    f64                  m_phase{0.0};
    u32                  m_gait{0};      // clip id
    u32                  m_gaitFrom{0};
    u32                  m_group{0};
    f32                  m_gaitFade{1.0f}; // [0,1], 1 = m_gait alone
    f32                  m_fadeTime{0.25f};
    f32                  m_moveWeight{0.0f};
    f32                  m_warp{0.0f};
    std::array<f32, 2>   m_lean{0.0f, 0.0f};    // forward, right (rad)
    std::array<f32, 2>   m_leanRate{0.0f, 0.0f};
    std::array<FootContact, 2> m_feet{};
    f32                  m_pelvisDrop{0.0f};
    f32                  m_pelvisRate{0.0f};
    // M6.
    Pose                 m_air;
    Pose                 m_airB;
    Pose                 m_frozen;            // last pose of an interrupted crossfade
    f32                  m_frozenWeight{0.0f};
    Air                  m_airState{};
    Landing              m_land{};
    f32                  m_dodgeWeight{0.0f};
    f32                  m_dodgeShown{0.0f};   // progress the dodge layer shows (kept while it fades)
    std::array<f32, 2>   m_dodgeCarry{0.0f, 0.0f}; // drop, lean carried over a chained dodge (decays)
    f32                  m_extraDrop{0.0f};    // m, pelvis down this frame for a landing or a dodge
    f32                  m_reachDrop{0.0f};    // m, pelvis down for the legs to reach (damped)
    AnimatorState        m_state{AnimatorState::Locomotion};
    bool                 m_started{false};
    // M7.
    const ActionSet*     m_actions{nullptr};
    Pose                 m_action;             // the action's clip, sampled
    Pose                 m_frozenUpper;        // the pose on screen when the action shown last changed
    f32                  m_upperFade{0.0f};
    u16                  m_actionShown{kNoAction};
    u32                  m_actionInstance{0};
    f32                  m_gripWeight{0.0f};
    GripRequest          m_lastGrip{};
    GripContinuity       m_gripCarry{};        // the hand of the last frame (skeleton space)
    AnimatorDebug        m_debug{};
};

} // namespace agi::motion
