#pragma once

#include "agi/core/Types.hpp"
#include <algorithm>
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/physics/CollisionFilter.hpp"
#include "agi/physics/RigidBody.hpp"

namespace agi {

// Body-type bits for QueryFilter::bodyTypes.
inline constexpr u8 kQueryStatic     = 1u << 0;
inline constexpr u8 kQueryKinematic  = 1u << 1;
inline constexpr u8 kQueryDynamic    = 1u << 2;
inline constexpr u8 kQueryAllBodies  = kQueryStatic | kQueryKinematic | kQueryDynamic;

// Which bodies a spatial query may report (v0.4). A body passes when it is
// not ignoreBody, its type bit is in bodyTypes and the query's category/mask
// accept the body's CollisionFilter both ways. The defaults see every body
// whose mask is not zero. Sleeping bodies are reported like awake ones.
struct QueryFilter {
    u32        categoryBits{0xFFFFFFFFu};
    u32        maskBits{0xFFFFFFFFu};
    u8         bodyTypes{kQueryAllBodies};
    BodyHandle ignoreBody{};

    [[nodiscard]] static constexpr u8 typeBit(BodyType type) noexcept {
        return static_cast<u8>(1u << static_cast<u8>(type));
    }
    [[nodiscard]] constexpr bool acceptsFilter(BodyType type, const CollisionFilter& body) const noexcept {
        return (bodyTypes & typeBit(type)) != 0u &&
               (body.categoryBits & maskBits) != 0u && (categoryBits & body.maskBits) != 0u;
    }
};

// Capsule = segment [pointA, pointB] swept by a sphere of `radius`. A sphere
// is a capsule with pointA == pointB.
struct Capsule {
    math::Vec3 pointA{0.0f, 0.0f, 0.0f};
    math::Vec3 pointB{0.0f, 0.0f, 0.0f};
    f32        radius{0.5f};

    // Vertical capsule centred at `center`; total height 2 * (halfHeight + radius).
    [[nodiscard]] static constexpr Capsule upright(const math::Vec3& center, f32 halfHeight, f32 radius) noexcept {
        return {{center.x, center.y - halfHeight, center.z}, {center.x, center.y + halfHeight, center.z}, radius};
    }
    [[nodiscard]] static constexpr Capsule sphere(const math::Vec3& center, f32 radius) noexcept {
        return {center, center, radius};
    }
    [[nodiscard]] AABB bounds() const noexcept {
        const AABB core{{std::min(pointA.x, pointB.x), std::min(pointA.y, pointB.y), std::min(pointA.z, pointB.z)},
                        {std::max(pointA.x, pointB.x), std::max(pointA.y, pointB.y), std::max(pointA.z, pointB.z)}};
        return core.expanded(radius);
    }
};

struct ShapeCastHit {
    bool       hit{false};
    bool       startPenetrating{false}; // overlapping at distance 0; normal is approximate
    BodyHandle body{};
    math::Vec3 point{0.0f, 0.0f, 0.0f};  // on the hit body's surface
    math::Vec3 normal{0.0f, 1.0f, 0.0f}; // from the hit body towards the cast shape
    f32        distance{0.0f};           // travel along the unit direction, <= true contact
};

// Exact per-body predicates used by PhysicsWorld queries, exposed so tests
// and tools can build brute-force references over the same definitions.
namespace SpatialQuery {

struct ClosestPoints {
    math::Vec3 onSegment{};
    math::Vec3 onBody{};
    math::Vec3 normal{0.0f, 1.0f, 0.0f}; // unit, from the body towards the segment
    // Spheres and capsules: distance between the segment and the surface,
    // negative inside. Boxes and hulls: Euclidean distance, 0 when they
    // intersect (the normal is then a fallback, not a penetration direction).
    // Compounds: that of the nearest child.
    f32        distance{0.0f};
    bool       normalValid{false};
};

// Closest points between segment [a, b] (a == b for a point) and the body's collider.
[[nodiscard]] ClosestPoints closestSegmentBody(const RigidBody& body, const math::Vec3& a, const math::Vec3& b) noexcept;
// Closest points between segment [a, b] and an oriented box.
[[nodiscard]] ClosestPoints closestSegmentBox(const math::Vec3& a, const math::Vec3& b,
                                              const math::Vec3& center, const math::Quat& rotation,
                                              const math::Vec3& halfExtents) noexcept;

// Body world AABB (Collider::computeWorldAABB) against `box`, closed intervals.
[[nodiscard]] bool overlapAabb(const RigidBody& body, const AABB& box) noexcept;
// Exact shape tests; touching counts as overlap.
[[nodiscard]] bool overlapSphere(const RigidBody& body, const math::Vec3& center, f32 radius) noexcept;
[[nodiscard]] bool overlapCapsule(const RigidBody& body, const Capsule& capsule) noexcept;
// Oriented box vs body. Box-box uses the 15-axis separating-axis test with a
// small parallel-edge epsilon (may report near-touching boxes as overlapping).
[[nodiscard]] bool overlapBox(const RigidBody& body, const math::Vec3& center, const math::Vec3& halfExtents,
                              const math::Quat& rotation) noexcept;

// Linear cast of a capsule (or sphere) along the unit `direction` against one
// body, by conservative advancement on the exact segment-collider distance
// (the distance is convex in the travel, so each step stays before the first
// contact). Hits iff contact happens at a travel <= maxDistance; the reported
// distance is within a small tolerance before the contact. The result does
// not depend on maxDistance other than through that bound. out.body is left null.
[[nodiscard]] bool castCapsule(const RigidBody& body, const Capsule& capsule, const math::Vec3& direction,
                               f32 maxDistance, ShapeCastHit& out) noexcept;

} // namespace SpatialQuery

} // namespace agi
