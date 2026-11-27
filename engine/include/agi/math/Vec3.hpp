#pragma once

#include "agi/core/Types.hpp"
#include <cmath>

namespace agi::math {

struct Vec3 {
    f32 x{0.0f};
    f32 y{0.0f};
    f32 z{0.0f};

    constexpr Vec3() noexcept = default;
    constexpr explicit Vec3(f32 scalar) noexcept : x(scalar), y(scalar), z(scalar) {}
    constexpr Vec3(f32 xVal, f32 yVal, f32 zVal) noexcept : x(xVal), y(yVal), z(zVal) {}

    [[nodiscard]] static constexpr Vec3 zero() noexcept    { return {0.0f, 0.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 one() noexcept     { return {1.0f, 1.0f, 1.0f}; }
    [[nodiscard]] static constexpr Vec3 unitX() noexcept   { return {1.0f, 0.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 unitY() noexcept   { return {0.0f, 1.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 unitZ() noexcept   { return {0.0f, 0.0f, 1.0f}; }
    [[nodiscard]] static constexpr Vec3 right() noexcept   { return {1.0f, 0.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 up() noexcept      { return {0.0f, 1.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 forward() noexcept { return {0.0f, 0.0f, 1.0f}; }

    [[nodiscard]] constexpr Vec3 operator+(const Vec3& rhs) const noexcept { return {x + rhs.x, y + rhs.y, z + rhs.z}; }
    [[nodiscard]] constexpr Vec3 operator-(const Vec3& rhs) const noexcept { return {x - rhs.x, y - rhs.y, z - rhs.z}; }
    [[nodiscard]] constexpr Vec3 operator*(f32 s) const noexcept { return {x * s, y * s, z * s}; }
    [[nodiscard]] constexpr Vec3 operator*(const Vec3& rhs) const noexcept { return {x * rhs.x, y * rhs.y, z * rhs.z}; }
    [[nodiscard]] constexpr Vec3 operator/(f32 s) const noexcept { return {x / s, y / s, z / s}; }
    [[nodiscard]] constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }

    constexpr Vec3& operator+=(const Vec3& rhs) noexcept { x += rhs.x; y += rhs.y; z += rhs.z; return *this; }
    constexpr Vec3& operator-=(const Vec3& rhs) noexcept { x -= rhs.x; y -= rhs.y; z -= rhs.z; return *this; }
    constexpr Vec3& operator*=(f32 s) noexcept { x *= s; y *= s; z *= s; return *this; }
    constexpr Vec3& operator/=(f32 s) noexcept { x /= s; y /= s; z /= s; return *this; }

    [[nodiscard]] constexpr f32 lengthSquared() const noexcept { return x * x + y * y + z * z; }
    [[nodiscard]] f32 length() const noexcept { return std::sqrt(lengthSquared()); }

    [[nodiscard]] Vec3 normalized() const noexcept {
        const f32 len = length();
        return (len > 1.0e-6f) ? (*this / len) : Vec3::zero();
    }

    [[nodiscard]] static constexpr f32 dot(const Vec3& a, const Vec3& b) noexcept {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    [[nodiscard]] static constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
        return {
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x
        };
    }
};

[[nodiscard]] constexpr Vec3 operator*(f32 s, const Vec3& v) noexcept {
    return v * s;
}

} // namespace agi::math
