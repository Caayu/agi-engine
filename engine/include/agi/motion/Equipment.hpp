#pragma once

#include "agi/motion/LimbIk.hpp"
#include "agi/motion/Skeleton.hpp"

#include <array>

namespace agi::motion {

// ============================================================================
// AGI Motion M7 — equipment on the skeleton: sockets and the hand's grip.
//
// Spaces, from the outside in (each is the one before times a transform):
//   world      the game's (feet, up, the body's visual facing);
//   character  +Y up, +Z where the body faces, +X right; at the feet;
//   skeleton   the rig's own (CharacterAsset: modelToCharacter, skeletonRoot);
//   joint      a joint's frame in the evaluated pose (Pose::models);
//   equipment  the piece's own frame: origin at its reference point (a
//              blade's guard), +Z along it (towards the tip), +X across its
//              width (the edges), +Y through its flat.
// A socket is an equipment frame given in a joint's frame. The hold of a hand
// (HandRig) is an equipment frame given in the hand joint's frame: where the
// closed hand holds a grip and how the grip lies in it.
//
// Authority (M7A). Where a held piece of equipment is, is not the animation's
// to say: for the sword it is the solid sword's pose (combat::BladeResolver).
// solveHandGrip() takes that pose as a request and brings the hand to it with
// the two-bone solver: the arm bends, the clavicle may help a little, the
// hand may hold the grip anywhere along its handle; nothing is stretched,
// shortened or moved to make it fit. What cannot be reached is reported
// (GripState::Short, shortfall), and the caller decides what to show.
// ============================================================================

struct Socket {
    i32        joint{-1};
    math::Vec3 position{};                         // equipment origin in the joint's frame
    math::Quat rotation{math::Quat::identity()};   // equipment frame -> joint frame
    [[nodiscard]] bool valid() const noexcept { return joint >= 0; }
};

// An equipment frame in some space (skeleton or world).
struct EquipmentFrame {
    math::Vec3 origin{};
    math::Quat rotation{math::Quat::identity()};
    [[nodiscard]] math::Vec3 axis() const noexcept { return rotation.rotate({0.0f, 0.0f, 1.0f}); }
};

// Where a socket's equipment is in skeleton space (pose models valid).
[[nodiscard]] bool socketFrame(const Pose& pose, const Socket& socket, EquipmentFrame& out) noexcept;

// One hand: its chain, the hold, and its fingers (closed on a grip).
struct HandRig {
    i32 clavicle{-1};
    i32 upper{-1};      // upper arm (the shoulder joint)
    i32 lower{-1};      // forearm (the elbow joint)
    i32 hand{-1};       // the wrist
    // The hold, in the hand joint's frame: the centre of the closed hand on a
    // grip, and the equipment frame there (+Z: the way the held piece points out
    // of the fist, on the thumb's side).
    math::Vec3 holdPoint{};
    math::Quat holdRotation{math::Quat::identity()};
    // Which way the elbow goes when the animation's own elbow says nothing
    // (skeleton space; for an arm: down, a little out).
    math::Vec3 elbowHint{0.0f, -1.0f, 0.0f};
    // The four fingers that close on a grip (index, middle, ring, little), three
    // phalanges each, from the knuckle out. -1: that finger is left as animated.
    std::array<std::array<i32, 3>, 4> fingers{{{-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}}};
    f32 fingerRadius{0.009f}; // m, from a finger joint's centre to the skin
    [[nodiscard]] bool valid() const noexcept { return clavicle >= 0 && upper >= 0 && lower >= 0 && hand >= 0; }
};

// Closes the fingers round a handle of `handleRadius` whose axis is the hand's
// own hold (holdPoint, holdRotation +Z): each phalanx turns about that axis so
// the next joint lies on the circle of handleRadius + fingerRadius, going on in
// the way the finger already curls (no bone changes length; the last phalanx
// follows the one before). `weight` blends from the pose as it is. Models must
// be valid; they are not on return (the caller evaluates). Never allocates.
// Returns the number of phalanges placed (0: nothing to do or no solution).
u32 wrapFingers(const Skeleton& skeleton, Pose& pose, const HandRig& rig, f32 handleRadius, f32 weight) noexcept;

// The hold of a hand, measured on the rig from its finger joints in the given
// pose (normally the bind pose): the knuckle line (index to little finger),
// the hand's length (wrist to middle knuckle) and the palm (the thumb's side).
// Returns false when the joints are missing or degenerate (then the rig's
// hold must be given by hand). `forwardTilt` turns the held piece from across
// the palm towards the fingers (a sword is held a little forward).
struct HandMeasureJoints {
    i32 index1{-1}, middle1{-1}, pinky1{-1}, thumb1{-1};
};
[[nodiscard]] bool measureHandHold(const Skeleton& skeleton, const Pose& pose, const HandMeasureJoints& fingers, HandRig& rig,
                                   f32 forwardTilt = 0.30f, f32 palmDepth = 0.022f, f32 knuckleShare = 0.80f) noexcept;

enum class GripState : u8 {
    None,     // nothing asked: the arm is the animation's
    Held,     // the hand holds the grip (hold point on the handle, axis along the piece)
    Short,    // the arm is at its reach and the hand is short of the handle by shortfall
    Releasing // nothing asked any more: the hand is going back to the animation (weight falling)
};
[[nodiscard]] const char* gripStateName(GripState state) noexcept;

// What the hand is asked to hold, in skeleton space. The handle is the
// segment of the piece's axis from origin + axis*holdMin to origin + axis*holdMax
// (holdMin <= holdNominal <= holdMax <= 0 for a blade held under its guard).
struct GripRequest {
    bool       active{false};
    math::Vec3 origin{};                    // the piece's reference point (the guard)
    math::Vec3 axis{0.0f, 0.0f, 1.0f};     // unit, along the piece
    f32        holdNominal{-0.075f};
    f32        holdMin{-0.17f};
    f32        holdMax{-0.04f};
    f32        handleRadius{0.019f};       // m, of the handle where the fingers close
};

struct GripSettings {
    TwoBoneSettings arm{0.999f, 0.55f}; // never straight, never folded tighter than 31 degrees
    f32 maxClavicle{0.30f};     // rad the clavicle may turn towards a target beyond the arm
    f32 heldTolerance{0.002f};  // m between the hold and the handle that still counts as held
};

struct GripResult {
    GripState  state{GripState::None};
    f32        weight{0.0f};      // of the grip over the animated arm
    f32        shortfall{0.0f};   // m from the hold point to the handle (0 when held)
    f32        hold{0.0f};        // m along the axis from the origin where the hand holds
    f32        clavicle{0.0f};    // rad the clavicle turned to help
    f32        elbow{0.0f};       // rad, interior angle at the elbow
    f32        axisError{0.0f};   // rad between the hand's grip axis and the piece's
    f32        reach{0.0f};       // m from the shoulder to the wrist target
    f32        armLength{0.0f};   // m, upper arm + forearm
    // The piece's frame as the hand holds it: origin and axis are the
    // request's (the authority's), the roll about the axis is the hand's.
    EquipmentFrame held{};
};

// Continuity of the hand from one frame to the next (skeleton space): the
// hand's roll about the held piece is carried from where it was (the shortest
// turn that puts the grip along the new axis) and pulled towards the
// animation's by `follow` (0: carried only, 1: the animation's), so a clip
// that spins its own wrist does not spin the hand on the sword.
struct GripContinuity {
    bool       valid{false};
    math::Quat hand{math::Quat::identity()};
    f32        follow{1.0f};
};

// Brings the hand to the request with `weight` (0: the animated arm, 1: the
// grip). The pose's models must be valid; they are valid again on return.
// Returns state None (and changes nothing) for an inactive request or weight 0.
[[nodiscard]] GripResult solveHandGrip(const Skeleton& skeleton, Pose& pose, const HandRig& rig, const GripRequest& request,
                                       f32 weight, const GripSettings& settings = {},
                                       const GripContinuity& continuity = {}) noexcept;

} // namespace agi::motion
