#pragma once

#include "agi/motion/AnimationClip.hpp"
#include "agi/motion/Equipment.hpp"
#include "agi/motion/JointMask.hpp"

#include <array>
#include <vector>

namespace agi::motion {

// ============================================================================
// AGI Motion M7 — actions over the locomotion (upper body), driven by the
// gameplay's own clock.
//
// The gameplay owns every action: when it begins, which phase it is in, how
// far into that phase, when it is cut. The animator is told that each frame
// (ActionInput) and shows it; it never times, extends, queues or refuses one.
// A clip is mapped to the gameplay's phases by windows: a stretch of the clip
// for each phase, played over the phase's progress (or looped, for a phase
// that lasts as long as the gameplay holds it). Replacing a clip by another
// one is a change of data (clip and windows); the rules do not see it.
//
// Composition, in this order, every update (CharacterAnimator::update):
//   1. locomotion (gaits, directions, air, dodge clip) through its transition;
//   2. action: the clip's arms replace the locomotion's (overrideMask), the
//      clip's torso is added to the locomotion's as its change from the clip's
//      own reference (additiveMask), so the legs keep walking and the
//      orientation warping of the spine is kept;
//      a change of action (begun, cut, ended, another one) freezes the pose
//      that was on screen and fades it out over the upper body: the new state
//      is shown on the same frame, the old one only fades (dead blending);
//   3. body: lean and the procedural dodge (root, pelvis, spine);
//   4. contact: the feet on the ground (foot IK, pelvis drop);
//   5. hand: the fingers close on the grip and the arm brings the hand to the
//      held piece's pose (solveHandGrip), last, on the final body;
//   6. the hierarchy is evaluated once more for what changed.
// Each layer reads the result of the ones before and writes only its joints
// (an action never writes the legs, the hand grip only the arm and fingers).
// ============================================================================

enum class ActionPhase : u8 {
    None,    // no action (or one in a phase this action has no window for)
    Enter,   // windup, raise, preparation
    Active,  // the strike, the release
    Recover, // the way back the gameplay times
    Hold,    // lasts while the gameplay holds it (guard, a sustained spell)
    Exit     // a visual way out after the gameplay ended it (never authority)
};
inline constexpr usize kActionPhaseCount = 6;
[[nodiscard]] const char* actionPhaseName(ActionPhase phase) noexcept;

inline constexpr u16 kNoAction = 0xFFFFu;

// A stretch of a clip, in seconds of the clip.
struct ClipWindow {
    f32 start{0.0f};
    f32 end{-1.0f}; // end < start: no window (the phase shows nothing of this action)
    [[nodiscard]] bool valid() const noexcept { return end >= start && start >= 0.0f; }
};

struct ActionClip {
    const AnimationClip* clip{nullptr};
    std::array<ClipWindow, kActionPhaseCount> windows{};
    const JointMask* overrideMask{nullptr}; // joints the clip replaces (null: none)
    const JointMask* additiveMask{nullptr}; // joints the clip adds its change to (null: none)
    f32 referenceTime{0.0f};                // clip time the additive change is measured from
    const AnimationClip* referenceClip{nullptr}; // measured from another clip (a standing idle); null: this one
    f32 additiveWeight{1.0f};               // share of the clip's change that is added (a capture's spin may be too much)
    f32 holdRate{1.0f};                     // Hold windows loop at this rate of the clip
};

// Shared, immutable: the actions of one asset (index = action id) and what the
// hand needs to hold things. References (poses at referenceTime, the closed
// hand) are prepared once by finalize().
struct ActionSet {
    const Skeleton* skeleton{nullptr};
    std::vector<ActionClip> actions;
    f32 fadeOut{0.12f};                     // s, a frozen pose fades over this (any change of action)
    const JointMask* fadeMask{nullptr};     // where the frozen pose shows (upper body)
    // The dominant hand.
    HandRig hand{};
    GripSettings grip{};
    const JointMask* fingerMask{nullptr};   // the dominant hand's fingers
    const AnimationClip* gripClip{nullptr}; // a clip whose fingers hold a grip (closed hand)
    f32 gripClipTime{0.0f};
    f32 gripRelease{0.10f};                 // s, the arm goes back to the animation (holding begins at once)
    f32 gripRollFollow{6.0f};               // 1/s, the held hand's roll is pulled towards the animation's at this rate

    // Prepared by finalize() (allocates, load time).
    std::vector<Pose> references;           // one per action (bind pose if it has no clip)
    std::vector<Pose> gripPose;             // [0]: the closed hand, if gripClip

    bool finalize();
    [[nodiscard]] bool valid() const noexcept;
};

// What the gameplay is doing this frame.
struct ActionInput {
    u16         action{kNoAction};
    ActionPhase phase{ActionPhase::None};
    f32         progress{0.0f};  // [0,1] through the phase (the gameplay's clock)
    f32         phaseTime{0.0f}; // s into the phase (looped Hold windows)
    u32         instance{0};     // changes when the gameplay begins a new action (even the same one)
};

// Clip time an action shows for a phase and its progress; false: no window.
[[nodiscard]] bool actionClipTime(const ActionClip& action, ActionPhase phase, f32 progress, f32 phaseTime, f32& time) noexcept;

} // namespace agi::motion
