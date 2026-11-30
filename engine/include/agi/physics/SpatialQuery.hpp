#pragma once

#include "agi/core/Types.hpp"
#include <algorithm>
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/physics/CollisionFilter.hpp"
#include "agi/physics/RigidBody.hpp"
#include <span>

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
    // v0.6.7. A kinematic or dynamic body must also have one of these
    // categories; static bodies are not asked. With bodyTypes == all this is
    // "static geometry, or what moves and is of these kinds" in one query
    // (a line of sight that a wall or a door stops and a loose crate does not).
    u32        movingCategoryBits{0xFFFFFFFFu};
    // Further bodies left out (what the one who asks is made of, or carries).
    // Filled from the first slot: a null handle ends the list.
    BodyHandle ignoreMore[3]{};

    [[nodiscard]] static constexpr u8 typeBit(BodyType type) noexcept {
        return static_cast<u8>(1u << static_cast<u8>(type));
    }
    [[nodiscard]] constexpr bool acceptsFilter(BodyType type, const CollisionFilter& body) const noexcept {
        return (bodyTypes & typeBit(type)) != 0u &&
               (body.categoryBits & maskBits) != 0u && (categoryBits & body.maskBits) != 0u &&
               (type == BodyType::Static || (body.categoryBits & movingCategoryBits) != 0u);
    }
    [[nodiscard]] constexpr bool ignores(BodyHandle handle) const noexcept {
        return handle == ignoreBody ||
               (!ignoreMore[0].isNull() && (handle == ignoreMore[0] || handle == ignoreMore[1] || handle == ignoreMore[2]));
    }
    // The whole answer for one body.
    [[nodiscard]] constexpr bool accepts(BodyHandle handle, BodyType type, const CollisionFilter& body) const noexcept {
        return !ignores(handle) && acceptsFilter(type, body);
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

// ---- v0.6.7: distance with a sign, and a rod in general motion -------------

// How far the surface of a capsule (segment [a, b], `radius`) is from the
// body: positive apart, negative when they overlap. Unlike
// ClosestPoints::distance it is defined inside a box or a hull too: there
// `normal` is a direction along which the capsule leaves the body and
// -separation is how far it has to go (a translation that is certain to
// separate the two: the shortest among the body's faces and the axes across
// the segment and one of its edges, a face being preferred to an edge that is
// less than 2 mm better). A compound answers with its child that is in the deepest: getting
// out of that one may leave the capsule in another.
struct SegmentSeparation {
    f32        separation{0.0f};
    math::Vec3 normal{0.0f, 1.0f, 0.0f}; // unit, out of the body towards the capsule
    math::Vec3 point{};                  // on the body's surface
    bool       valid{false};             // false for a shape that no longer exists
};

// A rigid rod between two poses, travelled in one unit of time. `origin` is a
// point of the rod's line and moves straight; `axis` (unit) is the rod's
// direction and turns along the great arc by normalized interpolation (the
// same function for whoever draws the rod in between: at() is the pose that
// was swept, not an approximation of it); `near` is how far along the axis
// the rod's reference point is from the origin. A rod that only moves has
// equal axes; one that turns about a fixed point has equal origins.
// Supported: a turn of up to 120 degrees per cast (kMaxRodTurnCos).
struct RodMotion {
    math::Vec3 origin0{};
    math::Vec3 origin1{};
    math::Vec3 axis0{0.0f, 0.0f, 1.0f};
    math::Vec3 axis1{0.0f, 0.0f, 1.0f};
    f32        near0{0.0f};
    f32        near1{0.0f};

    [[nodiscard]] math::Vec3 originAt(f32 t) const noexcept { return origin0 + (origin1 - origin0) * t; }
    [[nodiscard]] math::Vec3 axisAt(f32 t) const noexcept;
    [[nodiscard]] f32 nearAt(f32 t) const noexcept { return near0 + (near1 - near0) * t; }
    // The point `along` metres past the reference point, at time t.
    [[nodiscard]] math::Vec3 pointAt(f32 along, f32 t) const noexcept { return originAt(t) + axisAt(t) * (nearAt(t) + along); }
};
inline constexpr f32 kMaxRodTurnCos = -0.5f;

// A stretch of the rod, from `from` to `to` metres past its reference point
// (from <= to), with its own thickness: a blade and its hilt are two.
struct RodSection {
    f32 from{0.0f};
    f32 to{0.0f};
    f32 radius{0.0f};
};

// Where a body was when the motion began (it is where it is when it ends, and
// in between it goes straight and turns by Quat::slerp, as a renderer that
// interpolates poses shows it). Bodies that turn more than a quarter turn
// inside one cast are not supported: they are taken as standing where they are.
struct BodyStart {
    math::Vec3 position{};
    math::Quat rotation{math::Quat::identity()};
};

struct RodCastParams {
    f32 skin{0.004f};        // the rod stops when a section would come closer than this to a body
    f32 creep{0.0005f};      // a section that starts within this of the skin is stopped where it is if it would come this much closer
    f32 overlap{0.001f};     // a section that starts closer than this is reported as startOverlap
    f32 tolerance{0.00025f}; // a stop is found within this much of its limit
    f32 maxTime{1.0f};       // the motion is looked at up to here
    u32 maxSteps{24};        // advances per convex part and section (see RodCastHit::exhausted)
};

struct RodCastHit {
    bool       hit{false};
    // A section was closer than RodCastParams::overlap to the body when the
    // motion began: time is 0, gap is the separation there (negative inside)
    // and normal is the way out (separationSegmentBody).
    bool       startOverlap{false};
    // maxSteps advances were not enough for one pair: the rod is reported
    // stopped where the last safe advance left it (time is safe; point,
    // normal and gap are those of that moment). Time is lost, nothing is
    // passed through.
    bool       exhausted{false};
    BodyHandle body{};         // left null by the per-body cast
    u32        section{0};
    f32        time{1.0f};     // the rod is clear of the body on [0, time]
    f32        gap{0.0f};      // between the section's surface and the body at `time`
    math::Vec3 point{};        // on the body, at `time`, in the world
    math::Vec3 normal{0.0f, 1.0f, 0.0f}; // unit, from the body towards the rod
    u32        steps{0};       // distance evaluations spent (diagnostics)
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

// ---- v0.6.7: distance with a sign, and a rod in general motion -------------
[[nodiscard]] SegmentSeparation separationSegmentBody(const RigidBody& body, const math::Vec3& a, const math::Vec3& b,
                                                      f32 radius) noexcept;

// When does a rod in motion first come within `skin` of the body? By
// conservative advancement: at any moment the distance between a section and
// a convex part of the body is known exactly (closestSegmentBody), no point
// of the section can travel further than a bound on its speed allows, and the
// part lies wholly behind the plane through its closest point, so the motion
// is advanced to the first moment either bound allows a touch, and again.
// Both bounds are proved in docs/V0_6_7_BLADE_COLLISION.md; neither relies on
// the obstacle being thick. `start` null: the body does not move.
// True iff the rod is stopped before params.maxTime; `out.time` is then safe
// (every pose in [0, time] keeps every section further than its limit).
[[nodiscard]] bool castRodMotion(const RigidBody& body, const BodyStart* start, const RodMotion& motion,
                                 std::span<const RodSection> sections, const RodCastParams& params, RodCastHit& out) noexcept;

// Bounds of everything the sections pass through, with `margin` around.
[[nodiscard]] AABB rodMotionBounds(const RodMotion& motion, std::span<const RodSection> sections, f32 margin) noexcept;

} // namespace SpatialQuery

} // namespace agi
