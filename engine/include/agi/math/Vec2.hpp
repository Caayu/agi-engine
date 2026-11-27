#pragma once

#include "agi/core/Types.hpp"
#include <cmath>

namespace agi::math {

struct Vec2 {
    f32 x{0.0f};
    f32 y{0.0f};

    constexpr Vec2() noexcept = default;
    constexpr explicit Vec2(f32 scalar) noexcept : x(scalar), y(scalar) {}
    constexpr Vec2(f32 xVal, f32 yVal) noexcept : x(xVal), y(yVal) {}

    [[nodiscard]] constexpr Vec2 operator+(const Vec2& rhs) const noexcept { return {x + rhs.x, y + rhs.y}; }
    [[nodiscard]] constexpr Vec2 operator-(const Vec2& rhs) const noexcept { return {x - rhs.x, y - rhs.y}; }
    [[nodiscard]] constexpr Vec2 operator*(f32 s) const noexcept { return {x * s, y * s}; }
    [[nodiscard]] constexpr Vec2 operator/(f32 s) const noexcept { return {x / s, y / s}; }
    [[nodiscard]] constexpr Vec2 operator-() const noexcept { return {-x, -y}; }

    constexpr Vec2& operator+=(const Vec2& rhs) noexcept { x += rhs.x; y += rhs.y; return *this; }
    constexpr Vec2& operator-=(const Vec2& rhs) noexcept { x -= rhs.x; y -= rhs.y; return *this; }
    constexpr Vec2& operator*=(f32 s) noexcept { x *= s; y *= s; return *this; }

    [[nodiscard]] constexpr f32 lengthSquared() const noexcept { return x * x + y * y; }
    [[nodiscard]] f32 length() const noexcept { return std::sqrt(lengthSquared()); }

    [[nodiscard]] Vec2 normalized() const noexcept {
        const f32 len = length();
        return (len > 1.0e-6f) ? (*this / len) : Vec2{0.0f, 0.0f};
    }

    [[nodiscard]] static constexpr f32 dot(const Vec2& a, const Vec2& b) noexcept {
        return a.x * b.x + a.y * b.y;
    }
};

[[nodiscard]] constexpr Vec2 operator*(f32 s, const Vec2& v) noexcept {
    return v * s;
}

} // namespace agi::math
