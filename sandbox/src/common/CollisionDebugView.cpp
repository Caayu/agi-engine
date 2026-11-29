#include "CollisionDebugView.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_map>

namespace agi::sandbox {

namespace {

using math::Quat;
using math::Vec3;
using math::Vec4;

constexpr Vec4 kStandalone{0.35f, 0.55f, 1.00f, 1.0f};
constexpr Vec4 kStaticOne{0.30f, 0.90f, 0.30f, 1.0f};
constexpr Vec4 kCompound{0.15f, 0.90f, 0.90f, 1.0f};
constexpr Vec4 kDynamicAwake{1.00f, 0.55f, 0.10f, 1.0f};
constexpr Vec4 kDynamicAsleep{0.62f, 0.42f, 0.95f, 1.0f};
constexpr Vec4 kKinematic{1.00f, 0.35f, 0.75f, 1.0f};
constexpr Vec4 kAimed{1.00f, 1.00f, 1.00f, 1.0f};
constexpr Vec4 kBlocking{1.00f, 0.12f, 0.12f, 1.0f};
constexpr Vec4 kJoint{1.00f, 0.90f, 0.15f, 1.0f};
constexpr Vec4 kSensorEmpty{0.10f, 0.75f, 0.65f, 1.0f};
constexpr Vec4 kSensorFull{1.00f, 0.20f, 0.90f, 1.0f};
constexpr Vec4 kContact{1.00f, 1.00f, 1.00f, 1.0f};
constexpr Vec4 kPath{1.00f, 0.70f, 0.10f, 1.0f};

// How long the last blocking collider stays named after the contact ends:
// contacts last one tick, a label must be readable.
constexpr f32 kBlockingHold = 1.5f;

[[nodiscard]] Quat rotationFromZ(const Vec3& dir) noexcept {
    const Vec3 z{0.0f, 0.0f, 1.0f};
    const f32 d = Vec3::dot(z, dir);
    if (d > 0.99999f) return Quat::identity();
    if (d < -0.99999f) return Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, math::kPi);
    return Quat::fromAxisAngle(Vec3::cross(z, dir), std::acos(std::clamp(d, -1.0f, 1.0f)));
}

[[nodiscard]] const char* roleName(SceneObjectRole role) noexcept {
    switch (role) {
        case SceneObjectRole::Static:  return "estático";
        case SceneObjectRole::Dynamic: return "dinâmico";
        case SceneObjectRole::Decor:   return "decoração";
    }
    return "?";
}

[[nodiscard]] const char* typeName(BodyType type) noexcept {
    switch (type) {
        case BodyType::Static:    return "estático";
        case BodyType::Kinematic: return "cinemático";
        case BodyType::Dynamic:   return "dinâmico";
    }
    return "?";
}

} // namespace

void CollisionDebugView::reset() noexcept {
    m_lines.clear();
    m_lineCount     = 0;
    m_linesShown    = 0;
    m_bodiesDrawn   = 0;
    m_blocking      = {};
    m_blockingTimer = 0.0f;
    m_aimedLabel.clear();
    m_blockingLabel.clear();
}

void CollisionDebugView::setBodyInfos(std::span<const SceneBodyInfo> infos) {
    m_infos.clear();
    std::unordered_map<std::string, u32> collidersOf; // object name -> bodies it created
    for (const SceneBodyInfo& info : infos) {
        if (!info.archetypeId.empty()) {
            ++collidersOf[info.name];
        }
    }
    for (const SceneBodyInfo& info : infos) {
        if (info.body.isNull()) {
            continue;
        }
        if (m_infos.size() <= info.body.index) {
            m_infos.resize(static_cast<usize>(info.body.index) + 1u);
        }
        Info& out          = m_infos[info.body.index];
        out.name           = info.name;
        out.archetypeId    = info.archetypeId;
        out.role           = info.role;
        out.generation     = info.body.generation;
        out.colliderIndex  = info.colliderIndex;
        out.colliderCount  = info.archetypeId.empty() ? 1u : collidersOf[info.name];
        out.fittedToBounds = info.fittedToBounds;
    }
}

