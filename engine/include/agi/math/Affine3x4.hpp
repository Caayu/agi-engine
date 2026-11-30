#pragma once

#include "agi/math/Mat4.hpp"
#include "agi/math/Quat.hpp"
#include <cmath>
#include <type_traits>

namespace agi::math {

// Compact affine matrix. Row-major storage, column vectors, implicit row (0,0,0,1).
// Unlike scene::Transform, this path has no architecture-specific intrinsics.
struct Affine3x4 {
    f32 m[3][4]{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f}
    };

    [[nodiscard]] static constexpr Affine3x4 identity() noexcept { return {}; }

    // Local T * R * S; signed and non-uniform scales are retained.
    [[nodiscard]] static Affine3x4 fromTrs(const Vec3& translation, const Quat& rotation,
                                           const Vec3& scale) noexcept {
        const Mat4 r = rotation.toMat4();
        Affine3x4 out;
        for (usize row = 0; row < 3; ++row) {
            out.m[row][0] = r.m[row][0] * scale.x;
            out.m[row][1] = r.m[row][1] * scale.y;
            out.m[row][2] = r.m[row][2] * scale.z;
        }
        out.m[0][3] = translation.x;
        out.m[1][3] = translation.y;
        out.m[2][3] = translation.z;
        return out;
    }

    [[nodiscard]] constexpr Affine3x4 operator*(const Affine3x4& rhs) const noexcept {
        Affine3x4 out;
        for (usize row = 0; row < 3; ++row) {
            for (usize col = 0; col < 3; ++col) {
                out.m[row][col] = m[row][0] * rhs.m[0][col] +
                                  m[row][1] * rhs.m[1][col] +
                                  m[row][2] * rhs.m[2][col];
            }
            out.m[row][3] = m[row][0] * rhs.m[0][3] +
                            m[row][1] * rhs.m[1][3] +
                            m[row][2] * rhs.m[2][3] + m[row][3];
        }
        return out;
    }

    [[nodiscard]] constexpr Vec3 transformPoint(const Vec3& p) const noexcept {
        return {m[0][0]*p.x + m[0][1]*p.y + m[0][2]*p.z + m[0][3],
                m[1][0]*p.x + m[1][1]*p.y + m[1][2]*p.z + m[1][3],
                m[2][0]*p.x + m[2][1]*p.y + m[2][2]*p.z + m[2][3]};
    }

    [[nodiscard]] constexpr Vec3 transformDirection(const Vec3& v) const noexcept {
        return {m[0][0]*v.x + m[0][1]*v.y + m[0][2]*v.z,
                m[1][0]*v.x + m[1][1]*v.y + m[1][2]*v.z,
                m[2][0]*v.x + m[2][1]*v.y + m[2][2]*v.z};
    }

    [[nodiscard]] constexpr Mat4 toMat4() const noexcept {
        Mat4 out = Mat4::identity();
        for (usize row = 0; row < 3; ++row)
            for (usize col = 0; col < 4; ++col)
                out.m[row][col] = m[row][col];
        return out;
    }

    // Returns false for singular or non-finite matrices; output is untouched.
    [[nodiscard]] bool tryInverse(Affine3x4& out) const noexcept {
        const Vec3 a{m[0][0], m[1][0], m[2][0]};
        const Vec3 b{m[0][1], m[1][1], m[2][1]};
        const Vec3 c{m[0][2], m[1][2], m[2][2]};
        const Vec3 bc = Vec3::cross(b, c);
        const f32 det = Vec3::dot(a, bc);
        if (!std::isfinite(det) || std::fabs(det) <= 1.0e-8f) return false;
        const f32 invDet = 1.0f / det;
        const Vec3 ca = Vec3::cross(c, a);
        const Vec3 ab = Vec3::cross(a, b);
        Affine3x4 result;
        result.m[0][0] = bc.x * invDet; result.m[0][1] = bc.y * invDet; result.m[0][2] = bc.z * invDet;
        result.m[1][0] = ca.x * invDet; result.m[1][1] = ca.y * invDet; result.m[1][2] = ca.z * invDet;
        result.m[2][0] = ab.x * invDet; result.m[2][1] = ab.y * invDet; result.m[2][2] = ab.z * invDet;
        const Vec3 t{m[0][3], m[1][3], m[2][3]};
        const Vec3 it = -result.transformDirection(t);
        result.m[0][3] = it.x; result.m[1][3] = it.y; result.m[2][3] = it.z;
        for (usize row = 0; row < 3; ++row)
            for (usize col = 0; col < 4; ++col)
                if (!std::isfinite(result.m[row][col])) return false;
        out = result;
        return true;
    }
};

static_assert(sizeof(Affine3x4) == 48);
static_assert(std::is_trivially_copyable_v<Affine3x4>);

} // namespace agi::math
