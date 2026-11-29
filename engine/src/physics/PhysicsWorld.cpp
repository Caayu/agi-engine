#include "agi/physics/PhysicsWorld.hpp"
#include "agi/core/Profiler.hpp"
#include "agi/math/Math.hpp"
#include "agi/physics/Narrowphase.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <emmintrin.h> // SSE2: baseline of every x64 target
#include <limits>

namespace agi {

namespace {

constexpr f32 kSleepLinearThresholdSq  = 0.045f * 0.045f;
constexpr f32 kSleepAngularThresholdSq = 0.065f * 0.065f;
constexpr f32 kTimeToSleep             = 0.60f;
// m/s^2 (v0.6.6): acceleration below which nothing needs to hold a body for
// it to sleep. 0.001 g: left alone it would take 4.5 s to reach the sleep
// speed, and the equilibrium of a field edge is found well inside it.
constexpr f32 kSleepAccelerationFloor  = 0.01f;
constexpr f32 kCacheMatchDistSq        = 0.045f * 0.045f;
// Sphere rolling resistance: resisting angular impulse of one velocity pass =
// kRollingResistancePerPass x dynamic friction x radius x normal impulse, at
// kRollingReferencePasses passes per step (0.56 per step in total).
constexpr f32 kRollingResistancePerPass = 0.035f;
constexpr u32 kRollingReferencePasses   = 16u;
// Sleepers within this distance of a body that was removed, moved or edited
// wake: resting contacts overlap by construction, the margin covers rounding.
constexpr f32 kWakeMargin              = 0.02f;

[[nodiscard]] bool isNonZero(const math::Vec3& v) noexcept {
    return v.x != 0.0f || v.y != 0.0f || v.z != 0.0f; // NaN counts as motion
}
[[nodiscard]] bool isAsleep(const RigidBody& b) noexcept {
    return b.type == BodyType::Dynamic && b.isSleeping;
}
[[nodiscard]] bool isAwakeDynamic(const RigidBody& b) noexcept {
    return b.type == BodyType::Dynamic && !b.isSleeping;
}
[[nodiscard]] bool isMovingKinematic(const RigidBody& b) noexcept {
    return b.type == BodyType::Kinematic && (isNonZero(b.linearVelocity) || isNonZero(b.angularVelocity));
}
[[nodiscard]] bool sameBounds(const AABB& a, const AABB& b) noexcept {
    return a.min.x == b.min.x && a.min.y == b.min.y && a.min.z == b.min.z &&
           a.max.x == b.max.x && a.max.y == b.max.y && a.max.z == b.max.z;
}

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
    : m_config(config)
    , m_appliedGravity(config.gravity) {}

void PhysicsWorld::clear() {
    m_bodies.clear();
    m_broadphasePairs.clear();
    m_manifolds.clear();
    m_impacts.clear();
    m_cacheEntries.clear();
    m_cacheKeys.clear();
    m_sensors.clear();
    m_sensorTree.clear();
    m_sensorPairs.clear();
    m_contactPairs.clear();
    m_sensorEvents.clear();
    m_pendingSensorEvents.clear();
    m_contactEvents.clear();
    m_pendingContactEvents.clear();
    m_sensorTouched.clear();
    std::fill(m_slotSensorTouched.begin(), m_slotSensorTouched.end(), u8{0});
    std::fill(m_slotSensorStamp.begin(), m_slotSensorStamp.end(), 0u);
    m_contactListeners = false;
    m_joints.clear();
    m_activeJoints.clear();
    m_jointFilterKeys.clear();
    m_jointFilterDirty = false;
    std::fill(m_slotJointCount.begin(), m_slotJointCount.end(), u16{0});
    m_activity.clear();
    m_watchList.clear();
    m_sleepingCount = 0u;
    m_wokenPending  = 0u;
    m_dirtyList.clear();
    std::fill(m_slotDirty.begin(), m_slotDirty.end(), u8{0});
    m_trees[kTreeStatic].clear();
    m_trees[kTreeMovable].clear();
    std::fill(m_proxies.begin(), m_proxies.end(), ProxyRecord{});
    m_proxyQueue.clear();
    m_queriers.clear();
    m_pairKeys.clear();
    m_bpStats         = BroadphaseStats{};
    m_treeChanges[0] = m_treeChanges[1] = 0u;
    m_stepStats       = PhysicsStepStats{};
    m_timeAccumulator = 0.0f;
}

BodyHandle PhysicsWorld::createBody(
    BodyType type,
    const Collider& collider,
    const PhysicsMaterial& material,
    const math::Vec3& position,
    const math::Quat& rotation,
    EntityHandle linkedEntity) {

    RigidBody body{};
    body.linkedEntity = linkedEntity;
    body.type         = type;
    body.collider     = collider;
    body.material     = material;
    body.position     = position;
    body.rotation     = rotation.normalized();
    body.recalculateMassProperties();

    // Reserve change-tracking storage before inserting, so markPoseDirty()
    // (noexcept) never allocates: the flag table covers every slot and the
    // list keeps room for 2x slots, which compaction guarantees is enough.
    const usize slotsAfter = m_bodies.slotCount() + 1u;
    if (m_slotDirty.size() < slotsAfter) {
        m_slotDirty.resize(slotsAfter, u8{0});
    }
    const usize listCapacity = 2u * slotsAfter + 16u;
    if (m_dirtyList.capacity() < listCapacity) {
        m_dirtyList.reserve(std::max(listCapacity, 2u * m_dirtyList.capacity()));
    }
    // Broadphase records: the proxy queue and the querier list hold each slot
    // at most once, so slot-count capacity keeps their noexcept pushes safe.
    if (m_proxies.size() < slotsAfter) {
        m_proxies.resize(slotsAfter);
    }
    if (m_proxyQueue.capacity() < slotsAfter) {
        m_proxyQueue.reserve(std::max(slotsAfter, 2u * m_proxyQueue.capacity()));
    }
    if (m_queriers.capacity() < slotsAfter) {
        m_queriers.reserve(std::max(slotsAfter, 2u * m_queriers.capacity()));
    }
    if (m_watchList.capacity() < slotsAfter) {
        m_watchList.reserve(std::max(slotsAfter, 2u * m_watchList.capacity()));
    }
    if (m_slotJointCount.size() < slotsAfter) {
        m_slotJointCount.resize(slotsAfter, u16{0});
    }
    if (m_slotSensorStamp.size() < slotsAfter) {
        m_slotSensorStamp.resize(slotsAfter, 0u);
        m_slotSensorTouched.resize(slotsAfter, u8{0});
    }
    if (m_sensorTouched.capacity() < slotsAfter) {
        m_sensorTouched.reserve(std::max(slotsAfter, 2u * m_sensorTouched.capacity()));
    }

    // A static or kinematic body placed where bodies sleep: they wake to
    // resolve the overlap. (A new dynamic body is awake and wakes what it
    // touches in the next step.)
    if (m_sleepingCount != 0u && type != BodyType::Dynamic) {
        wakeSleepingIn(body.collider.computeWorldAABB(body.position, body.rotation), kWakeMargin);
    }

    const BodyHandle handle = m_bodies.insert(std::move(body));
    ProxyRecord& rec = m_proxies[handle.index];
    const u8 queued  = rec.queued;  // a removed body's queue entry may still be pending
    const u8 watched = rec.watched; // and so may its watch-list entry (generation mismatch)
    rec              = ProxyRecord{};
    rec.queued       = queued;
    rec.watched      = watched;
    rec.generation   = handle.generation;
    rec.bodyType     = type;
    queueProxy(handle.index); // inserted into a tree by the next update
    markPoseDirty(handle);    // a new body must publish its initial pose
    if (!m_sensors.empty()) {
        touchForSensors(handle.index); // it may have been created inside a sensor
    }
    return handle;
}

bool PhysicsWorld::removeBody(BodyHandle handle) noexcept {
    const RigidBody* body = m_bodies.get(handle);
    if (body == nullptr) {
        return false;
    }
    if (m_slotJointCount[handle.index] != 0u) {
        removeJointsOf(handle); // and what hung from it wakes
    }
    forgetBodyInEvents(handle); // v0.6.6: it leaves the sensors it was in and stops touching what it touched
    // Whatever sleeps against this body loses its support (or its neighbour).
    const bool wakeAround = m_sleepingCount != 0u;
    const AABB bounds     = wakeAround ? body->collider.computeWorldAABB(body->position, body->rotation) : AABB{};
    m_bodies.erase(handle);
    // Records hold slots, not dense indices: swap-and-pop needs no fix-up.
    ProxyRecord& rec = m_proxies[handle.index];
    if (rec.tree != kTreeNone) {
        ++m_treeChanges[rec.tree];
        m_trees[rec.tree].destroyProxy(rec.node); // never allocates
    }
    removeQuerier(rec);
    rec.tree       = kTreeNone;
    rec.node       = DynamicAabbTree::kNullNode;
    rec.generation = 0u; // a pending queue entry is skipped
    // The change-list entry (if any) becomes stale and is skipped at sync;
    // clearing the flag lets a future occupant of this slot be tracked.
    m_slotDirty[handle.index] = 0u;
    if (wakeAround) {
        wakeSleepingIn(bounds, kWakeMargin); // tree queries and flag writes only: never allocates
    }
    return true;
}

RigidBody* PhysicsWorld::getBodyMut(BodyHandle handle) noexcept {
    RigidBody* body = m_bodies.get(handle);
    if (body != nullptr) {
        watchBody(handle.index, *body); // before the caller writes
        markPoseDirty(handle);
        queueProxy(handle.index); // pose, collider, type or filter may change
        if (!m_sensors.empty()) {
            touchForSensors(handle.index);
        }
    }
    return body;
}

bool PhysicsWorld::teleportBody(BodyHandle handle, const math::Vec3& position, const math::Quat& rotation) noexcept {
    RigidBody* body = m_bodies.get(handle);
    if (body == nullptr) {
        return false;
    }
    watchBody(handle.index, *body); // what rested on it wakes in the next step
    body->position = position;
    body->rotation = rotation.normalized();
    body->updateWorldInertia();
    body->wakeUp(); // its contacts are no longer valid
    markPoseDirty(handle);
    queueProxy(handle.index);
    if (!m_sensors.empty()) {
        touchForSensors(handle.index);
    }
    return true;
}

bool PhysicsWorld::setCollisionFilter(BodyHandle handle, const CollisionFilter& filter) noexcept {
    RigidBody* body = m_bodies.get(handle);
    if (body == nullptr) {
        return false;
    }
    watchBody(handle.index, *body); // a body that stops colliding supports nothing
    body->filter = filter;
    queueProxy(handle.index);
    if (!m_sensors.empty()) {
        touchForSensors(handle.index);
    }
    return true;
}

bool PhysicsWorld::setLinkedEntity(BodyHandle handle, EntityHandle entity) noexcept {
    RigidBody* body = m_bodies.get(handle);
    if (body == nullptr) {
        return false;
    }
    body->linkedEntity = entity;
    markPoseDirty(handle);
    return true;
}

void PhysicsWorld::markPoseDirty(BodyHandle handle) noexcept {
    u8& flag = m_slotDirty[handle.index];
    if (flag != 0u) {
        return;
    }
    if (m_dirtyList.size() == m_dirtyList.capacity()) {
        compactDirtyList();
    }
    // After compaction every entry is a distinct live slot (<= slots <=
    // capacity / 2), so this push_back never reallocates.
    assert(m_dirtyList.size() < m_dirtyList.capacity());
    flag = 1u;
    m_dirtyList.push_back(handle);
}

void PhysicsWorld::compactDirtyList() noexcept {
    std::erase_if(m_dirtyList, [this](BodyHandle h) { return !m_bodies.contains(h); });
}

void PhysicsWorld::markAllPosesDirty() {
    for (usize i = 0; i < m_bodies.size(); ++i) {
        markPoseDirtyAt(i);
    }
}

bool PhysicsWorld::applyPoseToScene(RigidBody& body, Scene& scene, PhysicsSyncStats& stats) noexcept {
    if (body.linkedEntity.isNull()) {
        return false;
    }
    Entity* entity = scene.get(body.linkedEntity);
    if (entity == nullptr) {
        body.linkedEntity = {}; // entity destroyed: drop the obsolete association
        ++stats.staleLinks;
        return false;
    }
    entity->transform.position = body.position;
    entity->transform.rotation = body.rotation;
    ++stats.applied;
    return true;
}

PhysicsSyncStats PhysicsWorld::syncToScene(Scene& scene) {
    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSync);

