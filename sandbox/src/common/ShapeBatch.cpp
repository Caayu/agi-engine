#include "ShapeBatch.hpp"

#include <algorithm>
#include <cmath>

namespace agi::sandbox {

using math::Quat;
using math::Vec3;
using math::Vec4;

Quat rotationFromZ(const Vec3& direction) noexcept {
    const Vec3 z{0.0f, 0.0f, 1.0f};
    const f32 d = Vec3::dot(z, direction);
    if (d > 0.99999f) return Quat::identity();
    if (d < -0.99999f) return Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, math::kPi);
    return Quat::fromAxisAngle(Vec3::cross(z, direction), std::acos(std::clamp(d, -1.0f, 1.0f)));
}

void ShapeBatch::reset() noexcept {
    m_pool.clear();
    m_count = 0;
    m_shown = 0;
}

void ShapeBatch::begin(const Vec3& eye) noexcept {
    m_eye   = eye;
    m_count = 0;
}

void ShapeBatch::end(Scene& scene) {
    for (u32 i = m_count; i < m_shown && i < m_pool.size(); ++i) {
        if (Entity* e = scene.get(m_pool[i])) {
            e->visible = false;
        }
    }
    m_shown = m_count;
}

Entity* ShapeBatch::acquire(Scene& scene) {
    if (m_count >= kMaxShapes || !m_cube) {
        return nullptr;
    }
    if (m_count == m_pool.size()) {
        const EntityHandle handle = scene.createEntity();
        if (Entity* e = scene.get(handle)) {
            e->mesh        = m_cube;
            e->castsShadow = false;
        }
        m_pool.push_back(handle);
    }
    Entity* e = scene.get(m_pool[m_count]);
    if (e != nullptr) {
        ++m_count;
        e->visible = true;
    }
    return e;
}

void ShapeBatch::line(Scene& scene, const Vec3& a, const Vec3& b, const Vec4& color, f32 thickness) {
    const Vec3 d  = b - a;
    const f32 len = d.length();
    if (!(len > 1.0e-4f) || !std::isfinite(len)) {
        return;
    }
    Entity* e = acquire(scene);
    if (e == nullptr) {
        return;
    }
    const Vec3 mid  = (a + b) * 0.5f;
    const f32 scale = thickness * (1.0f + 0.06f * (mid - m_eye).length());
    e->transform.position        = mid;
    e->transform.rotation        = rotationFromZ(d / len);
    e->transform.scale           = {scale, scale, len};
    e->material.baseColor        = color;
    e->material.specularStrength = 0.0f;
}

void ShapeBatch::circle(Scene& scene, const Vec3& center, const Vec3& axisA, const Vec3& axisB, f32 radius, const Vec4& color,
                        f32 thickness, u32 segments) {
    segments      = std::clamp(segments, 3u, 96u);
    Vec3 previous = center + axisA * radius;
    for (u32 i = 1; i <= segments; ++i) {
        const f32 a     = math::kTwoPi * static_cast<f32>(i) / static_cast<f32>(segments);
        const Vec3 next = center + (axisA * std::cos(a) + axisB * std::sin(a)) * radius;
        line(scene, previous, next, color, thickness);
        previous = next;
    }
}

void ShapeBatch::sphere(Scene& scene, const Vec3& center, f32 radius, const Vec4& color, f32 thickness, u32 segments) {
    circle(scene, center, Vec3::unitX(), Vec3::unitZ(), radius, color, thickness, segments);
    circle(scene, center, Vec3::unitX(), Vec3::unitY(), radius, color, thickness, segments);
    circle(scene, center, Vec3::unitZ(), Vec3::unitY(), radius, color, thickness, segments);
}

void ShapeBatch::wireBox(Scene& scene, const Vec3& center, const Quat& rotation, const Vec3& halfExtents, const Vec4& color,
                         f32 thickness) {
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

void ShapeBatch::solidBox(Scene& scene, const Vec3& center, const Quat& rotation, const Vec3& halfExtents, const Vec4& color,
                          f32 specular) {
    Entity* e = acquire(scene);
    if (e == nullptr) {
        return;
    }
    e->transform.position        = center;
    e->transform.rotation        = rotation;
    e->transform.scale           = halfExtents * 2.0f;
    e->material.baseColor        = color;
    e->material.specularStrength = specular;
}

void ShapeBatch::arrow(Scene& scene, const Vec3& from, const Vec3& to, const Vec4& color, f32 thickness) {
    const Vec3 d  = to - from;
    const f32 len = d.length();
    if (!(len > 1.0e-3f)) {
        return;
    }
    const Vec3 dir = d / len;
    Vec3 side      = Vec3::cross(dir, Vec3::unitY());
    if (side.lengthSquared() < 1.0e-4f) {
        side = Vec3::cross(dir, Vec3::unitX());
    }
    side           = side.normalized();
    const f32 head = std::min(0.25f * len, 0.35f);
    line(scene, from, to, color, thickness);
    line(scene, to, to - dir * head + side * (0.5f * head), color, thickness);
    line(scene, to, to - dir * head - side * (0.5f * head), color, thickness);
}

} // namespace agi::sandbox