const CollisionDebugView::Info* CollisionDebugView::infoOf(BodyHandle body) const noexcept {
    if (body.index >= m_infos.size()) {
        return nullptr;
    }
    const Info& info = m_infos[body.index];
    return (info.generation != 0u && info.generation == body.generation) ? &info : nullptr;
}

std::string CollisionDebugView::describe(const PhysicsWorld& world, BodyHandle body) const {
    const RigidBody* b = world.getBody(body);
    if (b == nullptr) {
        return {};
    }
    std::string shape;
    switch (b->collider.type) {
        case ColliderType::Sphere: shape = std::format("esfera r {:.2f} m", b->collider.radius); break;
        case ColliderType::Capsule:
            shape = std::format("cápsula r {:.2f} m, altura {:.2f} m", b->collider.radius, 2.0f * b->collider.halfExtents.y);
            break;
        case ColliderType::Hull: {
            const ConvexHull* hull = CollisionShapes::hull(b->collider);
            shape = hull != nullptr ? std::format("casco convexo, {} vértices, {} faces", hull->vertices.size(), hull->faces.size())
                                    : std::string("casco convexo (forma destruída)");
            break;
        }
        case ColliderType::Compound: {
            const CompoundShape* compound = CollisionShapes::compound(b->collider);
            shape = compound != nullptr ? std::format("composto de {} filhos", compound->children.size())
                                        : std::string("composto (forma destruída)");
            break;
        }
        case ColliderType::Box:
            shape = std::format("caixa {:.2f} x {:.2f} x {:.2f} m", 2.0f * b->collider.halfExtents.x, 2.0f * b->collider.halfExtents.y,
                                2.0f * b->collider.halfExtents.z);
            break;
    }
    const char* state = (b->type == BodyType::Dynamic) ? (b->isSleeping ? ", dormindo" : ", acordado") : "";
    const Info* info  = infoOf(body);
    if (info == nullptr) {
        return std::format("corpo #{} [{}{}] {}", body.index, typeName(b->type), state, shape);
    }
    if (info->archetypeId.empty()) {
        return std::format("{} [colisor avulso, {}{}] {}", info->name, roleName(info->role), state, shape);
    }
    return std::format("{} [{}, {}{}, colisor {}/{}{}] {}", info->name, info->archetypeId, roleName(info->role), state,
                       info->colliderIndex + 1u, info->colliderCount, info->fittedToBounds ? ", ajustado ao modelo" : "", shape);
}

void CollisionDebugView::line(Scene& scene, const Vec3& a, const Vec3& b, const Vec4& color, f32 thickness) {
    if (m_lineCount >= kMaxLines || !m_cube) return;
    const Vec3 d  = b - a;
    const f32 len = d.length();
    if (!(len > 1.0e-4f)) return;
    if (m_lineCount == m_lines.size()) {
        const EntityHandle handle = scene.createEntity();
        if (Entity* e = scene.get(handle)) {
            e->mesh                      = m_cube;
            e->castsShadow               = false;
            e->material.specularStrength = 0.0f;
        }
        m_lines.push_back(handle);
    }
    Entity* e = scene.get(m_lines[m_lineCount++]);
    if (e == nullptr) return;
    // Thicker with distance, so a far collider is still a visible line.
    const Vec3 mid        = (a + b) * 0.5f;
    const f32 scale       = thickness * (1.0f + 0.12f * (mid - m_eye).length());
    e->visible            = true;
    e->transform.position = mid;
    e->transform.rotation = rotationFromZ(d / len);
    e->transform.scale    = {scale, scale, len};
    e->material.baseColor = color;
}

