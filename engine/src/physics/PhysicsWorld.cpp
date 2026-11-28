#include "agi/physics/PhysicsWorld.hpp"
#include "agi/core/Profiler.hpp"
#include "agi/math/Math.hpp"
#include "agi/physics/Narrowphase.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace agi {

namespace {

constexpr f32 kSleepLinearThresholdSq  = 0.045f * 0.045f;
constexpr f32 kSleepAngularThresholdSq = 0.065f * 0.065f;
constexpr f32 kTimeToSleep             = 0.60f;
constexpr f32 kWarmStartFactor         = 0.85f;
constexpr f32 kCacheMatchDistSq        = 0.045f * 0.045f;

[[nodiscard]] f32 computeEffectiveInvMass(
    const RigidBody& a,
    const RigidBody& b,
    const math::Vec3& rA,
    const math::Vec3& rB,
    const math::Vec3& dir) noexcept {

    const math::Vec3 rnA = math::Vec3::cross(rA, dir);
    const math::Vec3 rnB = math::Vec3::cross(rB, dir);

    const f32 angA = a.hasFiniteMass() ? math::Vec3::dot(rnA, a.worldInvInertia * rnA) : 0.0f;
    const f32 angB = b.hasFiniteMass() ? math::Vec3::dot(rnB, b.worldInvInertia * rnB) : 0.0f;

    return a.invMass + b.invMass + angA + angB;
}

void integrateRotation(math::Quat& q, const math::Vec3& omega, f32 dt) noexcept {
    if (omega.lengthSquared() <= 1.0e-12f) {
        return;
    }
    const math::Quat wQ{omega.x, omega.y, omega.z, 0.0f};
    const math::Quat dq = wQ * q;
    q = math::Quat{
        q.x + 0.5f * dt * dq.x,
        q.y + 0.5f * dt * dq.y,
        q.z + 0.5f * dt * dq.z,
        q.w + 0.5f * dt * dq.w
    }.normalized();
}

} // namespace

PhysicsWorld::PhysicsWorld(PhysicsConfig config)
    : m_config(config) {}

void PhysicsWorld::clear() {
    m_bodies.clear();
    m_broadphasePairs.clear();
    m_manifolds.clear();
    m_manifoldCache.clear();
    m_nextBodyId      = 1;
    m_timeAccumulator = 0.0f;
}

RigidBody& PhysicsWorld::createBody(
    BodyType type,
    const Collider& collider,
    const PhysicsMaterial& material,
    const math::Vec3& position,
    const math::Quat& rotation,
    EntityId linkedEntityId) {

    RigidBody body{};
    body.id             = m_nextBodyId++;
    body.linkedEntityId = linkedEntityId;
    body.type           = type;
    body.collider       = collider;
    body.material       = material;
    body.position       = position;
    body.rotation       = rotation.normalized();
    body.recalculateMassProperties();

    m_bodies.push_back(std::move(body));
    return m_bodies.back();
}

