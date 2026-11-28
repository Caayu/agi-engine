#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Contact.hpp"
#include "agi/physics/RigidBody.hpp"
#include "agi/scene/Scene.hpp"
#include <array>
#include <span>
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

// Result of one physics -> scene synchronization (ADR 0004).
struct PhysicsSyncStats {
    u32 inspected{0};   // change-list entries visited (includes stale entries)
    u32 applied{0};     // entity transforms written
    u32 staleLinks{0};  // bodies whose linked entity no longer exists (link cleared)
};

// Counters of the last stepFixed(), for tests and benchmarks.
struct PhysicsStepStats {
    u32 ccdSubSteps{0};
    u32 manifolds{0};          // manifolds of the last substep
    u32 warmStartedManifolds{0}; // manifolds of the last substep that matched the cache
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(PhysicsConfig config = {});

    // Removes every body and invalidates all outstanding BodyHandles.
    void clear();

    // Bodies live in a generational SlotMap (ADR 0003): lookups are O(1),
    // stale handles return nullptr, and removal is swap-and-pop. Pointers,
    // references and spans expire on create/remove; keep BodyHandle and
    // reacquire after structural changes. Main thread only.
    BodyHandle createBody(
        BodyType type,
        const Collider& collider,
        const PhysicsMaterial& material,
        const math::Vec3& position,
        const math::Quat& rotation = math::Quat::identity(),
        EntityHandle linkedEntity = {}
    );
    // Returns false for null/stale handles.
    bool removeBody(BodyHandle handle) noexcept;

    [[nodiscard]] const RigidBody* getBody(BodyHandle handle) const noexcept { return m_bodies.get(handle); }
    // Mutable access marks the body pose as changed (conservatively), so any
    // pose write through the returned pointer reaches the Scene on the next
    // syncToScene(). Writes made after that sync need a new acquisition.
    [[nodiscard]] RigidBody* getBodyMut(BodyHandle handle) noexcept;
    [[nodiscard]] bool isAlive(BodyHandle handle) const noexcept { return m_bodies.contains(handle); }

    // External pose change (teleport): normalizes rotation, wakes a dynamic
    // body and marks the pose changed. Velocities are preserved.
    bool teleportBody(BodyHandle handle, const math::Vec3& position, const math::Quat& rotation) noexcept;
    // Links/unlinks (null entity) a body; marks the pose changed so a new link
    // receives the current pose. Returns false for a stale body handle.
    bool setLinkedEntity(BodyHandle handle, EntityHandle entity) noexcept;

    // Advances simulation using fixed-timestep accumulator (for variable-FPS game loops).
    // Forces are consumed by the next fixed step; continuous inputs must be
    // reapplied per fixed tick, not once per variable render frame.
    u32 step(f32 frameDeltaTime);

    // Executes one fixed step with bounded discrete CCD substeps. Non-finite
    // or non-positive dt is ignored. Reproducibility is limited to a fixed build.
    void stepFixed(f32 dt);

    // Evaluates AABB broadphase overlap candidate pairs (exposed for deterministic benchmarking).
    // Uses a world-owned bounds scratch buffer: not reentrant, main thread only.
    void computeBroadphasePairs(std::vector<BroadphasePair>& outPairs);

    // Copies the poses of bodies changed since the last sync into their linked
    // entities (position and rotation; scale stays Scene-owned). Physics is the
    // authority for linked entity pose: Scene-side writes to a linked entity's
    // position/rotation are not detected; move the body with teleportBody().
    // Cost is proportional to the number of changed bodies (ADR 0004).
    PhysicsSyncStats syncToScene(Scene& scene);
    // Copies every linked pose regardless of change state (recovery, load,
    // validation) and clears the change list.
    PhysicsSyncStats syncToSceneFull(Scene& scene);
    // Marks every body changed (e.g. after bulk external edits).
    void markAllPosesDirty();
    [[nodiscard]] usize pendingPoseChanges() const noexcept { return m_dirtyList.size(); }

    // Checks active manifolds to determine if a body is resting on a walkable surface
    [[nodiscard]] bool isGrounded(BodyHandle handle, f32 minUpDot = 0.60f) const noexcept;