void CollisionDebugView::circle(Scene& scene, const Vec3& center, const Vec3& axisA, const Vec3& axisB, f32 radius,
                                const Vec4& color, f32 thickness) {
    constexpr int kSegments = 16;
    Vec3 previous = center + axisA * radius;
    for (int i = 1; i <= kSegments; ++i) {
        const f32 a     = math::kTwoPi * static_cast<f32>(i) / static_cast<f32>(kSegments);
        const Vec3 next = center + (axisA * std::cos(a) + axisB * std::sin(a)) * radius;
        line(scene, previous, next, color, thickness);
        previous = next;
    }
}

void CollisionDebugView::box(Scene& scene, const Vec3& center, const Quat& rotation, const Vec3& halfExtents,
                             const Vec4& color, f32 thickness) {
    Vec3 corner[8];
    for (u32 i = 0; i < 8u; ++i) {
        corner[i] = center + rotation.rotate({(i & 1u) ? halfExtents.x : -halfExtents.x,
                                              (i & 2u) ? halfExtents.y : -halfExtents.y,
                                              (i & 4u) ? halfExtents.z : -halfExtents.z});
    }
    constexpr u8 kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& edge : kEdges) {
        line(scene, corner[edge[0]], corner[edge[1]], color, thickness);
    }
}

void CollisionDebugView::body(Scene& scene, const RigidBody& b, const Vec4& color, f32 thickness) {
    collider(scene, b.collider, b.position, b.rotation, color, thickness);
}

// A collider as it is (v0.6.6): what the narrowphase collides, not its box.
void CollisionDebugView::collider(Scene& scene, const Collider& c, const Vec3& position, const Quat& rotation, const Vec4& color,
                                  f32 thickness) {
    const Vec3 x = rotation.rotate({1.0f, 0.0f, 0.0f});
    const Vec3 y = rotation.rotate({0.0f, 1.0f, 0.0f});
    const Vec3 z = rotation.rotate({0.0f, 0.0f, 1.0f});
    switch (c.type) {
        case ColliderType::Sphere:
            circle(scene, position, x, y, c.radius, color, thickness);
            circle(scene, position, y, z, c.radius, color, thickness);
            circle(scene, position, x, z, c.radius, color, thickness);
            return;
        case ColliderType::Box:
            box(scene, position, rotation, c.halfExtents, color, thickness);
            return;
        case ColliderType::Capsule: {
            const Vec3 half = y * c.capsuleHalfHeight();
            for (const Vec3& end : {position - half, position + half}) {
                circle(scene, end, x, z, c.radius, color, thickness);
                circle(scene, end, x, y, c.radius, color, thickness);
                circle(scene, end, z, y, c.radius, color, thickness);
            }
            for (const Vec3& side : {x, z, x * -1.0f, z * -1.0f}) {
                line(scene, position - half + side * c.radius, position + half + side * c.radius, color, thickness);
            }
            return;
        }
        case ColliderType::Hull:
            if (const ConvexHull* hull = CollisionShapes::hull(c)) {
                for (const HullEdge& edge : hull->edges) {
                    line(scene, position + rotation.rotate(hull->vertices[edge.v0]), position + rotation.rotate(hull->vertices[edge.v1]),
                         color, thickness);
                }
            }
            return;
        case ColliderType::Compound:
            if (const CompoundShape* compound = CollisionShapes::compound(c)) {
                for (const CompoundChild& child : compound->children) {
                    collider(scene, child.collider, position + rotation.rotate(child.position), rotation * child.rotation, color, thickness);
                }
            }
            return;
    }
}