RigidBody* PhysicsWorld::findBody(BodyId id) noexcept {
    for (auto& b : m_bodies) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

const RigidBody* PhysicsWorld::findBody(BodyId id) const noexcept {
    for (const auto& b : m_bodies) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

void PhysicsWorld::removeBody(BodyId id) {
    std::erase_if(m_bodies, [id](const RigidBody& b) { return b.id == id; });
}

u32 PhysicsWorld::step(f32 frameDeltaTime) {
    if (!std::isfinite(frameDeltaTime) || frameDeltaTime <= 0.0f ||
        !std::isfinite(m_config.fixedDeltaTime) || m_config.fixedDeltaTime <= 0.0f ||
        m_config.maxSubStepsPerFrame == 0) {
        return 0;
    }
    const f32 clampedDt = std::clamp(frameDeltaTime, 0.0f, 0.1f);
    m_timeAccumulator += clampedDt;

    u32 stepsExecuted = 0;
    while (m_timeAccumulator >= m_config.fixedDeltaTime && stepsExecuted < m_config.maxSubStepsPerFrame) {
        stepFixed(m_config.fixedDeltaTime);
        m_timeAccumulator -= m_config.fixedDeltaTime;
        ++stepsExecuted;
    }

    // Prevent spiral of death if clamped
    if (stepsExecuted == m_config.maxSubStepsPerFrame && m_timeAccumulator > m_config.fixedDeltaTime) {
        m_timeAccumulator = 0.0f;
    }

    return stepsExecuted;
}

void PhysicsWorld::stepFixed(f32 dt) {
    if (!std::isfinite(dt) || dt <= 0.0f || m_bodies.empty()) {
        return;
    }

    // Automatic Continuous Collision Detection (CCD) adaptive substepping:
    // Targets 45% of the smallest half-extent/radius, subject to a 16-step cap
    // and 0.05m floor. This is discrete substepping, not a no-tunnelling guarantee.
    u32 ccdSubSteps = 1;
    for (const RigidBody& body : m_bodies) {
        if (body.type != BodyType::Dynamic || body.isSleeping || !body.enableCcd) {
            continue;
        }
        const f32 speed     = body.linearVelocity.length();
        const f32 stepDist  = speed * dt;
        const f32 safeLimit = std::max(0.45f * body.collider.minCharacteristicRadius(), 0.05f);
        if (stepDist > safeLimit) {
            // Clamp BEFORE converting: a finite velocity can overflow length()
            // or produce a required count outside the range of u32.
            const f32 needed = std::min(std::ceil(stepDist / safeLimit), 16.0f);
            ccdSubSteps = std::max(ccdSubSteps, static_cast<u32>(needed));
        }
    }

    const f32 subDt = dt / static_cast<f32>(ccdSubSteps);
    for (u32 s = 0; s < ccdSubSteps; ++s) {
        stepSingleInternal(subDt);
    }
    // Force/torque apply throughout this fixed step, including every CCD substep.
    for (RigidBody& body : m_bodies) {
        body.forceAccumulator  = math::Vec3::zero();
        body.torqueAccumulator = math::Vec3::zero();
    }
}

void PhysicsWorld::stepSingleInternal(f32 dt) {
    // 1. Integrate external forces & gravity into velocities
    for (RigidBody& body : m_bodies) {
        body.updateWorldInertia();

        if (body.type == BodyType::Dynamic && !body.isSleeping) {
            const math::Vec3 linearAccel =
                m_config.gravity * body.gravityScale + body.forceAccumulator * body.invMass;
            body.linearVelocity += linearAccel * dt;

            if (!body.lockRotation) {
                body.angularVelocity += (body.worldInvInertia * body.torqueAccumulator) * dt;
            }

            // Unconditionally stable implicit drag
            body.linearVelocity  *= 1.0f / (1.0f + body.material.linearDamping * dt);
            body.angularVelocity *= 1.0f / (1.0f + body.material.angularDamping * dt);
        }

    }

    // 2. Broadphase + Narrowphase collision detection
    detectCollisions();

    // 3 & 4. Precompute constraint effective masses, warm-starting & iterative velocity solver
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSolver);

        preStepConstraints(dt);

        for (u32 iter = 0; iter < m_config.velocityIterations; ++iter) {
            solveVelocityConstraints();
        }

        // Update impulse cache for next frame's warm-starting
        m_manifoldCache.clear();
        for (const ContactManifold& m : m_manifolds) {
            CachedManifold cached{};
            cached.pointCount = m.pointCount;
            for (u32 i = 0; i < m.pointCount; ++i) {
                cached.points[i].position        = m.points[i].position;
                cached.points[i].normalImpulse   = m.points[i].normalImpulse;
                cached.points[i].tangentImpulse1 = m.points[i].tangentImpulse1;
                cached.points[i].tangentImpulse2 = m.points[i].tangentImpulse2;
            }
            m_manifoldCache[makePairKey(m.bodyA, m.bodyB)] = cached;
        }
    }

    // 5. Integrate velocities into positions & orientations (record local surface anchors first for NGS)
    struct LocalSurfaceAnchor {
        std::array<math::Vec3, ContactManifold::kMaxPoints> localSurfA{};
        std::array<math::Vec3, ContactManifold::kMaxPoints> localSurfB{};
    };
    std::vector<LocalSurfaceAnchor> anchors(m_manifolds.size());

    for (usize mIdx = 0; mIdx < m_manifolds.size(); ++mIdx) {
        const ContactManifold& m = m_manifolds[mIdx];
        const RigidBody& a       = m_bodies[m.indexA];
        const RigidBody& b       = m_bodies[m.indexB];
        const math::Mat3 invRotA = math::Mat3::fromQuat(a.rotation).transpose();
        const math::Mat3 invRotB = math::Mat3::fromQuat(b.rotation).transpose();

        for (u32 p = 0; p < m.pointCount; ++p) {
            const ContactPoint& cp    = m.points[p];
            const math::Vec3 worldSA  = cp.position + m.normal * (0.5f * cp.penetration);
            const math::Vec3 worldSB  = cp.position - m.normal * (0.5f * cp.penetration);
            anchors[mIdx].localSurfA[p] = invRotA * (worldSA - a.position);
            anchors[mIdx].localSurfB[p] = invRotB * (worldSB - b.position);
        }
    }

    for (RigidBody& body : m_bodies) {
        if (body.type == BodyType::Static || body.isSleeping) {
            continue;
        }
        body.position += body.linearVelocity * dt;
        if (!body.lockRotation) {
            integrateRotation(body.rotation, body.angularVelocity, dt);
        }
        body.updateWorldInertia();
    }

    // 6. Non-Linear Gauss-Seidel (NGS) Split-Impulse Position Correction
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSolver);

        for (u32 iter = 0; iter < m_config.positionIterations; ++iter) {
            for (usize mIdx = 0; mIdx < m_manifolds.size(); ++mIdx) {
                const ContactManifold& m = m_manifolds[mIdx];
                RigidBody& a             = m_bodies[m.indexA];
                RigidBody& b             = m_bodies[m.indexB];
                if (a.isSleeping && b.isSleeping) {
                    continue;
                }

                const math::Mat3 rotA = math::Mat3::fromQuat(a.rotation);
                const math::Mat3 rotB = math::Mat3::fromQuat(b.rotation);

                for (u32 p = 0; p < m.pointCount; ++p) {
                    const math::Vec3 rA      = rotA * anchors[mIdx].localSurfA[p];
                    const math::Vec3 rB      = rotB * anchors[mIdx].localSurfB[p];
                    const math::Vec3 surfA   = a.position + rA;
                    const math::Vec3 surfB   = b.position + rB;
                    const f32 livePen        = math::Vec3::dot(surfA - surfB, m.normal);

                    if (livePen <= m_config.penetrationSlop) {
                        continue;
                    }

                    const f32 invEffMass = computeEffectiveInvMass(a, b, rA, rB, m.normal);
                    if (invEffMass <= 1.0e-8f) {
                        continue;
                    }

                    const f32 correction = std::min(
                        m_config.positionCorrectionBeta * (livePen - m_config.penetrationSlop),
                        0.20f
                    );
                    const math::Vec3 pseudoImpulse = m.normal * (correction / invEffMass);

                    if (a.hasFiniteMass() && !a.isSleeping) {
                        a.position -= pseudoImpulse * a.invMass;
                        if (!a.lockRotation) {
                            const math::Vec3 dThetaA = -(a.worldInvInertia * math::Vec3::cross(rA, pseudoImpulse));
                            integrateRotation(a.rotation, dThetaA, 1.0f);
                            a.updateWorldInertia();
                        }
                    }
                    if (b.hasFiniteMass() && !b.isSleeping) {
                        b.position += pseudoImpulse * b.invMass;
                        if (!b.lockRotation) {
                            const math::Vec3 dThetaB = b.worldInvInertia * math::Vec3::cross(rB, pseudoImpulse);
                            integrateRotation(b.rotation, dThetaB, 1.0f);
                            b.updateWorldInertia();
                        }
                    }
                }
            }
        }
    }

    // 7. Sleep evaluation for settled bodies
    if (m_config.enableSleeping) {
        for (RigidBody& body : m_bodies) {
            if (body.type != BodyType::Dynamic || !body.canSleep || body.isSleeping) {
                continue;
            }
            const f32 linSq = body.linearVelocity.lengthSquared();
            const f32 angSq = body.angularVelocity.lengthSquared();
            if (linSq < kSleepLinearThresholdSq && angSq < kSleepAngularThresholdSq) {
                body.sleepTimer += dt;
                if (body.sleepTimer >= kTimeToSleep) {
                    body.isSleeping      = true;
                    body.linearVelocity  = math::Vec3::zero();
                    body.angularVelocity = math::Vec3::zero();
                }
            } else {
                body.sleepTimer = 0.0f;
            }
        }
    }
}