    PhysicsSyncStats stats{};
    for (const BodyHandle handle : m_dirtyList) {
        ++stats.inspected;
        RigidBody* body = m_bodies.get(handle);
        if (body == nullptr) {
            continue; // removed after being marked; its flag was cleared on removal
        }
        m_slotDirty[handle.index] = 0u;
        applyPoseToScene(*body, scene, stats);
    }
    m_dirtyList.clear();
    return stats;
}

PhysicsSyncStats PhysicsWorld::syncToSceneFull(Scene& scene) {
    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSync);

    PhysicsSyncStats stats{};
    for (RigidBody& body : m_bodies.dense()) {
        ++stats.inspected;
        applyPoseToScene(body, scene, stats);
    }
    m_dirtyList.clear();
    std::fill(m_slotDirty.begin(), m_slotDirty.end(), u8{0});
    return stats;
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
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    m_impacts.clear(); // a step that runs starts its own list, also when it finds nothing to do
    beginEventStep();  // v0.6.6: and so do the sensor and contact events
    if (m_bodies.empty()) {
        finishEventStep(); // what was removed since the last step is still told
        return;
    }

    // Edits made since the last step (gravity, supports moved or changed)
    // reach the sleeping bodies before anything is integrated.
    applyPendingWakeUps();

    // Automatic Continuous Collision Detection (CCD) adaptive substepping:
    // Targets 45% of the smallest half-extent/radius, subject to a 16-step cap
    // and 0.05m floor. This is discrete substepping, not a no-tunnelling guarantee.
    u32 ccdSubSteps = 1;
    m_sweepWanted           = false;
    m_stepStats.sweptBodies = 0;
    m_stepStats.sweptHits   = 0;
    for (const RigidBody& body : m_bodies.dense()) {
        if (body.type != BodyType::Dynamic || body.isSleeping || !body.enableCcd) {
            continue;
        }
        if (body.sweptCcd) {
            m_sweepWanted = true; // v0.6.6: swept alone; the world takes no substeps for it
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

    m_stepStats.ccdSubSteps = ccdSubSteps;
    const f32 subDt = dt / static_cast<f32>(ccdSubSteps);
    for (u32 s = 0; s < ccdSubSteps; ++s) {
        stepSingleInternal(subDt);
        trackSubstep(); // v0.6.6: sensors and reported contacts see every substep
    }
    finishEventStep();
    // Force/torque apply throughout this fixed step, including every CCD substep.
    for (RigidBody& body : m_bodies.dense()) {
        body.forceAccumulator  = math::Vec3::zero();
        body.torqueAccumulator = math::Vec3::zero();
    }
    // Bodies moved by the last substep are queued; refresh them now so
    // queries issued between steps take the tree path (lazy for Auto on a
    // small world, see computeBroadphasePairs).
    if (usesTreePairs() || m_config.broadphaseMode == BroadphaseMode::BruteForce) {
        updateBroadphase();
    }
    m_stepStats.wokenBodies = m_wokenPending;
    m_wokenPending          = 0u;
}

void PhysicsWorld::stepSingleInternal(f32 dt) {
    const std::span<RigidBody> bodies = m_bodies.dense();

    // 1. Integrate external forces & gravity into velocities, and record what
    // each body is to this substep. Only awake dynamic bodies are integrated;
    // the world inertia of the others is not read (infinite mass) or is still
    // the one of their last awake step (asleep).
    m_activity.resize(bodies.size());
    u8* const activity = m_activity.data();
    m_contactListeners = false;
    m_ccdTouches.clear();
    m_kinematicBlocks.clear();
    u32 awake = 0, sleeping = 0, movers = 0;
    for (usize i = 0; i < bodies.size(); ++i) {
        RigidBody& body = bodies[i];
        if (body.type != BodyType::Dynamic) {
            const bool moving = isMovingKinematic(body);
            activity[i]       = moving ? kMover : kInert;
            movers           += moving ? 1u : 0u;
            continue;
        }
        if (body.isSleeping) {
            activity[i] = kAsleep;
            ++sleeping;
            continue;
        }
        activity[i] = kAwake;
        ++awake;
        body.updateWorldInertia();

        // v0.6: a body under local gravity reads its own vector; the others
        // keep the expression (and the bits) they always had.
        const math::Vec3 linearAccel =
            (body.hasGravityOverride ? body.gravityOverride : m_config.gravity) * body.gravityScale +
            body.forceAccumulator * body.invMass;
        body.linearVelocity += linearAccel * dt;

        if (!body.lockRotation) {
            body.angularVelocity += (body.worldInvInertia * body.torqueAccumulator) * dt;
        }

        // Unconditionally stable implicit drag
        body.linearVelocity  *= 1.0f / (1.0f + body.material.linearDamping * dt);
        body.angularVelocity *= 1.0f / (1.0f + body.material.angularDamping * dt);
    }
    m_sleepingCount            = sleeping;
    m_stepStats.awakeBodies    = awake;
    m_stepStats.sleepingBodies = sleeping;

    // Nothing moves by itself: every body keeps its pose, so there is no pair
    // to find, no contact to solve and nobody to wake or put to sleep.
    if (awake == 0u && movers == 0u) {
        m_manifolds.clear();
        m_broadphasePairs.clear();
        m_kinematicManifolds             = 0;
        m_stepStats.manifolds            = 0;
        m_stepStats.warmStartedManifolds = 0;
        m_stepStats.kinematicYields      = 0;
        m_stepStats.activePairs          = 0;
        m_stepStats.contactPoints        = 0;
        m_stepStats.velocityIterations   = 0;
        m_stepStats.joints               = 0;
        m_activeJoints.clear();
        m_bpStats.candidates             = 0;
        m_bpStats.pairs                  = 0;
        return;
    }

    // 2. Broadphase + Narrowphase collision detection
    detectCollisions();

    // 3 & 4. Precompute constraint effective masses, warm-starting & iterative velocity solver
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSolver);

        m_stepStats.velocityIterations = 0;
        // v0.6.6: joints. Prepared before anything writes a velocity, warm
        // started after the contacts have read the impact speeds, and solved
        // before the contacts in every pass, so a contact has the last word.
        // Without joints this is the code of v0.6.5.
        const u32 activeJoints = prepareJoints();
        m_stepStats.joints     = activeJoints;
        if (!m_manifolds.empty() || activeJoints != 0u) {
            if (!m_manifolds.empty()) {
                preStepConstraints(dt);
            }
            if (activeJoints != 0u) {
                warmStartJoints();
            }
            for (u32 iter = 0; iter < m_config.velocityIterations; ++iter) {
                if (activeJoints != 0u) {
                    solveJointVelocities(dt);
                }
                if (!m_manifolds.empty()) {
                    solveVelocityConstraints();
                }
            }
            m_stepStats.velocityIterations = m_config.velocityIterations;
        }

        // Update impulse cache for next frame's warm-starting
        rebuildManifoldCache();
    }

    // 5. Integrate velocities into positions & orientations (record local surface anchors first for NGS)
    // Scratch is reused across steps; entries [0, pointCount) are written below
    // before being read, so stale values beyond pointCount are never observed.
    m_anchorScratch.resize(m_manifolds.size());
    std::vector<LocalSurfaceAnchor>& anchors = m_anchorScratch;

    for (usize mIdx = 0; mIdx < m_manifolds.size(); ++mIdx) {
        const ContactManifold& m = m_manifolds[mIdx];
        const RigidBody& a       = bodies[m.indexA];
        const RigidBody& b       = bodies[m.indexB];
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

    // v0.6.6: bodies that are swept instead of substepped are stopped here,
    // after the anchors above were taken from the poses the contacts were
    // found at and before those poses move.
    if (m_sweepWanted) {
        sweepFastBodies(dt);
    }

    // Every pose write inside the step happens here or in the NGS pass below,
    // and only for awake dynamic bodies and kinematic bodies in motion; both
    // mark the pose changed. Sleep is evaluated after integration, so a body
    // that moved and then fell asleep in this step is still reported
    // (sleeping != unchanged).
    for (usize i = 0; i < bodies.size(); ++i) {
        if ((activity[i] & 1u) == 0u) {
            continue; // static, kinematic at rest or asleep: the pose stays
        }
        RigidBody& body = bodies[i];
        markPoseDirtyAt(i);
        queueProxyAt(i); // the broadphase refreshes only bodies that moved
        body.position += body.linearVelocity * dt;
        if (!body.lockRotation) {
            integrateRotation(body.rotation, body.angularVelocity, dt);
        }
        body.updateWorldInertia();
    }

    // 6. Non-Linear Gauss-Seidel (NGS) Split-Impulse Position Correction
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsSolver);

