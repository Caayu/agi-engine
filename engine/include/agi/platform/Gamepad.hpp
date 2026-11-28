#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec2.hpp"
#include <array>

namespace agi {

enum class GamepadButton : u8 {
    A, B, X, Y,
    LeftShoulder, RightShoulder,
    Back, Start,
    LeftThumb, RightThumb,
    DpadUp, DpadDown, DpadLeft, DpadRight,
    Count
};

enum class GamepadAxis : u8 {
    LeftX, LeftY,   // right and up are positive
    RightX, RightY,
    LeftTrigger, RightTrigger, // 0 released, 1 fully pressed
    Count
};

// Dead zones as a fraction of full travel. Sticks use a radial dead zone:
// the direction is kept and the magnitude is rescaled to start at zero on
// the edge of the dead zone, so there is no jump when leaving it.
struct GamepadDeadzones {
    f32 leftStick{0.24f};
    f32 rightStick{0.24f};
    f32 trigger{0.12f};
};

// One controller after dead zones. A disconnected pad reads as all zero.
struct GamepadState {
    bool connected{false};
    u16  buttons{0}; // bit per GamepadButton
    std::array<f32, static_cast<usize>(GamepadAxis::Count)> axes{};

    [[nodiscard]] constexpr bool isDown(GamepadButton button) const noexcept {
        return (buttons & static_cast<u16>(1u << static_cast<u32>(button))) != 0u;
    }
    [[nodiscard]] constexpr f32 axis(GamepadAxis a) const noexcept {
        const auto i = static_cast<usize>(a);
        return i < axes.size() ? axes[i] : 0.0f;
    }
    [[nodiscard]] constexpr math::Vec2 leftStick() const noexcept { return {axis(GamepadAxis::LeftX), axis(GamepadAxis::LeftY)}; }
    [[nodiscard]] constexpr math::Vec2 rightStick() const noexcept { return {axis(GamepadAxis::RightX), axis(GamepadAxis::RightY)}; }
    void setButton(GamepadButton button, bool down) noexcept {
        const u16 bit = static_cast<u16>(1u << static_cast<u32>(button));
        buttons       = down ? static_cast<u16>(buttons | bit) : static_cast<u16>(buttons & ~bit);
    }
};

// Shaping functions, independent of the platform (and testable without a pad).
[[nodiscard]] math::Vec2 applyRadialDeadzone(const math::Vec2& stick, f32 deadzone) noexcept;
[[nodiscard]] f32 applyAxisDeadzone(f32 value, f32 deadzone) noexcept;
// Raw values in [-1, 1] / [0, 1] in, shaped state out.
[[nodiscard]] GamepadState shapeGamepadState(const GamepadState& raw, const GamepadDeadzones& deadzones) noexcept;

// One XInput controller slot (0..3). Polling an empty slot is slow, so a
// disconnected pad is only probed again about once a second.
class Gamepad {
public:
    explicit Gamepad(u32 index = 0) noexcept : m_index(index) {}

    // Reads the controller. Call once per frame.
    const GamepadState& poll(f32 frameDt, const GamepadDeadzones& deadzones = {});
    [[nodiscard]] const GamepadState& state() const noexcept { return m_state; }
    [[nodiscard]] u32 index() const noexcept { return m_index; }

private:
    u32          m_index{0};
    f32          m_retryTimer{0.0f};
    GamepadState m_state{};
};

} // namespace agi
