#pragma once

#include "agi/core/Types.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace agi::math {

inline constexpr f32 kPi        = std::numbers::pi_v<f32>;
inline constexpr f32 kTwoPi     = 2.0f * kPi;
inline constexpr f32 kHalfPi    = 0.5f * kPi;
inline constexpr f32 kDegToRad  = kPi / 180.0f;
inline constexpr f32 kRadToDeg  = 180.0f / kPi;
inline constexpr f32 kEpsilon   = 1.0e-5f;

[[nodiscard]] constexpr f32 radians(f32 degrees) noexcept {
    return degrees * kDegToRad;
}

[[nodiscard]] constexpr f32 degrees(f32 radiansVal) noexcept {
    return radiansVal * kRadToDeg;
}

template <typename T>
[[nodiscard]] constexpr T clamp(T value, T minVal, T maxVal) noexcept {
    return std::clamp(value, minVal, maxVal);
}

template <typename T>
[[nodiscard]] constexpr T lerp(const T& a, const T& b, f32 t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] inline bool nearlyEqual(f32 a, f32 b, f32 eps = kEpsilon) noexcept {
    return std::fabs(a - b) <= eps;
}

// The fastest something may go for a step of `dt` with `distance` left so
// as to end on it at rest, slowing by no more than `decel` (v0.6.7C-R2; the
// turn of the character's body and of its view). After the step what is left
// is still enough to stop in: (distance - v*dt) >= v*v / (2*decel), which gives
//   v = sqrt((decel*dt)^2 + 2*decel*distance) - decel*dt.
// From one step to the next this never falls by more than decel*dt, whatever
// the steps are (frames are not of one length), and tends to the continuous
// sqrt(2*decel*distance) as they shorten. Sampling that curve instead brakes
// up to twice as hard in its last step; making it exact for steps of one
// length brakes four times as hard when a long frame is followed by a short one.
[[nodiscard]] inline f32 stoppingSpeed(f32 distance, f32 decel, f32 dt) noexcept {
    const f32 unit = decel * dt; // what one step can take off
    if (!(unit > 0.0f) || !(distance > 0.0f)) {
        return 0.0f;
    }
    return std::sqrt(unit * unit + 2.0f * decel * distance) - unit;
}

} // namespace agi::math
