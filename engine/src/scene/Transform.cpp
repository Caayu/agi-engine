#include "agi/scene/Transform.hpp"
#include <cmath>

namespace agi {

// Direct TRS construction (v0.3, ADR 0005).
//
// Reference semantics (v0.2): world = T * R * S with generic 4x4 products and
// normal = inverse(world)^T via a 4x4 cofactor inverse. With column vectors and
// row-major storage, the product expands to
//     world[r][c] = R[r][c] * s[c]   (r, c < 3)
//     world[r][3] = t[r],  world[3] = (0, 0, 0, 1).
// Every term the generic product adds is an exact zero (x*0, x*1, +0) for
// finite inputs, so this form is bit-identical to the reference except for
// the sign of zero. For the affine A = R*S, inverse(A)^T = R * S^-1 and the
// translation row of inverse(world)^T is -(A^-1 t)^T = -(S^-1 R^T t)^T:
//     normal[r][c] = R[r][c] / s[c]               (r, c < 3)
//     normal[3][c] = -(R[0][c]t.x + R[1][c]t.y + R[2][c]t.z) / s[c]
//     normal[r][3] = 0, normal[3][3] = 1.
// Singular contract preserved: the reference returns identity when the 4x4
// determinant has |det| < 1e-8; det(world) = sx*sy*sz for a unit quaternion.
// Rotation entries come from Quat::toMat4(), the same arithmetic as before.

namespace {

struct Rotation3 {
    f32 m[3][3];
};

[[nodiscard]] Rotation3 rotationOf(const math::Quat& q) noexcept {
    const math::Mat4 r = q.toMat4(); // normalizes; identity for |q| <= 1e-6
    Rotation3 out{};
    for (usize i = 0; i < 3; ++i) {
        for (usize j = 0; j < 3; ++j) {
            out.m[i][j] = r.m[i][j];
        }
    }
    return out;
}

[[nodiscard]] math::Mat4 composeWorld(const Rotation3& r, const math::Vec3& t, const math::Vec3& s) noexcept {
    math::Mat4 w{};
    const f32 sc[3] = {s.x, s.y, s.z};
    const f32 tr[3] = {t.x, t.y, t.z};
    for (usize i = 0; i < 3; ++i) {
        for (usize j = 0; j < 3; ++j) {
            w.m[i][j] = r.m[i][j] * sc[j];
        }
        w.m[i][3] = tr[i];
    }
    w.m[3][0] = 0.0f; w.m[3][1] = 0.0f; w.m[3][2] = 0.0f; w.m[3][3] = 1.0f;
    return w;
}

[[nodiscard]] math::Mat4 composeNormal(const Rotation3& r, const math::Vec3& t, const math::Vec3& s) noexcept {
    const f32 det = s.x * s.y * s.z;
    if (std::fabs(det) < 1.0e-8f) { // same threshold and NaN behaviour as Mat4::inverse()
        return math::Mat4::identity();
    }
    const f32 inv[3] = {1.0f / s.x, 1.0f / s.y, 1.0f / s.z};
    math::Mat4 n{};
    for (usize i = 0; i < 3; ++i) {
        for (usize j = 0; j < 3; ++j) {
            n.m[i][j] = r.m[i][j] * inv[j];
        }
        n.m[i][3] = 0.0f;
    }
    for (usize j = 0; j < 3; ++j) {
        n.m[3][j] = -(r.m[0][j] * t.x + r.m[1][j] * t.y + r.m[2][j] * t.z) * inv[j];
    }
    n.m[3][3] = 1.0f;
    return n;
}

} // namespace

math::Mat4 Transform::worldMatrix() const noexcept {
    return composeWorld(rotationOf(rotation), position, scale);
}

math::Mat4 Transform::normalMatrix() const noexcept {
    return composeNormal(rotationOf(rotation), position, scale);
}

void Transform::worldAndNormalMatrices(math::Mat4& outWorld, math::Mat4& outNormal) const noexcept {
    const Rotation3 r = rotationOf(rotation);
    outWorld  = composeWorld(r, position, scale);
    outNormal = composeNormal(r, position, scale);
}

math::Mat4 Transform::referenceWorldMatrix() const noexcept {
    return math::Mat4::translate(position) * rotation.toMat4() * math::Mat4::scale(scale);
}

math::Mat4 Transform::referenceNormalMatrix() const noexcept {
    return referenceWorldMatrix().inverse().transpose();
}

} // namespace agi