        m_stepStats.kinematicYields = 0;
        for (u32 iter = 0; iter < m_config.positionIterations; ++iter) {
            for (usize mIdx = 0; mIdx < m_manifolds.size(); ++mIdx) {
                const ContactManifold& m = m_manifolds[mIdx];
                RigidBody& a             = bodies[m.indexA];
                RigidBody& b             = bodies[m.indexB];
                if (a.isSleeping && b.isSleeping) {
                    continue;
                }
                // A kinematic contact that ended the velocity solve at its
                // impulse limit has yielded: the dynamic body is held by
                // something else. Pushing it out of the kinematic body here
                // would drive it into that obstacle position by position.
                if (m.normalImpulseLimit != std::numeric_limits<f32>::infinity()) {
                    f32 total = 0.0f;
                    for (u32 p = 0; p < m.pointCount; ++p) {
                        total += m.points[p].normalImpulse;
                    }
                    if (total >= 0.999f * m.normalImpulseLimit) {
                        if (iter == 0u) {
                            ++m_stepStats.kinematicYields;
                            const bool aIsKinematic = a.type == BodyType::Kinematic;
                            m_kinematicBlocks.push_back({aIsKinematic ? m.bodyA : m.bodyB, aIsKinematic ? m.bodyB : m.bodyA,
                                                         aIsKinematic ? m.normal : -m.normal});
                        }
                        continue;
                    }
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
                        markPoseDirtyAt(m.indexA);
                        queueProxyAt(m.indexA);
                        a.position -= pseudoImpulse * a.invMass;
                        if (!a.lockRotation) {
                            const math::Vec3 dThetaA = -(a.worldInvInertia * math::Vec3::cross(rA, pseudoImpulse));
                            integrateRotation(a.rotation, dThetaA, 1.0f);
                            a.updateWorldInertia();
                        }
                    }
                    if (b.hasFiniteMass() && !b.isSleeping) {
                        markPoseDirtyAt(m.indexB);
                        queueProxyAt(m.indexB);
                        b.position += pseudoImpulse * b.invMass;
                        if (!b.lockRotation) {
                            const math::Vec3 dThetaB = b.worldInvInertia * math::Vec3::cross(rB, pseudoImpulse);
                            integrateRotation(b.rotation, dThetaB, 1.0f);
                            b.updateWorldInertia();
                        }
                    }
                }
            }
            // v0.6.6: joints after the contacts. In the velocity passes a
            // contact has the last word (nothing is left moving into what it
            // touches); here the joint has it, so pushing two bodies apart
            // never leaves a hinge open or a locked door ajar: what gives is
            // the body that is free to.
            if (!m_activeJoints.empty()) {
                solveJointPositions();
            }
        }
    }

    // 7. Sleep evaluation for settled islands
    if (m_config.enableSleeping) {
        updateSleeping(dt);
    }
    m_stepStats.sleepingBodies = m_sleepingCount;
    m_stepStats.awakeBodies    = awake + sleeping - m_sleepingCount; // dynamic bodies not asleep
}

// ---------------------------------------------------------------------------
// Sleeping (v0.5.1)
// ---------------------------------------------------------------------------

// A body falls asleep only with its whole island: the dynamic bodies it
// reaches through overlapping pairs. One body still moving, one that may not
// sleep, or a kinematic body in motion next to any of them keeps all awake.
// That is what lets a sleeping body be skipped entirely: nothing awake ever
// rests on it, and nothing asleep rests on something awake.
void PhysicsWorld::updateSleeping(f32 dt) {
    const std::span<RigidBody> bodies = m_bodies.dense();
    const usize count                 = bodies.size();
    u8* const activity                = m_activity.data();

    bool candidate = false;
    for (usize i = 0; i < count; ++i) {
        if (activity[i] != kAwake) {
            continue;
        }
        RigidBody& body = bodies[i];
        const f32 linSq = body.linearVelocity.lengthSquared();
        const f32 angSq = body.angularVelocity.lengthSquared();
        if (body.canSleep && linSq < kSleepLinearThresholdSq && angSq < kSleepAngularThresholdSq) {
            body.sleepTimer += dt;
            candidate |= body.sleepTimer >= kTimeToSleep;
        } else {
            body.sleepTimer = 0.0f;
        }
    }
    if (!candidate) {
        return; // the usual case while things move: no island work
    }

    // Islands: union-find over this substep's pairs of awake dynamic bodies.
    // The smaller dense index becomes the root, so the result does not depend
    // on how the pairs were found.
    m_islandParent.resize(count);
    u32* const parent = m_islandParent.data();
    for (usize i = 0; i < count; ++i) {
        parent[i] = static_cast<u32>(i);
    }
    auto find = [parent](u32 x) noexcept {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x         = parent[x];
        }
        return x;
    };
    for (const BroadphasePair& pair : m_broadphasePairs) {
        const u8 a = activity[pair.indexA];
        const u8 b = activity[pair.indexB];
        if (a == kAwake && b == kAwake) {
            const u32 ra = find(pair.indexA);
            const u32 rb = find(pair.indexB);
            if (ra != rb) {
                parent[std::max(ra, rb)] = std::min(ra, rb);
            }
        } else if (a == kAwake && b == kMover) {
            bodies[pair.indexA].sleepTimer = 0.0f; // it would be woken in the next step
        } else if (b == kAwake && a == kMover) {
            bodies[pair.indexB].sleepTimer = 0.0f;
        }
    }
    // v0.6.6: jointed bodies are one island, however far apart they are.
    for (const u32 dense : m_activeJoints) {
        const Joint& joint = m_joints.atDense(dense);
        const u8 a = activity[joint.indexA];
        const u8 b = activity[joint.indexB];
        if (a == kAwake && b == kAwake) {
            const u32 ra = find(joint.indexA);
            const u32 rb = find(joint.indexB);
            if (ra != rb) {
                parent[std::max(ra, rb)] = std::min(ra, rb);
            }
        } else if (a == kAwake && b == kMover) {
            bodies[joint.indexA].sleepTimer = 0.0f;
        } else if (b == kAwake && a == kMover) {
            bodies[joint.indexB].sleepTimer = 0.0f;
        }
    }
    m_islandTimer.resize(count);
    f32* const lowest = m_islandTimer.data();
    for (usize i = 0; i < count; ++i) {
        lowest[i] = std::numeric_limits<f32>::infinity();
    }
    for (usize i = 0; i < count; ++i) {
        if (activity[i] == kAwake) {
            const u32 root = find(static_cast<u32>(i));
            lowest[root]   = std::min(lowest[root], bodies[i].sleepTimer);
        }
    }
    // v0.6.6 (backlog P17): slow is not the same as at rest. A body the forces
    // on it would move (its own gravity plus what was applied to it for this
    // step) is at rest only while something holds it: the contacts of this
    // substep must give back at least half of that push. One that is not
    // held keeps its island awake, so a body under a weak gravity no longer
    // freezes in mid-air (until v0.6.5: below about 0.075 m/s^2 it did).
    // Below kSleepAccelerationFloor a body counts as weightless and may sleep
    // where it floats. Only evaluated when an island is about to sleep.
    bool anyReady = false;
    for (usize i = 0; i < count && !anyReady; ++i) {
        anyReady = activity[i] == kAwake && lowest[find(static_cast<u32>(i))] >= kTimeToSleep;
    }
    if (anyReady) {
        m_supportScratch.assign(count, math::Vec3::zero());
        math::Vec3* const held = m_supportScratch.data();
        for (const ContactManifold& m : m_manifolds) {
            f32 jn = 0.0f, jt1 = 0.0f, jt2 = 0.0f;
            for (u32 p = 0; p < m.pointCount; ++p) {
                jn  += m.points[p].normalImpulse;
                jt1 += m.points[p].tangentImpulse1;
                jt2 += m.points[p].tangentImpulse2;
            }
            const math::Vec3 impulse = m.normal * jn + m.tangent1 * jt1 + m.tangent2 * jt2; // on B; A gets the opposite
            held[m.indexB] += impulse;
            held[m.indexA] -= impulse;
        }
        accumulateJointSupport(held); // a body hanging from a joint is held too
        for (usize i = 0; i < count; ++i) {
            if (activity[i] != kAwake) {
                continue;
            }
            const u32 root = find(static_cast<u32>(i));
            if (!(lowest[root] >= kTimeToSleep)) {
                continue;
            }
            RigidBody& body          = bodies[i];
            const math::Vec3 pushed  = body.effectiveGravity(m_config.gravity) + body.forceAccumulator * body.invMass;
            const f32 pushSq         = pushed.lengthSquared();
            if (!(pushSq > kSleepAccelerationFloor * kSleepAccelerationFloor)) {
                continue; // weightless, or NaN: the old rule
            }
            const f32 push = std::sqrt(pushSq);
            if (-math::Vec3::dot(held[i], pushed) / push < 0.5f * body.mass * push * dt) {
                body.sleepTimer = 0.0f;
                lowest[root]    = 0.0f;
            }
        }
    }
    for (usize i = 0; i < count; ++i) {
        if (activity[i] == kAwake && lowest[find(static_cast<u32>(i))] >= kTimeToSleep) {
            RigidBody& body      = bodies[i];
            body.isSleeping      = true;
            body.linearVelocity  = math::Vec3::zero();
            body.angularVelocity = math::Vec3::zero();
            activity[i]          = kAsleep;
            ++m_sleepingCount;
        }
    }
}

