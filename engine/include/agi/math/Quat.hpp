#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Vec3.hpp"
#include <cmath>

namespace agi::math {

struct Quat {
    f32 x{0.0f};
    f32 y{0.0f};
    f32 z{0.0f};
    f32 w{1.0f};

    constexpr Quat() noexcept = default;
    constexpr Quat(f32 xVal, f32 yVal, f32 zVal, f32 wVal) noexcept
        : x(xVal), y(yVal), z(zVal), w(wVal) {}

    [[nodiscard]] static constexpr Quat identity() noexcept {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }

    [[nodiscard]] static Quat fromAxisAngle(const Vec3& axis, f32 angleRad) noexcept {
        const Vec3 n = axis.normalized();
        const f32 halfAngle = angleRad * 0.5f;
        const f32 s = std::sin(halfAngle);
        return {n.x * s, n.y * s, n.z * s, std::cos(halfAngle)};
    }

    // Yaw (Y), Pitch (X), Roll (Z) in radians (intrinsic Y -> X -> Z)
    [[nodiscard]] static Quat fromEuler(f32 pitchRad, f32 yawRad, f32 rollRad) noexcept {
        const Quat qYaw   = fromAxisAngle(Vec3::unitY(), yawRad);
        const Quat qPitch = fromAxisAngle(Vec3::unitX(), pitchRad);
        const Quat qRoll  = fromAxisAngle(Vec3::unitZ(), rollRad);
        return (qYaw * qPitch * qRoll).normalized();
    }

    [[nodiscard]] f32 length() const noexcept {
        return std::sqrt(x * x + y * y + z * z + w * w);
    }

    [[nodiscard]] Quat normalized() const noexcept {
        const f32 len = length();
        if (len <= 1.0e-6f) {
            return identity();
        }
        const f32 inv = 1.0f / len;
        return {x * inv, y * inv, z * inv, w * inv};
    }

    [[nodiscard]] constexpr Quat conjugate() const noexcept {
        return {-x, -y, -z, w};
    }

    [[nodiscard]] constexpr Quat operator*(const Quat& rhs) const noexcept {
        return {
            w * rhs.x + x * rhs.w + y * rhs.z - z * rhs.y,
            w * rhs.y - x * rhs.z + y * rhs.w + z * rhs.x,
            w * rhs.z + x * rhs.y - y * rhs.x + z * rhs.w,
            w * rhs.w - x * rhs.x - y * rhs.y - z * rhs.z
        };
    }

    [[nodiscard]] constexpr Vec3 rotate(const Vec3& v) const noexcept {
        const Vec3 qv{x, y, z};
        const Vec3 t = 2.0f * Vec3::cross(qv, v);
        return v + w * t + Vec3::cross(qv, t);
    }

    [[nodiscard]] constexpr Vec3 operator*(const Vec3& v) const noexcept {
        return rotate(v);
    }

    [[nodiscard]] static Quat slerp(const Quat& a, const Quat& b, f32 t) noexcept {
        Quat q1 = a.normalized();
        Quat q2 = b.normalized();

        f32 cosTheta = q1.x * q2.x + q1.y * q2.y + q1.z * q2.z + q1.w * q2.w;
        if (cosTheta < 0.0f) {
            q2 = {-q2.x, -q2.y, -q2.z, -q2.w};
            cosTheta = -cosTheta;
        }

        if (cosTheta > 0.9995f) {
            return Quat{
                q1.x + (q2.x - q1.x) * t,
                q1.y + (q2.y - q1.y) * t,
                q1.z + (q2.z - q1.z) * t,
                q1.w + (q2.w - q1.w) * t
            }.normalized();
        }

        const f32 theta     = std::acos(cosTheta);
        const f32 sinTheta  = std::sin(theta);
        const f32 weightA   = std::sin((1.0f - t) * theta) / sinTheta;
        const f32 weightB   = std::sin(t * theta) / sinTheta;

        return {
            q1.x * weightA + q2.x * weightB,
            q1.y * weightA + q2.y * weightB,
            q1.z * weightA + q2.z * weightB,
            q1.w * weightA + q2.w * weightB
        };
    }

    // Fast shortest-path interpolation for already normalized animation keys.
    // Callers choose nlerp only when its non-constant angular speed is acceptable.
    [[nodiscard]] static Quat nlerp(const Quat& a, const Quat& b, f32 t) noexcept {
        const f32 dot = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
        const f32 sign = dot < 0.0f ? -1.0f : 1.0f;
        return Quat{a.x + (sign*b.x - a.x)*t,
                    a.y + (sign*b.y - a.y)*t,
                    a.z + (sign*b.z - a.z)*t,
                    a.w + (sign*b.w - a.w)*t}.normalized();
    }

    [[nodiscard]] Mat4 toMat4() const noexcept {
        const Quat q = normalized();
        const f32 xx = q.x * q.x;
        const f32 yy = q.y * q.y;
        const f32 zz = q.z * q.z;
        const f32 xy = q.x * q.y;
        const f32 xz = q.x * q.z;
        const f32 yz = q.y * q.z;
        const f32 wx = q.w * q.x;
        const f32 wy = q.w * q.y;
        const f32 wz = q.w * q.z;

        Mat4 res = Mat4::identity();
        res.m[0][0] = 1.0f - 2.0f * (yy + zz);
        res.m[0][1] = 2.0f * (xy - wz);
        res.m[0][2] = 2.0f * (xz + wy);

        res.m[1][0] = 2.0f * (xy + wz);
        res.m[1][1] = 1.0f - 2.0f * (xx + zz);
        res.m[1][2] = 2.0f * (yz - wx);

        res.m[2][0] = 2.0f * (xz - wy);
        res.m[2][1] = 2.0f * (yz + wx);
        res.m[2][2] = 1.0f - 2.0f * (xx + yy);
        return res;
    }
};

} // namespace agi::math
