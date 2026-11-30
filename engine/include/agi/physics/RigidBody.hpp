#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat3.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/physics/CollisionFilter.hpp"
#include "agi/physics/PhysicsMaterial.hpp"
#include "agi/core/SlotMap.hpp"
#include "agi/scene/Entity.hpp"
#include <type_traits>

namespace agi {

struct BodyTag;
// Generational runtime identity of a PhysicsWorld body (ADR 0003).
using BodyHandle = Handle<BodyTag>;

enum class BodyType : u8 {
    Static    = 0,
    Kinematic = 1,
    Dynamic   = 2
};

// Pose written from outside PhysicsWorld must go through PhysicsWorld::teleportBody
// or a fresh PhysicsWorld::getBodyMut() acquisition, so the change reaches the
// Scene (see PhysicsWorld sync contract and ADR 0004).
struct RigidBody {
    EntityHandle    linkedEntity{};    // null if not linked to a Scene Entity
    BodyType        type{BodyType::Dynamic};
    Collider        collider{};
    PhysicsMaterial material{};
    CollisionFilter filter{};          // v0.4: pair and query filtering

    // Pose
    math::Vec3 position{0.0f, 0.0f, 0.0f};
    math::Quat rotation{math::Quat::identity()};

    // 6-DOF velocities & force accumulators
    math::Vec3 linearVelocity{0.0f, 0.0f, 0.0f};
    math::Vec3 angularVelocity{0.0f, 0.0f, 0.0f};
    math::Vec3 forceAccumulator{0.0f, 0.0f, 0.0f};
    math::Vec3 torqueAccumulator{0.0f, 0.0f, 0.0f};

    // Mass & 3D Inertia Tensor
    f32        mass{1.0f};
    f32        invMass{1.0f};
    math::Vec3 localInvInertia{1.0f, 1.0f, 1.0f};
    math::Mat3 worldInvInertia{math::Mat3::zero()};

    // Simulation flags
    f32  gravityScale{1.0f};
    // v0.6: local gravity. While hasGravityOverride is set, gravityOverride
    // (m/s^2) stands for PhysicsConfig::gravity on this body; gravityScale
    // still multiplies it. Written like gravityScale, through a fresh
    // PhysicsWorld::getBodyMut(): that is what wakes a sleeping body whose
    // gravity changed. Arcana gravity fields own it for the bodies inside them.
    bool       hasGravityOverride{false};
    // v0.6.1: contacts of this body that close faster than
    // PhysicsConfig::impactSpeedThreshold are listed in PhysicsWorld::impacts().
    // Reading only: it changes nothing in how the body is simulated. (Kept
    // here, in what was padding, so the body is the size it was.)
    bool       reportImpacts{false};
    // v0.6.6: the bodies this one starts and stops touching are listed in
    // PhysicsWorld::contactEvents(), and the ones it touches now in
    // contactPairs(). Reading only, like reportImpacts (and in what was its
    // neighbouring padding byte).
    bool       reportContacts{false};
    // v0.6.6: continuous collision by sweeping this body alone. While set
    // (and enableCcd), a step in which the body would move or turn further
    // than is safe casts it along its path against everything it may
    // collide with and stops it at the first thing it would have passed
    // through, with the impulse of that impact; the world takes no CCD
    // substeps on its account. For what is small and fast or long and
    // turning: projectiles, thrown objects, what telekinesis flings.
    // Without it a body uses the substeps (PhysicsWorld::stepFixed).
    bool       sweptCcd{false};
    math::Vec3 gravityOverride{0.0f, 0.0f, 0.0f};
    bool lockRotation{false};
    bool enableCcd{true};
    bool canSleep{true};
    bool isSleeping{false};
    f32  sleepTimer{0.0f};

    void recalculateMassProperties() noexcept;
    void updateWorldInertia() noexcept;

    void wakeUp() noexcept {
        if (type == BodyType::Dynamic) {
            isSleeping = false;
            sleepTimer = 0.0f;
        }
    }

    void applyForce(const math::Vec3& force) noexcept {
        if (type != BodyType::Dynamic) return;
        wakeUp();
        forceAccumulator += force;
    }

    void applyForceAtPoint(const math::Vec3& force, const math::Vec3& worldPoint) noexcept {
        if (type != BodyType::Dynamic) return;
        wakeUp();
        forceAccumulator  += force;
        torqueAccumulator += math::Vec3::cross(worldPoint - position, force);
    }

    // Torque about the centre of mass (N*m), consumed like a force by the
    // next fixed step. Ignored while lockRotation is set.
    void applyTorque(const math::Vec3& torque) noexcept {
        if (type != BodyType::Dynamic || lockRotation) return;
        wakeUp();
        torqueAccumulator += torque;
    }

    // Gravity this body is under for a world gravity of `worldGravity`.
    [[nodiscard]] math::Vec3 effectiveGravity(const math::Vec3& worldGravity) const noexcept {
        return (hasGravityOverride ? gravityOverride : worldGravity) * gravityScale;
    }

    void applyImpulse(const math::Vec3& impulse) noexcept {
        if (type != BodyType::Dynamic || invMass <= 0.0f) return;
        wakeUp();
        linearVelocity += impulse * invMass;
    }

    void applyImpulseAtPoint(const math::Vec3& impulse, const math::Vec3& worldPoint) noexcept {
        if (type != BodyType::Dynamic || invMass <= 0.0f) return;
        wakeUp();
        linearVelocity += impulse * invMass;
        if (!lockRotation) {
            angularVelocity += worldInvInertia * math::Vec3::cross(worldPoint - position, impulse);
        }
    }

    [[nodiscard]] math::Vec3 velocityAtPoint(const math::Vec3& worldPoint) const noexcept {
        return linearVelocity + math::Vec3::cross(angularVelocity, worldPoint - position);
    }

    [[nodiscard]] bool hasFiniteMass() const noexcept {
        return (type == BodyType::Dynamic) && (invMass > 0.0f);
    }
};
// A body is copied inside the step (the swept collision poses two per touch,
// a compound collider one per pair of children, in noexcept functions): the
// copy must be bytes, never an allocation. A member that owns memory (a
// std::string, a std::vector) breaks this line, on purpose.
static_assert(std::is_trivially_copyable_v<RigidBody>, "a RigidBody is copied in the step: it must not own memory");

} // namespace agi