void PhysicsWorld::computeBroadphasePairs(std::vector<BroadphasePair>& outPairs) const {
    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsBroadphase);

    outPairs.clear();
    const usize count = m_bodies.size();
    if (count < 2) {
        return;
    }

    std::vector<AABB> worldBounds(count);
    for (usize i = 0; i < count; ++i) {
        worldBounds[i] = m_bodies[i].collider.computeWorldAABB(
            m_bodies[i].position, m_bodies[i].rotation);
    }

    for (usize i = 0; i < count; ++i) {
        for (usize j = i + 1; j < count; ++j) {
            const RigidBody& a = m_bodies[i];
            const RigidBody& b = m_bodies[j];

            if (!a.hasFiniteMass() && !b.hasFiniteMass()) {
                continue;
            }
            if (!worldBounds[i].overlaps(worldBounds[j])) {
                continue;
            }
            outPairs.push_back(BroadphasePair{static_cast<u32>(i), static_cast<u32>(j)});
        }
    }
}

void PhysicsWorld::detectCollisions() {
    m_manifolds.clear();
    computeBroadphasePairs(m_broadphasePairs);
    if (m_broadphasePairs.empty()) {
        return;
    }

    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsNarrowphase);

    for (const BroadphasePair& pair : m_broadphasePairs) {
        RigidBody& a = m_bodies[pair.indexA];
        RigidBody& b = m_bodies[pair.indexB];

        if (a.isSleeping && b.isSleeping) {
            continue;
        }

        ContactManifold manifold{};
        if (!Narrowphase::collide(a, b, manifold)) {
            continue;
        }

        manifold.indexA = pair.indexA;
        manifold.indexB = pair.indexB;

        // Wake sleeping body when struck by a moving body
        if (a.isSleeping && !b.isSleeping) {
            if (b.linearVelocity.lengthSquared() > 0.02f || b.angularVelocity.lengthSquared() > 0.02f) {
                a.wakeUp();
            }
        } else if (b.isSleeping && !a.isSleeping) {
            if (a.linearVelocity.lengthSquared() > 0.02f || a.angularVelocity.lengthSquared() > 0.02f) {
                b.wakeUp();
            }
        }

        // Match cached impulses for Warm-Starting
        if (m_config.enableWarmStarting) {
            const auto cacheIt = m_manifoldCache.find(makePairKey(a.id, b.id));
            if (cacheIt != m_manifoldCache.end()) {
                const CachedManifold& cached = cacheIt->second;
                for (u32 p = 0; p < manifold.pointCount; ++p) {
                    ContactPoint& cp = manifold.points[p];
                    for (u32 c = 0; c < cached.pointCount; ++c) {
                        if ((cp.position - cached.points[c].position).lengthSquared() < kCacheMatchDistSq) {
                            cp.normalImpulse   = cached.points[c].normalImpulse * kWarmStartFactor;
                            cp.tangentImpulse1 = cached.points[c].tangentImpulse1 * kWarmStartFactor;
                            cp.tangentImpulse2 = cached.points[c].tangentImpulse2 * kWarmStartFactor;
                            break;
                        }
                    }
                }
            }
        }

        m_manifolds.push_back(manifold);
    }
}

