#include "CollisionLab.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace agi::sandbox {

namespace {

using math::Quat;
using math::Vec3;

constexpr f32 kDoorSwing = 1.75f; // rad: how far a door of the bench opens either way
constexpr usize kMaxShots = 8;
constexpr usize kMaxTrail = 240;

[[nodiscard]] std::vector<Vec3> boxCorners(const Vec3& half) {
    std::vector<Vec3> out;
    for (int i = 0; i < 8; ++i) {
        out.push_back({(i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z});
    }
    return out;
}

} // namespace

BodyHandle CollisionLab::add(PhysicsWorld& world, BodyType type, const Collider& collider, const PhysicsMaterial& material,
                             const Vec3& localPosition, const Quat& rotation) {
    const BodyHandle handle = world.createBody(type, collider, material, m_origin + localPosition, rotation);
    m_bodies.push_back(handle);
    return handle;
}

JointHandle CollisionLab::keep(JointHandle joint) {
    m_joints.push_back(joint);
    return joint;
}

void CollisionLab::build(PhysicsWorld& world, const Vec3& origin) {
    if (m_built) {
        destroy(world);
    }
    m_origin = origin;
    m_stats  = {};
    m_locked = true;
    const PhysicsMaterial stone = PhysicsMaterial::stone();

    // The floor, a kerb around it so nothing rolls off, and a slab overhead
    // on one side for whatever is made to fall upwards.
    add(world, BodyType::Static, Collider::makeBox({12.0f, 0.25f, 8.0f}), stone, {0.0f, -0.25f, 0.0f});
    add(world, BodyType::Static, Collider::makeBox({12.0f, 0.3f, 0.1f}), stone, {0.0f, 0.3f, -8.1f});
    add(world, BodyType::Static, Collider::makeBox({12.0f, 0.3f, 0.1f}), stone, {0.0f, 0.3f, 8.1f});
    add(world, BodyType::Static, Collider::makeBox({0.1f, 0.3f, 8.0f}), stone, {-12.1f, 0.3f, 0.0f});
    add(world, BodyType::Static, Collider::makeBox({0.1f, 0.3f, 8.0f}), stone, {12.1f, 0.3f, 0.0f});
    add(world, BodyType::Static, Collider::makeBox({3.0f, 0.1f, 2.5f}), stone, {7.5f, 4.6f, -5.0f});

    buildDoors(world);
    buildMechanism(world);
    buildColliders(world);
    buildConnected(world);
    buildCorridorAndBlade(world);
    buildRange(world);
    m_built = true;
}

void CollisionLab::destroy(PhysicsWorld& world) {
    for (const BodyHandle body : m_bodies) {
        world.removeBody(body); // its joints go with it
    }
    for (const ShotRecord& shot : m_shots) {
        world.removeBody(shot.body);
    }
    world.removeSensor(m_zone);
    world.removeSensor(m_plate);
    for (const ShapeId shape : m_shapes) {
        CollisionShapes::destroy(shape);
    }
    m_bodies.clear();
    m_joints.clear();
    m_shapes.clear();
    m_loose.clear();
    m_chain.clear();
    m_trail.clear();
    m_shots.clear();
    m_zone = {};
    m_plate = {};
    m_lastShot  = {};
    m_plateLoad = 0;
    m_built     = false;
}

// Three doorways in a row, each a leaf on a hinge between two posts. The
// leaves are barriers (kBarrierCollisionCategory): a blade does not reach
// through them.
void CollisionLab::buildDoors(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    for (u32 i = 0; i < 3u; ++i) {
        const f32 x = -10.0f + 2.0f * static_cast<f32>(i);
        const BodyHandle post = add(world, BodyType::Static, Collider::makeBox({0.1f, 1.1f, 0.1f}), stone, {x - 0.6f, 1.1f, -5.0f});
        add(world, BodyType::Static, Collider::makeBox({0.1f, 1.1f, 0.1f}), stone, {x + 0.6f, 1.1f, -5.0f});
        m_doorLeaf[i] = add(world, BodyType::Dynamic, Collider::makeBox({0.49f, 1.0f, 0.04f}), PhysicsMaterial::wood(), {x - 0.01f, 1.02f, -5.0f});
        world.setCollisionFilter(m_doorLeaf[i], CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
        m_doorHinge[i] = keep(world.createHingeJoint(post, m_doorLeaf[i], m_origin + Vec3{x - 0.5f, 1.02f, -5.0f}, {0.0f, 1.0f, 0.0f}));
        if (Joint* hinge = world.getJointMut(m_doorHinge[i])) {
            hinge->enableLimit = true;
            hinge->lowerLimit  = (i == 2u) ? 0.0f : -kDoorSwing; // the third one is locked
            hinge->upperLimit  = (i == 2u) ? 0.0f : kDoorSwing;
            if (i == 1u) { // closes by itself: tick() steers the motor back to 0
                hinge->enableMotor   = true;
                hinge->maxMotorForce = 60.0f;
            }
        }
    }
}

// A lever that stays where it is thrown, a gate on a vertical slider, and a
// pressure plate. The gate goes up while the lever is up or the plate is
// loaded and comes down otherwise.
void CollisionLab::buildMechanism(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    const BodyHandle stand = add(world, BodyType::Static, Collider::makeBox({0.08f, 0.5f, 0.08f}), stone, {-3.8f, 0.5f, -5.6f});
    // The arm stands above its pivot, so it falls to one stop or the other.
    m_lever      = add(world, BodyType::Dynamic, Collider::makeBox({0.04f, 0.3f, 0.04f}), PhysicsMaterial::wood(), {-3.8f, 1.35f, -5.6f});
    m_leverHinge = keep(world.createHingeJoint(stand, m_lever, m_origin + Vec3{-3.8f, 1.05f, -5.6f}, {1.0f, 0.0f, 0.0f}));
    if (Joint* hinge = world.getJointMut(m_leverHinge)) {
        hinge->enableLimit = true;
        hinge->lowerLimit  = -0.7f;
        hinge->upperLimit  = 0.7f;
    }
    throwLever(world, false);

    const BodyHandle lintel = add(world, BodyType::Static, Collider::makeBox({1.2f, 0.1f, 0.1f}), stone, {-1.6f, 2.9f, -5.0f});
    add(world, BodyType::Static, Collider::makeBox({0.1f, 1.4f, 0.1f}), stone, {-2.7f, 1.4f, -5.0f});
    add(world, BodyType::Static, Collider::makeBox({0.1f, 1.4f, 0.1f}), stone, {-0.5f, 1.4f, -5.0f});
    m_gate = add(world, BodyType::Dynamic, Collider::makeBox({0.95f, 0.6f, 0.05f}), PhysicsMaterial::wood(), {-1.6f, 0.602f, -5.0f});
    world.setCollisionFilter(m_gate, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
    m_gateRail = keep(world.createSliderJoint(lintel, m_gate, {0.0f, 1.0f, 0.0f}));
    if (Joint* rail = world.getJointMut(m_gateRail)) {
        rail->enableLimit   = true;
        rail->lowerLimit    = 0.0f;
        rail->upperLimit    = kGateTravel;
        rail->enableMotor   = true;
        rail->motorSpeed    = -0.8f;
        rail->maxMotorForce = world.getBody(m_gate)->mass * 9.81f * 2.0f;
    }

    SensorDesc plate{};
    plate.shape    = Collider::makeBox({0.5f, 0.2f, 0.5f});
    plate.position = m_origin + Vec3{-1.6f, 0.2f, -3.2f};
    m_plate        = world.createSensor(plate);
    m_plateCrate   = add(world, BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {-3.0f, 0.301f, -3.2f});

    // A zone that counts what crosses it, and a ball to roll through it.
    SensorDesc zone{};
    zone.shape    = Collider::makeSphere(0.9f);
    zone.position = m_origin + Vec3{2.0f, 0.9f, -5.0f};
    m_zone        = world.createSensor(zone);
    m_zoneBall    = add(world, BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::rubber(), {2.0f, 0.2f, -2.8f});
}

// One of each collider that is not a box or a sphere, on and around a ramp.
void CollisionLab::buildColliders(PhysicsWorld& world) {
    const PhysicsMaterial wood  = PhysicsMaterial::wood();
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    const auto hull = [&](const std::vector<Vec3>& points, Vec3& centre) {
        const ShapeBuild built = CollisionShapes::createHull(points);
        m_shapes.push_back(built.id);
        centre = built.centerOfMass;
        return CollisionShapes::collider(built.id);
    };
    const auto compound = [&](std::span<const CompoundChild> children, Vec3& centre) {
        const ShapeBuild built = CollisionShapes::createCompound(children);
        m_shapes.push_back(built.id);
        centre = built.centerOfMass;
        return CollisionShapes::collider(built.id);
    };
    Vec3 centre{};
    // A ramp: 2 m long, rising to 0.8 m.
    const Collider ramp = hull({{0.0f, 0.0f, -0.6f}, {2.0f, 0.0f, -0.6f}, {2.0f, 0.8f, -0.6f}, {0.0f, 0.0f, 0.6f}, {2.0f, 0.0f, 0.6f}, {2.0f, 0.8f, 0.6f}}, centre);
    add(world, BodyType::Static, ramp, stone, Vec3{4.4f, 0.0f, -6.6f} + centre);
    // A log.
    m_loose.push_back(add(world, BodyType::Dynamic, Collider::makeCapsule(0.15f, 0.6f), wood, {7.6f, 0.152f, -3.6f},
                          Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::kPi * 0.5f)));
    // A rock: twelve points, no two faces alike.
    const Collider rock = hull({{0.35f, 0.0f, 0.1f},  {-0.3f, 0.05f, 0.25f}, {-0.2f, 0.0f, -0.3f}, {0.25f, 0.1f, -0.28f},
                                {0.4f, 0.3f, 0.0f},   {-0.38f, 0.32f, 0.05f}, {0.0f, 0.35f, 0.36f}, {0.05f, 0.3f, -0.36f},
                                {0.2f, 0.55f, 0.15f}, {-0.2f, 0.58f, -0.1f},  {0.0f, 0.62f, 0.05f}, {-0.05f, -0.05f, 0.0f}}, centre);
    m_loose.push_back(add(world, BodyType::Dynamic, rock, stone, Vec3{9.0f, 0.06f, -5.6f} + centre));
    // Two hull crates, one on the other.
    const Collider crate = hull(boxCorners({0.35f, 0.25f, 0.3f}), centre);
    m_loose.push_back(add(world, BodyType::Dynamic, crate, wood, {6.6f, 0.251f, -5.6f}));
    m_loose.push_back(add(world, BodyType::Dynamic, crate, wood, {6.6f, 0.753f, -5.6f}));
    // An L and a table: compounds.
    const CompoundChild ell[2] = {{Collider::makeBox({0.5f, 0.12f, 0.15f}), {0.0f, 0.0f, 0.0f}, Quat::identity()},
                                  {Collider::makeBox({0.12f, 0.4f, 0.15f}), {0.38f, 0.52f, 0.0f}, Quat::identity()}};
    const Collider ellCollider = compound(ell, centre);
    m_loose.push_back(add(world, BodyType::Dynamic, ellCollider, wood, Vec3{7.8f, 0.122f, -6.8f} + centre));
    const CompoundChild table[5] = {{Collider::makeBox({0.5f, 0.04f, 0.35f}), {0.0f, 0.6f, 0.0f}, Quat::identity()},
                                    {Collider::makeCapsule(0.04f, 0.26f), {-0.42f, 0.3f, -0.27f}, Quat::identity()},
                                    {Collider::makeCapsule(0.04f, 0.26f), {0.42f, 0.3f, -0.27f}, Quat::identity()},
                                    {Collider::makeCapsule(0.04f, 0.26f), {-0.42f, 0.3f, 0.27f}, Quat::identity()},
                                    {Collider::makeCapsule(0.04f, 0.26f), {0.42f, 0.3f, 0.27f}, Quat::identity()}};
    const Collider tableCollider = compound(table, centre);
    m_loose.push_back(add(world, BodyType::Dynamic, tableCollider, wood, Vec3{9.8f, 0.002f, -3.6f} + centre));
}

// Bodies that only hold together because of their joints.
void CollisionLab::buildConnected(PhysicsWorld& world) {
    const PhysicsMaterial wood = PhysicsMaterial::wood();
    const BodyHandle beam = add(world, BodyType::Static, Collider::makeBox({1.6f, 0.08f, 0.08f}), PhysicsMaterial::stone(), {7.4f, 2.7f, 0.0f});
    add(world, BodyType::Static, Collider::makeBox({0.08f, 1.35f, 0.08f}), PhysicsMaterial::stone(), {5.8f, 1.35f, 0.0f});
    add(world, BodyType::Static, Collider::makeBox({0.08f, 1.35f, 0.08f}), PhysicsMaterial::stone(), {9.0f, 1.35f, 0.0f});
    // A chain of four links.
    BodyHandle previous = beam;
    Vec3 pivot{6.6f, 2.62f, 0.0f};
    for (int i = 0; i < 4; ++i) {
        const BodyHandle link = add(world, BodyType::Dynamic, Collider::makeBox({0.05f, 0.2f, 0.05f}), wood, pivot - Vec3{0.0f, 0.2f, 0.0f});
        m_chain.push_back(keep(world.createHingeJoint(previous, link, m_origin + pivot, {0.0f, 0.0f, 1.0f})));
        previous = link;
        pivot.y -= 0.4f;
    }
    // A hammer: a head welded to a handle.
    const BodyHandle handle = add(world, BodyType::Dynamic, Collider::makeBox({0.4f, 0.04f, 0.04f}), wood, {7.6f, 0.2f, 1.2f});
    const BodyHandle head   = add(world, BodyType::Dynamic, Collider::makeBox({0.08f, 0.2f, 0.1f}), PhysicsMaterial::metal(), {8.08f, 0.2f, 1.2f});
    keep(world.createFixedJoint(handle, head));
    // A ball on a tether.
    const BodyHandle ball = add(world, BodyType::Dynamic, Collider::makeSphere(0.15f), PhysicsMaterial::rubber(), {8.4f, 1.2f, 0.0f});
    m_tether = keep(world.createDistanceJoint(beam, ball, m_origin + Vec3{8.4f, 2.62f, 0.0f}, m_origin + Vec3{8.4f, 1.2f, 0.0f}, 0.0f, 1.5f));
}

// A corner with a thin wall and steps to walk against, and two dummies for a
// blade: one in the open, one behind a wall.
void CollisionLab::buildCorridorAndBlade(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    add(world, BodyType::Static, Collider::makeBox({2.5f, 1.2f, 0.025f}), stone, {-8.5f, 1.2f, 3.0f}); // 5 cm
    add(world, BodyType::Static, Collider::makeBox({0.025f, 1.2f, 1.5f}), stone, {-11.0f, 1.2f, 1.5f});
    for (int i = 0; i < 3; ++i) {
        const f32 height = 0.2f * static_cast<f32>(i + 1);
        add(world, BodyType::Static, Collider::makeBox({0.3f, 0.5f * height, 0.6f}), stone, {-7.0f + 0.6f * static_cast<f32>(i), 0.5f * height, 0.8f});
    }
    m_openDummy   = add(world, BodyType::Dynamic, Collider::makeBox({0.2f, 0.7f, 0.2f}), PhysicsMaterial::flesh(), {-1.0f, 0.701f, 2.0f});
    add(world, BodyType::Static, Collider::makeBox({0.7f, 1.1f, 0.03f}), stone, {1.2f, 1.1f, 1.6f}); // 6 cm
    m_hiddenDummy = add(world, BodyType::Dynamic, Collider::makeBox({0.2f, 0.7f, 0.2f}), PhysicsMaterial::flesh(), {1.2f, 0.701f, 2.0f});
}

// The range: what fire() shoots along +X meets a plate 2 cm thick, and
// whatever gets through it, a wall.
void CollisionLab::buildRange(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    add(world, BodyType::Static, Collider::makeBox({0.01f, 1.0f, 1.0f}), stone, {kPlateX + 0.01f, 1.0f, 5.8f});
    add(world, BodyType::Static, Collider::makeBox({0.3f, 1.3f, 1.3f}), stone, {10.5f, 1.3f, 5.8f});
    add(world, BodyType::Static, Collider::makeBox({0.15f, 0.6f, 0.15f}), stone, {-10.6f, 0.6f, 5.8f}); // the launcher's stand
}

void CollisionLab::fire(PhysicsWorld& world, Shot shot) {
    if (!m_built) {
        return;
    }
    if (m_shots.size() >= kMaxShots) {
        world.removeBody(m_shots.front().body);
        m_shots.erase(m_shots.begin());
    }
    const BodyHandle ball = world.createBody(BodyType::Dynamic, Collider::makeSphere(kShotRadius), PhysicsMaterial::metal(),
                                             m_origin + Vec3{-10.2f, 1.3f, 5.8f});
    if (RigidBody* body = world.getBodyMut(ball)) {
        body->linearVelocity         = {kShotSpeed, 0.0f, 0.0f};
        body->gravityScale           = 0.0f; // straight, so the two kinds of shot fly the same line
        body->material.linearDamping = 0.0f;
        body->sweptCcd               = shot == Shot::Swept;
    }
    m_shots.push_back({ball, 0.0f, false});
    m_lastShot = ball;
    m_trail.clear();
    ++m_stats.shotsFired;
}

void CollisionLab::setDoorLocked(PhysicsWorld& world, bool locked) {
    m_locked = locked;
    if (Joint* hinge = world.getJointMut(m_doorHinge[2])) {
        hinge->lowerLimit = locked ? 0.0f : -kDoorSwing;
        hinge->upperLimit = locked ? 0.0f : kDoorSwing;
    }
}

void CollisionLab::throwLever(PhysicsWorld& world, bool up) {
    // Turning about its pivot (not spinning about its own centre: most of
    // that would be taken back by the hinge), fast enough to go over the top
    // from the other stop.
    Vec3 pivot{}, onLever{}, axis{};
    if (!world.jointWorldFrame(m_leverHinge, pivot, onLever, axis)) {
        return;
    }
    if (RigidBody* lever = world.getBodyMut(m_lever)) {
        const Vec3 spin        = axis * (up ? 6.0f : -6.0f);
        lever->angularVelocity = spin;
        lever->linearVelocity  = Vec3::cross(spin, lever->position - pivot);
        lever->wakeUp();
    }
}

void CollisionLab::tick(PhysicsWorld& world, f32 dt) {
    if (!m_built) {
        return;
    }
    // What the sensors said of the last step.
    for (const SensorEvent& event : world.sensorEvents()) {
        if (event.sensor == m_zone) {
            (event.type == SensorEventType::Enter ? m_stats.zoneEnters : m_stats.zoneExits) += 1u;
        } else if (event.sensor == m_plate && event.type == SensorEventType::Enter) {
            ++m_stats.plateEnters;
        }
    }
    // The plate is a state, not a count of events: what is on it now.
    m_plateLoad = static_cast<u32>(world.sensorOverlaps(m_plate, m_onPlate));

    // The gate follows the lever and the plate. Written only on a change, so
    // a gate at rest stays asleep.
    const bool open = leverAngle(world) > 0.2f || m_plateLoad != 0u;
    if (const Joint* rail = world.getJoint(m_gateRail)) {
        const f32 wanted = open ? 0.8f : -0.8f;
        if (rail->motorSpeed != wanted) {
            world.getJointMut(m_gateRail)->motorSpeed = wanted;
        }
    }
    // The second door closes by itself: its motor turns it back towards 0,
    // and is left alone once it is shut.
    if (const Joint* closer = world.getJoint(m_doorHinge[1])) {
        const f32 angle  = world.jointPosition(m_doorHinge[1]);
        const f32 wanted = std::fabs(angle) < 0.01f ? 0.0f : std::clamp(-3.0f * angle, -2.0f, 2.0f);
        if (std::fabs(closer->motorSpeed - wanted) > 0.05f || (wanted == 0.0f && closer->motorSpeed != 0.0f)) {
            world.getJointMut(m_doorHinge[1])->motorSpeed = wanted;
        }
    }

    // Shots: which side of the plate each one ended on.
    for (usize i = 0; i < m_shots.size();) {
        ShotRecord& shot      = m_shots[i];
        const RigidBody* body = world.getBody(shot.body);
        shot.age += dt;
        if (body == nullptr || shot.age > 6.0f) {
            if (body != nullptr) {
                world.removeBody(shot.body);
            }
            if (!shot.counted) {
                ++m_stats.shotsStopped;
            }
            m_shots.erase(m_shots.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        if (shot.body == m_lastShot && m_trail.size() < kMaxTrail) {
            m_trail.push_back(body->position);
        }
        if (!shot.counted) {
            if (body->position.x > plateFaceX() + 0.5f) {
                shot.counted = true;
                ++m_stats.shotsPassed;
            } else if (shot.age > 0.5f) {
                shot.counted = true;
                ++m_stats.shotsStopped;
            }
        }
        ++i;
    }
}

std::string CollisionLab::statusLine(const PhysicsWorld& world) const {
    if (!m_built) {
        return {};
    }
    return std::format("porta 3 {} | alavanca {:+.0f} graus | grade {:.2f} m | placa {} | zona {} entradas, {} saidas | tiros {} ({} parados, {} atravessaram)",
                       m_locked ? "trancada" : "destrancada", math::degrees(leverAngle(world)), gateHeight(world),
                       m_plateLoad != 0u ? "pisada" : "livre", m_stats.zoneEnters, m_stats.zoneExits, m_stats.shotsFired,
                       m_stats.shotsStopped, m_stats.shotsPassed);
}

} // namespace agi::sandbox
