#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/math/Vec4.hpp"
#include <cmath>

namespace agi::math {

// Row-major storage m[row][col], column-vector convention (v' = M * v).
// Matches HLSL `row_major float4x4` with `mul(M, v)` without transposing.
struct Mat4 {
    f32 m[4][4]{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f}
    };

    [[nodiscard]] static constexpr Mat4 identity() noexcept {
        return Mat4{};
    }

    [[nodiscard]] static constexpr Mat4 zero() noexcept {
        Mat4 res{};
        for (usize r = 0; r < 4; ++r) {
            for (usize c = 0; c < 4; ++c) {
                res.m[r][c] = 0.0f;
            }
        }
        return res;
    }

    [[nodiscard]] static constexpr Mat4 translate(const Vec3& t) noexcept {
        Mat4 res = identity();
        res.m[0][3] = t.x;
        res.m[1][3] = t.y;
        res.m[2][3] = t.z;
        return res;
    }

    [[nodiscard]] static constexpr Mat4 scale(const Vec3& s) noexcept {
        Mat4 res = identity();
        res.m[0][0] = s.x;
        res.m[1][1] = s.y;
        res.m[2][2] = s.z;
        return res;
    }

    [[nodiscard]] static Mat4 rotationX(f32 angleRad) noexcept {
        const f32 c = std::cos(angleRad);
        const f32 s = std::sin(angleRad);
        Mat4 res = identity();
        res.m[1][1] =  c;
        res.m[1][2] = -s;
        res.m[2][1] =  s;
        res.m[2][2] =  c;
        return res;
    }

    [[nodiscard]] static Mat4 rotationY(f32 angleRad) noexcept {
        const f32 c = std::cos(angleRad);
        const f32 s = std::sin(angleRad);
        Mat4 res = identity();
        res.m[0][0] =  c;
        res.m[0][2] =  s;
        res.m[2][0] = -s;
        res.m[2][2] =  c;
        return res;
    }

    [[nodiscard]] static Mat4 rotationZ(f32 angleRad) noexcept {
        const f32 c = std::cos(angleRad);
        const f32 s = std::sin(angleRad);
        Mat4 res = identity();
        res.m[0][0] =  c;
        res.m[0][1] = -s;
        res.m[1][0] =  s;
        res.m[1][1] =  c;
        return res;
    }

    // Left-handed view matrix (+X right, +Y up, +Z forward)
    [[nodiscard]] static Mat4 lookAtLH(const Vec3& eye, const Vec3& target, const Vec3& worldUp) noexcept {
        const Vec3 f = (target - eye).normalized();
        Vec3 r = Vec3::cross(worldUp, f);
        if (r.lengthSquared() < 1.0e-8f) {
            const Vec3 fallbackUp = (std::fabs(f.y) < 0.99f) ? Vec3::up() : Vec3::unitZ();
            r = Vec3::cross(fallbackUp, f);
        }
        r = r.normalized();
        const Vec3 u = Vec3::cross(f, r);

        Mat4 res = identity();
        res.m[0][0] = r.x; res.m[0][1] = r.y; res.m[0][2] = r.z; res.m[0][3] = -Vec3::dot(r, eye);
        res.m[1][0] = u.x; res.m[1][1] = u.y; res.m[1][2] = u.z; res.m[1][3] = -Vec3::dot(u, eye);
        res.m[2][0] = f.x; res.m[2][1] = f.y; res.m[2][2] = f.z; res.m[2][3] = -Vec3::dot(f, eye);
        return res;
    }

    // Left-handed perspective projection for Direct3D NDC z in [0, 1]
    [[nodiscard]] static Mat4 perspectiveFovLH(f32 fovYRad, f32 aspect, f32 zNear, f32 zFar) noexcept {
        const f32 h = 1.0f / std::tan(fovYRad * 0.5f);
        const f32 w = h / aspect;
        const f32 q = zFar / (zFar - zNear);

        Mat4 res = zero();
        res.m[0][0] = w;
        res.m[1][1] = h;
        res.m[2][2] = q;
        res.m[2][3] = -q * zNear;
        res.m[3][2] = 1.0f;
        return res;
    }

    // Left-handed orthographic projection for Direct3D NDC z in [0, 1]
    [[nodiscard]] static Mat4 orthographicLH(f32 width, f32 height, f32 zNear, f32 zFar) noexcept {
        const f32 range = 1.0f / (zFar - zNear);

        Mat4 res = identity();
        res.m[0][0] = 2.0f / width;
        res.m[1][1] = 2.0f / height;
        res.m[2][2] = range;
        res.m[2][3] = -range * zNear;
        return res;
    }

    [[nodiscard]] constexpr Mat4 transpose() const noexcept {
        Mat4 res{};
        for (usize r = 0; r < 4; ++r) {
            for (usize c = 0; c < 4; ++c) {
                res.m[r][c] = m[c][r];
            }
        }
        return res;
    }