void PhysicsWorld::preStepConstraints(f32 dt) {
    for (ContactManifold& m : m_manifolds) {
        RigidBody& a = m_bodies[m.indexA];
        RigidBody& b = m_bodies[m.indexB];

        // Gravity normal delta added during Phase 1 (removed from bounce velocity to preserve exact energy)
        const f32 gravScaleDiff = (b.hasFiniteMass() ? b.gravityScale : 0.0f) -
                                  (a.hasFiniteMass() ? a.gravityScale : 0.0f);
        const f32 gravityAlongN = math::Vec3::dot(m_config.gravity * (gravScaleDiff * dt), m.normal);

        for (u32 i = 0; i < m.pointCount; ++i) {
            ContactPoint& cp = m.points[i];
            cp.rA            = cp.position - a.position;
            cp.rB            = cp.position - b.position;

            const f32 invKn  = computeEffectiveInvMass(a, b, cp.rA, cp.rB, m.normal);
            const f32 invKt1 = computeEffectiveInvMass(a, b, cp.rA, cp.rB, m.tangent1);
            const f32 invKt2 = computeEffectiveInvMass(a, b, cp.rA, cp.rB, m.tangent2);

            cp.normalMass   = (invKn  > 1.0e-8f) ? (1.0f / invKn)  : 0.0f;
            cp.tangentMass1 = (invKt1 > 1.0e-8f) ? (1.0f / invKt1) : 0.0f;
            cp.tangentMass2 = (invKt2 > 1.0e-8f) ? (1.0f / invKt2) : 0.0f;

            // Compute impact velocity BEFORE warm-start impulses are applied
            const math::Vec3 vRel = b.velocityAtPoint(cp.position) - a.velocityAtPoint(cp.position);
            const f32 vRelN       = math::Vec3::dot(vRel, m.normal);

            if (vRelN < -m_config.restitutionVelocityThreshold) {
                const f32 impactVelWithoutStepGravity = std::min(vRelN - gravityAlongN, 0.0f);
                cp.velocityBias = m.materialProps.restitution * impactVelWithoutStepGravity;
                // Elastic impact frame: solve fresh bounce impulse rather than warm-starting resting load
                cp.normalImpulse   = 0.0f;
                cp.tangentImpulse1 = 0.0f;
                cp.tangentImpulse2 = 0.0f;
            } else {
                cp.velocityBias = 0.0f;
                if (vRelN > 0.05f) {
                    // Separating contact: clear stale cached impulses
                    cp.normalImpulse   = 0.0f;
                    cp.tangentImpulse1 = 0.0f;
                    cp.tangentImpulse2 = 0.0f;
                }
            }
        }

        // Apply Warm-Start cached impulses
        if (m_config.enableWarmStarting) {
            for (u32 i = 0; i < m.pointCount; ++i) {
                const ContactPoint& cp = m.points[i];
                const math::Vec3 warmImpulse =
                    m.normal * cp.normalImpulse +
                    m.tangent1 * cp.tangentImpulse1 +
                    m.tangent2 * cp.tangentImpulse2;

                if (a.hasFiniteMass() && !a.isSleeping) {
                    a.linearVelocity -= warmImpulse * a.invMass;
                    if (!a.lockRotation) {
                        a.angularVelocity -= a.worldInvInertia * math::Vec3::cross(cp.rA, warmImpulse);
                    }
                }
                if (b.hasFiniteMass() && !b.isSleeping) {
                    b.linearVelocity += warmImpulse * b.invMass;
                    if (!b.lockRotation) {
                        b.angularVelocity += b.worldInvInertia * math::Vec3::cross(cp.rB, warmImpulse);
                    }
                }
            }
        }
    }
}

