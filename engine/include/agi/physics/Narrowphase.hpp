#pragma once

#include "agi/physics/Contact.hpp"
#include "agi/physics/RigidBody.hpp"

namespace agi::Narrowphase {

// Computes an exact contact manifold between bodyA and bodyB (normal points A -> B).
// Identity fields (bodyA/bodyB/indexA/indexB) are left for the caller to fill.
// Returns true if the colliders intersect.
[[nodiscard]] bool collide(
    const RigidBody& bodyA,
    const RigidBody& bodyB,
    ContactManifold& outManifold) noexcept;
// The same with the world's gravity given (v0.6.6): the seam guard of a
// shallow box contact on static geometry prefers the face that supports the
// moving body against *its* gravity (RigidBody::effectiveGravity), whichever
// way that points. The overload above assumes the default world gravity (-Y).
[[nodiscard]] bool collide(
    const RigidBody& bodyA,
    const RigidBody& bodyB,
    const math::Vec3& worldGravity,
    ContactManifold& outManifold) noexcept;

// v0.6.6: every contact manifold of the pair. Two convex colliders (box,
// sphere, capsule, hull) give at most one, the one collide() gives. A
// Compound gives one for each pair of children that touch, told apart by
// ContactManifold::featureId. Writes at most `capacity` manifolds and returns
// how many; kMaxPairManifolds is enough for any pair but two compounds with
// many children in contact at once (the deepest are not preferred: the first
// found are kept).
inline constexpr u32 kMaxPairManifolds = 16;
[[nodiscard]] u32 collideAll(
    const RigidBody& bodyA,
    const RigidBody& bodyB,
    const math::Vec3& worldGravity,
    ContactManifold* outManifolds,
    u32 capacity) noexcept;

// Exact ray intersection against a body's collider (v0.6.6: any type).
// outHit.body is left null; PhysicsWorld::raycast fills it.
[[nodiscard]] bool raycastBody(
    const RigidBody& body,
    const math::Vec3& rayOrigin,
    const math::Vec3& rayDirNormalized,
    f32 maxDistance,
    RaycastHit& outHit) noexcept;

// Times the bounded clip scratch refused a vertex (proven unreachable; see
// Narrowphase.cpp). Process-wide, for tests and diagnostics.
[[nodiscard]] u64 clipCapacityOverflowCount() noexcept;

} // namespace agi::Narrowphase