// Carries wake-ups through this substep's pairs until nothing changes: a
// sleeping body overlapped by an awake dynamic body or by a kinematic body in
// motion wakes, and then wakes the sleepers it overlaps. Passes alternate
// direction so a chain is crossed in a couple of passes whichever way the
// indices run; without anything to wake it is a single pass over the pairs.
void PhysicsWorld::propagateWakeUps() noexcept {
    const std::span<RigidBody> bodies = m_bodies.dense();
    u8* const activity                = m_activity.data();
    const BroadphasePair* const pairs = m_broadphasePairs.data();
    const usize count                 = m_broadphasePairs.size();
    bool forward = true;
    for (;;) {
        bool woke = false;
        for (usize k = 0; k < count; ++k) {
            const BroadphasePair& pair = pairs[forward ? k : count - 1u - k];
            const u8 a = activity[pair.indexA];
            const u8 b = activity[pair.indexB];
            u32 sleeper = 0;
            if (a == kAsleep && (b & 1u) != 0u) {
                sleeper = pair.indexA;
            } else if (b == kAsleep && (a & 1u) != 0u) {
                sleeper = pair.indexB;
            } else {
                continue;
            }
            RigidBody& body = bodies[sleeper];
            body.wakeUp();
            body.updateWorldInertia();
            activity[sleeper] = kAwake;
            --m_sleepingCount;
            ++m_wokenPending;
            woke = true;
        }
        if (!woke) {
            break;
        }
        forward = !forward;
    }
}

void PhysicsWorld::watchBody(u32 slot, const RigidBody& body) noexcept {
    if (m_sleepingCount == 0u) {
        return; // nobody to wake: an edit cannot leave a sleeper behind
    }
    ProxyRecord& rec = m_proxies[slot];
    if (rec.watched != 0u || isAwakeDynamic(body)) {
        return; // already recorded, or followed by the wake-up propagation of the step
    }
    rec.watched = 1u;
    WatchedBody watched{};
    watched.bounds       = body.collider.computeWorldAABB(body.position, body.rotation);
    watched.filter       = body.filter;
    watched.slot         = slot;
    watched.generation   = rec.generation;
    watched.gravityScale = body.gravityScale;
    watched.gravityOverride    = body.gravityOverride;
    watched.hasGravityOverride = body.hasGravityOverride;
    watched.type         = body.type;
    m_watchList.push_back(watched); // capacity >= slot count (createBody)
}

void PhysicsWorld::applyPendingWakeUps() noexcept {
    const math::Vec3& g = m_config.gravity;
    if (!(g.x == m_appliedGravity.x && g.y == m_appliedGravity.y && g.z == m_appliedGravity.z)) {
        m_appliedGravity = g;
        if (m_sleepingCount != 0u) {
            for (RigidBody& body : m_bodies.dense()) {
                if (isAsleep(body) && body.gravityScale != 0.0f) {
                    body.wakeUp(); // what was a resting pose may no longer be one
                    ++m_wokenPending;
                }
            }
        }
    }
    for (const WatchedBody& watched : m_watchList) {
        ProxyRecord& rec = m_proxies[watched.slot];
        rec.watched = 0u;
        if (rec.generation == 0u || m_sleepingCount == 0u) {
            continue; // removed (removeBody woke its surroundings), or nobody asleep
        }
        RigidBody& body = m_bodies.atDense(denseOf(watched.slot));
        const AABB now  = body.collider.computeWorldAABB(body.position, body.rotation);
        // A different generation is another body created in the slot after
        // the record was taken: treated as moved, around where it is now.
        const bool sameBody = rec.generation == watched.generation;
        if (!sameBody || body.type != watched.type || !(body.filter == watched.filter) ||
            !sameBounds(now, watched.bounds)) {
            if (sameBody) {
                wakeSleepingIn(watched.bounds, kWakeMargin); // what it held
            }
            wakeSleepingIn(now, kWakeMargin);                // what it now overlaps, itself included
            if (m_slotJointCount[watched.slot] != 0u) {
                wakeJointPartners(watched.slot);             // v0.6.6: and what hangs from it by a joint
            }
        }
        // v0.6: local gravity given, taken away or changed counts like a new scale.
        const bool gravityChanged =
            sameBody && (body.gravityScale != watched.gravityScale ||
                         body.hasGravityOverride != watched.hasGravityOverride ||
                         (body.hasGravityOverride && !(body.gravityOverride.x == watched.gravityOverride.x &&
                                                       body.gravityOverride.y == watched.gravityOverride.y &&
                                                       body.gravityOverride.z == watched.gravityOverride.z)));
        if (isAsleep(body) && (isNonZero(body.linearVelocity) || isNonZero(body.angularVelocity) ||
                               !body.canSleep || gravityChanged)) {
            body.wakeUp();
            ++m_wokenPending;
        }
    }
    m_watchList.clear();
}

// Wakes the sleeping bodies whose bounds overlap `region` grown by `margin`.
// Same view of the world as the spatial queries: tree leaves for bodies whose
// proxy is current, the queue for the rest. Never allocates.
u32 PhysicsWorld::wakeSleepingIn(const AABB& region, f32 margin) noexcept {
    if (m_sleepingCount == 0u || std::isnan(region.min.x) || std::isnan(region.min.y) || std::isnan(region.min.z) ||
        std::isnan(region.max.x) || std::isnan(region.max.y) || std::isnan(region.max.z)) {
        return 0u;
    }
    const AABB box = region.expanded(margin);
    u32 woken = 0;
    m_trees[kTreeMovable].query(box, [&](u32 slot) noexcept {
        const ProxyRecord& rec = m_proxies[slot];
        if (rec.queued == 0u && rec.tight.overlaps(box)) {
            RigidBody& body = m_bodies.atDense(denseOf(slot));
            if (isAsleep(body)) {
                body.wakeUp();
                ++woken;
            }
        }
        return true;
    });
    for (const u32 slot : m_proxyQueue) {
        if (m_proxies[slot].generation == 0u) {
            continue;
        }
        RigidBody& body = m_bodies.atDense(denseOf(slot));
        if (isAsleep(body) && body.collider.computeWorldAABB(body.position, body.rotation).overlaps(box)) {
            body.wakeUp();
            ++woken;
        }
    }
    m_wokenPending += woken;
    return woken;
}

bool PhysicsWorld::wakeBody(BodyHandle handle) noexcept {
    RigidBody* body = m_bodies.get(handle);
    if (body == nullptr || body->type != BodyType::Dynamic) {
        return false;
    }
    body->wakeUp(); // the next step wakes what touches it
    return true;
}

usize PhysicsWorld::wakeBodiesInAabb(const AABB& box) noexcept {
    return wakeSleepingIn(box, 0.0f);
}

// ---------------------------------------------------------------------------
// Broadphase proxies (ADR 0007)
// ---------------------------------------------------------------------------
namespace {

// Fat-box policy. Static proxies only need room for the rounding between
// Collider::computeWorldAABB and the exact query tests; movable ones also
// absorb a few steps of motion so most steps reinsert nothing.
constexpr f32 kStaticMargin     = 0.02f;
constexpr f32 kMovableMargin    = 0.10f;
constexpr f32 kPredictionSteps  = 4.0f;  // fat box extended along velocity * 4 fixed steps
constexpr f32 kMaxPrediction    = 4.0f;  // metres, per axis

[[nodiscard]] bool hasNaN(const AABB& b) noexcept {
    return std::isnan(b.min.x) || std::isnan(b.min.y) || std::isnan(b.min.z) ||
           std::isnan(b.max.x) || std::isnan(b.max.y) || std::isnan(b.max.z);
}

[[nodiscard]] bool isFinite(const math::Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] u64 pairKey(u32 denseA, u32 denseB) noexcept {
    const u64 lo = denseA < denseB ? denseA : denseB;
    const u64 hi = denseA < denseB ? denseB : denseA;
    return (lo << 32u) | hi;
}

} // namespace

AABB PhysicsWorld::fatBounds(u8 tree, const AABB& tight, const RigidBody& body) const noexcept {
    if (tree == kTreeStatic) {
        return tight.expanded(kStaticMargin);
    }
    AABB fat = tight.expanded(kMovableMargin);
    const f32 dt = (std::isfinite(m_config.fixedDeltaTime) && m_config.fixedDeltaTime > 0.0f)
        ? m_config.fixedDeltaTime : (1.0f / 120.0f);
    const math::Vec3 d = body.linearVelocity * (kPredictionSteps * dt);
    auto extend = [](f32& lo, f32& hi, f32 delta) noexcept {
        if (!std::isfinite(delta)) {
            return; // non-finite velocity: margin only
        }
        delta = std::clamp(delta, -kMaxPrediction, kMaxPrediction);
        if (delta < 0.0f) {
            lo += delta;
        } else {
            hi += delta;
        }
    };
    extend(fat.min.x, fat.max.x, d.x);
    extend(fat.min.y, fat.max.y, d.y);
    extend(fat.min.z, fat.max.z, d.z);
    return fat;
}

void PhysicsWorld::removeQuerier(ProxyRecord& rec) noexcept {
    if (rec.querierIndex == kNoQuerier) {
        return;
    }
    const u32 moved = m_queriers.back();
    m_queriers[rec.querierIndex]       = moved;
    m_proxies[moved].querierIndex      = rec.querierIndex;
    m_queriers.pop_back();
    rec.querierIndex = kNoQuerier;
}

void PhysicsWorld::refreshProxy(u32 slot) {
    ProxyRecord& rec = m_proxies[slot];
    rec.queued = 0u;
    if (rec.generation == 0u) {
        return; // removed after being queued; its leaf was destroyed then
    }
    ++m_bpStats.proxiesRefreshed;
    const RigidBody& body = m_bodies.atDense(denseOf(slot));
    const AABB tight      = body.collider.computeWorldAABB(body.position, body.rotation);
    rec.tight    = tight;
    rec.filter   = body.filter;
    rec.bodyType = body.type;

    // NaN bounds never overlap anything (every comparison is false), so a
    // parked proxy loses no pair; +-inf bounds stay in the trees.
    const bool nan   = hasNaN(tight);
    const u8 desired = nan ? kTreeNone : (body.type == BodyType::Static ? kTreeStatic : kTreeMovable);

    const bool querier = !nan && body.hasFiniteMass();
    if (querier && rec.querierIndex == kNoQuerier) {
        rec.querierIndex = static_cast<u32>(m_queriers.size());
        m_queriers.push_back(slot); // capacity >= slot count (createBody)
    } else if (!querier) {
        removeQuerier(rec);
    }

    if (desired != rec.tree) {
        if (rec.tree != kTreeNone) {
            ++m_treeChanges[rec.tree];
            m_trees[rec.tree].destroyProxy(rec.node);
        }
        rec.tree = kTreeNone;
        rec.node = DynamicAabbTree::kNullNode;
        if (desired != kTreeNone) {
            ++m_treeChanges[desired];
            rec.node = m_trees[desired].createProxy(fatBounds(desired, tight, body), slot); // may allocate
            rec.tree = desired;
        }
        ++m_bpStats.treeTransfers;
        return;
    }
    if (desired != kTreeNone && !DynamicAabbTree::contains(m_trees[desired].fatAabb(rec.node), tight)) {
        m_treeChanges[desired] += (desired == kTreeStatic) ? 1u : 0u;
        m_trees[desired].moveProxy(rec.node, fatBounds(desired, tight, body));
        ++m_bpStats.proxiesReinserted;
    }
}