void PhysicsWorld::solveVelocityConstraints() {
    for (ContactManifold& m : m_manifolds) {
        RigidBody& a = m_bodies[m.indexA];
        RigidBody& b = m_bodies[m.indexB];
        if (a.isSleeping && b.isSleeping) {
            continue;
        }

        // 1. Solve Normal Non-Penetration + Restitution Constraints
        for (u32 i = 0; i < m.pointCount; ++i) {
            ContactPoint& cp = m.points[i];

            const math::Vec3 vRel =
                (b.linearVelocity + math::Vec3::cross(b.angularVelocity, cp.rB)) -
                (a.linearVelocity + math::Vec3::cross(a.angularVelocity, cp.rA));

            const f32 vn    = math::Vec3::dot(vRel, m.normal);
            const f32 dJn   = -cp.normalMass * (vn + cp.velocityBias);
            const f32 oldJn = cp.normalImpulse;
            cp.normalImpulse = std::max(oldJn + dJn, 0.0f);
            const f32 applyJn = cp.normalImpulse - oldJn;

            const math::Vec3 impulse = m.normal * applyJn;
            if (a.hasFiniteMass() && !a.isSleeping) {
                a.linearVelocity -= impulse * a.invMass;
                if (!a.lockRotation) {
                    a.angularVelocity -= a.worldInvInertia * math::Vec3::cross(cp.rA, impulse);
                }
            }
            if (b.hasFiniteMass() && !b.isSleeping) {
                b.linearVelocity += impulse * b.invMass;
                if (!b.lockRotation) {
                    b.angularVelocity += b.worldInvInertia * math::Vec3::cross(cp.rB, impulse);
                }
            }
        }

        // 2. Solve 2D Radial Coulomb Friction Constraints (Static -> Dynamic Cone)
        for (u32 i = 0; i < m.pointCount; ++i) {
            ContactPoint& cp = m.points[i];

            const math::Vec3 vRel =
                (b.linearVelocity + math::Vec3::cross(b.angularVelocity, cp.rB)) -
                (a.linearVelocity + math::Vec3::cross(a.angularVelocity, cp.rA));

            const f32 vt1  = math::Vec3::dot(vRel, m.tangent1);
            const f32 vt2  = math::Vec3::dot(vRel, m.tangent2);
            const f32 dJt1 = -cp.tangentMass1 * vt1;
            const f32 dJt2 = -cp.tangentMass2 * vt2;

            f32 newJt1 = cp.tangentImpulse1 + dJt1;
            f32 newJt2 = cp.tangentImpulse2 + dJt2;

            const f32 mag        = std::sqrt(newJt1 * newJt1 + newJt2 * newJt2);
            const f32 maxStatic  = m.materialProps.staticFriction * cp.normalImpulse;
            const f32 maxDynamic = m.materialProps.dynamicFriction * cp.normalImpulse;

            if (mag > maxStatic && mag > 1.0e-8f) {
                const f32 scale = maxDynamic / mag;
                newJt1 *= scale;
                newJt2 *= scale;
            }

            const f32 applyJt1 = newJt1 - cp.tangentImpulse1;
            const f32 applyJt2 = newJt2 - cp.tangentImpulse2;
            cp.tangentImpulse1 = newJt1;
            cp.tangentImpulse2 = newJt2;

            const math::Vec3 frictionImpulse = m.tangent1 * applyJt1 + m.tangent2 * applyJt2;
            if (a.hasFiniteMass() && !a.isSleeping) {
                a.linearVelocity -= frictionImpulse * a.invMass;
                if (!a.lockRotation) {
                    a.angularVelocity -= a.worldInvInertia * math::Vec3::cross(cp.rA, frictionImpulse);
                }
            }
            if (b.hasFiniteMass() && !b.isSleeping) {
                b.linearVelocity += frictionImpulse * b.invMass;
                if (!b.lockRotation) {
                    b.angularVelocity += b.worldInvInertia * math::Vec3::cross(cp.rB, frictionImpulse);
                }
            }

            // 3. Rolling Resistance Torque for Spherical Colliders (Rubber > Wood > Metal > Ice)
            auto applySphereRollingResistance = [&](RigidBody& sphere) {
                if (!sphere.hasFiniteMass() || sphere.isSleeping || sphere.lockRotation ||
                    sphere.collider.type != ColliderType::Sphere) {
                    return;
                }
                const f32 wLen = sphere.angularVelocity.length();
                if (wLen <= 1.0e-5f) {
                    return;
                }
                // Rolling resistance coefficient proportional to surface deformation / dynamic friction
                const f32 rollCoeff        = 0.035f * m.materialProps.dynamicFriction * sphere.collider.radius;
                const f32 maxRollTorqueImp = rollCoeff * cp.normalImpulse;
                const math::Vec3 dw        = sphere.worldInvInertia * (sphere.angularVelocity / wLen * maxRollTorqueImp);
                if (dw.length() >= wLen) {
                    sphere.angularVelocity = math::Vec3::zero();
                } else {
                    sphere.angularVelocity -= dw;
                }
            };

            applySphereRollingResistance(a);
            applySphereRollingResistance(b);
        }
    }
}

