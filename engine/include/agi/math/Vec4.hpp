#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include <cmath>

namespace agi::math {

struct Vec4 {
    f32 x{0.0f};
    f32 y{0.0f};
    f32 z{0.0f};
    f32 w{0.0f};

    constexpr Vec4() noexcept = default;
    constexpr explicit Vec4(f32 scalar) noexcept : x(scalar), y(scalar), z(scalar), w(scalar) {}
    constexpr Vec4(f32 xVal, f32 yVal, f32 zVal, f32 wVal) noexcept : x(xVal), y(yVal), z(zVal), w(wVal) {}
    constexpr Vec4(const Vec3& v, f32 wVal) noexcept : x(v.x), y(v.y), z(v.z), w(wVal) {}

    [[nodiscard]] constexpr Vec3 xyz() const noexcept { return {x, y, z}; }

    [[nodiscard]] constexpr Vec4 operator+(const Vec4& rhs) const noexcept { return {x + rhs.x, y + rhs.y, z + rhs.z, w + rhs.w}; }
    [[nodiscard]] constexpr Vec4 operator-(const Vec4& rhs) const noexcept { return {x - rhs.x, y - rhs.y, z - rhs.z, w - rhs.w}; }
    [[nodiscard]] constexpr Vec4 operator*(f32 s) const noexcept { return {x * s, y * s, z * s, w * s}; }
    [[nodiscard]] constexpr Vec4 operator/(f32 s) const noexcept { return {x / s, y / s, z / s, w / s}; }

    [[nodiscard]] static constexpr f32 dot(const Vec4& a, const Vec4& b) noexcept {
        return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    }
};

[[nodiscard]] constexpr Vec4 operator*(f32 s, const Vec4& v) noexcept {
    return v * s;
}

} // namespace agi::math
