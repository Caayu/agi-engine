#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Contact.hpp"
#include "agi/physics/RigidBody.hpp"
#include "agi/scene/Scene.hpp"
#include <unordered_map>
#include <vector>

namespace agi {

struct PhysicsConfig {
    math::Vec3 gravity{0.0f, -9.81f, 0.0f};
    f32        fixedDeltaTime{1.0f / 120.0f};
    u32        maxSubStepsPerFrame{8};
    u32        velocityIterations{16};
    u32        positionIterations{5};
    f32        restitutionVelocityThreshold{1.0f}; // Below 1.0 m/s inelastic to prevent micro-bounce jitter
    f32        penetrationSlop{0.003f};
    f32        positionCorrectionBeta{0.35f};
    bool       enableWarmStarting{true};
    bool       enableSleeping{true};
};

struct BroadphasePair {
    u32 indexA{0};
    u32 indexB{0};
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(PhysicsConfig config = {});

    void clear();

    // References/pointers into bodies expire on vector growth or erasure.
    // Keep BodyId and reacquire after structural changes. Main thread only.
    RigidBody& createBody(
        BodyType type,
        const Collider& collider,
        const PhysicsMaterial& material,
        const math::Vec3& position,
        const math::Quat& rotation = math::Quat::identity(),
        EntityId linkedEntityId = 0
    );

    [[nodiscard]] RigidBody* findBody(BodyId id) noexcept;
    [[nodiscard]] const RigidBody* findBody(BodyId id) const noexcept;
    void removeBody(BodyId id);

    // Advances simulation using fixed-timestep accumulator (for variable-FPS game loops).
    // Forces are consumed by the next fixed step; continuous inputs must be
    // reapplied per fixed tick, not once per variable render frame.
    u32 step(f32 frameDeltaTime);

    // Executes one fixed step with bounded discrete CCD substeps. Non-finite
    // or non-positive dt is ignored. Reproducibility is limited to a fixed build.
    void stepFixed(f32 dt);

    // Evaluates AABB broadphase overlap candidate pairs (exposed for deterministic benchmarking)
    void computeBroadphasePairs(std::vector<BroadphasePair>& outPairs) const;

    // Copies simulated RigidBody poses into their linked Scene Entities
    void syncToScene(Scene& scene) const;

    // Checks active manifolds to determine if a body is resting on a walkable surface
    [[nodiscard]] bool isGrounded(BodyId id, f32 minUpDot = 0.60f) const noexcept;

    [[nodiscard]] RaycastHit raycast(
        const math::Vec3& origin,
        const math::Vec3& direction,
        f32 maxDistance = 200.0f,
        BodyId ignoreBodyId = 0) const noexcept;

    [[nodiscard]] PhysicsConfig& config() noexcept { return m_config; }
    [[nodiscard]] const PhysicsConfig& config() const noexcept { return m_config; }

    [[nodiscard]] std::vector<RigidBody>& bodies() noexcept { return m_bodies; }
    [[nodiscard]] const std::vector<RigidBody>& bodies() const noexcept { return m_bodies; }

    [[nodiscard]] const std::vector<ContactManifold>& activeManifolds() const noexcept { return m_manifolds; }

private:
    struct CachedContactPoint {
        math::Vec3 position{};
        f32        normalImpulse{0.0f};
        f32        tangentImpulse1{0.0f};
        f32        tangentImpulse2{0.0f};
    };

    struct CachedManifold {
        std::array<CachedContactPoint, ContactManifold::kMaxPoints> points{};
        u32 pointCount{0};
    };

    void stepSingleInternal(f32 dt);
    void detectCollisions();
    void preStepConstraints(f32 dt);
    void solveVelocityConstraints();

    [[nodiscard]] static u64 makePairKey(BodyId a, BodyId b) noexcept {
        const u64 lo = (a < b) ? a : b;
        const u64 hi = (a < b) ? b : a;
        return (hi << 32u) | lo;
    }

    PhysicsConfig                          m_config{};
    BodyId                                 m_nextBodyId{1};
    f32                                    m_timeAccumulator{0.0f};
    std::vector<RigidBody>                  m_bodies;
    std::vector<BroadphasePair>             m_broadphasePairs;
    std::vector<ContactManifold>            m_manifolds;
    std::unordered_map<u64, CachedManifold> m_manifoldCache;
};

} // namespace agi
