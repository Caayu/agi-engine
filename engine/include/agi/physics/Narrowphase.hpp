#pragma once

#include "agi/physics/Contact.hpp"
#include "agi/physics/RigidBody.hpp"

namespace agi::Narrowphase {

// Computes an exact contact manifold between bodyA and bodyB (normal points A -> B).
// Returns true if the colliders intersect.
[[nodiscard]] bool collide(
    const RigidBody& bodyA,
    const RigidBody& bodyB,
    ContactManifold& outManifold) noexcept;

// Exact analytical ray intersection against Sphere or Oriented Box (OBB).
[[nodiscard]] bool raycastBody(
    const RigidBody& body,
    const math::Vec3& rayOrigin,
    const math::Vec3& rayDirNormalized,
    f32 maxDistance,
    RaycastHit& outHit) noexcept;

} // namespace agi::Narrowphase