// Joints, sensors, contact points and the path given with path().
void CollisionDebugView::extras(Scene& scene, const PhysicsWorld& world) {
    const f32 rangeSq = m_range * m_range;
    m_jointsDrawn = m_sensorsDrawn = m_contactsDrawn = 0;
    for (usize i = 0; i < world.jointCount(); ++i) {
        Vec3 a{}, b{}, axis{};
        if (!world.jointWorldFrame(world.jointHandleAt(i), a, b, axis) || (a - m_eye).lengthSquared() > rangeSq) {
            continue;
        }
        const Joint& joint = world.joints()[i];
        line(scene, a, b, kJoint, 0.014f);
        // A small cross at each anchor, and the axis the joint leaves free.
        for (const Vec3& p : {a, b}) {
            line(scene, p - Vec3{0.06f, 0.0f, 0.0f}, p + Vec3{0.06f, 0.0f, 0.0f}, kJoint, 0.014f);
            line(scene, p - Vec3{0.0f, 0.06f, 0.0f}, p + Vec3{0.0f, 0.06f, 0.0f}, kJoint, 0.014f);
            line(scene, p - Vec3{0.0f, 0.0f, 0.06f}, p + Vec3{0.0f, 0.0f, 0.06f}, kJoint, 0.014f);
        }
        if (joint.type == JointType::Hinge || joint.type == JointType::Slider) {
            line(scene, a - axis * 0.35f, a + axis * 0.35f, kJoint, 0.02f);
        }
        ++m_jointsDrawn;
    }
    for (usize i = 0; i < world.sensorCount(); ++i) {
        const Sensor& sensor = world.sensors()[i];
        if ((sensor.position - m_eye).lengthSquared() > rangeSq) {
            continue;
        }
        const bool full = world.sensorOverlaps(world.sensorHandleAt(i), m_insideSensor) != 0u;
        collider(scene, sensor.shape, sensor.position, sensor.rotation,
                 !sensor.enabled ? Vec4{0.4f, 0.4f, 0.4f, 1.0f} : (full ? kSensorFull : kSensorEmpty), 0.016f);
        ++m_sensorsDrawn;
    }
    for (const ContactManifold& manifold : world.activeManifolds()) {
        for (u32 p = 0; p < manifold.pointCount; ++p) {
            const Vec3& point = manifold.points[p].position;
            if ((point - m_eye).lengthSquared() > rangeSq) {
                continue;
            }
            line(scene, point, point + manifold.normal * 0.18f, kContact, 0.012f);
            ++m_contactsDrawn;
        }
    }
    for (usize i = 1; i < m_path.size(); ++i) {
        line(scene, m_path[i - 1], m_path[i], kPath, 0.016f);
    }
    m_path.clear();
}

void CollisionDebugView::capsule(Scene& scene, const Viewer& viewer) {
    const CharacterController& c = *viewer.character;
    const Vec4 color = c.events().crushed ? Vec4{1.0f, 0.1f, 0.1f, 1.0f}
                     : (c.isGrounded() ? Vec4{0.2f, 1.0f, 0.3f, 1.0f} : Vec4{1.0f, 0.75f, 0.1f, 1.0f});
    const Vec3 up{0.0f, 1.0f, 0.0f}, x{1.0f, 0.0f, 0.0f}, z{0.0f, 0.0f, 1.0f};
    const f32 radius = c.radius();
    const Vec3 low   = viewer.feetDrawn + up * radius;
    const Vec3 high  = viewer.feetDrawn + up * (c.height() - radius);
    circle(scene, low, x, z, radius, color);
    if (!viewer.drawFullCapsule) {
        return; // first person: the camera is inside it
    }
    circle(scene, high, x, z, radius, color);
    for (const Vec3& side : {x, z, x * -1.0f, z * -1.0f}) {
        line(scene, low + side * radius, high + side * radius, color);
    }
    circle(scene, low, x, up, radius, color);
    circle(scene, high, x, up, radius, color);
}

void CollisionDebugView::hideUnused(Scene& scene) {
    for (usize i = m_lineCount; i < m_linesShown && i < m_lines.size(); ++i) {
        if (Entity* e = scene.get(m_lines[i])) e->visible = false;
    }
    m_linesShown = m_lineCount;
}

