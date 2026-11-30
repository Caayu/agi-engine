#include "BladeLab.hpp"

#include <algorithm>

namespace agi::sandbox {

namespace {

using math::Quat;
using math::Vec3;

constexpr f32 kStationX[BladeLab::kStations] = {-10.5f, -7.0f, -3.5f, 0.0f, 3.5f, 7.0f, 10.5f};
constexpr f32 kDoorSwing = 1.75f; // rad either way

} // namespace

std::string_view BladeLab::stationName(Station station) noexcept {
    switch (station) {
        case Station::Open:       return "área aberta";
        case Station::Wall:       return "parede próxima";
        case Station::Corridor:   return "corredor estreito";
        case Station::LockedDoor: return "porta trancada";
        case Station::SwingDoor:  return "porta móvel";
        case Station::Loose:      return "objetos dinâmicos";
        case Station::Barrier:    return "alvo atrás de uma barreira";
        case Station::Count:      break;
    }
    return "?";
}

Vec3 BladeLab::stand(Station station) const noexcept {
    const usize i = std::min(static_cast<usize>(station), kStations - 1u);
    return m_origin + Vec3{kStationX[i], 0.02f, 0.0f};
}

bool BladeLab::isDummy(BodyHandle body) const noexcept {
    return !body.isNull() && std::find(m_dummy.begin(), m_dummy.end(), body) != m_dummy.end();
}

f32 BladeLab::doorAngle(const PhysicsWorld& world, Station door) const noexcept {
    const JointHandle hinge = m_hinge[std::min(static_cast<usize>(door), kStations - 1u)];
    return hinge.isNull() ? 0.0f : world.jointPosition(hinge);
}

BodyHandle BladeLab::add(PhysicsWorld& world, BodyType type, const Collider& collider, const PhysicsMaterial& material,
                         const Vec3& localPosition) {
    const BodyHandle handle = world.createBody(type, collider, material, m_origin + localPosition);
    m_bodies.push_back(handle);
    if (type != BodyType::Static) {
        m_movable.push_back({handle, m_origin + localPosition, Quat::identity()});
    }
    return handle;
}

// A post of flesh, as tall as a person's shoulder.
BodyHandle BladeLab::addDummy(PhysicsWorld& world, Station station, const Vec3& localPosition) {
    const BodyHandle handle = add(world, BodyType::Dynamic, Collider::makeBox({0.25f, 0.85f, 0.2f}), PhysicsMaterial::flesh(), localPosition);
    m_dummy[static_cast<usize>(station)] = handle;
    return handle;
}

// A doorway at local z = kWallFaceZ: two posts and a leaf on a hinge at its
// west edge (and a lintel over the locked one). The leaf is a barrier
// (kBarrierCollisionCategory).
BodyHandle BladeLab::addDoor(PhysicsWorld& world, Station station, f32 x, bool locked) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    const f32 z                 = kWallFaceZ + 0.03f;
    const BodyHandle post = add(world, BodyType::Static, Collider::makeBox({0.08f, 1.15f, 0.08f}), stone, {x - 0.74f, 1.15f, z});
    add(world, BodyType::Static, Collider::makeBox({0.08f, 1.15f, 0.08f}), stone, {x + 0.74f, 1.15f, z});
    if (locked) {
        add(world, BodyType::Static, Collider::makeBox({0.82f, 0.08f, 0.08f}), stone, {x, 2.38f, z}); // a lintel: the overhead cut ends on it
    } // the swing door is a gate with nothing over it: the overhead cut lands on the leaf, and the leaf swings
    const BodyHandle leaf = add(world, BodyType::Dynamic, Collider::makeBox({0.64f, 1.12f, 0.03f}), PhysicsMaterial::wood(), {x, 1.14f, z});
    world.setCollisionFilter(leaf, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
    const JointHandle hinge = world.createHingeJoint(post, leaf, m_origin + Vec3{x - 0.65f, 1.14f, z}, {0.0f, 1.0f, 0.0f});
    if (Joint* joint = world.getJointMut(hinge)) {
        joint->enableLimit = true;
        joint->lowerLimit  = locked ? 0.0f : -kDoorSwing;
        joint->upperLimit  = locked ? 0.0f : kDoorSwing;
    }
    m_obstacle[static_cast<usize>(station)] = leaf;
    m_hinge[static_cast<usize>(station)]    = hinge;
    return leaf;
}

void BladeLab::build(PhysicsWorld& world, const Vec3& origin) {
    if (m_built) {
        destroy(world);
    }
    m_origin = origin;
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    add(world, BodyType::Static, Collider::makeBox({14.0f, 0.25f, 6.0f}), stone, {0.0f, -0.25f, 1.5f}); // the floor

    // Open: a dummy with nothing near.
    addDummy(world, Station::Open, {kStationX[0], 0.86f, 1.3f});

    // Wall: 6 cm thick, 2.8 m wide, its near face a metre from where the visitor stands.
    m_obstacle[static_cast<usize>(Station::Wall)] =
        add(world, BodyType::Static, Collider::makeBox({1.4f, 1.25f, 0.03f}), stone, {kStationX[1], 1.25f, kWallFaceZ + 0.03f});

    // Corridor: a metre between two walls 4 m long, a dummy inside.
    add(world, BodyType::Static, Collider::makeBox({0.03f, 1.25f, 2.0f}), stone, {kStationX[2] - 0.53f, 1.25f, 1.2f});
    m_obstacle[static_cast<usize>(Station::Corridor)] =
        add(world, BodyType::Static, Collider::makeBox({0.03f, 1.25f, 2.0f}), stone, {kStationX[2] + 0.53f, 1.25f, 1.2f});
    addDummy(world, Station::Corridor, {kStationX[2], 0.86f, 1.4f});

    // The two doors, a dummy behind each.
    addDoor(world, Station::LockedDoor, kStationX[3], true);
    addDummy(world, Station::LockedDoor, {kStationX[3], 0.86f, 1.65f});
    addDoor(world, Station::SwingDoor, kStationX[4], false);
    addDummy(world, Station::SwingDoor, {kStationX[4], 0.86f, 2.6f});

    // Loose: a crate and a ball on a table, a block of stone on the floor beside it.
    add(world, BodyType::Static, Collider::makeBox({0.6f, 0.45f, 0.3f}), stone, {kStationX[5] - 0.2f, 0.45f, 1.25f});
    m_loose.push_back(add(world, BodyType::Dynamic, Collider::makeBox({0.16f, 0.16f, 0.16f}), PhysicsMaterial::wood(), {kStationX[5] - 0.45f, 1.065f, 1.2f}));
    m_loose.push_back(add(world, BodyType::Dynamic, Collider::makeSphere(0.14f), PhysicsMaterial::wood(), {kStationX[5] + 0.05f, 1.045f, 1.2f}));
    m_loose.push_back(add(world, BodyType::Dynamic, Collider::makeBox({0.3f, 0.5f, 0.3f}), stone, {kStationX[5] + 0.95f, 0.505f, 1.3f}));
    m_obstacle[static_cast<usize>(Station::Loose)] = m_loose.back();

    // Barrier: a slab 1.4 m wide and 2 m high, a dummy right behind it.
    m_obstacle[static_cast<usize>(Station::Barrier)] =
        add(world, BodyType::Static, Collider::makeBox({0.7f, 1.0f, 0.04f}), stone, {kStationX[6], 1.0f, kWallFaceZ + 0.04f});
    addDummy(world, Station::Barrier, {kStationX[6], 0.86f, kWallFaceZ + 0.45f});

    m_built = true;
}

void BladeLab::destroy(PhysicsWorld& world) {
    for (const BodyHandle body : m_bodies) {
        world.removeBody(body); // its joints go with it
    }
    m_bodies.clear();
    m_movable.clear();
    m_loose.clear();
    m_dummy.fill({});
    m_obstacle.fill({});
    m_hinge.fill({});
    m_built = false;
}

void BladeLab::reset(PhysicsWorld& world) {
    for (const Placed& placed : m_movable) {
        if (RigidBody* body = world.getBodyMut(placed.body)) {
            body->linearVelocity  = Vec3::zero();
            body->angularVelocity = Vec3::zero();
            world.teleportBody(placed.body, placed.position, placed.rotation);
            world.wakeBody(placed.body);
        }
    }
}

} // namespace agi::sandbox
