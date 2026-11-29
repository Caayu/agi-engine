#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Collider.hpp"
#include <span>
#include <vector>

namespace agi {

// Shared collision shapes (v0.6.6): the geometry of Hull and Compound
// colliders. A shape is built once, is immutable, and any number of bodies in
// any number of worlds refer to it through a Collider (20 bytes, as always).
//
// Scope, on purpose. A hull is a small convex polyhedron (at most
// kMaxHullVertices vertices): the collision volume of a prop, not its visual
// mesh. A compound is a handful of convex children. There is no triangle
// mesh and no heightfield here (docs/V0_6_6_PHYSICS_ADVANCED.md, 6.6D).
//
// The registry is one per process and, like the rest of the physics, is used
// from one thread. Destroy a shape only when no body uses it: a collider
// whose shape is gone behaves as an empty one (it collides with nothing), it
// does not read freed memory.
struct ShapeTag;
using ShapeId = Handle<ShapeTag>;

inline constexpr usize kMaxHullVertices     = 32;
inline constexpr usize kMaxHullFaces        = 2 * kMaxHullVertices - 4; // Euler, all faces triangles
inline constexpr usize kMaxHullEdges        = 3 * kMaxHullVertices - 6;
inline constexpr usize kMaxCompoundChildren = 16;

struct HullFace {
    math::Vec3 normal{};   // unit, outward
    f32        offset{0};  // dot(normal, x) == offset on the face
    u16        first{0};   // its vertices are ConvexHull::faceVertices[first, first + count),
    u16        count{0};   // counter-clockwise seen from outside
};

struct HullEdge {
    u8 v0{0};
    u8 v1{0};
    u8 faceA{0}; // the face that has the edge as v0 -> v1
    u8 faceB{0}; // the face that has it as v1 -> v0
};

// A convex polyhedron about its centre of mass (the origin of its space).
struct ConvexHull {
    std::vector<math::Vec3> vertices;
    std::vector<HullFace>   faces;
    std::vector<u8>         faceVertices;
    std::vector<HullEdge>   edges;
    AABB       bounds{};
    f32        volume{0.0f};
    // Principal moments of inertia for a density of 1, and the rotation from
    // the principal axes to the shape's space.
    math::Vec3 inertia{};
    math::Quat inertiaFrame{math::Quat::identity()};
    f32        innerRadius{0.0f};    // distance from the centre to the nearest face
    f32        boundingRadius{0.0f}; // and to the farthest vertex
};

struct CompoundChild {
    Collider   collider{}; // Box, Sphere, Capsule or Hull
    math::Vec3 position{}; // of the child's centre in the compound's space
    math::Quat rotation{math::Quat::identity()};
};

// Convex children in fixed places, about the centre of mass of the whole.
struct CompoundShape {
    std::vector<CompoundChild> children;
    std::vector<AABB>          childBounds; // of each child, in the compound's space
    AABB       bounds{};
    f32        volume{0.0f}; // sum of the children's (overlapping children count twice)
    math::Vec3 inertia{};
    math::Quat inertiaFrame{math::Quat::identity()};
    f32        innerRadius{0.0f};    // the largest inner radius among the children
    f32        boundingRadius{0.0f};
};

// Result of building a shape. The input is given in any space ("model
// space"); the shape is stored about its centre of mass, which is where a
// body's position is. `centerOfMass` is that point in model space: a body
// whose model origin should be at P with rotation R goes at
// P + R.rotate(centerOfMass). On failure `id` is null and `error` says why.
struct ShapeBuild {
    ShapeId     id{};
    math::Vec3  centerOfMass{};
    const char* error{nullptr};
};

namespace CollisionShapes {

// Convex hull of a cloud of points. More than kMaxHullVertices hull vertices
// are reduced to that many (the extreme points along a fixed set of
// directions: the result is inside the true hull). Nearly coplanar triangles
// become one face. Refused: fewer than four points, non-finite points, a
// cloud without volume (flat or a line).
[[nodiscard]] ShapeBuild createHull(std::span<const math::Vec3> points);

// A compound of 1 to kMaxCompoundChildren children. Refused: a child that is
// itself a compound, a child whose shape does not exist, non-finite poses.
[[nodiscard]] ShapeBuild createCompound(std::span<const CompoundChild> children);

// False for a null or stale id.
bool destroy(ShapeId id) noexcept;
[[nodiscard]] bool isAlive(ShapeId id) noexcept;
[[nodiscard]] usize count() noexcept;
[[nodiscard]] usize memoryBytes() noexcept;

// The collider of a body that has this shape. For a null or stale id: an
// empty hull collider (collides with nothing).
[[nodiscard]] Collider collider(ShapeId id) noexcept;

// The shape a collider refers to; null if it is of another type or its shape
// no longer exists. The pointer is valid until the shape is destroyed.
[[nodiscard]] const ConvexHull*    hull(const Collider& collider) noexcept;
[[nodiscard]] const CompoundShape* compound(const Collider& collider) noexcept;

// Rotation from the principal axes of inertia to the collider's space
// (identity for a box, a sphere and a capsule).
[[nodiscard]] math::Quat inertiaFrame(const Collider& collider) noexcept;
// Principal moments of inertia for a density of 1, any collider type.
[[nodiscard]] math::Vec3 unitInertia(const Collider& collider) noexcept;
// Inverse inertia in the world of a body whose collider is a Hull or a
// Compound, from its inverse principal moments: the principal axes are the
// shape's (inertiaFrame), not the body's own. It lives here and not in
// RigidBody.cpp on purpose: see RigidBody::updateWorldInertia().
[[nodiscard]] math::Mat3 worldInvInertia(const Collider& collider, const math::Quat& rotation,
                                         const math::Vec3& localInvInertia) noexcept;

} // namespace CollisionShapes

} // namespace agi