void PhysicsWorld::updateBroadphase() {
    // Index loop: refreshProxy never queues, so the queue does not grow here.
    for (usize i = 0; i < m_proxyQueue.size(); ++i) {
        refreshProxy(m_proxyQueue[i]);
    }
    m_proxyQueue.clear();
    // Bodies arrive and leave in bulk (level/cell streaming, spawns). The
    // incremental tree stays shallow but loses spatial tightness under bulk
    // insertion, so a tree is rebuilt with SAH once a quarter of it has
    // changed since its last rebuild: amortized O(log N) per change.
    m_bpStats.staticRebuilds  = 0;
    m_bpStats.movableRebuilds = 0;
    for (u8 t = 0; t < 2u; ++t) {
        if (m_treeChanges[t] > std::max<u32>(64u, m_trees[t].proxyCount() / 4u)) {
            m_trees[t].rebuild();
            m_treeChanges[t] = 0u;
            (t == kTreeStatic ? m_bpStats.staticRebuilds : m_bpStats.movableRebuilds) = 1u;
        }
    }
    m_bpStats.staticProxies  = m_trees[kTreeStatic].proxyCount();
    m_bpStats.movableProxies = m_trees[kTreeMovable].proxyCount();
    m_bpStats.parkedProxies  = static_cast<u32>(m_bodies.size()) - m_bpStats.staticProxies - m_bpStats.movableProxies;
    m_bpStats.staticHeight   = m_trees[kTreeStatic].height();
    m_bpStats.movableHeight  = m_trees[kTreeMovable].height();
}

usize PhysicsWorld::broadphaseBytes() const noexcept {
    return m_trees[kTreeStatic].capacityBytes() + m_trees[kTreeMovable].capacityBytes() +
           m_proxies.capacity() * sizeof(ProxyRecord) + m_proxyQueue.capacity() * sizeof(u32) +
           m_queriers.capacity() * sizeof(u32) + m_pairKeys.capacity() * sizeof(u64);
}

void PhysicsWorld::computeBroadphasePairs(std::vector<BroadphasePair>& outPairs) {
    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsBroadphase);

    m_bpStats.proxiesRefreshed  = 0;
    m_bpStats.proxiesReinserted = 0;
    m_bpStats.treeTransfers     = 0;
    m_bpStats.candidates        = 0;
    const bool useTree = usesTreePairs();
    // Auto on a small world keeps the trees lazy: nothing reads them but
    // queries, which test queued bodies directly (at most ~256 here).
    if (useTree || m_config.broadphaseMode == BroadphaseMode::BruteForce) {
        updateBroadphase();
    }
    m_bpStats.treePairs = useTree;
    if (!useTree) {
        computeBroadphasePairsReference(outPairs);
        m_bpStats.queriers = static_cast<u32>(m_queriers.size());
        m_bpStats.pairs    = static_cast<u32>(outPairs.size());
        return;
    }

    // Candidates come from two simultaneous tree descents: the movable tree
    // against itself (each unordered leaf pair once) and the movable tree
    // against the static tree. Static-static pairs are never visited. The
    // leaf test (fat boxes) is a superset; the exact test below is the
    // oracle's AABB::overlaps on the same tight boxes plus its mass rule
    // (at least one finite-mass body) and the filters, so the set is identical.
    m_pairKeys.clear();
    u32 candidates = 0;
    const ProxyRecord* const proxies = m_proxies.data();
    auto consider = [&](u32 slotA, u32 slotB) {
        ++candidates;
        const ProxyRecord& a = proxies[slotA];
        const ProxyRecord& b = proxies[slotB];
        if ((a.querierIndex != kNoQuerier || b.querierIndex != kNoQuerier) && a.tight.overlaps(b.tight) &&
            CollisionFilter::shouldCollide(a.filter, b.filter)) {
            m_pairKeys.push_back(pairKey(denseOf(slotA), denseOf(slotB)));
        }
    };
    m_trees[kTreeMovable].queryPairs(consider);
    m_trees[kTreeMovable].queryPairs(m_trees[kTreeStatic], consider);

    // Canonical order: (indexA, indexB) ascending, as the quadratic loop.
    std::sort(m_pairKeys.begin(), m_pairKeys.end());
    outPairs.resize(m_pairKeys.size());
    for (usize k = 0; k < m_pairKeys.size(); ++k) {
        outPairs[k] = BroadphasePair{static_cast<u32>(m_pairKeys[k] >> 32u), static_cast<u32>(m_pairKeys[k])};
    }
    m_bpStats.queriers   = static_cast<u32>(m_queriers.size());
    m_bpStats.candidates = candidates;
    m_bpStats.pairs      = static_cast<u32>(outPairs.size());
}

// Pairs of one substep when most of the world is at rest (v0.5.1): instead of
// descending both trees for every overlapping pair, each active body (awake
// dynamic or kinematic in motion) queries the trees with its own box. A
// sleeper it finds wakes and joins the list, so the wake-up reaches the whole
// island here. The result holds every pair with at least one active body, in
// canonical order: exactly the pairs of computeBroadphasePairs() that the
// narrowphase and the sleep islands use, since a pair of two bodies that do
// not move is never solved. Returns false (and does nothing) when the full
// pair list is the cheaper or the only way (few bodies, most of them active).
bool PhysicsWorld::computeActivePairs() {
    if (!usesTreePairs()) {
        return false;
    }
    const usize bodyCount = m_bodies.size();
    u8* const activity    = m_activity.data();
    m_activeScratch.clear();
    for (usize i = 0; i < bodyCount; ++i) {
        if ((activity[i] & 1u) != 0u) {
            m_activeScratch.push_back(static_cast<u32>(i));
        }
    }
    // One query per body costs more than that body's share of a simultaneous
    // descent (about 1.4x, v0.4 measurements): worth it below a quarter.
    if (m_activeScratch.size() * 4u > m_trees[kTreeMovable].proxyCount()) {
        return false;
    }

    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsBroadphase);
    m_bpStats.proxiesRefreshed  = 0;
    m_bpStats.proxiesReinserted = 0;
    m_bpStats.treeTransfers     = 0;
    updateBroadphase();
    m_bpStats.treePairs = true;

    m_pairKeys.clear();
    m_activeScratch.reserve(bodyCount); // sleepers that wake are appended below
    u32 candidates = 0;
    const ProxyRecord* const proxies = m_proxies.data();
    for (usize k = 0; k < m_activeScratch.size(); ++k) {
        const u32 dense         = m_activeScratch[k];
        const u32 slot          = m_bodies.slotIndexAt(dense);
        const ProxyRecord& self = proxies[slot];
        if (self.tree == kTreeNone) {
            continue; // NaN bounds: overlaps nothing
        }
        const bool selfFinite = self.querierIndex != kNoQuerier;
        auto consider = [&](u32 otherSlot) {
            if (otherSlot == slot) {
                return true;
            }
            ++candidates;
            const ProxyRecord& other = proxies[otherSlot];
            if ((selfFinite || other.querierIndex != kNoQuerier) && self.tight.overlaps(other.tight) &&
                CollisionFilter::shouldCollide(self.filter, other.filter)) {
                const u32 otherDense = denseOf(otherSlot);
                if (activity[otherDense] == kAsleep) {
                    RigidBody& sleeper = m_bodies.atDense(otherDense);
                    sleeper.wakeUp();
                    sleeper.updateWorldInertia();
                    activity[otherDense] = kAwake;
                    --m_sleepingCount;
                    ++m_wokenPending;
                    m_activeScratch.push_back(otherDense); // capacity reserved above
                }
                // Two active bodies find each other from both sides: keep one.
                if ((activity[otherDense] & 1u) == 0u || dense < otherDense) {
                    m_pairKeys.push_back(pairKey(dense, otherDense));
                }
            }
            return true;
        };
        m_trees[kTreeMovable].query(self.tight, consider);
        if (selfFinite) { // no pair forms between a kinematic and a static body
            m_trees[kTreeStatic].query(self.tight, consider);
        }
    }

    std::sort(m_pairKeys.begin(), m_pairKeys.end());
    m_broadphasePairs.resize(m_pairKeys.size());
    for (usize k = 0; k < m_pairKeys.size(); ++k) {
        m_broadphasePairs[k] = BroadphasePair{static_cast<u32>(m_pairKeys[k] >> 32u), static_cast<u32>(m_pairKeys[k])};
    }
    m_bpStats.queriers   = static_cast<u32>(m_queriers.size());
    m_bpStats.candidates = candidates;
    m_bpStats.pairs      = static_cast<u32>(m_broadphasePairs.size());
    return true;
}