void PhysicsWorld::syncToScene(Scene& scene) const {
    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSync);

    for (const RigidBody& body : m_bodies) {
        if (body.linkedEntityId == 0) {
            continue;
        }
        if (Entity* entity = scene.findEntity(body.linkedEntityId)) {
            entity->transform.position = body.position;
            entity->transform.rotation = body.rotation;
        }
    }
}

bool PhysicsWorld::isGrounded(BodyId id, f32 minUpDot) const noexcept {
    for (const ContactManifold& m : m_manifolds) {
        if (m.pointCount == 0) continue;
        if (m.bodyB == id) {
            // Normal points A -> B, so upward support on B means normal.y >= minUpDot
            if (m.normal.y >= minUpDot) {
                return true;
            }
        } else if (m.bodyA == id) {
            // Normal points A -> B, so upward support on A means (-normal).y >= minUpDot
            if (-m.normal.y >= minUpDot) {
                return true;
            }
        }
    }
    return false;
}

RaycastHit PhysicsWorld::raycast(
    const math::Vec3& origin,
    const math::Vec3& direction,
    f32 maxDistance,
    BodyId ignoreBodyId) const noexcept {

    const math::Vec3 dirNorm = direction.normalized();
    if (dirNorm.lengthSquared() < 1.0e-6f) {
        return {};
    }

    RaycastHit closest{};
    closest.distance = maxDistance;

    for (const RigidBody& body : m_bodies) {
        if (body.id == ignoreBodyId) {
            continue;
        }
        RaycastHit candidate{};
        if (Narrowphase::raycastBody(body, origin, dirNorm, closest.distance, candidate)) {
            if (candidate.hit && candidate.distance <= closest.distance) {
                closest = candidate;
            }
        }
    }

    return closest;
}

} // namespace agi