    [[nodiscard]] Mat4 inverse() const noexcept {
        // Each m[row] is a separate four-element array. Flatten explicitly;
        // pointer arithmetic from &m[0][0] cannot legally cross its bounds.
        f32 a[16]{};
        for (usize r = 0; r < 4; ++r) {
            for (usize c = 0; c < 4; ++c) {
                a[r * 4 + c] = m[r][c];
            }
        }
        f32 inv[16]{};

        inv[0] =  a[5]  * a[10] * a[15] - a[5]  * a[11] * a[14] - a[9]  * a[6]  * a[15] +
                  a[9]  * a[7]  * a[14] + a[13] * a[6]  * a[11] - a[13] * a[7]  * a[10];

        inv[4] = -a[4]  * a[10] * a[15] + a[4]  * a[11] * a[14] + a[8]  * a[6]  * a[15] -
                  a[8]  * a[7]  * a[14] - a[12] * a[6]  * a[11] + a[12] * a[7]  * a[10];

        inv[8] =  a[4]  * a[9]  * a[15] - a[4]  * a[11] * a[13] - a[8]  * a[5]  * a[15] +
                  a[8]  * a[7]  * a[13] + a[12] * a[5]  * a[11] - a[12] * a[7]  * a[9];

        inv[12] = -a[4] * a[9]  * a[14] + a[4]  * a[10] * a[13] + a[8]  * a[5]  * a[14] -
                   a[8] * a[6]  * a[13] - a[12] * a[5]  * a[10] + a[12] * a[6]  * a[9];

        inv[1] = -a[1]  * a[10] * a[15] + a[1]  * a[11] * a[14] + a[9]  * a[2]  * a[15] -
                  a[9]  * a[3]  * a[14] - a[13] * a[2]  * a[11] + a[13] * a[3]  * a[10];

        inv[5] =  a[0]  * a[10] * a[15] - a[0]  * a[11] * a[14] - a[8]  * a[2]  * a[15] +
                  a[8]  * a[3]  * a[14] + a[12] * a[2]  * a[11] - a[12] * a[3]  * a[10];

        inv[9] = -a[0]  * a[9]  * a[15] + a[0]  * a[11] * a[13] + a[8]  * a[1]  * a[15] -
                  a[8]  * a[3]  * a[13] - a[12] * a[1]  * a[11] + a[12] * a[3]  * a[9];

        inv[13] = a[0]  * a[9]  * a[14] - a[0]  * a[10] * a[13] - a[8]  * a[1]  * a[14] +
                  a[8]  * a[2]  * a[13] + a[12] * a[1]  * a[10] - a[12] * a[2]  * a[9];

        inv[2] =  a[1]  * a[6]  * a[15] - a[1]  * a[7]  * a[14] - a[5]  * a[2]  * a[15] +
                  a[5]  * a[3]  * a[14] + a[13] * a[2]  * a[7]  - a[13] * a[3]  * a[6];

        inv[6] = -a[0]  * a[6]  * a[15] + a[0]  * a[7]  * a[14] + a[4]  * a[2]  * a[15] -
                  a[4]  * a[3]  * a[14] - a[12] * a[2]  * a[7]  + a[12] * a[3]  * a[6];

        inv[10] = a[0]  * a[5]  * a[15] - a[0]  * a[7]  * a[13] - a[4]  * a[1]  * a[15] +
                  a[4]  * a[3]  * a[13] + a[12] * a[1]  * a[7]  - a[12] * a[3]  * a[5];

        inv[14] = -a[0] * a[5]  * a[14] + a[0]  * a[6]  * a[13] + a[4]  * a[1]  * a[14] -
                   a[4] * a[2]  * a[13] - a[12] * a[1]  * a[6]  + a[12] * a[2]  * a[5];

        inv[3] = -a[1]  * a[6]  * a[11] + a[1]  * a[7]  * a[10] + a[5]  * a[2]  * a[11] -
                  a[5]  * a[3]  * a[10] - a[9]  * a[2]  * a[7]  + a[9]  * a[3]  * a[6];

        inv[7] =  a[0]  * a[6]  * a[11] - a[0]  * a[7]  * a[10] - a[4]  * a[2]  * a[11] +
                  a[4]  * a[3]  * a[10] + a[8]  * a[2]  * a[7]  - a[8]  * a[3]  * a[6];

        inv[11] = -a[0] * a[5]  * a[11] + a[0]  * a[7]  * a[9]  + a[4]  * a[1]  * a[11] -
                   a[4] * a[3]  * a[9]  - a[8]  * a[1]  * a[7]  + a[8]  * a[3]  * a[5];

        inv[15] = a[0]  * a[5]  * a[10] - a[0]  * a[6]  * a[9]  - a[4]  * a[1]  * a[10] +
                  a[4]  * a[2]  * a[9]  + a[8]  * a[1]  * a[6]  - a[8]  * a[2]  * a[5];

        const f32 det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        if (std::fabs(det) < 1.0e-8f) {
            return identity();
        }

        const f32 invDet = 1.0f / det;
        Mat4 res{};
        for (usize i = 0; i < 16; ++i) {
            res.m[i / 4][i % 4] = inv[i] * invDet;
        }
        return res;
    }

    [[nodiscard]] constexpr Mat4 operator*(const Mat4& rhs) const noexcept {
        Mat4 res = zero();
        for (usize r = 0; r < 4; ++r) {
            for (usize c = 0; c < 4; ++c) {
                res.m[r][c] = m[r][0] * rhs.m[0][c] +
                              m[r][1] * rhs.m[1][c] +
                              m[r][2] * rhs.m[2][c] +
                              m[r][3] * rhs.m[3][c];
            }
        }
        return res;
    }

    [[nodiscard]] constexpr Vec4 operator*(const Vec4& v) const noexcept {
        return {
            m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3] * v.w,
            m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3] * v.w,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3] * v.w,
            m[3][0] * v.x + m[3][1] * v.y + m[3][2] * v.z + m[3][3] * v.w
        };
    }

    [[nodiscard]] constexpr Vec3 transformPoint(const Vec3& p) const noexcept {
        const Vec4 r = (*this) * Vec4{p, 1.0f};
        return (std::fabs(r.w) > 1.0e-6f) ? (r.xyz() / r.w) : r.xyz();
    }

    [[nodiscard]] constexpr Vec3 transformDirection(const Vec3& d) const noexcept {
        return ((*this) * Vec4{d, 0.0f}).xyz();
    }
};

} // namespace agi::math
