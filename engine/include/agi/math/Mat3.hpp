#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"

namespace agi::math {

struct Mat3 {
    f32 m[3][3]{
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}
    };

    [[nodiscard]] static constexpr Mat3 identity() noexcept {
        return Mat3{};
    }

    [[nodiscard]] static constexpr Mat3 zero() noexcept {
        Mat3 res{};
        for (usize r = 0; r < 3; ++r) {
            for (usize c = 0; c < 3; ++c) {
                res.m[r][c] = 0.0f;
            }
        }
        return res;
    }

    [[nodiscard]] static constexpr Mat3 diagonal(const Vec3& d) noexcept {
        Mat3 res = zero();
        res.m[0][0] = d.x;
        res.m[1][1] = d.y;
        res.m[2][2] = d.z;
        return res;
    }

    [[nodiscard]] static Mat3 fromQuat(const Quat& q) noexcept {
        const Mat4 m4 = q.toMat4();
        Mat3 res{};
        for (usize r = 0; r < 3; ++r) {
            for (usize c = 0; c < 3; ++c) {
                res.m[r][c] = m4.m[r][c];
            }
        }
        return res;
    }

    [[nodiscard]] constexpr Vec3 column(usize col) const noexcept {
        return {m[0][col], m[1][col], m[2][col]};
    }

    [[nodiscard]] constexpr Mat3 transpose() const noexcept {
        Mat3 res{};
        for (usize r = 0; r < 3; ++r) {
            for (usize c = 0; c < 3; ++c) {
                res.m[r][c] = m[c][r];
            }
        }
        return res;
    }

    [[nodiscard]] constexpr Mat3 operator*(const Mat3& rhs) const noexcept {
        Mat3 res = zero();
        for (usize r = 0; r < 3; ++r) {
            for (usize c = 0; c < 3; ++c) {
                res.m[r][c] = m[r][0] * rhs.m[0][c] +
                              m[r][1] * rhs.m[1][c] +
                              m[r][2] * rhs.m[2][c];
            }
        }
        return res;
    }

    [[nodiscard]] constexpr Vec3 operator*(const Vec3& v) const noexcept {
        return {
            m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
            m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z
        };
    }
};

} // namespace agi::math
