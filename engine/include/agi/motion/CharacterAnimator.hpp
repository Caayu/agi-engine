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
// command. The animator only turns the speed it is given into a pose: it never
// moves the character, never delays or queues a command, and an action the
// gameplay starts (a dodge) shows on the same frame, driven by the gameplay's
// own clock (its progress), so a cancel allowed by the gameplay is a cancel
// on screen too.
//
// Feet: each gait clip is measured once (analyseGait): the speed at which its
// planted foot slides backwards in place is the ground speed the clip shows
// at rate 1. The playback rate is speed / groundSpeed, so the planted foot
// stays planted at any speed in range. Gaits share one normalised phase,
// aligned on the left foot's contact, so blending two gaits never crosses
// their legs. One gait plays at a time: the animator changes gait when the
// speed crosses the point where both are equally far from their own cadence
// (the geometric mean of their ground speeds, with a little hysteresis), by a
// short crossfade in time. Gaits with different stance timing slide their
// feet when mixed, so a mix is only ever a passage, never a steady state.
//
// Shared data (LocomotionSet, clips, skeleton) is immutable and may serve any
// number of characters; a CharacterAnimator is one character's state.
// update() never allocates.
// ============================================================================

struct GaitAnalysis {
    bool ok{false};
    f32  groundSpeed{0.0f};   // m/s shown at playback rate 1
    f32  contactPhase{0.0f};  // [0,1): left foot furthest forward (heel strike)
    f32  strideLength{0.0f};  // m travelled per cycle at rate 1
    f32  footLift{0.0f};      // m, highest swing of the feet above their lowest point
    math::Vec3 forward{0.0f, 0.0f, 1.0f}; // model-space front, found from the clip itself
    f32  forwardAgreement{0.0f};          // |mean planted velocity| / mean |planted velocity| (1: one straight line)
};

// Samples the clip `samples` times in model space (skeletonRoot * model) with
// +Y up. A foot is planted while it is within plantedHeight of its lowest
// point. The front is the opposite of the planted feet's mean horizontal
// velocity (an in-place gait slides its planted foot backwards), so the
// analysis does not assume where the model faces; groundSpeed is the median
// backward speed along it. Allocates (load-time analysis, not per frame).
[[nodiscard]] GaitAnalysis analyseGait(const Skeleton& skeleton, const AnimationClip& clip,
                                       const math::Affine3x4& skeletonRoot, u32 leftFoot, u32 rightFoot,
                                       u32 samples = 240, f32 plantedHeight = 0.03f,
                                       std::vector<math::Vec3>* traceLeft = nullptr,
                                       std::vector<math::Vec3>* traceRight = nullptr);

struct GaitClip {
    const AnimationClip* clip{nullptr};
    f32 groundSpeed{0.0f};
    f32 contactPhase{0.0f};
};

struct LocomotionSet {
    const Skeleton*        skeleton{nullptr};
    const AnimationClip*   idle{nullptr};
    std::vector<GaitClip>  gaits;           // ascending ground speed (walk, jog, sprint...)
    const AnimationClip*   dodge{nullptr};  // optional: played by the gameplay's dodge progress
    f32 minGaitRate{0.55f};                 // below it the gait fades into idle instead of slowing further
    f32 maxGaitRate{1.6f};                  // above the fastest gait's speed
    f32 gaitHysteresis{0.06f};              // relative margin around each change point
    f32 gaitCrossfade{0.25f};               // s, one gait to the next
    f32 dodgeBlendIn{0.12f};                // s, from whatever shows to the dodge (begins on its first frame)
    f32 dodgeBlendOut{0.18f};               // s, back to locomotion

    [[nodiscard]] bool valid() const noexcept;
};

struct AnimatorInput {
    f32  dt{0.0f};             // s, this frame
    f32  speed{0.0f};          // m/s over the ground, from the controller
    bool grounded{true};
    bool dodging{false};
    f32  dodgeProgress{0.0f};  // [0,1], the gameplay's clock of the dodge
};

enum class AnimatorState : u8 { Locomotion, Dodge };

struct AnimatorDebug {
    AnimatorState state{AnimatorState::Locomotion};
    f32 phase{0.0f};          // shared gait phase [0,1)
    f32 idleWeight{1.0f};
    u32 gaitA{0}, gaitB{0};
    f32 gaitBlend{0.0f};      // weight of gaitB against gaitA
    f32 rate{0.0f};           // gait playback rate (cycles of gaitA's clip per its duration)
    bool transitioning{false};
    u32 failures{0};          // updates that kept the last valid pose
};

class CharacterAnimator {
public:
    explicit CharacterAnimator(const LocomotionSet& set);

    // Advances time and publishes a new pose. On any failure the last valid
    // pose stays published (never a half-written one) and failures counts it.
    bool update(const AnimatorInput& input) noexcept;

    // Evaluated pose (locals and models) of this frame.
    [[nodiscard]] const Pose& pose() const noexcept { return m_transition.visual(); }
    [[nodiscard]] const AnimatorDebug& debug() const noexcept { return m_debug; }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    bool buildLocomotion(f32 speed, f32 dt) noexcept;
    bool buildDodge(f32 progress) noexcept;

    const LocomotionSet* m_set;
    Pose                 m_idle;
    Pose                 m_gaitA;
    Pose                 m_gaitB;
    Pose                 m_locomotion;
    Pose                 m_dodge;
    AnimationTransition  m_transition;
    f64                  m_idleTime{0.0};
    f64                  m_phase{0.0};
    u32                  m_gait{0};
    u32                  m_gaitFrom{0};
    f32                  m_gaitFade{1.0f}; // [0,1], 1 = m_gait alone
    AnimatorState        m_state{AnimatorState::Locomotion};
    bool                 m_started{false};
    AnimatorDebug        m_debug{};
};

} // namespace agi::motion
