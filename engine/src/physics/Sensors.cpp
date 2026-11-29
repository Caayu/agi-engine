// Sensors and contact events (v0.6.6): the part of PhysicsWorld that knows
// which bodies are inside which volumes and which reported bodies touch.
//
// Both are a PairTracker (agi/physics/PairTracker.hpp): a set of pairs kept
// from step to step, to which every substep adds what it found and from which
// it takes what it looked at and did not find. What is not looked at stays:
// a sleeping body inside a sensor is still inside, a sleeping pile is still
// touching, and neither costs anything.
//
// What is looked at, per substep:
//   sensors   bodies that moved by themselves (awake dynamic, kinematic in
//             motion) and bodies edited since the last substep, against a
//             small tree of the sensors; sensors that moved or were edited,
//             against the world (the ordinary overlap queries, which see
//             sleeping bodies and do not wake them)
//   contacts  the manifolds of the substep that involve a body with
//             RigidBody::reportContacts
//
// Events are produced once, when the step ends, so a body that crossed a
// sensor inside one step (several CCD substeps) is one Enter and one Exit.

#include "agi/physics/PhysicsWorld.hpp"
#include <algorithm>
#include <cmath>

namespace agi {

namespace {

constexpr f32 kSensorMargin = 0.05f; // fat box of a sensor in its tree

[[nodiscard]] bool hasNaN(const AABB& b) noexcept {
    return std::isnan(b.min.x) || std::isnan(b.min.y) || std::isnan(b.min.z) ||
           std::isnan(b.max.x) || std::isnan(b.max.y) || std::isnan(b.max.z);
}
[[nodiscard]] bool isFinite(const math::Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] bool validShape(const Collider& shape) noexcept {
    switch (shape.type) {
        case ColliderType::Sphere: return std::isfinite(shape.radius) && shape.radius > 0.0f;
        case ColliderType::Box:
            return isFinite(shape.halfExtents) && shape.halfExtents.x > 0.0f && shape.halfExtents.y > 0.0f &&
                   shape.halfExtents.z > 0.0f;
        case ColliderType::Capsule:
            return std::isfinite(shape.radius) && shape.radius > 0.0f && isFinite(shape.halfExtents);
        case ColliderType::Hull:
        case ColliderType::Compound:
            return false; // a sensor is a box, a sphere or a capsule
    }
    return false;
}

[[nodiscard]] Capsule sensorCapsule(const Sensor& sensor) noexcept {
    const math::Vec3 half = sensor.rotation.rotate({0.0f, sensor.shape.capsuleHalfHeight(), 0.0f});
    return {sensor.position - half, sensor.position + half, sensor.shape.radius};
}

// Exact test of a sensor's volume against a body's collider: the predicates
// of the spatial queries.
[[nodiscard]] bool sensorTouches(const Sensor& sensor, const RigidBody& body) noexcept {
    switch (sensor.shape.type) {
        case ColliderType::Sphere: return SpatialQuery::overlapSphere(body, sensor.position, sensor.shape.radius);
        case ColliderType::Box:
            return SpatialQuery::overlapBox(body, sensor.position, sensor.shape.halfExtents, sensor.rotation);
        case ColliderType::Capsule:
            return SpatialQuery::overlapCapsule(body, sensorCapsule(sensor));
        case ColliderType::Hull:
        case ColliderType::Compound:
            break;
    }
    return false;
}

[[nodiscard]] constexpr u64 makeKey(u32 high, u32 low) noexcept { return (static_cast<u64>(high) << 32u) | low; }
[[nodiscard]] constexpr u32 highOf(u64 key) noexcept { return static_cast<u32>(key >> 32u); }
[[nodiscard]] constexpr u32 lowOf(u64 key) noexcept { return static_cast<u32>(key); }

} // namespace

// ---------------------------------------------------------------------------
// Sensors: creation, removal, edits
// ---------------------------------------------------------------------------
SensorHandle PhysicsWorld::createSensor(const SensorDesc& desc) {
    const math::Quat rotation = desc.rotation.normalized();
    if (!validShape(desc.shape) || !isFinite(desc.position) ||
        !std::isfinite(rotation.x + rotation.y + rotation.z + rotation.w)) {
        return {};
    }
    Sensor sensor{};
    sensor.shape    = desc.shape;
    sensor.position = desc.position;
    sensor.rotation = rotation;
    sensor.filter   = desc.filter;
    sensor.userData = desc.userData;
    sensor.enabled  = desc.enabled;
    sensor.dirty    = true; // looked at whole by the next step: what is inside it enters then
    const SensorHandle handle = m_sensors.insert(sensor);
    Sensor& stored            = *m_sensors.get(handle);
    stored.proxy = m_sensorTree.createProxy(stored.shape.computeWorldAABB(stored.position, stored.rotation).expanded(kSensorMargin),
                                            handle.index);
    return handle;
}

bool PhysicsWorld::removeSensor(SensorHandle handle) {
    const Sensor* sensor = m_sensors.get(handle);
    if (sensor == nullptr) {
        return false;
    }
    // What was inside it leaves, told by the next step.
    const u64 userData = sensor->userData;
    m_sensorPairs.remove(
        [&](const detail::TrackedPair& p) noexcept { return highOf(p.key) == handle.index; },
        [&](const detail::TrackedPair& p) {
            SensorEvent event{};
            event.type     = SensorEventType::Exit;
            event.reason   = SensorExitReason::SensorRemoved;
            event.sensor   = handle;
            event.body     = BodyHandle{lowOf(p.key), p.generationB};
            event.userData = userData;
            m_pendingSensorEvents.push_back(event);
        });
    m_sensorTree.destroyProxy(sensor->proxy);
    m_sensors.erase(handle);
    return true;
}

bool PhysicsWorld::setSensorPose(SensorHandle handle, const math::Vec3& position, const math::Quat& rotation) noexcept {
    Sensor* sensor = m_sensors.get(handle);
    const math::Quat q = rotation.normalized();
    if (sensor == nullptr || !isFinite(position) || !std::isfinite(q.x + q.y + q.z + q.w)) {
        return false;
    }
    sensor->position = position;
    sensor->rotation = q;
    sensor->dirty    = true;
    const AABB tight = sensor->shape.computeWorldAABB(position, q);
    if (!DynamicAabbTree::contains(m_sensorTree.fatAabb(sensor->proxy), tight)) {
        m_sensorTree.moveProxy(sensor->proxy, tight.expanded(kSensorMargin));
    }
    return true;
}

Sensor* PhysicsWorld::getSensorMut(SensorHandle handle) noexcept {
    Sensor* sensor = m_sensors.get(handle);
    if (sensor != nullptr) {
        sensor->dirty = true; // shape, filter or enabled may change: the next step looks at it whole
    }
    return sensor;
}

usize PhysicsWorld::sensorOverlaps(SensorHandle handle, std::vector<BodyHandle>& out) const {
    out.clear();
    if (!m_sensors.contains(handle)) {
        return 0;
    }
    const std::vector<detail::TrackedPair>& pairs = m_sensorPairs.pairs();
    for (usize i = m_sensorPairs.lowerBound(makeKey(handle.index, 0u)); i < pairs.size() && highOf(pairs[i].key) == handle.index; ++i) {
        if ((pairs[i].flags & detail::PairTracker::kPresent) != 0u) {
            out.push_back(BodyHandle{lowOf(pairs[i].key), pairs[i].generationB});
        }
    }
    return out.size();
}

bool PhysicsWorld::sensorContains(SensorHandle sensor, BodyHandle body) const noexcept {
    if (!m_sensors.contains(sensor) || !m_bodies.contains(body)) {
        return false;
    }
    const detail::TrackedPair* pair = m_sensorPairs.find(makeKey(sensor.index, body.index));
    return pair != nullptr && pair->generationB == body.generation && (pair->flags & detail::PairTracker::kPresent) != 0u;
}

usize PhysicsWorld::contactPairs(std::vector<ContactPair>& out) const {
    out.clear();
    for (const detail::TrackedPair& p : m_contactPairs.pairs()) {
        if ((p.flags & detail::PairTracker::kPresent) != 0u) {
            out.push_back(ContactPair{BodyHandle{highOf(p.key), p.generationA}, BodyHandle{lowOf(p.key), p.generationB}, p.peak});
        }
    }
    return out.size();
}

bool PhysicsWorld::areTouching(BodyHandle a, BodyHandle b) const noexcept {
    if (!m_bodies.contains(a) || !m_bodies.contains(b)) {
        return false;
    }
    const u32 lo = std::min(a.index, b.index);
    const u32 hi = std::max(a.index, b.index);
    const detail::TrackedPair* pair = m_contactPairs.find(makeKey(lo, hi));
    return pair != nullptr && (pair->flags & detail::PairTracker::kPresent) != 0u;
}

// ---------------------------------------------------------------------------
// Edits of bodies
// ---------------------------------------------------------------------------

// A body that does not move by itself (static, kinematic at rest, asleep) was
// created, edited or teleported: the next substep looks at it. Only recorded
// while there are sensors; each slot at most once, so the list never grows
// past the slot count reserved in createBody().
void PhysicsWorld::touchForSensors(u32 slot) noexcept {
    if (m_slotSensorTouched[slot] == 0u) {
        m_slotSensorTouched[slot] = 1u;
        m_sensorTouched.push_back(slot);
    }
}

// A body is being removed: the pairs it was in end, told by the next step
// with the handle it had. The lists were given room for every tracked pair
// when the last step ended, so this does not allocate.
void PhysicsWorld::forgetBodyInEvents(BodyHandle body) noexcept {
    if (!m_sensorPairs.empty()) {
        m_sensorPairs.remove(
            [&](const detail::TrackedPair& p) noexcept { return lowOf(p.key) == body.index; },
            [&](const detail::TrackedPair& p) noexcept {
                SensorEvent event{};
                event.type   = SensorEventType::Exit;
                event.reason = SensorExitReason::BodyRemoved;
                event.sensor = SensorHandle{highOf(p.key), p.generationA};
                event.body   = body;
                if (const Sensor* sensor = m_sensors.get(event.sensor)) {
                    event.userData = sensor->userData;
                }
                m_pendingSensorEvents.push_back(event);
            });
    }
    if (!m_contactPairs.empty()) {
        m_contactPairs.remove(
            [&](const detail::TrackedPair& p) noexcept { return lowOf(p.key) == body.index || highOf(p.key) == body.index; },
            [&](const detail::TrackedPair& p) noexcept {
                ContactEvent event{};
                event.type        = ContactEventType::End;
                event.bodyRemoved = true;
                event.bodyA       = BodyHandle{highOf(p.key), p.generationA};
                event.bodyB       = BodyHandle{lowOf(p.key), p.generationB};
                m_pendingContactEvents.push_back(event);
            });
    }
}

// ---------------------------------------------------------------------------
// The step
// ---------------------------------------------------------------------------
void PhysicsWorld::beginEventStep() noexcept {
    m_sensorEvents.clear();
    m_contactEvents.clear();
    m_sensorPairs.beginStep();
    m_contactPairs.beginStep();
}

void PhysicsWorld::trackSubstep() {
    if (!m_sensors.empty() || !m_sensorPairs.empty() || !m_sensorTouched.empty()) {
        updateSensorPairs();
    }
    if (m_contactListeners || !m_contactPairs.empty() || !m_ccdTouches.empty()) {
        updateContactPairs();
    }
}

void PhysicsWorld::updateSensorPairs() {
    const u32 stamp = ++m_sensorStamp;
    if (!m_sensors.empty()) {
        const u8* const activity = m_activity.data();
        auto lookAtBody = [&](u32 dense) {
            const u32 slot = m_bodies.slotIndexAt(dense);
            if (m_slotSensorStamp[slot] == stamp) {
                return;
            }
            m_slotSensorStamp[slot] = stamp;
            const RigidBody& body = m_bodies.atDense(dense);
            const AABB box        = body.collider.computeWorldAABB(body.position, body.rotation);
            if (hasNaN(box)) {
                return; // overlaps nothing
            }
            const BodyHandle handle = m_bodies.handleAt(dense);
            m_sensorTree.query(box, [&](u32 sensorSlot) {
                const u32 sensorDense = m_sensors.denseIndexOfSlot(sensorSlot);
                const Sensor& sensor  = m_sensors.atDense(sensorDense);
                // A dirty sensor looks at everything itself, below.
                if (sensor.enabled && !sensor.dirty && handle != sensor.filter.ignoreBody &&
                    sensor.filter.acceptsFilter(body.type, body.filter) && sensorTouches(sensor, body)) {
                    m_sensorPairs.confirm(makeKey(sensorSlot, slot), m_sensors.handleAt(sensorDense).generation, handle.generation);
                }
                return true;
            });
        };
        const usize count = std::min(m_activity.size(), m_bodies.size());
        for (usize i = 0; i < count; ++i) {
            if ((activity[i] & 1u) != 0u) {
                lookAtBody(static_cast<u32>(i));
            }
        }
        for (const u32 slot : m_sensorTouched) {
            m_slotSensorTouched[slot] = 0u;
            if (m_proxies[slot].generation != 0u) { // still a body
                lookAtBody(denseOf(slot));
            }
        }
        m_sensorTouched.clear();

        for (usize i = 0; i < m_sensors.size(); ++i) {
            Sensor& sensor = m_sensors.atDense(i);
            if (!sensor.dirty) {
                continue;
            }
            sensor.dirty = false;
            sensor.stamp = stamp;
            // The shape may have been edited: the tree follows.
            const AABB tight = sensor.shape.computeWorldAABB(sensor.position, sensor.rotation);
            if (!DynamicAabbTree::contains(m_sensorTree.fatAabb(sensor.proxy), tight)) {
                m_sensorTree.moveProxy(sensor.proxy, tight.expanded(kSensorMargin));
            }
            if (!sensor.enabled || !validShape(sensor.shape)) {
                continue; // nothing is inside a sensor that is off
            }
            if (sensor.shape.type == ColliderType::Sphere) {
                overlapSphere(sensor.position, sensor.shape.radius, m_sensorScratch, sensor.filter);
            } else if (sensor.shape.type == ColliderType::Capsule) {
                overlapCapsule(sensorCapsule(sensor), m_sensorScratch, sensor.filter);
            } else {
                overlapBox(sensor.position, sensor.shape.halfExtents, sensor.rotation, m_sensorScratch, sensor.filter);
            }
            const SensorHandle handle = m_sensors.handleAt(i);
            for (const BodyHandle body : m_sensorScratch) {
                m_sensorPairs.confirm(makeKey(handle.index, body.index), handle.generation, body.generation);
            }
        }
    } else {
        for (const u32 slot : m_sensorTouched) {
            m_slotSensorTouched[slot] = 0u;
        }
        m_sensorTouched.clear();
    }

    // A pair nobody confirmed stays only if neither side was looked at.
    m_sensorPairs.endSubstep([&](const detail::TrackedPair& p) noexcept {
        const Sensor* sensor = m_sensors.get(SensorHandle{highOf(p.key), p.generationA});
        return sensor != nullptr && sensor->stamp != stamp && m_slotSensorStamp[lowOf(p.key)] != stamp;
    });
}

void PhysicsWorld::updateContactPairs() {
    const std::span<const RigidBody> bodies = m_bodies.dense();
    const u8* const activity                = m_activity.data();
    if (m_contactListeners) {
        for (const ContactManifold& m : m_manifolds) {
            if (!bodies[m.indexA].reportContacts && !bodies[m.indexB].reportContacts) {
                continue;
            }
            f32 impulse = 0.0f;
            for (u32 p = 0; p < m.pointCount; ++p) {
                impulse += m.points[p].normalImpulse;
            }
            const bool aLow = m.bodyA.index < m.bodyB.index;
            const BodyHandle lo = aLow ? m.bodyA : m.bodyB;
            const BodyHandle hi = aLow ? m.bodyB : m.bodyA;
            m_contactPairs.confirm(makeKey(lo.index, hi.index), lo.generation, hi.generation, impulse);
        }
    }
    // A swept body that was stopped at something touched it, though no
    // manifold of this substep says so (ContinuousCollision.cpp).
    for (const SweptTouch& touch : m_ccdTouches) {
        const bool aLow     = touch.bodyA.index < touch.bodyB.index;
        const BodyHandle lo = aLow ? touch.bodyA : touch.bodyB;
        const BodyHandle hi = aLow ? touch.bodyB : touch.bodyA;
        m_contactPairs.confirm(makeKey(lo.index, hi.index), lo.generation, hi.generation, touch.impulse);
    }
    // Not confirmed: still touching only if neither body was simulated (both
    // asleep, or asleep on something that does not move) and one still listens.
    m_contactPairs.endSubstep([&](const detail::TrackedPair& p) noexcept {
        const u32 a = denseOf(highOf(p.key));
        const u32 b = denseOf(lowOf(p.key));
        if (!bodies[a].reportContacts && !bodies[b].reportContacts) {
            return false;
        }
        return a < m_activity.size() && b < m_activity.size() && activity[a] != kAwake && activity[b] != kAwake;
    });
}

void PhysicsWorld::finishEventStep() {
    // What was removed since the last step, then what this step saw.
    m_sensorEvents.insert(m_sensorEvents.end(), m_pendingSensorEvents.begin(), m_pendingSensorEvents.end());
    m_pendingSensorEvents.clear();
    m_contactEvents.insert(m_contactEvents.end(), m_pendingContactEvents.begin(), m_pendingContactEvents.end());
    m_pendingContactEvents.clear();

    m_sensorPairs.endStep([&](const detail::TrackedPair& p, bool began, bool ended) {
        SensorEvent event{};
        event.sensor = SensorHandle{highOf(p.key), p.generationA};
        event.body   = BodyHandle{lowOf(p.key), p.generationB};
        if (const Sensor* sensor = m_sensors.get(event.sensor)) {
            event.userData = sensor->userData;
        }
        if (began) {
            event.type = SensorEventType::Enter;
            m_sensorEvents.push_back(event);
        }
        if (ended) {
            event.type   = SensorEventType::Exit;
            event.reason = SensorExitReason::Left;
            m_sensorEvents.push_back(event);
        }
    });
    m_contactPairs.endStep([&](const detail::TrackedPair& p, bool began, bool ended) {
        ContactEvent event{};
        event.bodyA = BodyHandle{highOf(p.key), p.generationA};
        event.bodyB = BodyHandle{lowOf(p.key), p.generationB};
        if (began) {
            event.type              = ContactEventType::Begin;
            event.peakNormalImpulse = p.peak;
            m_contactEvents.push_back(event);
        }
        if (ended) {
            event.type              = ContactEventType::End;
            event.peakNormalImpulse = 0.0f;
            m_contactEvents.push_back(event);
        }
    });
    m_stepStats.sensorOverlaps = static_cast<u32>(m_sensorPairs.pairs().size());
    m_stepStats.contactPairs   = static_cast<u32>(m_contactPairs.pairs().size());

    // Room for every pair to end by removal before the next step (removeBody
    // is noexcept and must not allocate).
    if (m_pendingSensorEvents.capacity() < m_sensorPairs.pairs().size()) {
        m_pendingSensorEvents.reserve(std::max(m_sensorPairs.pairs().size(), 2u * m_pendingSensorEvents.capacity()));
    }
    if (m_pendingContactEvents.capacity() < m_contactPairs.pairs().size()) {
        m_pendingContactEvents.reserve(std::max(m_contactPairs.pairs().size(), 2u * m_pendingContactEvents.capacity()));
    }
}

} // namespace agi
