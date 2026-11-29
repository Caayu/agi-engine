// The registry of shared collision shapes (v0.6.6) and what builds them:
// convex hulls from point clouds, compounds from convex children, and the
// mass properties of both.
//
// The hull builder is exhaustive on purpose. A hull here has at most 32
// vertices, so every plane through three of them can simply be tried (4,960
// planes at most): no incremental algorithm, no horizon, no numerical state
// to go wrong, and the result is validated (closed surface, Euler's formula)
// before anything uses it.

#include "agi/physics/CollisionShapes.hpp"
#include "agi/math/Mat3.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace agi {

namespace {

using math::Mat3;
using math::Quat;
using math::Vec3;

struct Record {
    std::unique_ptr<ConvexHull>    hull;
    std::unique_ptr<CompoundShape> compound;
    u32                            generation{1};
    bool                           alive{false};
};

struct Registry {
    std::vector<Record> records;
    std::vector<u16>    freeSlots;
    usize               alive{0};
};

Registry& registry() noexcept {
    static Registry instance;
    return instance;
}

constexpr usize kMaxShapes = 0xFFFFu;

[[nodiscard]] const Record* lookup(const Collider& collider) noexcept {
    const Registry& r = registry();
    if (collider.shape >= r.records.size()) {
        return nullptr;
    }
    const Record& record = r.records[collider.shape];
    return (record.alive && static_cast<u8>(record.generation) == collider.shapeGeneration) ? &record : nullptr;
}

[[nodiscard]] bool isFinite(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
[[nodiscard]] bool isFinite(const Quat& q) noexcept {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}

[[nodiscard]] Vec3 vmin(const Vec3& a, const Vec3& b) noexcept { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
[[nodiscard]] Vec3 vmax(const Vec3& a, const Vec3& b) noexcept { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

// ---- Symmetric 3x3 matrices as six numbers --------------------------------
struct Sym3 {
    f32 xx{0}, yy{0}, zz{0}, xy{0}, xz{0}, yz{0};
    Sym3& operator+=(const Sym3& o) noexcept {
        xx += o.xx; yy += o.yy; zz += o.zz; xy += o.xy; xz += o.xz; yz += o.yz;
        return *this;
    }
};

// R * diag(d) * R^T
[[nodiscard]] Sym3 rotatedDiagonal(const Mat3& r, const Vec3& d) noexcept {
    const f32 dv[3] = {d.x, d.y, d.z};
    f32 out[3][3]   = {};
    for (usize i = 0; i < 3; ++i) {
        for (usize j = i; j < 3; ++j) {
            f32 sum = 0.0f;
            for (usize k = 0; k < 3; ++k) {
                sum += r.m[i][k] * dv[k] * r.m[j][k];
            }
            out[i][j] = sum;
        }
    }
    return {out[0][0], out[1][1], out[2][2], out[0][1], out[0][2], out[1][2]};
}

// Inertia of a point mass `m` at `d` from the axis origin.
[[nodiscard]] Sym3 pointInertia(f32 m, const Vec3& d) noexcept {
    return {m * (d.y * d.y + d.z * d.z), m * (d.x * d.x + d.z * d.z), m * (d.x * d.x + d.y * d.y),
            -m * d.x * d.y, -m * d.x * d.z, -m * d.y * d.z};
}

[[nodiscard]] Quat quatFromMat3(const Mat3& m) noexcept {
    const f32 trace = m.m[0][0] + m.m[1][1] + m.m[2][2];
    Quat q{};
    if (trace > 0.0f) {
        const f32 s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(m.m[2][1] - m.m[1][2]) / s, (m.m[0][2] - m.m[2][0]) / s, (m.m[1][0] - m.m[0][1]) / s, 0.25f * s};
    } else if (m.m[0][0] > m.m[1][1] && m.m[0][0] > m.m[2][2]) {
        const f32 s = std::sqrt(1.0f + m.m[0][0] - m.m[1][1] - m.m[2][2]) * 2.0f;
        q = {0.25f * s, (m.m[0][1] + m.m[1][0]) / s, (m.m[0][2] + m.m[2][0]) / s, (m.m[2][1] - m.m[1][2]) / s};
    } else if (m.m[1][1] > m.m[2][2]) {
        const f32 s = std::sqrt(1.0f + m.m[1][1] - m.m[0][0] - m.m[2][2]) * 2.0f;
        q = {(m.m[0][1] + m.m[1][0]) / s, 0.25f * s, (m.m[1][2] + m.m[2][1]) / s, (m.m[0][2] - m.m[2][0]) / s};
    } else {
        const f32 s = std::sqrt(1.0f + m.m[2][2] - m.m[0][0] - m.m[1][1]) * 2.0f;
        q = {(m.m[0][2] + m.m[2][0]) / s, (m.m[1][2] + m.m[2][1]) / s, 0.25f * s, (m.m[1][0] - m.m[0][1]) / s};
    }
    return q.normalized();
}

// Principal moments and axes of a symmetric positive tensor (cyclic Jacobi).
// A tensor that is already diagonal for practical purposes keeps the
// identity frame, so a box-shaped hull has the inertia of the box.
void diagonalize(const Sym3& tensor, Vec3& moments, Quat& frame) noexcept {
    const f32 scale = std::fabs(tensor.xx) + std::fabs(tensor.yy) + std::fabs(tensor.zz);
    if (std::fabs(tensor.xy) + std::fabs(tensor.xz) + std::fabs(tensor.yz) <= 1.0e-5f * scale) {
        moments = {tensor.xx, tensor.yy, tensor.zz};
        frame   = Quat::identity();
        return;
    }
    f32 a[3][3] = {{tensor.xx, tensor.xy, tensor.xz}, {tensor.xy, tensor.yy, tensor.yz}, {tensor.xz, tensor.yz, tensor.zz}};
    f32 v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int sweep = 0; sweep < 24; ++sweep) {
        const f32 off = std::fabs(a[0][1]) + std::fabs(a[0][2]) + std::fabs(a[1][2]);
        if (off <= 1.0e-9f * scale) {
            break;
        }
        for (int p = 0; p < 2; ++p) {
            for (int q = p + 1; q < 3; ++q) {
                if (std::fabs(a[p][q]) <= 1.0e-12f * scale) {
                    continue;
                }
                const f32 theta = (a[q][q] - a[p][p]) / (2.0f * a[p][q]);
                const f32 t     = (theta >= 0.0f ? 1.0f : -1.0f) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0f));
                const f32 c     = 1.0f / std::sqrt(t * t + 1.0f);
                const f32 s     = t * c;
                for (int k = 0; k < 3; ++k) { // columns p and q of a
                    const f32 akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (int k = 0; k < 3; ++k) { // rows p and q of a
                    const f32 apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (int k = 0; k < 3; ++k) {
                    const f32 vkp = v[k][p], vkq = v[k][q];
                    v[k][p] = c * vkp - s * vkq;
                    v[k][q] = s * vkp + c * vkq;
                }
            }
        }
    }
    Mat3 axes{};
    for (usize r = 0; r < 3; ++r) {
        for (usize c = 0; c < 3; ++c) {
            axes.m[r][c] = v[r][c];
        }
    }
    // A rotation, not a reflection.
    const Vec3 x = axes.column(0), y = axes.column(1), z = axes.column(2);
    if (Vec3::dot(Vec3::cross(x, y), z) < 0.0f) {
        for (usize r = 0; r < 3; ++r) {
            axes.m[r][2] = -axes.m[r][2];
        }
    }
    moments = {a[0][0], a[1][1], a[2][2]};
    frame   = quatFromMat3(axes);
}

// ---- Hull construction ------------------------------------------------------
struct BuiltFace {
    Vec3 normal{};
    f32  offset{0.0f};
    u8   vertices[kMaxHullVertices]{};
    u32  count{0};
};

// The faces of the convex hull of `count` (<= 64) points: every plane through
// three of them that leaves no point outside. Returns false when the points
// have no volume or the tolerance cannot tell the faces apart.
[[nodiscard]] bool buildFaces(const Vec3* points, u32 count, f32 eps, std::vector<BuiltFace>& faces, u64& usedMask) {
    faces.clear();
    usedMask = 0;
    struct Plane {
        Vec3 n;
        f32  d;
    };
    std::vector<Plane> planes;
    std::vector<u64>   onPlane; // bit per point
    for (u32 i = 0; i < count; ++i) {
        for (u32 j = i + 1; j < count; ++j) {
            for (u32 k = j + 1; k < count; ++k) {
                Vec3 n        = Vec3::cross(points[j] - points[i], points[k] - points[i]);
                const f32 len = n.length();
                if (!(len > eps * eps)) {
                    continue; // the three are (nearly) on a line
                }
                n     = n / len;
                f32 d = Vec3::dot(n, points[i]);
                bool above = false, below = false;
                u64 mask = 0;
                for (u32 m = 0; m < count && !(above && below); ++m) {
                    const f32 s = Vec3::dot(n, points[m]) - d;
                    if (s > eps) {
                        above = true;
                    } else if (s < -eps) {
                        below = true;
                    } else {
                        mask |= u64{1} << m;
                    }
                }
                if (above && below) {
                    continue; // cuts through the cloud
                }
                if (!above && !below) {
                    return false; // every point on one plane: no volume
                }
                if (above) {
                    n = -n;
                    d = -d;
                }
                bool known = false;
                for (usize p = 0; p < planes.size(); ++p) {
                    if (Vec3::dot(planes[p].n, n) > 0.99999f && std::fabs(planes[p].d - d) <= 2.0f * eps) {
                        onPlane[p] |= mask; // the same face found from another triple
                        known = true;
                        break;
                    }
                }
                if (!known) {
                    planes.push_back({n, d});
                    onPlane.push_back(mask);
                }
            }
        }
    }
    if (planes.size() < 4u || planes.size() > 4u * kMaxHullFaces) {
        return false;
    }

    for (usize p = 0; p < planes.size(); ++p) {
        // The polygon of the face: 2D convex hull of the points on its plane.
        const Vec3 n = planes[p].n;
        const Vec3 u = (std::fabs(n.x) < 0.57735f ? Vec3::cross(n, Vec3{1.0f, 0.0f, 0.0f}) : Vec3::cross(n, Vec3{0.0f, 1.0f, 0.0f})).normalized();
        const Vec3 v = Vec3::cross(n, u); // u x v = n: counter-clockwise in (u, v) is counter-clockwise from outside
        struct Flat {
            f32 x, y;
            u8  index;
        };
        Flat flat[64];
        u32 flatCount = 0;
        for (u32 m = 0; m < count; ++m) {
            if ((onPlane[p] >> m) & 1u) {
                flat[flatCount++] = {Vec3::dot(points[m], u), Vec3::dot(points[m], v), static_cast<u8>(m)};
            }
        }
        if (flatCount < 3u) {
            return false;
        }
        std::sort(flat, flat + flatCount, [](const Flat& a, const Flat& b) noexcept { return a.x < b.x || (a.x == b.x && a.y < b.y); });
        const auto turn = [](const Flat& o, const Flat& a, const Flat& b) noexcept {
            return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
        };
        const f32 flatEps = eps * eps;
        Flat chain[130];
        u32 size = 0;
        for (u32 m = 0; m < flatCount; ++m) { // lower chain
            while (size >= 2u && turn(chain[size - 2], chain[size - 1], flat[m]) <= flatEps) --size;
            chain[size++] = flat[m];
        }
        const u32 lower = size + 1u;
        for (u32 m = flatCount - 1u; m-- > 0u;) { // upper chain
            while (size >= lower && turn(chain[size - 2], chain[size - 1], flat[m]) <= flatEps) --size;
            chain[size++] = flat[m];
        }
        --size; // the first point again
        if (size < 3u || size > kMaxHullVertices) {
            return false;
        }
        BuiltFace face{};
        face.normal = n;
        face.offset = planes[p].d;
        face.count  = size;
        for (u32 m = 0; m < size; ++m) {
            face.vertices[m] = chain[m].index;
            usedMask        |= u64{1} << chain[m].index;
        }
        faces.push_back(face);
    }
    return true;
}

// Volume, centre of mass and inertia about the origin (density 1) of a closed
// polyhedron given by its faces: a sum of tetrahedra from the origin.
void polyhedronMass(const Vec3* points, const std::vector<BuiltFace>& faces, f32& volume, Vec3& center, Sym3& inertiaAtOrigin) noexcept {
    f64 vol = 0.0;
    f64 cx = 0.0, cy = 0.0, cz = 0.0;
    f64 c[3][3] = {}; // covariance: integral of x x^T
    for (const BuiltFace& face : faces) {
        const Vec3& a = points[face.vertices[0]];
        for (u32 i = 1; i + 1 < face.count; ++i) {
            const Vec3& b = points[face.vertices[i]];
            const Vec3& d = points[face.vertices[i + 1]];
            const f64 det = static_cast<f64>(Vec3::dot(a, Vec3::cross(b, d)));
            vol += det / 6.0;
            cx  += det * static_cast<f64>(a.x + b.x + d.x) / 24.0;
            cy  += det * static_cast<f64>(a.y + b.y + d.y) / 24.0;
            cz  += det * static_cast<f64>(a.z + b.z + d.z) / 24.0;
            const f64 p[3][3] = {{a.x, a.y, a.z}, {b.x, b.y, b.z}, {d.x, d.y, d.z}};
            // Covariance of the tetrahedron (0, a, b, d): det / 120 * sum over
            // vertex pairs, each vertex counted twice with itself.
            for (int r = 0; r < 3; ++r) {
                for (int s = 0; s < 3; ++s) {
                    f64 sum = 0.0;
                    for (int m = 0; m < 3; ++m) {
                        for (int n = 0; n < 3; ++n) {
                            sum += p[m][r] * p[n][s] * (m == n ? 2.0 : 1.0);
                        }
                    }
                    c[r][s] += det * sum / 120.0;
                }
            }
        }
    }
    volume = static_cast<f32>(vol);
    center = vol > 0.0 ? Vec3{static_cast<f32>(cx / vol), static_cast<f32>(cy / vol), static_cast<f32>(cz / vol)} : Vec3::zero();
    const f64 trace = c[0][0] + c[1][1] + c[2][2];
    inertiaAtOrigin = {static_cast<f32>(trace - c[0][0]), static_cast<f32>(trace - c[1][1]), static_cast<f32>(trace - c[2][2]),
                       static_cast<f32>(-c[0][1]), static_cast<f32>(-c[0][2]), static_cast<f32>(-c[1][2])};
}

// Directions spread over the sphere (a Fibonacci spiral), for picking the
// extreme points of a large cloud.
[[nodiscard]] Vec3 spiralDirection(u32 i, u32 n) noexcept {
    const f32 y     = 1.0f - 2.0f * (static_cast<f32>(i) + 0.5f) / static_cast<f32>(n);
    const f32 r     = std::sqrt(std::max(1.0f - y * y, 0.0f));
    const f32 angle = 2.39996323f * static_cast<f32>(i);
    return {r * std::cos(angle), y, r * std::sin(angle)};
}

ShapeBuild fail(const char* why) noexcept {
    ShapeBuild out{};
    out.error = why;
    return out;
}

[[nodiscard]] ShapeId allocate(Record*& out) {
    Registry& r = registry();
    u16 index   = 0;
    if (!r.freeSlots.empty()) {
        index = r.freeSlots.back();
        r.freeSlots.pop_back();
    } else {
        if (r.records.size() >= kMaxShapes) {
            out = nullptr;
            return {};
        }
        index = static_cast<u16>(r.records.size());
        r.records.emplace_back();
    }
    Record& record = r.records[index];
    record.alive   = true;
    ++r.alive;
    out = &record;
    return ShapeId{index, record.generation};
}

} // namespace

// ---------------------------------------------------------------------------
// What a Collider asks of its shape
// ---------------------------------------------------------------------------
namespace detail {

f32 shapeVolume(const Collider& collider) noexcept {
    if (collider.type == ColliderType::Capsule) {
        return math::kPi * collider.radius * collider.radius * (2.0f * collider.capsuleHalfHeight() + (4.0f / 3.0f) * collider.radius);
    }
    const Record* record = lookup(collider);
    if (record == nullptr) {
        return 0.0f;
    }
    return record->hull ? record->hull->volume : record->compound->volume;
}

f32 shapeInnerRadius(const Collider& collider) noexcept {
    if (collider.type == ColliderType::Capsule) {
        return collider.radius;
    }
    const Record* record = lookup(collider);
    if (record == nullptr) {
        return 0.0f;
    }
    return record->hull ? record->hull->innerRadius : record->compound->innerRadius;
}

AABB shapeWorldAABB(const Collider& collider, const math::Vec3& pos, const math::Quat& rot) noexcept {
    if (collider.type == ColliderType::Capsule) {
        const Vec3 axis = rot.rotate({0.0f, collider.capsuleHalfHeight(), 0.0f});
        const Vec3 half{std::fabs(axis.x) + collider.radius, std::fabs(axis.y) + collider.radius, std::fabs(axis.z) + collider.radius};
        return {pos - half, pos + half};
    }
    const Record* record = lookup(collider);
    if (record == nullptr) {
        return {pos, pos};
    }
    // The local box as an oriented box: a bound, tight for a box-like hull.
    const AABB& local = record->hull ? record->hull->bounds : record->compound->bounds;
    const Vec3 centre = (local.min + local.max) * 0.5f;
    const Vec3 half   = (local.max - local.min) * 0.5f;
    const Mat3 r      = Mat3::fromQuat(rot);
    const Vec3 worldHalf{std::fabs(r.m[0][0]) * half.x + std::fabs(r.m[0][1]) * half.y + std::fabs(r.m[0][2]) * half.z,
                         std::fabs(r.m[1][0]) * half.x + std::fabs(r.m[1][1]) * half.y + std::fabs(r.m[1][2]) * half.z,
                         std::fabs(r.m[2][0]) * half.x + std::fabs(r.m[2][1]) * half.y + std::fabs(r.m[2][2]) * half.z};
    const Vec3 worldCentre = pos + r * centre;
    return {worldCentre - worldHalf, worldCentre + worldHalf};
}

} // namespace detail

// ---------------------------------------------------------------------------
// CollisionShapes
// ---------------------------------------------------------------------------
namespace CollisionShapes {

ShapeBuild createHull(std::span<const math::Vec3> points) {
    if (points.size() < 4u) {
        return fail("a hull needs at least four points");
    }
    Vec3 lo = points[0], hi = points[0];
    for (const Vec3& p : points) {
        if (!isFinite(p)) {
            return fail("a point is not finite");
        }
        lo = vmin(lo, p);
        hi = vmax(hi, p);
    }
    const f32 size = (hi - lo).length();
    if (!(size > 1.0e-4f) || !std::isfinite(size)) {
        return fail("the points have no extent");
    }

    // Candidates: every point of a small cloud, the extreme points of a large
    // one. Welded, so no two are the same vertex.
    constexpr u32 kMaxCandidates = 64;
    const f32 weld = 1.0e-4f * size;
    Vec3 candidates[kMaxCandidates];
    u32 candidateCount = 0;
    const auto offer = [&](const Vec3& p) noexcept {
        for (u32 i = 0; i < candidateCount; ++i) {
            if ((candidates[i] - p).lengthSquared() <= weld * weld) {
                return;
            }
        }
        if (candidateCount < kMaxCandidates) {
            candidates[candidateCount++] = p;
        }
    };
    if (points.size() <= kMaxCandidates) {
        for (const Vec3& p : points) offer(p);
    } else {
        // As many directions as there is room for candidates, spread evenly:
        // with more, the first ones taken would all be from one side (the
        // spiral runs from pole to pole) and the hull would be a cap of the
        // cloud (measured: 20% of a sphere's volume).
        constexpr u32 kDirections = kMaxCandidates;
        for (u32 d = 0; d < kDirections && candidateCount < kMaxCandidates; ++d) {
            const Vec3 dir = spiralDirection(d, kDirections);
            usize best     = 0;
            f32 bestDot    = -std::numeric_limits<f32>::infinity();
            for (usize i = 0; i < points.size(); ++i) {
                const f32 dot = Vec3::dot(points[i], dir);
                if (dot > bestDot) {
                    bestDot = dot;
                    best    = i;
                }
            }
            offer(points[best]);
        }
    }
    if (candidateCount < 4u) {
        return fail("fewer than four distinct points");
    }

    std::vector<BuiltFace> faces;
    u64 used = 0;
    f32 eps  = 1.0e-5f * size;
    bool ok  = buildFaces(candidates, candidateCount, eps, faces, used);
    if (!ok) {
        return fail("the points have no volume (flat, or a line)");
    }
    // Too many vertices: keep the ones farthest from each other and build again.
    u32 usedCount = 0;
    for (u32 i = 0; i < candidateCount; ++i) usedCount += static_cast<u32>((used >> i) & 1u);
    if (usedCount > kMaxHullVertices) {
        Vec3 kept[kMaxHullVertices];
        u32 keptCount = 0;
        bool taken[kMaxCandidates] = {};
        for (u32 pick = 0; pick < kMaxHullVertices; ++pick) {
            u32 best    = kMaxCandidates;
            f32 bestGap = -1.0f;
            for (u32 i = 0; i < candidateCount; ++i) {
                if (taken[i] || ((used >> i) & 1u) == 0u) continue;
                f32 gap = std::numeric_limits<f32>::infinity();
                if (keptCount == 0u) {
                    gap = candidates[i].x; // start from an extreme
                } else {
                    for (u32 k = 0; k < keptCount; ++k) gap = std::min(gap, (candidates[i] - kept[k]).lengthSquared());
                }
                if (gap > bestGap) {
                    bestGap = gap;
                    best    = i;
                }
            }
            if (best == kMaxCandidates) break;
            taken[best]       = true;
            kept[keptCount++] = candidates[best];
        }
        for (u32 i = 0; i < keptCount; ++i) candidates[i] = kept[i];
        candidateCount = keptCount;
        if (!buildFaces(candidates, candidateCount, eps, faces, used)) {
            return fail("the reduced hull has no volume");
        }
    }
    if (faces.size() > kMaxHullFaces) {
        return fail("too many faces");
    }

    // Mass properties in model space, then everything moves to the centre of mass.
    f32 volume = 0.0f;
    Vec3 centre{};
    Sym3 inertia{};
    polyhedronMass(candidates, faces, volume, centre, inertia);
    if (!(volume > 1.0e-9f * size * size * size) || !std::isfinite(volume)) {
        return fail("the hull has no volume");
    }

    auto hull = std::make_unique<ConvexHull>();
    u8 remap[kMaxCandidates];
    std::fill(std::begin(remap), std::end(remap), u8{0xFF});
    for (u32 i = 0; i < candidateCount; ++i) {
        if ((used >> i) & 1u) {
            remap[i] = static_cast<u8>(hull->vertices.size());
            hull->vertices.push_back(candidates[i] - centre);
        }
    }
    const usize vertexCount = hull->vertices.size();
    if (vertexCount < 4u || vertexCount > kMaxHullVertices) {
        return fail("the hull has too many or too few vertices");
    }
    // Faces and the edges between them. Every directed edge of a face must be
    // the reverse of an edge of exactly one other face.
    u8 owner[kMaxHullVertices][kMaxHullVertices];
    std::fill(&owner[0][0], &owner[0][0] + sizeof(owner), u8{0xFF});
    for (const BuiltFace& built : faces) {
        HullFace face{};
        face.normal = built.normal;
        face.offset = built.offset - Vec3::dot(built.normal, centre);
        face.first  = static_cast<u16>(hull->faceVertices.size());
        face.count  = static_cast<u16>(built.count);
        const u8 faceIndex = static_cast<u8>(hull->faces.size());
        for (u32 i = 0; i < built.count; ++i) {
            const u8 a = remap[built.vertices[i]];
            const u8 b = remap[built.vertices[(i + 1u) % built.count]];
            if (a == 0xFF || b == 0xFF || a == b || owner[a][b] != 0xFF) {
                return fail("the hull's faces do not close (try points that are less nearly coplanar)");
            }
            owner[a][b] = faceIndex;
            hull->faceVertices.push_back(a);
        }
        hull->faces.push_back(face);
    }
    for (usize a = 0; a < vertexCount; ++a) {
        for (usize b = a + 1; b < vertexCount; ++b) {
            const bool forward = owner[a][b] != 0xFF, backward = owner[b][a] != 0xFF;
            if (forward != backward) {
                return fail("the hull's faces do not close (try points that are less nearly coplanar)");
            }
            if (forward) {
                hull->edges.push_back({static_cast<u8>(a), static_cast<u8>(b), owner[a][b], owner[b][a]});
            }
        }
    }
    if (vertexCount + hull->faces.size() != hull->edges.size() + 2u || hull->edges.size() > kMaxHullEdges) {
        return fail("the hull is not a closed convex surface");
    }

    hull->volume = volume;
    // Inertia about the centre of mass (parallel axes, the other way).
    const Sym3 shift = pointInertia(volume, centre);
    const Sym3 atCentre{inertia.xx - shift.xx, inertia.yy - shift.yy, inertia.zz - shift.zz,
                        inertia.xy - shift.xy, inertia.xz - shift.xz, inertia.yz - shift.yz};
    diagonalize(atCentre, hull->inertia, hull->inertiaFrame);
    hull->bounds = {hull->vertices[0], hull->vertices[0]};
    for (const Vec3& v : hull->vertices) {
        hull->bounds.min     = vmin(hull->bounds.min, v);
        hull->bounds.max     = vmax(hull->bounds.max, v);
        hull->boundingRadius = std::max(hull->boundingRadius, v.length());
    }
    hull->innerRadius = std::numeric_limits<f32>::infinity();
    for (const HullFace& face : hull->faces) {
        hull->innerRadius = std::min(hull->innerRadius, face.offset);
    }
    if (!(hull->innerRadius > 0.0f) || !(hull->inertia.x > 0.0f) || !(hull->inertia.y > 0.0f) || !(hull->inertia.z > 0.0f)) {
        return fail("the hull is degenerate");
    }

    Record* record   = nullptr;
    const ShapeId id = allocate(record);
    if (record == nullptr) {
        return fail("the shape registry is full");
    }
    record->hull = std::move(hull);
    ShapeBuild out{};
    out.id           = id;
    out.centerOfMass = centre;
    return out;
}

ShapeBuild createCompound(std::span<const CompoundChild> children) {
    if (children.empty() || children.size() > kMaxCompoundChildren) {
        return fail("a compound has 1 to 16 children");
    }
    f32 volume = 0.0f;
    Vec3 centre{};
    for (const CompoundChild& child : children) {
        if (child.collider.type == ColliderType::Compound) {
            return fail("a compound cannot contain a compound");
        }
        if (child.collider.type == ColliderType::Hull && lookup(child.collider) == nullptr) {
            return fail("a child refers to a shape that does not exist");
        }
        const f32 childVolume = child.collider.computeVolume();
        if (!isFinite(child.position) || !isFinite(child.rotation) || !(childVolume > 0.0f) || !std::isfinite(childVolume)) {
            return fail("a child has a non-finite pose or no volume");
        }
        volume += childVolume;
        centre += child.position * childVolume;
    }
    centre = centre / volume;

    auto compound = std::make_unique<CompoundShape>();
    Sym3 inertia{};
    bool first = true;
    for (const CompoundChild& source : children) {
        CompoundChild child = source;
        child.rotation      = child.rotation.normalized();
        child.position      = child.position - centre;
        const f32 childVolume = child.collider.computeVolume();
        // The child's own inertia, turned into the compound's space, plus its
        // mass at its place.
        const Mat3 r = Mat3::fromQuat(child.rotation * inertiaFrame(child.collider));
        inertia     += rotatedDiagonal(r, unitInertia(child.collider));
        inertia     += pointInertia(childVolume, child.position);
        const AABB box = child.collider.computeWorldAABB(child.position, child.rotation);
        compound->bounds.min = first ? box.min : vmin(compound->bounds.min, box.min);
        compound->bounds.max = first ? box.max : vmax(compound->bounds.max, box.max);
        first = false;
        compound->innerRadius = std::max(compound->innerRadius, child.collider.minCharacteristicRadius());
        compound->childBounds.push_back(box);
        compound->children.push_back(child);
    }
    compound->volume = volume;
    diagonalize(inertia, compound->inertia, compound->inertiaFrame);
    const Vec3 corner = vmax(Vec3{std::fabs(compound->bounds.min.x), std::fabs(compound->bounds.min.y), std::fabs(compound->bounds.min.z)},
                             Vec3{std::fabs(compound->bounds.max.x), std::fabs(compound->bounds.max.y), std::fabs(compound->bounds.max.z)});
    compound->boundingRadius = corner.length();
    if (!(compound->inertia.x > 0.0f) || !(compound->inertia.y > 0.0f) || !(compound->inertia.z > 0.0f)) {
        return fail("the compound is degenerate");
    }

    Record* record   = nullptr;
    const ShapeId id = allocate(record);
    if (record == nullptr) {
        return fail("the shape registry is full");
    }
    record->compound = std::move(compound);
    ShapeBuild out{};
    out.id           = id;
    out.centerOfMass = centre;
    return out;
}

bool destroy(ShapeId id) noexcept {
    Registry& r = registry();
    if (id.isNull() || id.index >= r.records.size()) {
        return false;
    }
    Record& record = r.records[id.index];
    if (!record.alive || record.generation != id.generation) {
        return false;
    }
    record.hull.reset();
    record.compound.reset();
    record.alive = false;
    do { // a collider keeps the low byte; it is never 0 for a live shape
        ++record.generation;
    } while (static_cast<u8>(record.generation) == 0u || record.generation == 0u);
    --r.alive;
    r.freeSlots.push_back(static_cast<u16>(id.index)); // capacity: the registry never holds more slots than records
    return true;
}

bool isAlive(ShapeId id) noexcept {
    const Registry& r = registry();
    return !id.isNull() && id.index < r.records.size() && r.records[id.index].alive &&
           r.records[id.index].generation == id.generation;
}

usize count() noexcept { return registry().alive; }

usize memoryBytes() noexcept {
    usize bytes = registry().records.capacity() * sizeof(Record);
    for (const Record& record : registry().records) {
        if (record.hull) {
            bytes += sizeof(ConvexHull) + record.hull->vertices.capacity() * sizeof(Vec3) +
                     record.hull->faces.capacity() * sizeof(HullFace) + record.hull->faceVertices.capacity() +
                     record.hull->edges.capacity() * sizeof(HullEdge);
        }
        if (record.compound) {
            bytes += sizeof(CompoundShape) + record.compound->children.capacity() * sizeof(CompoundChild) +
                     record.compound->childBounds.capacity() * sizeof(AABB);
        }
    }
    return bytes;
}

Collider collider(ShapeId id) noexcept {
    Collider c{};
    c.type        = ColliderType::Hull;
    c.shape       = 0xFFFFu;
    c.halfExtents = Vec3::zero();
    c.radius      = 0.0f;
    if (!isAlive(id)) {
        return c;
    }
    const Record& record = registry().records[id.index];
    c.type            = record.hull ? ColliderType::Hull : ColliderType::Compound;
    c.shape           = static_cast<u16>(id.index);
    c.shapeGeneration = static_cast<u8>(record.generation);
    const AABB& box   = record.hull ? record.hull->bounds : record.compound->bounds;
    c.halfExtents     = vmax(Vec3{std::fabs(box.min.x), std::fabs(box.min.y), std::fabs(box.min.z)},
                             Vec3{std::fabs(box.max.x), std::fabs(box.max.y), std::fabs(box.max.z)});
    c.radius          = record.hull ? record.hull->boundingRadius : record.compound->boundingRadius;
    return c;
}

const ConvexHull* hull(const Collider& collider) noexcept {
    if (collider.type != ColliderType::Hull) {
        return nullptr;
    }
    const Record* record = lookup(collider);
    return record != nullptr ? record->hull.get() : nullptr;
}

const CompoundShape* compound(const Collider& collider) noexcept {
    if (collider.type != ColliderType::Compound) {
        return nullptr;
    }
    const Record* record = lookup(collider);
    return record != nullptr ? record->compound.get() : nullptr;
}

math::Quat inertiaFrame(const Collider& collider) noexcept {
    if (!collider.usesShape()) {
        return Quat::identity();
    }
    const Record* record = lookup(collider);
    if (record == nullptr) {
        return Quat::identity();
    }
    return record->hull ? record->hull->inertiaFrame : record->compound->inertiaFrame;
}

math::Mat3 worldInvInertia(const Collider& collider, const math::Quat& rotation, const math::Vec3& localInvInertia) noexcept {
    const Mat3 rotMat = Mat3::fromQuat(rotation * inertiaFrame(collider));
    return rotMat * Mat3::diagonal(localInvInertia) * rotMat.transpose();
}

math::Vec3 unitInertia(const Collider& collider) noexcept {
    switch (collider.type) {
        case ColliderType::Box: {
            const f32 m = collider.computeVolume();
            const f32 w = 2.0f * collider.halfExtents.x, h = 2.0f * collider.halfExtents.y, d = 2.0f * collider.halfExtents.z;
            return {(1.0f / 12.0f) * m * (h * h + d * d), (1.0f / 12.0f) * m * (w * w + d * d), (1.0f / 12.0f) * m * (w * w + h * h)};
        }
        case ColliderType::Sphere: {
            const f32 i = 0.4f * collider.computeVolume() * collider.radius * collider.radius;
            return {i, i, i};
        }
        case ColliderType::Capsule: {
            // A cylinder and the two halves of a sphere at its ends.
            const f32 r        = collider.radius;
            const f32 length   = 2.0f * collider.capsuleHalfHeight();
            const f32 cylinder = math::kPi * r * r * length;
            const f32 sphere   = (4.0f / 3.0f) * math::kPi * r * r * r;
            const f32 along    = 0.5f * cylinder * r * r + 0.4f * sphere * r * r;
            const f32 across   = cylinder * (length * length / 12.0f + r * r / 4.0f) +
                                 sphere * (0.4f * r * r + length * length / 4.0f + 0.375f * length * r);
            return {across, along, across};
        }
        case ColliderType::Hull:
        case ColliderType::Compound: {
            const Record* record = lookup(collider);
            if (record == nullptr) {
                return Vec3::zero();
            }
            return record->hull ? record->hull->inertia : record->compound->inertia;
        }
    }
    return Vec3::zero();
}

} // namespace CollisionShapes

} // namespace agi
