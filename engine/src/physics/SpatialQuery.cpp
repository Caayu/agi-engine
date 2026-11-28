#include "agi/physics/SpatialQuery.hpp"
#include "agi/math/Mat3.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace agi::SpatialQuery {

namespace {

// min/max form: no precondition on the bounds (std::clamp asserts lo <= hi).
[[nodiscard]] f32 clampf(f32 x, f32 lo, f32 hi) noexcept { return std::min(std::max(x, lo), hi); }

// Squared distance from a local-space point to the box [-e, e].
[[nodiscard]] f32 pointBoxDistSq(const f32 p[3], const f32 e[3]) noexcept {
    f32 sum = 0.0f;
    for (int i = 0; i < 3; ++i) {
        const f32 c = clampf(p[i], -e[i], e[i]);
        const f32 d = p[i] - c;
        sum += d * d;
    }
    return sum;
}

// Closest point to `p` on segment [a, b].
[[nodiscard]] math::Vec3 closestOnSegment(const math::Vec3& a, const math::Vec3& b, const math::Vec3& p) noexcept {
    const math::Vec3 ab = b - a;
    const f32 len2      = math::Vec3::dot(ab, ab);
    if (!(len2 > 1.0e-12f)) {
        return a;
    }
    const f32 s = clampf(math::Vec3::dot(p - a, ab) / len2, 0.0f, 1.0f);
    return a + ab * s;
}

} // namespace

ClosestPoints closestSegmentBox(const math::Vec3& a, const math::Vec3& b,
                                const math::Vec3& center, const math::Quat& rotation,
                                const math::Vec3& halfExtents) noexcept {
    // In box space the squared distance of p(s) = o + s*d to the box is a sum
    // of per-axis terms, each 0 inside the slab and a quadratic outside it:
    // a convex piecewise quadratic in s with at most 6 breakpoints (where an
    // axis crosses +-e). Minimizing the quadratic of every piece gives the
    // exact closest pair without iteration.
    const math::Mat3 rot    = math::Mat3::fromQuat(rotation);
    const math::Mat3 invRot = rot.transpose();
    const math::Vec3 oV     = invRot * (a - center);
    const math::Vec3 dV     = invRot * (b - a);
    const f32 o[3] = {oV.x, oV.y, oV.z};
    const f32 d[3] = {dV.x, dV.y, dV.z};
    const f32 e[3] = {halfExtents.x, halfExtents.y, halfExtents.z};

    f32 breaks[8];
    int count   = 0;
    breaks[count++] = 0.0f;
    for (int i = 0; i < 3; ++i) {
        if (d[i] == 0.0f) continue;
        for (const f32 bound : {-e[i], e[i]}) {
            const f32 s = (bound - o[i]) / d[i];
            if (s > 0.0f && s < 1.0f) breaks[count++] = s;
        }
    }
    breaks[count++] = 1.0f;
    std::sort(breaks, breaks + count);

    f32 bestS  = 0.0f;
    f32 bestSq = std::numeric_limits<f32>::infinity();
    for (int k = 0; k + 1 < count; ++k) {
        const f32 s0 = breaks[k];
        const f32 s1 = breaks[k + 1];
        if (k > 0 && !(s1 > s0)) continue;
        const f32 mid = 0.5f * (s0 + s1);
        // f(s) = A s^2 + B s + C on this piece; only the slope terms matter.
        f32 A = 0.0f;
        f32 B = 0.0f;
        for (int i = 0; i < 3; ++i) {
            const f32 x = o[i] + mid * d[i];
            f32 k0 = 0.0f;
            if (x > e[i]) {
                k0 = o[i] - e[i];
            } else if (x < -e[i]) {
                k0 = o[i] + e[i];
            } else {
                continue;
            }
            A += d[i] * d[i];
            B += 2.0f * k0 * d[i];
        }
        f32 s = s0;
        if (A > 0.0f) {
            s = clampf(-B / (2.0f * A), s0, s1);
        }
        const f32 p[3] = {o[0] + s * d[0], o[1] + s * d[1], o[2] + s * d[2]};
        const f32 sq   = pointBoxDistSq(p, e);
        if (sq < bestSq) {
            bestSq = sq;
            bestS  = s;
        }
        if (bestSq == 0.0f) break;
    }
    // Endpoint 1 is covered by the last piece's clamp; a degenerate segment
    // (d == 0) has a single piece evaluated at s = 0.

    ClosestPoints out{};
    const f32 p[3] = {o[0] + bestS * d[0], o[1] + bestS * d[1], o[2] + bestS * d[2]};
    const math::Vec3 local{p[0], p[1], p[2]};
    const math::Vec3 clamped{clampf(p[0], -e[0], e[0]), clampf(p[1], -e[1], e[1]), clampf(p[2], -e[2], e[2])};
    out.onSegment = a + (b - a) * bestS;
    out.onBody    = center + rot * clamped;
    out.distance  = std::sqrt(bestSq);
    const math::Vec3 localN = local - clamped;
    const f32 nLen          = localN.length();
    if (nLen > 1.0e-7f) {
        out.normal      = rot * (localN / nLen);
        out.normalValid = true;
    }
    return out;
}

ClosestPoints closestSegmentBody(const RigidBody& body, const math::Vec3& a, const math::Vec3& b) noexcept {
    if (body.collider.type == ColliderType::Sphere) {
        ClosestPoints out{};
        const math::Vec3 q   = closestOnSegment(a, b, body.position);
        const math::Vec3 off = q - body.position;
        const f32 len        = off.length();
        out.onSegment        = q;
        out.distance         = len - body.collider.radius;
        if (len > 1.0e-7f) {
            out.normal      = off / len;
            out.normalValid = true;
        }
        out.onBody = body.position + out.normal * body.collider.radius;
        return out;
    }
    return closestSegmentBox(a, b, body.position, body.rotation, body.collider.halfExtents);
}

