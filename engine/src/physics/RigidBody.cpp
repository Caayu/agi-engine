#include "agi/physics/RigidBody.hpp"
#include "agi/physics/CollisionShapes.hpp"
#include <algorithm>

namespace agi {

void RigidBody::recalculateMassProperties() noexcept {
    if (type != BodyType::Dynamic) {
        mass            = 0.0f;
        invMass         = 0.0f;
        localInvInertia = math::Vec3::zero();
        worldInvInertia = math::Mat3::zero();
        return;
    }

    const f32 volume  = std::max(collider.computeVolume(), 1.0e-5f);
    const f32 safeRho = std::max(material.density, 1.0f);
    mass              = safeRho * volume;
    invMass           = 1.0f / mass;

    if (lockRotation) {
        localInvInertia = math::Vec3::zero();
        worldInvInertia = math::Mat3::zero();
        return;
    }

    if (collider.type == ColliderType::Sphere) {
        const f32 r = std::max(collider.radius, 1.0e-3f);
        // Solid sphere inertia: I = (2/5) * m * r^2
        const f32 inertia    = 0.4f * mass * r * r;
        const f32 invInertia = (inertia > 1.0e-8f) ? (1.0f / inertia) : 0.0f;
        localInvInertia      = {invInertia, invInertia, invInertia};
    } else if (collider.type != ColliderType::Box) {
        // v0.6.6: capsule, hull, compound. Principal moments for a density of
        // 1, scaled by the density actually used (mass / volume, which is the
        // material's unless the volume was clamped above). For a hull or a
        // compound they are about the shape's principal axes, which
        // updateWorldInertia() turns into the world with the body.
        const math::Vec3 unit = CollisionShapes::unitInertia(collider) * (mass / volume);
        localInvInertia = {
            (unit.x > 1.0e-8f) ? (1.0f / unit.x) : 0.0f,
            (unit.y > 1.0e-8f) ? (1.0f / unit.y) : 0.0f,
            (unit.z > 1.0e-8f) ? (1.0f / unit.z) : 0.0f
        };
    } else {
        // Solid box inertia: I_x = (1/12) * m * (h^2 + d^2), etc.
        const f32 w  = 2.0f * collider.halfExtents.x;
        const f32 h  = 2.0f * collider.halfExtents.y;
        const f32 d  = 2.0f * collider.halfExtents.z;
        const f32 ix = (1.0f / 12.0f) * mass * (h * h + d * d);
        const f32 iy = (1.0f / 12.0f) * mass * (w * w + d * d);
        const f32 iz = (1.0f / 12.0f) * mass * (w * w + h * h);

        localInvInertia = {
            (ix > 1.0e-8f) ? (1.0f / ix) : 0.0f,
            (iy > 1.0e-8f) ? (1.0f / iy) : 0.0f,
            (iz > 1.0e-8f) ? (1.0f / iz) : 0.0f
        };
    }

    updateWorldInertia();
}

void RigidBody::updateWorldInertia() noexcept {
    if (type != BodyType::Dynamic || lockRotation) {
        worldInvInertia = math::Mat3::zero();
        return;
    }

    // A hull's or a compound's principal axes are not its own axes (v0.6.6).
    const math::Mat3 rotMat = collider.usesShape()
        ? math::Mat3::fromQuat(rotation * CollisionShapes::inertiaFrame(collider))
        : math::Mat3::fromQuat(rotation);
    const math::Mat3 invLocalDiag = math::Mat3::diagonal(localInvInertia);
    worldInvInertia = rotMat * invLocalDiag * rotMat.transpose();
}

} // namespace agi
