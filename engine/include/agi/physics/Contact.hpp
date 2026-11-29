#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsMaterial.hpp"
#include "agi/physics/RigidBody.hpp"
#include <array>
#include <limits>

namespace agi {

struct ContactPoint {
    math::Vec3 position{0.0f, 0.0f, 0.0f};
    math::Vec3 rA{0.0f, 0.0f, 0.0f};
    math::Vec3 rB{0.0f, 0.0f, 0.0f};
    f32        penetration{0.0f};

    // Solver precomputed effective masses & bias
    f32        normalMass{0.0f};
    f32        tangentMass1{0.0f};
    f32        tangentMass2{0.0f};
    f32        velocityBias{0.0f};

    // Cached accumulated impulses (for Sequential Impulse clamping & Warm-Starting)
    f32        normalImpulse{0.0f};
    f32        tangentImpulse1{0.0f};
    f32        tangentImpulse2{0.0f};
};

struct ContactManifold {
    static constexpr u32 kMaxPoints = 4;

    BodyHandle bodyA{};   // set by PhysicsWorld, not by Narrowphase
    BodyHandle bodyB{};
    u32        indexA{0};
    u32        indexB{0};

    // Unit normal ALWAYS pointing FROM bodyA TOWARD bodyB
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    math::Vec3 tangent1{1.0f, 0.0f, 0.0f};
    math::Vec3 tangent2{0.0f, 0.0f, 1.0f};

    std::array<ContactPoint, kMaxPoints> points{};
    u32                                  pointCount{0};
    CombinedMaterialProps                materialProps{};
    // v0.5: upper bound of the accumulated normal impulse of all points
    // together. Infinite except between a kinematic and a dynamic body, where
    // the solver bounds the push so an infeasible squeeze cannot accumulate
    // impulse without limit (PhysicsConfig::kinematicPushAcceleration).
    // Negative only inside a step, between collision detection and pre-step.
    f32                                  normalImpulseLimit{std::numeric_limits<f32>::infinity()};
    // v0.6.6: which contact of the pair this is. 0 for two convex colliders
    // (one manifold a pair); for a Compound, the two children that touch
    // (PhysicsWorld keys its warm-start cache by pair and feature).
    u32                                  featureId{0};

    void addPoint(const math::Vec3& worldPos, f32 penetrationDepth) noexcept;
};

namespace detail {
// Default-valued instances in read-only storage. Resetting from them is a
// plain block copy; building a temporary on the stack and copying it writes
// the fields as 4-byte stores and then reloads them as 16-byte blocks, which
// cannot be store-forwarded (measured in the v0.3.0 closure).
inline constexpr ContactPoint    kDefaultContactPoint{};
inline constexpr ContactManifold kDefaultContactManifold{};
} // namespace detail

inline void ContactManifold::addPoint(const math::Vec3& worldPos, f32 penetrationDepth) noexcept {
    if (pointCount < kMaxPoints) {
        ContactPoint& cp = points[pointCount++];
        cp             = detail::kDefaultContactPoint;
        cp.position    = worldPos;
        cp.penetration = penetrationDepth;
    }
}

struct RaycastHit {
    bool       hit{false};
    BodyHandle body{};
    math::Vec3 point{0.0f, 0.0f, 0.0f};
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    f32        distance{0.0f};
};

} // namespace agi
