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

// Exact analytical ray intersection against Sphere or Oriented Box (OBB).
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