void PhysicsWorld::computeBroadphasePairsReference(std::vector<BroadphasePair>& outPairs) {
    outPairs.clear();
    const std::span<const RigidBody> bodies = m_bodies.dense();
    const usize count = bodies.size();
    if (count < 2) {
        return;
    }

    // Every element in [0, count) is overwritten before use. A local pointer
    // (not the member vector) lets the compiler keep it in a register across
    // outPairs.push_back, which could otherwise alias *this.
    m_boundsScratch.resize(count);
    AABB* const worldBounds = m_boundsScratch.data();
    for (usize i = 0; i < count; ++i) {
        worldBounds[i] = bodies[i].collider.computeWorldAABB(
            bodies[i].position, bodies[i].rotation);
    }

    // Same pairs in the same (i, j) order as v0.2. The six comparisons of
    // AABB::overlaps are evaluated together, as two packed compares, instead
    // of a chain of up to six conditional branches:
    //   A.min <= B.max  (x, y, z)   and   B.min <= A.max  (x, y, z).
    // "a >= b" and "b <= a" agree for every input, NaN included (both false),
    // so the predicate is exactly AABB::overlaps. The branch chain made this
    // O(N^2) loop depend on where the linker placed it: the same instructions
    // ran 6% to 14% slower when shifted by 32 bytes relative to a 64-byte line
    // (v0.3.0 closure). With one rarely taken branch per pair it no longer
    // does, and overlap is tested before the mass filter so body records are
    // only read for the few pairs that overlap.
    static_assert(sizeof(AABB) == 24u && offsetof(AABB, max) == 12u, "packed loads below read min and max as six floats");
    const char* const boundsBytes = reinterpret_cast<const char*>(worldBounds);
    for (usize i = 0; i < count; ++i) {
        const bool finiteA = bodies[i].hasFiniteMass();
        const AABB boundsA = worldBounds[i];
        const __m128 aMax = _mm_setr_ps(boundsA.max.x, boundsA.max.y, boundsA.max.z, 0.0f); // lanes 0..2
        const __m128 aMin = _mm_setr_ps(0.0f, boundsA.min.x, boundsA.min.y, boundsA.min.z); // lanes 1..3
        for (usize j = i + 1; j < count; ++j) {
            // Two overlapping 16-byte views of the 24-byte box, both inside it:
            //   bytes 0..15 = (min.x, min.y, min.z, max.x), bytes 8..23 = (min.z, max.x, max.y, max.z).
            __m128 lo, hi;
            std::memcpy(&lo, boundsBytes + j * sizeof(AABB), sizeof(lo));
            std::memcpy(&hi, boundsBytes + j * sizeof(AABB) + 8u, sizeof(hi));
            const int minLeMax = _mm_movemask_ps(_mm_cmple_ps(lo, aMax)); // bits 0..2: B.min <= A.max
            const int maxGeMin = _mm_movemask_ps(_mm_cmple_ps(aMin, hi)); // bits 1..3: A.min <= B.max
            if ((minLeMax & (maxGeMin >> 1) & 7) != 7) {
                continue;
            }
            if (!finiteA && !bodies[j].hasFiniteMass()) {
                continue;
            }
            if (!CollisionFilter::shouldCollide(bodies[i].filter, bodies[j].filter)) {
                continue;
            }
            outPairs.push_back(BroadphasePair{static_cast<u32>(i), static_cast<u32>(j)});
        }
    }
}

void PhysicsWorld::detectCollisions() {
    m_manifolds.clear();
    m_kinematicManifolds             = 0;
    m_stepStats.manifolds            = 0;
    m_stepStats.warmStartedManifolds = 0;
    m_stepStats.activePairs          = 0;
    m_stepStats.contactPoints        = 0;
    // Sleepers reached by something active wake before any contact is built,
    // so they enter this substep with all their contacts, supports included.
    // With few active bodies the pairs come from one tree query per active
    // body, which wakes sleepers as it finds them; otherwise from the full
    // pair list followed by the propagation pass.
    // v0.6.6: a wake-up also crosses joints, which need not overlap. A body
    // that a joint wakes after the pairs were found may touch other sleepers,
    // so the pairs are found again; that happens only in the substep in which
    // a jointed sleeper wakes.
    const bool jointWake = m_sleepingCount != 0u && !m_joints.empty();
    if (jointWake) {
        wakeThroughJoints();
    }
    for (;;) {
        if (!computeActivePairs()) {
            computeBroadphasePairs(m_broadphasePairs);
            if (!m_broadphasePairs.empty() && m_sleepingCount != 0u) {
                propagateWakeUps();
            }
        }
        if (!jointWake || m_sleepingCount == 0u || !wakeThroughJoints()) {
            break;
        }
    }
    if (m_broadphasePairs.empty()) {
        return;
    }
    if (m_jointFilterDirty) {
        rebuildJointFilter();
    }
    const bool jointFilter = !m_jointFilterKeys.empty();

    AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsNarrowphase);

    const std::span<RigidBody> bodies = m_bodies.dense();
    const u8* const activity          = m_activity.data();
    u32 activePairs = 0, contactPoints = 0;
    for (const BroadphasePair& pair : m_broadphasePairs) {
        // A pair without an awake dynamic body has nothing to solve: both
        // sides keep their pose (asleep, static, kinematic). After the
        // propagation above no sleeping body is paired with an active one,
        // so no manifold ever holds a sleeping body.
        if (activity[pair.indexA] != kAwake && activity[pair.indexB] != kAwake) {
            continue;
        }
        if (jointFilter && jointsForbid(pair.indexA, pair.indexB)) {
            continue; // v0.6.6: jointed and not meant to collide with each other
        }
        ++activePairs;
        RigidBody& a = bodies[pair.indexA];
        RigidBody& b = bodies[pair.indexB];

        // v0.6.6: a compound touches through its children, one manifold each.
        if (!a.collider.isConvex() || !b.collider.isConvex()) {
            ContactManifold many[Narrowphase::kMaxPairManifolds];
            const u32 count = Narrowphase::collideAll(a, b, m_config.gravity, many, Narrowphase::kMaxPairManifolds);
            for (u32 k = 0; k < count; ++k) {
                contactPoints += addManifold(many[k], pair);
            }
            continue;
        }

        ContactManifold manifold{};
        if (!Narrowphase::collide(a, b, m_config.gravity, manifold)) {
            continue;
        }
        contactPoints += addManifold(manifold, pair);
    }
    m_stepStats.manifolds     = static_cast<u32>(m_manifolds.size());
    m_stepStats.activePairs   = activePairs;
    m_stepStats.contactPoints = contactPoints;
}

// Gives a manifold of the narrowphase its identity, the impulses it had in
// the last substep (warm start) and its place in the list of this one.
// Returns its number of points.
u32 PhysicsWorld::addManifold(ContactManifold& manifold, const BroadphasePair& pair) {
    const RigidBody& a = m_bodies.atDense(pair.indexA);
    const RigidBody& b = m_bodies.atDense(pair.indexB);
    {
        manifold.indexA = pair.indexA;
        manifold.indexB = pair.indexB;
        manifold.bodyA  = m_bodies.handleAt(pair.indexA);
        manifold.bodyB  = m_bodies.handleAt(pair.indexB);
        // Exactly one kinematic body means kinematic against dynamic (no pair
        // forms without a finite mass). Marked for limitKinematicPush().
        if ((a.type == BodyType::Kinematic) != (b.type == BodyType::Kinematic)) {
            manifold.normalImpulseLimit = -1.0f;
            ++m_kinematicManifolds;
        }

        // Match cached impulses for Warm-Starting
        if (m_config.enableWarmStarting) {
            if (const CachedManifold* cachedPtr = findCachedManifold(manifold.bodyA, manifold.bodyB, manifold.featureId)) {
                const CachedManifold& cached = *cachedPtr;
                ++m_stepStats.warmStartedManifolds;
                // v0.5.1: the cached impulses are carried over whole. Until
                // v0.5.0 they were scaled by 0.85, which made every resting
                // load leak 15% per step for the iterations to find again:
                //  - tall stacks never held their full load, sank and crept
                //    sideways until they fell (a column of 8 crates and the
                //    11-row pyramid collapsed within 15 s);
                //  - a kinematic body pressing a dynamic one against
                //    something that cannot move adds impulse in every
                //    iteration, but that growth and the leak balanced at
                //    about 107 x mass x speed: below ~2 cm/s the impulse
                //    never reached its limit, the contact never yielded and
                //    the position solver sank the body into the obstacle
                //    (backlog P12). Undecayed, an infeasible push reaches the
                //    limit after about 1 mm of travel at any speed.
                // The accumulated-impulse clamps of the solver remove a stale
                // warm start within the first iteration, as before.
                for (u32 p = 0; p < manifold.pointCount; ++p) {
                    ContactPoint& cp = manifold.points[p];
                    for (u32 c = 0; c < cached.pointCount; ++c) {
                        if ((cp.position - cached.points[c].position).lengthSquared() < kCacheMatchDistSq) {
                            cp.normalImpulse   = cached.points[c].normalImpulse;
                            cp.tangentImpulse1 = cached.points[c].tangentImpulse1;
                            cp.tangentImpulse2 = cached.points[c].tangentImpulse2;
                            break;
                        }
                    }
                }
            }
        }

        m_manifolds.push_back(manifold);
    }
    return manifold.pointCount;
}

void PhysicsWorld::rebuildManifoldCache() {
    // Same content as the v0.2 unordered_map (one entry per manifold, keyed by
    // body pair), stored in two reused vectors and binary searched; std::sort
    // works in place, so no allocation once capacities have settled.
    m_cacheEntries.clear();
    m_cacheKeys.clear();
    for (const ContactManifold& m : m_manifolds) {
        CachedManifold cached{};
        cached.pointCount = m.pointCount;
        for (u32 i = 0; i < m.pointCount; ++i) {
            cached.points[i].position        = m.points[i].position;
            cached.points[i].normalImpulse   = m.points[i].normalImpulse;
            cached.points[i].tangentImpulse1 = m.points[i].tangentImpulse1;
            cached.points[i].tangentImpulse2 = m.points[i].tangentImpulse2;
        }
        const bool aIsLo     = m.bodyA.index < m.bodyB.index;
        cached.generationLo  = aIsLo ? m.bodyA.generation : m.bodyB.generation;
        cached.generationHi  = aIsLo ? m.bodyB.generation : m.bodyA.generation;
        m_cacheKeys.push_back(CacheKey{makePairKey(m.bodyA, m.bodyB), static_cast<u32>(m_cacheEntries.size()), m.featureId});
        m_cacheEntries.push_back(cached);
    }
    // By pair, then by feature (v0.6.6). Two convex bodies have one manifold
    // with feature 0, so for them this is the order it always was.
    std::sort(m_cacheKeys.begin(), m_cacheKeys.end(), [](const CacheKey& l, const CacheKey& r) {
        return l.key < r.key || (l.key == r.key && l.feature < r.feature);
    });
}