void CollisionDebugView::update(Scene& scene, const PhysicsWorld& world, const Viewer& viewer, f32 dt) {
    m_lineCount   = 0;
    m_bodiesDrawn = 0;
    m_aimedLabel.clear();
    if (!m_enabled) {
        m_path.clear();
        m_blocking      = {};
        m_blockingTimer = 0.0f;
        m_blockingLabel.clear();
        hideUnused(scene);
        return;
    }
    m_eye = viewer.eye;

    // What the crosshair is on.
    const RaycastHit aim = world.raycast(viewer.aimOrigin, viewer.aimDirection, viewer.aimReach, viewer.aimFilter);
    if (aim.hit) {
        m_aimedLabel = std::format("{} a {:.1f} m", describe(world, aim.body), aim.distance);
    }

    // What stopped the character in its last tick (walls, steep ground,
    // ceilings, and dynamic bodies it pushes against).
    if (viewer.character != nullptr) {
        const CharacterDebugInfo& info = viewer.character->debugInfo();
        for (u32 i = 0; i < info.contactCount; ++i) {
            const CharacterContact& contact = info.contacts[i];
            const bool blocks = contact.kind == CharacterContact::Kind::Wall || contact.kind == CharacterContact::Kind::Steep ||
                                contact.kind == CharacterContact::Kind::Ceiling || contact.kind == CharacterContact::Kind::Dynamic;
            if (blocks && world.isAlive(contact.body)) {
                m_blocking      = contact.body;
                m_blockingTimer = kBlockingHold;
                break;
            }
        }
    }
    m_blockingTimer = std::max(m_blockingTimer - std::max(dt, 0.0f), 0.0f);
    if (m_blockingTimer <= 0.0f || !world.isAlive(m_blocking)) {
        m_blocking = {};
        m_blockingLabel.clear();
    } else {
        m_blockingLabel = describe(world, m_blocking);
    }

    // Colliders around the viewer, through the broadphase.
    const Vec3 reach{m_range, m_range, m_range};
    world.overlapAabb(AABB{viewer.eye - reach, viewer.eye + reach}, m_inRange);
    for (const BodyHandle handle : m_inRange) {
        const RigidBody* b = world.getBody(handle);
        if (b == nullptr) {
            continue;
        }
        Vec4 color      = kStaticOne;
        f32 thickness   = 0.012f;
        const Info* info = infoOf(handle);
        if (b->type == BodyType::Dynamic) {
            color = b->isSleeping ? kDynamicAsleep : kDynamicAwake;
        } else if (b->type == BodyType::Kinematic) {
            color = kKinematic;
        } else if (info != nullptr && info->archetypeId.empty()) {
            color = kStandalone;
        } else if (info != nullptr && info->colliderCount > 1u) {
            color = kCompound;
        }
        if (handle == m_blocking) {
            color     = kBlocking;
            thickness = 0.03f;
        } else if (aim.hit && handle == aim.body) {
            color     = kAimed;
            thickness = 0.024f;
        }
        body(scene, *b, color, thickness);
        ++m_bodiesDrawn;
    }
    if (aim.hit) {
        line(scene, aim.point, aim.point + aim.normal * 0.5f, kAimed, 0.02f);
    }
    extras(scene, world);
    if (viewer.character != nullptr) {
        capsule(scene, viewer);
        const CharacterDebugInfo& info = viewer.character->debugInfo();
        for (u32 i = 0; i < info.contactCount; ++i) {
            const CharacterContact& contact = info.contacts[i];
            const bool ground = contact.kind == CharacterContact::Kind::Ground || contact.kind == CharacterContact::Kind::Step;
            line(scene, contact.point, contact.point + contact.normal * 0.45f,
                 ground ? Vec4{0.2f, 1.0f, 0.3f, 1.0f} : kBlocking, 0.018f);
        }
    }
    hideUnused(scene);
}

} // namespace agi::sandbox
