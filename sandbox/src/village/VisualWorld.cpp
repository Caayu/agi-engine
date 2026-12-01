#include "VisualWorld.hpp"

#include "agi/assets/GltfAsset.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace agi::village {

using math::Vec3;

namespace {

constexpr u32 kLeafSize = 6;

[[nodiscard]] Vec3 vmin(const Vec3& a, const Vec3& b) noexcept { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
[[nodiscard]] Vec3 vmax(const Vec3& a, const Vec3& b) noexcept { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
[[nodiscard]] f32 axis(const Vec3& v, int i) noexcept { return i == 0 ? v.x : (i == 1 ? v.y : v.z); }

// Ericson, Real-Time Collision Detection, 5.1.5.
[[nodiscard]] Vec3 closestOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) noexcept {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const f32 d1 = Vec3::dot(ab, ap), d2 = Vec3::dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const Vec3 bp = p - b;
    const f32 d3 = Vec3::dot(ab, bp), d4 = Vec3::dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;
    const f32 vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const f32 d5 = Vec3::dot(ab, cp), d6 = Vec3::dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;
    const f32 vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
    const f32 va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const f32 denom = 1.0f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

// Ericson 5.1.9: closest points of two segments; returns the squared distance.
[[nodiscard]] f32 segmentSegment(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2, Vec3& c2) noexcept {
    const Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const f32 a = Vec3::dot(d1, d1), e = Vec3::dot(d2, d2), f = Vec3::dot(d2, r);
    f32 s = 0.0f, t = 0.0f;
    constexpr f32 eps = 1.0e-12f;
    if (a <= eps && e <= eps) {
        c2 = p2;
        return Vec3::dot(r, r);
    }
    if (a <= eps) {
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const f32 c = Vec3::dot(d1, r);
        if (e <= eps) {
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const f32 b     = Vec3::dot(d1, d2);
            const f32 denom = a * e - b * b;
            s               = denom > eps ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t               = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    const Vec3 c1 = p1 + d1 * s;
    c2            = p2 + d2 * t;
    return (c1 - c2).lengthSquared();
}

// Where the line through p (direction d, any length) crosses the triangle, as
// a multiple of d; false if it does not. Either side.
[[nodiscard]] bool lineTriangle(const Vec3& p, const Vec3& d, const Vec3& a, const Vec3& b, const Vec3& c, f32& t) noexcept {
    const Vec3 e1 = b - a, e2 = c - a;
    const Vec3 h  = Vec3::cross(d, e2);
    const f32 det = Vec3::dot(e1, h);
    if (std::fabs(det) < 1.0e-12f) {
        return false;
    }
    const f32 inv = 1.0f / det;
    const Vec3 s  = p - a;
    const f32 u   = Vec3::dot(s, h) * inv;
    if (u < 0.0f || u > 1.0f) {
        return false;
    }
    const Vec3 q = Vec3::cross(s, e1);
    const f32 v  = Vec3::dot(d, q) * inv;
    if (v < 0.0f || u + v > 1.0f) {
        return false;
    }
    t = Vec3::dot(e2, q) * inv;
    return true;
}

[[nodiscard]] f32 boxDistanceSq(const AABB& box, const Vec3& p) noexcept {
    const Vec3 c = vmax(box.min, vmin(p, box.max));
    return (c - p).lengthSquared();
}

[[nodiscard]] bool rayBox(const AABB& box, const Vec3& origin, const Vec3& inv, f32 maxDistance) noexcept {
    f32 t0 = 0.0f, t1 = maxDistance;
    for (int i = 0; i < 3; ++i) {
        const f32 o  = axis(origin, i);
        const f32 iv = axis(inv, i);
        f32 near     = (axis(box.min, i) - o) * iv;
        f32 far      = (axis(box.max, i) - o) * iv;
        if (near > far) std::swap(near, far);
        t0 = std::max(t0, near);
        t1 = std::min(t1, far);
        if (t0 > t1) return false;
    }
    return true;
}

} // namespace

f32 segmentTriangleDistance(const Vec3& p, const Vec3& q, const Vec3& a, const Vec3& b, const Vec3& c, Vec3* onTriangle) noexcept {
    f32 t = 0.0f;
    if (lineTriangle(p, q - p, a, b, c, t) && t >= 0.0f && t <= 1.0f) {
        if (onTriangle != nullptr) *onTriangle = p + (q - p) * t;
        return 0.0f;
    }
    f32 best  = std::numeric_limits<f32>::infinity();
    Vec3 at{};
    const auto take = [&](f32 distanceSq, const Vec3& point) {
        if (distanceSq < best) {
            best = distanceSq;
            at   = point;
        }
    };
    const Vec3 onP = closestOnTriangle(p, a, b, c);
    take((onP - p).lengthSquared(), onP);
    const Vec3 onQ = closestOnTriangle(q, a, b, c);
    take((onQ - q).lengthSquared(), onQ);
    Vec3 edge{};
    take(segmentSegment(p, q, a, b, edge), edge);
    take(segmentSegment(p, q, b, c, edge), edge);
    take(segmentSegment(p, q, c, a, edge), edge);
    if (onTriangle != nullptr) *onTriangle = at;
    return std::sqrt(best);
}

void VisualWorld::clear() {
    m_triangles.clear();
    m_nodes.clear();
    m_names.clear();
    m_bounds = AABB{};
}

std::string_view VisualWorld::objectName(u32 object) const noexcept {
    return object < m_names.size() ? std::string_view{m_names[object]} : std::string_view{"?"};
}

void VisualWorld::append(const GltfModelData& data, u32 object, const Vec3& position, const math::Quat& rotation, const Vec3& scale) {
    for (const GltfNodeData& node : data.nodes) {
        if (node.meshGroupIndex < 0) {
            continue;
        }
        for (const u32 primitive : data.meshGroups[static_cast<usize>(node.meshGroupIndex)].primitiveIndices) {
            const MeshData& mesh = data.primitives[primitive].mesh;
            const auto place     = [&](u32 index) {
                const Vec3 local = node.worldMatrix.transformPoint(mesh.vertices[index].position);
                return position + rotation.rotate(Vec3{local.x * scale.x, local.y * scale.y, local.z * scale.z});
            };
            for (usize i = 0; i + 2 < mesh.indices.size(); i += 3) {
                m_triangles.push_back(Triangle{place(mesh.indices[i]), place(mesh.indices[i + 1]), place(mesh.indices[i + 2]), object});
            }
        }
    }
}

bool VisualWorld::addModel(const std::filesystem::path& modelFile, std::string_view name, const Vec3& position, const math::Quat& rotation,
                           const Vec3& scale, std::string* error) {
    GltfModelData data{};
    if (!loadGltfModelData(modelFile, data, error, GltfLoadOptions{GltfImageLoading::None})) { // triangles only: no image is decoded
        return false;
    }
    m_names.emplace_back(name);
    append(data, static_cast<u32>(m_names.size() - 1u), position, rotation, scale);
    return true;
}

bool VisualWorld::addManifest(const SceneManifest& manifest, const Selection& selection, std::string* error) {
    std::unordered_map<std::string, GltfModelData> models;
    for (const SceneObjectDesc& obj : manifest.objects()) {
        if (obj.role == SceneObjectRole::Dynamic || (obj.role == SceneObjectRole::Static && !selection.statics) ||
            (obj.role == SceneObjectRole::Decor && !selection.decor)) {
            continue;
        }
        if (!selection.onlyObject.empty() && obj.name != selection.onlyObject) {
            continue;
        }
        if (std::find(selection.skipArchetypes.begin(), selection.skipArchetypes.end(), obj.archetypeId) != selection.skipArchetypes.end()) {
            continue;
        }
        const SceneArchetypeDesc* arch = manifest.findArchetype(obj.archetypeId);
        if (arch == nullptr) {
            continue;
        }
        auto it = models.find(arch->id);
        if (it == models.end()) {
            GltfModelData data{};
            if (!loadGltfModelData(manifest.baseDirectory() / arch->modelRelativePath, data, error, GltfLoadOptions{GltfImageLoading::None})) {
                return false;
            }
            it = models.emplace(arch->id, std::move(data)).first;
        }
        m_names.push_back(obj.name);
        append(it->second, static_cast<u32>(m_names.size() - 1u), obj.position, obj.rotation, obj.scale);
    }
    return true;
}

void VisualWorld::split(u32 nodeIndex, u32 first, u32 count, u32 depth) {
    AABB box{Vec3{std::numeric_limits<f32>::max()}, Vec3{std::numeric_limits<f32>::lowest()}};
    AABB centroids = box;
    for (u32 i = first; i < first + count; ++i) {
        const Triangle& t = m_triangles[i];
        box.min           = vmin(box.min, vmin(t.a, vmin(t.b, t.c)));
        box.max           = vmax(box.max, vmax(t.a, vmax(t.b, t.c)));
        const Vec3 mid    = (t.a + t.b + t.c) * (1.0f / 3.0f);
        centroids.min     = vmin(centroids.min, mid);
        centroids.max     = vmax(centroids.max, mid);
    }
    m_nodes[nodeIndex].bounds = box;
    const Vec3 size           = centroids.max - centroids.min;
    const int along           = size.x >= size.y && size.x >= size.z ? 0 : (size.y >= size.z ? 1 : 2);
    if (count <= kLeafSize || depth > 48u || !(axis(size, along) > 1.0e-6f)) {
        m_nodes[nodeIndex].left  = first;
        m_nodes[nodeIndex].count = count;
        return;
    }
    const u32 half = count / 2u;
    std::nth_element(m_triangles.begin() + first, m_triangles.begin() + first + half, m_triangles.begin() + first + count,
                     [along](const Triangle& l, const Triangle& r) {
                         return axis(l.a + l.b + l.c, along) < axis(r.a + r.b + r.c, along);
                     });
    const u32 left = static_cast<u32>(m_nodes.size());
    m_nodes.push_back({});
    m_nodes.push_back({});
    m_nodes[nodeIndex].left  = left;
    m_nodes[nodeIndex].count = 0;
    split(left, first, half, depth + 1u);
    split(left + 1u, first + half, count - half, depth + 1u);
}

void VisualWorld::finish() {
    m_nodes.clear();
    m_bounds = AABB{};
    if (m_triangles.empty()) {
        return;
    }
    m_nodes.reserve(m_triangles.size() / 2u + 2u);
    m_nodes.push_back({});
    split(0u, 0u, static_cast<u32>(m_triangles.size()), 0u);
    m_bounds = m_nodes[0].bounds;
}

VisualHit VisualWorld::raycast(const Vec3& origin, const Vec3& directionIn, f32 maxDistance) const noexcept {
    VisualHit out{};
    const f32 length = directionIn.length();
    if (m_nodes.empty() || !(length > 1.0e-8f) || !(maxDistance > 0.0f)) {
        return out;
    }
    const Vec3 dir = directionIn / length;
    const auto inverse = [](f32 v) { return std::fabs(v) > 1.0e-9f ? 1.0f / v : (v < 0.0f ? -1.0e9f : 1.0e9f); };
    const Vec3 inv{inverse(dir.x), inverse(dir.y), inverse(dir.z)};
    f32 best = maxDistance;
    u32 stack[64];
    u32 top      = 0;
    stack[top++] = 0u;
    while (top > 0u) {
        const Node& node = m_nodes[stack[--top]];
        if (!rayBox(node.bounds, origin, inv, best)) {
            continue;
        }
        if (node.count == 0u) {
            if (top + 2u <= 64u) {
                stack[top++] = node.left;
                stack[top++] = node.left + 1u;
            }
            continue;
        }
        for (u32 i = node.left; i < node.left + node.count; ++i) {
            const Triangle& t = m_triangles[i];
            f32 at            = 0.0f;
            if (lineTriangle(origin, dir, t.a, t.b, t.c, at) && at >= 0.0f && at < best) {
                best          = at;
                out.hit       = true;
                out.distance  = at;
                out.point     = origin + dir * at;
                const Vec3 n  = Vec3::cross(t.b - t.a, t.c - t.a).normalized();
                out.normal    = Vec3::dot(n, dir) > 0.0f ? -n : n;
                out.object    = t.object;
            }
        }
    }
    return out;
}

VisualNearest VisualWorld::nearest(const Vec3& a, const Vec3& b, f32 reach) const noexcept {
    VisualNearest out{};
    if (m_nodes.empty() || !(reach >= 0.0f)) {
        return out;
    }
    const Vec3 mid       = (a + b) * 0.5f;
    const f32 halfLength = 0.5f * (b - a).length();
    f32 best             = reach;
    u32 stack[64];
    u32 top      = 0;
    stack[top++] = 0u;
    while (top > 0u) {
        const Node& node = m_nodes[stack[--top]];
        const f32 limit  = best + halfLength;
        if (boxDistanceSq(node.bounds, mid) > limit * limit) {
            continue;
        }
        if (node.count == 0u) {
            if (top + 2u <= 64u) {
                stack[top++] = node.left;
                stack[top++] = node.left + 1u;
            }
            continue;
        }
        for (u32 i = node.left; i < node.left + node.count; ++i) {
            const Triangle& t = m_triangles[i];
            Vec3 on{};
            const f32 d = segmentTriangleDistance(a, b, t.a, t.b, t.c, &on);
            if (d <= best) {
                best         = d;
                out.found    = true;
                out.distance = d;
                out.point    = on;
                out.object   = t.object;
            }
        }
    }
    return out;
}

} // namespace agi::village