const PhysicsWorld::CachedManifold* PhysicsWorld::findCachedManifold(BodyHandle a, BodyHandle b, u32 feature) const noexcept {
    const u64 key = makePairKey(a, b);
    const auto it = std::lower_bound(m_cacheKeys.begin(), m_cacheKeys.end(), key, [feature](const CacheKey& entry, u64 k) {
        return entry.key < k || (entry.key == k && entry.feature < feature);
    });
    if (it == m_cacheKeys.end() || it->key != key || it->feature != feature) {
        return nullptr;
    }
    const CachedManifold& cached = m_cacheEntries[it->entry];
    const bool aIsLo = a.index < b.index;
    const u32 genLo  = aIsLo ? a.generation : b.generation;
    const u32 genHi  = aIsLo ? b.generation : a.generation;
    // A slot reused by a different body must not inherit the old impulses.
    if (cached.generationLo != genLo || cached.generationHi != genHi) {
        return nullptr;
    }
    return &cached;
}

void PhysicsWorld::limitKinematicPush(f32 dt) {
    // v0.5 (backlog P3). A kinematic body has infinite mass, so pressing a
    // dynamic body against something that cannot move is an infeasible pair
    // of constraints. Sequential impulses answer it by growing both
    // accumulated impulses every iteration and every step (warm start), and
    // that stored impulse comes out as velocity the moment the two sides stop
    // cancelling. Each kinematic-dynamic manifold is therefore given the
    // budget a real push needs: stop the dynamic body's approach (restitution
    // included) plus kinematicPushAcceleration on its mass for this step,
    // split over the contact points. Beyond it the contact yields, the rest
    // of the problem is feasible again and the solver converges.
    //
    // The approach speed is read here, before any manifold is warm started:
    // inside preStepConstraints the bodies already carry the cached impulses
    // of earlier manifolds, and a budget measured from those would feed the
    // stored impulse back into its own limit.
    const bool bounded = std::isfinite(m_config.kinematicPushAcceleration);
    const f32 pushDv   = bounded ? std::max(m_config.kinematicPushAcceleration, 0.0f) * dt : 0.0f;
    for (ContactManifold& m : m_manifolds) {
        if (!(m.normalImpulseLimit < 0.0f)) {
            continue; // not marked by detectCollisions
        }
        m.normalImpulseLimit = std::numeric_limits<f32>::infinity();
        if (!bounded || m.pointCount == 0u) {
            continue;
        }
        const RigidBody& a = m_bodies.atDense(m.indexA);
        const RigidBody& b = m_bodies.atDense(m.indexB);
        f32 approach = 0.0f;
        for (u32 i = 0; i < m.pointCount; ++i) {
            const math::Vec3& p = m.points[i].position;
            approach = std::max(approach, -math::Vec3::dot(b.velocityAtPoint(p) - a.velocityAtPoint(p), m.normal));
        }
        const RigidBody& dynamicBody = (a.type == BodyType::Kinematic) ? b : a;
        const f32 budget = dynamicBody.mass * (approach * (1.0f + m.materialProps.restitution) + pushDv);
        if (!std::isfinite(budget)) {
            continue;
        }
        // The budget belongs to the manifold, not to each point: a body leaning
        // on one corner needs all of it there.
        m.normalImpulseLimit = budget;
        f32 cached = 0.0f;
        for (u32 i = 0; i < m.pointCount; ++i) {
            cached += m.points[i].normalImpulse;
        }
        if (cached > budget) { // the cached impulses may exceed this step's budget
            const f32 scale = budget / cached;
            for (u32 i = 0; i < m.pointCount; ++i) {
                m.points[i].normalImpulse *= scale;
            }
        }
    }
}