bool overlapAabb(const RigidBody& body, const AABB& box) noexcept {
    return body.collider.computeWorldAABB(body.position, body.rotation).overlaps(box);
}

bool overlapSphere(const RigidBody& body, const math::Vec3& center, f32 radius) noexcept {
    if (body.collider.type == ColliderType::Sphere) {
        const f32 r = radius + body.collider.radius;
        return (center - body.position).lengthSquared() <= r * r;
    }
    const ClosestPoints cp = closestSegmentBox(center, center, body.position, body.rotation, body.collider.halfExtents);
    return cp.distance <= radius;
}

bool overlapCapsule(const RigidBody& body, const Capsule& capsule) noexcept {
    return closestSegmentBody(body, capsule.pointA, capsule.pointB).distance <= capsule.radius;
}

bool overlapBox(const RigidBody& body, const math::Vec3& center, const math::Vec3& halfExtents,
                const math::Quat& rotation) noexcept {
    if (body.collider.type == ColliderType::Sphere) {
        const ClosestPoints cp = closestSegmentBox(body.position, body.position, center, rotation, halfExtents);
        return cp.distance <= body.collider.radius;
    }

    // OBB-OBB separating axis test (Ericson, Real-Time Collision Detection 4.4.1).
    const math::Mat3 ra = math::Mat3::fromQuat(rotation);
    const math::Mat3 rb = math::Mat3::fromQuat(body.rotation);
    const f32 ea[3] = {halfExtents.x, halfExtents.y, halfExtents.z};
    const math::Vec3& heB = body.collider.halfExtents;
    const f32 eb[3] = {heB.x, heB.y, heB.z};
    math::Vec3 axA[3], axB[3];
    for (int i = 0; i < 3; ++i) {
        axA[i] = ra.column(static_cast<usize>(i));
        axB[i] = rb.column(static_cast<usize>(i));
    }
    f32 R[3][3], AbsR[3][3];
    constexpr f32 kEps = 1.0e-6f;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            R[i][j]    = math::Vec3::dot(axA[i], axB[j]);
            AbsR[i][j] = std::fabs(R[i][j]) + kEps;
        }
    }
    const math::Vec3 tw = body.position - center;
    const f32 t[3] = {math::Vec3::dot(tw, axA[0]), math::Vec3::dot(tw, axA[1]), math::Vec3::dot(tw, axA[2])};

    for (int i = 0; i < 3; ++i) {
        const f32 rA = ea[i];
        const f32 rB = eb[0] * AbsR[i][0] + eb[1] * AbsR[i][1] + eb[2] * AbsR[i][2];
        if (std::fabs(t[i]) > rA + rB) return false;
    }
    for (int j = 0; j < 3; ++j) {
        const f32 rA = ea[0] * AbsR[0][j] + ea[1] * AbsR[1][j] + ea[2] * AbsR[2][j];
        const f32 rB = eb[j];
        if (std::fabs(t[0] * R[0][j] + t[1] * R[1][j] + t[2] * R[2][j]) > rA + rB) return false;
    }
    for (int i = 0; i < 3; ++i) {
        const int i1 = (i + 1) % 3;
        const int i2 = (i + 2) % 3;
        for (int j = 0; j < 3; ++j) {
            const int j1 = (j + 1) % 3;
            const int j2 = (j + 2) % 3;
            const f32 rA = ea[i1] * AbsR[i2][j] + ea[i2] * AbsR[i1][j];
            const f32 rB = eb[j1] * AbsR[i][j2] + eb[j2] * AbsR[i][j1];
            if (std::fabs(t[i2] * R[i1][j] - t[i1] * R[i2][j]) > rA + rB) return false;
        }
    }
    return true;
}

bool castCapsule(const RigidBody& body, const Capsule& capsule, const math::Vec3& direction,
                 f32 maxDistance, ShapeCastHit& out) noexcept {
    out = ShapeCastHit{};
    // Tolerance scales with the coordinates so far-from-origin casts still
    // converge despite float spacing (~6e-8 relative).
    const f32 scale = std::max({std::fabs(capsule.pointA.x), std::fabs(capsule.pointA.y), std::fabs(capsule.pointA.z),
                                std::fabs(capsule.pointB.x), std::fabs(capsule.pointB.y), std::fabs(capsule.pointB.z)}) +
                      maxDistance;
    const f32 tolerance = std::max(1.0e-4f, 4.0e-7f * scale);
    constexpr int kMaxIterations = 32;

    f32 t = 0.0f;
    for (int iter = 0; iter < kMaxIterations; ++iter) {
        const math::Vec3 shift = direction * t;
        const ClosestPoints cp = closestSegmentBody(body, capsule.pointA + shift, capsule.pointB + shift);
        const f32 gap          = cp.distance - capsule.radius;
        if (gap <= tolerance) {
            out.hit              = true;
            out.distance         = t;
            out.startPenetrating = (iter == 0) && gap < 0.0f;
            out.normal           = cp.normalValid ? cp.normal : -direction;
            out.point            = cp.onBody;
            return true;
        }
        // D(t) is convex, so the tangent step t + D / -D' never passes the root;
        // D' >= 0 means the distance never decreases again.
        const f32 approach = -math::Vec3::dot(direction, cp.normal);
        if (!cp.normalValid || !(approach > 1.0e-6f)) {
            return false;
        }
        t += gap / approach;
        if (!(t <= maxDistance)) {
            return false;
        }
    }
    return false; // grazing contact that did not converge: reported as a miss
}

} // namespace agi::SpatialQuery
