#pragma once

#include "agi/math/Affine3x4.hpp"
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
// Shared data (LocomotionSet, clips, skeleton) is immutable and may serve any
// number of characters; a CharacterAnimator is one character's state.
// update() never allocates.
// ============================================================================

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
    // Skeleton space -> the character's frame (+Y up, +Z front, +X right).
    math::Quat skeletonToCharacter{math::Quat::identity()};

    [[nodiscard]] bool legs() const noexcept;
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
    f32  maxGroundOffset{0.35f};            // m, ground heights further than this are ignored
    f32  groundRate{1.6f};                  // m/s a foot's ground height may change (a step edge is not a jump)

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
};

enum class AnimatorState : u8 { Locomotion, Dodge };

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
};

class CharacterAnimator {
public:
    explicit CharacterAnimator(const LocomotionSet& set);

    // Advances time and publishes a new pose. On any failure the last valid
    // pose stays published (never a half-written one) and failures counts it.
    bool update(const AnimatorInput& input) noexcept;

    // Evaluated pose (locals and models) of this frame.
    [[nodiscard]] const Pose& pose() const noexcept { return m_output; }
    [[nodiscard]] const AnimatorDebug& debug() const noexcept { return m_debug; }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    struct FootContact {
        bool locked{false};
        math::Vec3 lock{};        // skeleton space, where the toe touched (moved with the character)
        math::Vec3 offset{};      // skeleton space, IK target - animated toe while letting go
        f32 release{0.0f};        // 1 -> 0 while letting go
        f32 ground{0.0f};         // m, eased ground height under the foot
    };

    bool buildLocomotion(const AnimatorInput& in, f32 speed, f32 dt) noexcept;
    bool buildDodge(f32 progress) noexcept;
    u32  pickClip(const AnimatorInput& in, f32 speed) noexcept;
    bool warp(Pose& pose, f32 angle) noexcept;
    bool lean(Pose& pose, const AnimatorInput& in, f32 dt) noexcept;
    bool contact(Pose& pose, const AnimatorInput& in, f32 speed, f32 dt) noexcept;

    const LocomotionSet* m_set;
    Pose                 m_idle;
    Pose                 m_gaitA;
    Pose                 m_gaitB;
    Pose                 m_locomotion;
    Pose                 m_dodge;
    Pose                 m_output;
    Pose                 m_scratch;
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
    AnimatorState        m_state{AnimatorState::Locomotion};
    bool                 m_started{false};
    AnimatorDebug        m_debug{};
};

} // namespace agi::motion