    [[nodiscard]] RaycastHit raycast(
        const math::Vec3& origin,
        const math::Vec3& direction,
        f32 maxDistance = 200.0f,
        BodyHandle ignoreBody = {}) const noexcept;

    [[nodiscard]] PhysicsConfig& config() noexcept { return m_config; }
    [[nodiscard]] const PhysicsConfig& config() const noexcept { return m_config; }

    // Dense, read-only iteration; order is unspecified and changes on removal.
    [[nodiscard]] std::span<const RigidBody> bodies() const noexcept { return m_bodies.dense(); }
    [[nodiscard]] BodyHandle bodyHandleAt(usize denseIndex) const noexcept { return m_bodies.handleAt(denseIndex); }
    [[nodiscard]] usize bodyCount() const noexcept { return m_bodies.size(); }
    [[nodiscard]] usize bodyStorageBytes() const noexcept { return m_bodies.capacityBytes(); }
    [[nodiscard]] const SlotMap<RigidBody, BodyTag>& bodyStore() const noexcept { return m_bodies; }

    [[nodiscard]] const std::vector<ContactManifold>& activeManifolds() const noexcept { return m_manifolds; }
    [[nodiscard]] const PhysicsStepStats& lastStepStats() const noexcept { return m_stepStats; }

private:
    struct CachedContactPoint {
        math::Vec3 position{};
        f32        normalImpulse{0.0f};
        f32        tangentImpulse1{0.0f};
        f32        tangentImpulse2{0.0f};
    };

    // Warm-start cache entry. The key orders the two slot indices; the
    // generations make a reused slot miss instead of inheriting impulses.
    struct CachedManifold {
        std::array<CachedContactPoint, ContactManifold::kMaxPoints> points{};
        u32 pointCount{0};
        u32 generationLo{0};
        u32 generationHi{0};
    };
    struct CacheKey {
        u64 key{0};
        u32 entry{0};
    };

    struct LocalSurfaceAnchor {
        std::array<math::Vec3, ContactManifold::kMaxPoints> localSurfA{};
        std::array<math::Vec3, ContactManifold::kMaxPoints> localSurfB{};
    };

    void stepSingleInternal(f32 dt);
    void detectCollisions();
    void preStepConstraints(f32 dt);
    void solveVelocityConstraints();
    void rebuildManifoldCache();
    [[nodiscard]] const CachedManifold* findCachedManifold(BodyHandle a, BodyHandle b) const noexcept;

    void markPoseDirty(BodyHandle handle) noexcept;
    // Hot path (integration/NGS): check the slot flag before building the handle.
    void markPoseDirtyAt(usize denseIndex) noexcept {
        if (m_slotDirty[m_bodies.slotIndexAt(denseIndex)] == 0u) {
            markPoseDirty(m_bodies.handleAt(denseIndex));
        }
    }
    void compactDirtyList() noexcept;
    bool applyPoseToScene(RigidBody& body, Scene& scene, PhysicsSyncStats& stats) noexcept;

    [[nodiscard]] static u64 makePairKey(BodyHandle a, BodyHandle b) noexcept {
        const u64 lo = (a.index < b.index) ? a.index : b.index;
        const u64 hi = (a.index < b.index) ? b.index : a.index;
        return (hi << 32u) | lo;
    }

    PhysicsConfig                  m_config{};
    f32                            m_timeAccumulator{0.0f};
    SlotMap<RigidBody, BodyTag>    m_bodies;
    std::vector<BroadphasePair>    m_broadphasePairs;
    std::vector<ContactManifold>   m_manifolds;
    PhysicsStepStats               m_stepStats{};

    // Warm-start cache: entries + keys sorted by key (binary search). Both
    // buffers are reused, so the steady state performs no heap allocation.
    std::vector<CachedManifold>    m_cacheEntries;
    std::vector<CacheKey>          m_cacheKeys;

    // Per-step scratch (reused capacity).
    std::vector<AABB>              m_boundsScratch;
    std::vector<LocalSurfaceAnchor> m_anchorScratch;

    // Pose change tracking (ADR 0004): one flag per slot deduplicates, the
    // list holds handles so removed/reused slots are detected at sync time.
    std::vector<u8>                m_slotDirty;
    std::vector<BodyHandle>        m_dirtyList;
};

} // namespace agi
