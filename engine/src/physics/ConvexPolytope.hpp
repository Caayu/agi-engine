#pragma once

// Convex polyhedra in the world (v0.6.6): what the narrowphase and the
// spatial queries share for boxes seen as polyhedra and for hulls. Private to
// engine/src/physics.
//
// Which algorithm, and why:
//   polyhedron x polyhedron   separating axes: the face normals of both and
//                             the edge pairs that span a face of the
//                             Minkowski difference (found on the Gauss map,
//                             so most edge pairs cost four dot products).
//                             The contact is the incident face clipped
//                             against the reference one: up to four points
//                             on one plane, which is what lets things rest.
//   segment x polyhedron      (a capsule's axis, a sphere's centre) exact
//                             closest features while they are apart; the
//                             separating axes only once the segment is
//                             inside, where there is no closest feature.
// GJK and EPA are not used: every shape here is small enough (32 vertices)
// for exact features to be cheaper to trust than an iteration to tune.

#include "agi/physics/CollisionShapes.hpp"
#include "agi/physics/Contact.hpp"
#include "agi/physics/SpatialQuery.hpp"

namespace agi::convex {

// A convex polyhedron placed in the world: vertices and face planes in world
// space, topology shared with the shape (or the box tables).
struct Polytope {
    math::Vec3      vertices[kMaxHullVertices];
    math::Vec3      normals[kMaxHullFaces];
    f32             offsets[kMaxHullFaces];
    const HullFace* faces{nullptr};
    const u8*       faceVertices{nullptr};
    const HullEdge* edges{nullptr};
    u32             vertexCount{0};
    u32             faceCount{0};
    u32             edgeCount{0};
    math::Vec3      centre{};
};

void placeBox(Polytope& out, const math::Vec3& position, const math::Quat& rotation, const math::Vec3& halfExtents) noexcept;
void placeHull(Polytope& out, const ConvexHull& hull, const math::Vec3& position, const math::Quat& rotation) noexcept;
// A box or hull collider at a pose. False for any other type and for a hull
// whose shape no longer exists.
[[nodiscard]] bool place(Polytope& out, const Collider& collider, const math::Vec3& position, const math::Quat& rotation) noexcept;

// Closest points between segment [a, b] (a == b: a point) and the polyhedron.
// distance is 0 and normalValid false when they intersect.
[[nodiscard]] SpatialQuery::ClosestPoints closestSegment(const Polytope& p, const math::Vec3& a, const math::Vec3& b) noexcept;

// The segment crosses the polyhedron (closestSegment gave distance 0): the
// direction, out of the polyhedron, along which it leaves soonest among the
// faces and the axes across the segment and an edge, and how far that is. A
// face is preferred to an edge that is less than 2 mm better.
void penetrationOfSegment(const Polytope& p, const math::Vec3& a, const math::Vec3& b, math::Vec3& normal, f32& depth) noexcept;

// Do the two overlap (touching does not count)?
[[nodiscard]] bool overlap(const Polytope& a, const Polytope& b) noexcept;

// Ray against the polyhedron. A ray that starts inside hits at 0.
[[nodiscard]] bool raycast(const Polytope& p, const math::Vec3& origin, const math::Vec3& direction, f32 maxDistance,
                           f32& outDistance, math::Vec3& outNormal) noexcept;

// Contact of two polyhedra; the normal points from a to b. Only normal and
// points of the manifold are written. False when they do not overlap.
[[nodiscard]] bool collide(const Polytope& a, const Polytope& b, ContactManifold& out) noexcept;

// Contact of a capsule (segment [a, b] and a radius; a == b for a sphere)
// with a polyhedron; the normal points from the capsule to the polyhedron.
// A capsule lying on a face gets two points.
[[nodiscard]] bool collideCapsule(const math::Vec3& a, const math::Vec3& b, f32 radius, const Polytope& p,
                                  ContactManifold& out) noexcept;

// How far apart two convex colliders are at the given poses (v0.6.6, for
// continuous collision). distance > 0: apart by at least that much along
// `normal` (unit, from a towards b); exact unless both are polyhedra, where
// it is the widest gap along a separating axis (never more than the true
// distance). distance <= 0: touching or overlapping. `point` is on or near
// b's surface where the two are closest. False for a compound and for a
// shape that no longer exists.
struct Separation {
    f32        distance{0.0f};
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    math::Vec3 point{};
};
[[nodiscard]] bool separation(const Collider& a, const math::Vec3& positionA, const math::Quat& rotationA,
                              const Collider& b, const math::Vec3& positionB, const math::Quat& rotationB,
                              Separation& out) noexcept;

// Closest points of two segments (Ericson 5.1.9).
void closestSegmentSegment(const math::Vec3& p1, const math::Vec3& q1, const math::Vec3& p2, const math::Vec3& q2,
                           math::Vec3& outC1, math::Vec3& outC2) noexcept;

} // namespace agi::convex