void PhysicsWorld::preStepConstraints(f32 dt) {
    if (m_kinematicManifolds != 0u) {
        limitKinematicPush(dt);
    }
    // Pass 1 (v0.5.1, backlog P11): everything that reads body velocities is
    // decided for every manifold before any warm-start impulse is applied.
    // In a single loop the second manifold of a body saw the velocity its
    // first manifold had just warm started, without the opposing warm start
    // of the manifolds still to come: a compressed, resting contact then
    // looked like an impact (spurious restitution) or like a separation (its
    // cached impulses were thrown away every step).
    for (ContactManifold& m : m_manifolds) {
        const RigidBody& a = m_bodies.atDense(m.indexA);
        const RigidBody& b = m_bodies.atDense(m.indexB);

        // Gravity normal delta added during Phase 1 (removed from bounce velocity to preserve exact energy)
        f32 gravityAlongN = 0.0f;
        if (!a.hasGravityOverride && !b.hasGravityOverride) {
            const f32 gravScaleDiff = (b.hasFiniteMass() ? b.gravityScale : 0.0f) -
                                      (a.hasFiniteMass() ? a.gravityScale : 0.0f);
            gravityAlongN = math::Vec3::dot(m_config.gravity * (gravScaleDiff * dt), m.normal);
        } else {
            // v0.6: under local gravity the two bodies may not even share a
            // direction; the difference of what each one was given this step.
            const math::Vec3 gravityB = b.hasFiniteMass() ? b.effectiveGravity(m_config.gravity) : math::Vec3::zero();
            const math::Vec3 gravityA = a.hasFiniteMass() ? a.effectiveGravity(m_config.gravity) : math::Vec3::zero();
            gravityAlongN = math::Vec3::dot((gravityB - gravityA) * dt, m.normal);
        }

        // v0.6.1: is this a contact somebody listens to, struck hard at any
        // of its points? Reads what the loop below computes anyway and writes
        // nothing a body uses.
        const bool listened = a.reportImpacts || b.reportImpacts;
        bool struck         = false;
        m_contactListeners  = m_contactListeners || a.reportContacts || b.reportContacts; // v0.6.6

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

            // Impact velocity after integration, before any warm start
            const math::Vec3 vRel = b.velocityAtPoint(cp.position) - a.velocityAtPoint(cp.position);
            const f32 vRelN       = math::Vec3::dot(vRel, m.normal);
            struck = struck || (listened && gravityAlongN - vRelN > m_config.impactSpeedThreshold);

            if (vRelN < -m_config.restitutionVelocityThreshold) {
                const f32 impactVelWithoutStepGravity = std::min(vRelN - gravityAlongN, 0.0f);
                cp.velocityBias = m.materialProps.restitution * impactVelWithoutStepGravity;
                // Elastic impact frame: solve fresh bounce impulse rather than warm-starting resting load
                cp.normalImpulse   = 0.0f;
                cp.tangentImpulse1 = 0.0f;
                cp.tangentImpulse2 = 0.0f;
            } else {
                cp.velocityBias = 0.0f;
                // Separating contact: clear stale cached impulses. Gravity
                // applied in this step that pulls the pair apart (a body
                // under a ceiling or under a kinematic press) is not a
                // separation: 8 cm/s per step at 1 g would clear the impulse
                // of a loaded contact every step, and a press coming down
                // slowly could never build up to its limit and yield (P12).
                if (vRelN - std::max(gravityAlongN, 0.0f) > 0.05f) {
                    cp.normalImpulse   = 0.0f;
                    cp.tangentImpulse1 = 0.0f;
                    cp.tangentImpulse2 = 0.0f;
                }
            }
        }

        if (struck) {
            // Described at the centre of the contact patch: what the two
            // bodies as wholes bring to it. A face landing flat presents its
            // whole mass there; a corner, the part of it that does not simply
            // start to turn.
            math::Vec3 centre{};
            for (u32 i = 0; i < m.pointCount; ++i) {
                centre += m.points[i].position;
            }
            centre         = centre / static_cast<f32>(m.pointCount);
            const f32 invK = computeEffectiveInvMass(a, b, centre - a.position, centre - b.position, m.normal);
            const f32 vA   = math::Vec3::dot(a.velocityAtPoint(centre), m.normal);
            const f32 vB   = math::Vec3::dot(b.velocityAtPoint(centre), m.normal);
            ContactImpact impact{};
            impact.bodyA         = m.bodyA;
            impact.bodyB         = m.bodyB;
            impact.point         = centre;
            impact.normal        = m.normal;
            impact.closingSpeed  = std::max(gravityAlongN - (vB - vA), 0.0f);
            impact.effectiveMass = invK > 1.0e-8f ? 1.0f / invK : 0.0f;
            impact.approachA     = vA;
            impact.approachB     = -vB;
            m_impacts.push_back(impact);
        }
    }

    // Pass 2: apply the warm-start impulses that survived pass 1.
    if (!m_config.enableWarmStarting) {
        return;
    }
    for (const ContactManifold& m : m_manifolds) {
        RigidBody& a = m_bodies.atDense(m.indexA);
        RigidBody& b = m_bodies.atDense(m.indexB);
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

void PhysicsWorld::solveVelocityConstraints() {
    // v0.5.1: this pass's share of the step's rolling resistance. The
    // resistance used to be applied whole in every pass, so its strength
    // followed velocityIterations (8 passes: half, 32: double). The step
    // total is now fixed and split evenly; at the reference count the share
    // is exactly the 0.035 of v0.5.0, so default behaviour is unchanged.
    const f32 rollPerIteration = kRollingResistancePerPass *
        (static_cast<f32>(kRollingReferencePasses) / static_cast<f32>(std::max(m_config.velocityIterations, 1u)));
    for (ContactManifold& m : m_manifolds) {
        RigidBody& a = m_bodies.atDense(m.indexA);
        RigidBody& b = m_bodies.atDense(m.indexB);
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
            if (m.normalImpulseLimit != std::numeric_limits<f32>::infinity()) {
                // Kinematic push: the points of the manifold share its budget.
                f32 others = 0.0f;
                for (u32 j = 0; j < m.pointCount; ++j) {
                    others += (j != i) ? m.points[j].normalImpulse : 0.0f;
                }
                cp.normalImpulse = std::min(cp.normalImpulse, std::max(m.normalImpulseLimit - others, 0.0f));
            }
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
                // v0.6.6: a capsule rolls like a sphere of its radius and
                // needs the same resistance, or one lying on the ground
                // never stops.
                if (!sphere.hasFiniteMass() || sphere.isSleeping || sphere.lockRotation ||
                    (sphere.collider.type != ColliderType::Sphere && sphere.collider.type != ColliderType::Capsule)) {
                    return;
                }
                const f32 wLen = sphere.angularVelocity.length();
                if (wLen <= 1.0e-5f) {
                    return;
                }
                // Rolling resistance coefficient proportional to surface deformation / dynamic friction
                const f32 rollCoeff        = rollPerIteration * m.materialProps.dynamicFriction * sphere.collider.radius;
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

bool PhysicsWorld::isSupported(BodyHandle id, const math::Vec3& up, f32 minUpDot) const noexcept {
    if (!(up.lengthSquared() > 1.0e-12f)) { // zero or NaN: no direction to be held along
        return false;
    }
    for (const ContactManifold& m : m_manifolds) {
        if (m.pointCount == 0) continue;
        // The normal points A -> B: it holds B along itself and A against itself.
        if (m.bodyB == id) {
            if (math::Vec3::dot(m.normal, up) >= minUpDot) {
                return true;
            }
        } else if (m.bodyA == id) {
            if (-math::Vec3::dot(m.normal, up) >= minUpDot) {
                return true;
            }
        }
    }
    return false;
}

bool PhysicsWorld::isGrounded(BodyHandle id, f32 minUpDot) const noexcept {
    const RigidBody* body = m_bodies.get(id);
    if (body == nullptr) {
        return false;
    }
    const math::Vec3 g = body->effectiveGravity(m_config.gravity);
    const f32 length   = g.length();
    if (!(length > 1.0e-6f)) {
        return false; // weightless: nothing is "down"
    }
    return isSupported(id, -(g / length), minUpDot);
}

// ---------------------------------------------------------------------------
// Spatial queries (v0.4). Tree leaves of queued slots are stale and skipped;
// those bodies are tested directly from the queue with their current state.
// ---------------------------------------------------------------------------
RaycastHit PhysicsWorld::raycast(
    const math::Vec3& origin,
    const math::Vec3& direction,
    f32 maxDistance,
    BodyHandle ignoreBody) const noexcept {
    QueryFilter filter{};
    filter.ignoreBody = ignoreBody;
    return raycast(origin, direction, maxDistance, filter);
}

RaycastHit PhysicsWorld::raycast(
    const math::Vec3& origin,
    const math::Vec3& direction,
    f32 maxDistance,
    const QueryFilter& filter) const noexcept {

    const math::Vec3 dirNorm = direction.normalized();
    if (dirNorm.lengthSquared() < 1.0e-6f) {
        return {};
    }
    RaycastHit closest{};
    closest.distance = maxDistance;
    if (!isFinite(origin) || !isFinite(dirNorm) || !(maxDistance >= 0.0f)) {
        return closest;
    }

    u32 closestDense = 0;
    // Same acceptance as the v0.3 linear loop: the minimum distance wins and,
    // among equal distances, the highest dense index.
    auto consider = [&](const RigidBody& body, u32 dense, BodyHandle handle) noexcept {
        RaycastHit candidate{};
        if (!Narrowphase::raycastBody(body, origin, dirNorm, closest.distance, candidate)) {
            return;
        }
        if (!closest.hit || candidate.distance < closest.distance ||
            (candidate.distance == closest.distance && dense > closestDense)) {
            closest      = candidate;
            closest.body = handle;
            closestDense = dense;
        }
    };

    const math::Vec3 noInflate{0.0f, 0.0f, 0.0f};
    for (const DynamicAabbTree& tree : m_trees) {
        tree.raycast(origin, dirNorm, closest.distance, noInflate, [&](u32 slot, f32) noexcept {
            const ProxyRecord& rec  = m_proxies[slot];
            const BodyHandle handle = handleOfSlot(slot);
            if (rec.queued == 0u && handle != filter.ignoreBody && filter.acceptsFilter(rec.bodyType, rec.filter)) {
                { const u32 dense = denseOf(slot); consider(m_bodies.atDense(dense), dense, handle); }
            }
            return closest.distance;
        });
    }
    for (const u32 slot : m_proxyQueue) {
        const ProxyRecord& rec = m_proxies[slot];
        if (rec.generation == 0u) continue;
        const RigidBody& body   = m_bodies.atDense(denseOf(slot));
        const BodyHandle handle = handleOfSlot(slot);
        if (handle != filter.ignoreBody && filter.acceptsFilter(body.type, body.filter)) {
            consider(body, denseOf(slot), handle);
        }
    }
    return closest;
}

template <typename Exact>
usize PhysicsWorld::overlapQuery(const AABB& bounds, const QueryFilter& filter, std::vector<BodyHandle>& out,
                                 Exact&& exact) const {
    out.clear();
    if (hasNaN(bounds)) {
        return 0;
    }
    for (const DynamicAabbTree& tree : m_trees) {
        tree.query(bounds, [&](u32 slot) {
            const ProxyRecord& rec  = m_proxies[slot];
            const BodyHandle handle = handleOfSlot(slot);
            if (rec.queued == 0u && handle != filter.ignoreBody && filter.acceptsFilter(rec.bodyType, rec.filter) &&
                exact(m_bodies.atDense(denseOf(slot)), rec.tight)) {
                out.push_back(handle);
            }
            return true;
        });
    }
    for (const u32 slot : m_proxyQueue) {
        const ProxyRecord& rec = m_proxies[slot];
        if (rec.generation == 0u) continue;
        const RigidBody& body   = m_bodies.atDense(denseOf(slot));
        const BodyHandle handle = handleOfSlot(slot);
        if (handle != filter.ignoreBody && filter.acceptsFilter(body.type, body.filter) &&
            exact(body, body.collider.computeWorldAABB(body.position, body.rotation))) {
            out.push_back(handle);
        }
    }
    return out.size();
}

usize PhysicsWorld::overlapAabb(const AABB& box, std::vector<BodyHandle>& out, const QueryFilter& filter) const {
    return overlapQuery(box, filter, out, [&](const RigidBody&, const AABB& tight) { return tight.overlaps(box); });
}

usize PhysicsWorld::overlapSphere(const math::Vec3& center, f32 radius, std::vector<BodyHandle>& out,
                                  const QueryFilter& filter) const {
    if (!isFinite(center) || !(radius >= 0.0f) || !std::isfinite(radius)) {
        out.clear();
        return 0;
    }
    const AABB bounds{center - math::Vec3{radius}, center + math::Vec3{radius}};
    return overlapQuery(bounds, filter, out, [&](const RigidBody& body, const AABB&) {
        return SpatialQuery::overlapSphere(body, center, radius);
    });
}

usize PhysicsWorld::overlapCapsule(const Capsule& capsule, std::vector<BodyHandle>& out, const QueryFilter& filter) const {
    if (!isFinite(capsule.pointA) || !isFinite(capsule.pointB) || !(capsule.radius >= 0.0f) ||
        !std::isfinite(capsule.radius)) {
        out.clear();
        return 0;
    }
    return overlapQuery(capsule.bounds(), filter, out, [&](const RigidBody& body, const AABB&) {
        return SpatialQuery::overlapCapsule(body, capsule);
    });
}

usize PhysicsWorld::overlapBox(const math::Vec3& center, const math::Vec3& halfExtents, const math::Quat& rotation,
                               std::vector<BodyHandle>& out, const QueryFilter& filter) const {
    const math::Quat q = rotation.normalized();
    const bool validExtents = halfExtents.x >= 0.0f && halfExtents.y >= 0.0f && halfExtents.z >= 0.0f;
    if (!isFinite(center) || !isFinite(halfExtents) || !validExtents ||
        !std::isfinite(q.x + q.y + q.z + q.w)) {
        out.clear();
        return 0;
    }
    const AABB bounds = Collider::makeBox(halfExtents).computeWorldAABB(center, q);
    return overlapQuery(bounds, filter, out, [&](const RigidBody& body, const AABB&) {
        return SpatialQuery::overlapBox(body, center, halfExtents, q);
    });
}

ShapeCastHit PhysicsWorld::sphereCast(const math::Vec3& center, f32 radius, const math::Vec3& direction,
                                      f32 maxDistance, const QueryFilter& filter) const noexcept {
    return capsuleCast(Capsule::sphere(center, radius), direction, maxDistance, filter);
}

ShapeCastHit PhysicsWorld::capsuleCast(const Capsule& capsule, const math::Vec3& direction,
                                       f32 maxDistance, const QueryFilter& filter) const noexcept {
    const math::Vec3 dirNorm = direction.normalized();
    if (dirNorm.lengthSquared() < 1.0e-6f || !isFinite(dirNorm) || !isFinite(capsule.pointA) ||
        !isFinite(capsule.pointB) || !(capsule.radius >= 0.0f) || !std::isfinite(capsule.radius) ||
        !(maxDistance >= 0.0f) || !std::isfinite(maxDistance)) {
        return {};
    }

    ShapeCastHit closest{};
    f32 best         = maxDistance;
    u32 closestDense = 0;
    auto consider = [&](const RigidBody& body, u32 dense, BodyHandle handle) noexcept {
        ShapeCastHit candidate{};
        if (!SpatialQuery::castCapsule(body, capsule, dirNorm, best, candidate)) {
            return;
        }
        if (!closest.hit || candidate.distance < best || (candidate.distance == best && dense > closestDense)) {
            closest      = candidate;
            closest.body = handle;
            closestDense = dense;
            best         = candidate.distance;
        }
    };

    // Sweep the AABB of the capsule: its centre travels along the ray and
    // every node is inflated by the half extents (Minkowski sum of boxes).
    const AABB box          = capsule.bounds();
    const math::Vec3 center = (box.min + box.max) * 0.5f;
    const math::Vec3 half   = (box.max - box.min) * 0.5f;
    for (const DynamicAabbTree& tree : m_trees) {
        tree.raycast(center, dirNorm, best, half, [&](u32 slot, f32) noexcept {
            const ProxyRecord& rec  = m_proxies[slot];
            const BodyHandle handle = handleOfSlot(slot);
            if (rec.queued == 0u && handle != filter.ignoreBody && filter.acceptsFilter(rec.bodyType, rec.filter)) {
                { const u32 dense = denseOf(slot); consider(m_bodies.atDense(dense), dense, handle); }
            }
            return best;
        });
    }
    for (const u32 slot : m_proxyQueue) {
        const ProxyRecord& rec = m_proxies[slot];
        if (rec.generation == 0u) continue;
        const RigidBody& body   = m_bodies.atDense(denseOf(slot));
        const BodyHandle handle = handleOfSlot(slot);
        if (handle != filter.ignoreBody && filter.acceptsFilter(body.type, body.filter)) {
            consider(body, denseOf(slot), handle);
        }
    }
    return closest;
}

} // namespace agi
