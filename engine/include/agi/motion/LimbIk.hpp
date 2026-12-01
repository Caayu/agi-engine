#pragma once

#include "agi/motion/Skeleton.hpp"

namespace agi::motion {

// ============================================================================
// AGI Motion M7 — the two-bone limb solver (arm or leg) as a function.
//
// Not a general IK system: one chain of three joints (upper, lower, end), one
// target for the end joint, one pole that says which way the middle joint
// bends. Only rotations are written: no bone ever changes length, so a target
// beyond reach is reported (shortfall), never reached by stretching. The
// upper joint swings the chain onto the target by the shortest arc (no twist
// is added), the lower joint bends in the plane of the root, the target and
// the pole, and the end joint can be given an orientation of its own.
//
// Works in skeleton space on a Pose whose models are valid on entry; the
// locals of the three joints change and the models are evaluated again before
// it returns. Never allocates.
// ============================================================================

struct TwoBoneChain {
    u32 upper{0};
    u32 lower{0};
    u32 end{0};
};

struct TwoBoneSettings {
    // Of the limb's length (upper + lower bone) the chain may straighten to: a
    // fully straight limb has no bend plane and snaps when it bends again.
    f32 maxExtension{0.999f};
    // The tightest the middle joint may fold (interior angle, rad): an elbow
    // does not close past ~30 degrees. A target nearer than that is a
    // shortfall too (the limb stays at this bend), never a fold through the bone.
    f32 minBend{0.0f};
};

struct TwoBoneResult {
    bool applied{false};    // false: degenerate chain or input, the pose is untouched
    f32  length{0.0f};      // m, upper + lower bone
    f32  wanted{0.0f};      // m, from the upper joint to the target
    f32  shortfall{0.0f};   // m the end joint stays short of the target (limb at maxExtension or at minBend)
    f32  bend{0.0f};        // rad, interior angle at the middle joint after the solve (pi: straight)
};

// target and pole are points in skeleton space. The pole is where the middle
// joint should lean towards (for an arm: the elbow of the animation, nudged by
// a hint); when it lies on the line from the upper joint to the target the
// current middle joint decides, then any perpendicular. endRotation (skeleton
// space), when given, is the orientation the end joint is left with.
[[nodiscard]] TwoBoneResult solveTwoBone(const Skeleton& skeleton, Pose& pose, const TwoBoneChain& chain,
                                         const math::Vec3& target, const math::Vec3& pole,
                                         const TwoBoneSettings& settings = {},
                                         const math::Quat* endRotation = nullptr) noexcept;

// Helpers the layers share (skeleton space, rig with unit scales).
[[nodiscard]] math::Quat jointModelRotation(const Skeleton& skeleton, const Pose& pose, u32 joint) noexcept;
// Turns a joint in skeleton space by q about its own position (its children follow).
[[nodiscard]] bool rotateJointInModel(const Skeleton& skeleton, Pose& pose, u32 joint, const math::Quat& q) noexcept;
// Gives a joint the orientation q in skeleton space (its children follow).
[[nodiscard]] bool setJointModelRotation(const Skeleton& skeleton, Pose& pose, u32 joint, const math::Quat& q) noexcept;
// Shortest rotation taking direction a onto direction b (both non-zero).
[[nodiscard]] math::Quat rotationBetween(math::Vec3 a, math::Vec3 b) noexcept;

} // namespace agi::motion
