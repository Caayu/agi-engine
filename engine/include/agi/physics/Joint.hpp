#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Mat3.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/RigidBody.hpp"

namespace agi {

// Joints (v0.6.6): constraints between two bodies of a PhysicsWorld, solved
// with the contacts by the same sequential-impulse solver. Created, removed
// and edited through PhysicsWorld (createJoint, removeJoint, getJointMut).
//
// What exists, on purpose: the four joints doors, levers, mechanisms and
// attached objects need. No chains built for ropes, no vehicles, no ragdolls.
struct JointTag;
// Generational identity of a joint (ADR 0003). Stale after removeJoint(),
// after either body is removed and after PhysicsWorld::clear().
using JointHandle = Handle<JointTag>;

enum class JointType : u8 {
    // Keeps the distance between the two anchors inside [lowerLimit,
    // upperLimit] (metres). Equal limits make a rigid rod; a lower limit of 0
    // makes a tether that only pulls.
    Distance = 0,
    // Welds the two bodies: no relative motion at all.
    Fixed    = 1,
    // Holds the two anchors together and leaves one rotation free, about the
    // X axis of the joint frame. Optional limits (radians, inside (-pi, pi))
    // and motor (rad/s, limited by maxMotorForce in N*m).
    Hinge    = 2,
    // Leaves one translation free, along the X axis of the joint frame, and
    // no rotation. Optional limits (metres) and motor (m/s, maxMotorForce in N).
    Slider   = 3
};

// A joint as it is described. The frame of the joint is given in each body's
// local space: the anchor (the point of the body the joint acts on) and a
// rotation whose X axis is the hinge or slider axis. A joint is at its zero
// position (angle 0, translation 0) when the two frames coincide in the
// world. PhysicsWorld::createHingeJoint and the other helpers build these
// from world-space points and axes at the bodies' current poses.
struct JointDesc {
    JointType  type{JointType::Fixed};
    BodyHandle bodyA{};
    BodyHandle bodyB{};
    math::Vec3 localAnchorA{};
    math::Vec3 localAnchorB{};
    math::Quat localFrameA{math::Quat::identity()};
    math::Quat localFrameB{math::Quat::identity()};
    // Whether the two bodies still collide with each other. Off by default: a
    // door does not fight its own frame at the hinge.
    bool       collideConnected{false};
    bool       enableLimit{false};  // Hinge, Slider (a Distance joint always uses its limits)
    f32        lowerLimit{0.0f};
    f32        upperLimit{0.0f};
    bool       enableMotor{false};  // Hinge, Slider
    f32        motorSpeed{0.0f};    // of B relative to A along the axis
    f32        maxMotorForce{0.0f}; // N*m (Hinge) or N (Slider): what the motor may apply
};

struct Joint {
    // ---- Description. Edit through PhysicsWorld::getJointMut(), which wakes
    // the two bodies; bodyA and bodyB are fixed for the joint's lifetime.
    JointType  type{JointType::Fixed};
    bool       collideConnected{false};
    bool       enableLimit{false};
    bool       enableMotor{false};
    BodyHandle bodyA{};
    BodyHandle bodyB{};
    math::Vec3 localAnchorA{};
    math::Vec3 localAnchorB{};
    math::Quat localFrameA{math::Quat::identity()};
    math::Quat localFrameB{math::Quat::identity()};
    f32        lowerLimit{0.0f};
    f32        upperLimit{0.0f};
    f32        motorSpeed{0.0f};
    f32        maxMotorForce{0.0f};

    // ---- State of the last substep that solved it (read only). Impulses are
    // accumulated over the substep (N*s, or N*m*s) and warm start the next.
    math::Vec3 linearImpulse{};   // on B at its anchor (A gets the opposite); world space
    math::Vec3 angularImpulse{};  // on B (A gets the opposite); world space
    f32        lowerImpulse{0.0f}; // of the lower limit (or of a rigid Distance joint)
    f32        upperImpulse{0.0f};
    f32        motorImpulse{0.0f};
    // Hinge: angle of B's frame about the axis, radians. Slider: translation
    // of B's anchor along the axis, metres. Distance: distance between the
    // anchors. Fixed: 0.
    f32        position{0.0f};

    // ---- Solver scratch, valid inside a substep only.
    struct Row { // one scalar constraint: Cdot = lin.(vB - vA) + angB.wB - angA.wA
        math::Vec3 lin{};
        math::Vec3 angA{};
        math::Vec3 angB{};
        f32        mass{0.0f};
    };
    u32        indexA{0};
    u32        indexB{0};
    math::Vec3 rA{};
    math::Vec3 rB{};
    math::Vec3 axis{1.0f, 0.0f, 0.0f}; // world: hinge or slider axis, or the direction A -> B of a Distance joint
    math::Vec3 perp1{};                // world, across the axis
    math::Vec3 perp2{};
    math::Mat3 pointMass{math::Mat3::zero()};   // inverse of the 3x3 (or, in its upper-left block, 2x2) linear system
    math::Mat3 angularMass{math::Mat3::zero()}; // same for the rotation rows
    Row        axial{};                // along the axis: limits and motor
    math::Vec3 perpAngA[2]{};          // Slider: the two rows across the axis
    math::Vec3 perpAngB[2]{};
    f32        lowerC{0.0f};           // room left to the lower limit at the start of the substep (>= 0: inside)
    f32        upperC{0.0f};
    bool       rigid{false};           // Distance with equal limits
};

} // namespace agi
