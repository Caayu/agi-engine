#include "agi/platform/Gamepad.hpp"
#include <algorithm>
#include <cmath>

#include <Windows.h>
#include <Xinput.h>

namespace agi {

math::Vec2 applyRadialDeadzone(const math::Vec2& stick, f32 deadzone) noexcept {
    const f32 magnitude = std::sqrt(stick.x * stick.x + stick.y * stick.y);
    const f32 dz        = std::clamp(deadzone, 0.0f, 0.95f);
    if (!(magnitude > dz) || !std::isfinite(magnitude)) {
        return {0.0f, 0.0f};
    }
    const f32 scaled = std::min((magnitude - dz) / (1.0f - dz), 1.0f);
    return {stick.x / magnitude * scaled, stick.y / magnitude * scaled};
}

f32 applyAxisDeadzone(f32 value, f32 deadzone) noexcept {
    const f32 dz        = std::clamp(deadzone, 0.0f, 0.95f);
    const f32 magnitude = std::fabs(value);
    if (!(magnitude > dz) || !std::isfinite(magnitude)) {
        return 0.0f;
    }
    const f32 scaled = std::min((magnitude - dz) / (1.0f - dz), 1.0f);
    return value < 0.0f ? -scaled : scaled;
}

GamepadState shapeGamepadState(const GamepadState& raw, const GamepadDeadzones& deadzones) noexcept {
    GamepadState out = raw;
    if (!raw.connected) {
        return GamepadState{};
    }
    const math::Vec2 left  = applyRadialDeadzone(raw.leftStick(), deadzones.leftStick);
    const math::Vec2 right = applyRadialDeadzone(raw.rightStick(), deadzones.rightStick);
    out.axes[static_cast<usize>(GamepadAxis::LeftX)]        = left.x;
    out.axes[static_cast<usize>(GamepadAxis::LeftY)]        = left.y;
    out.axes[static_cast<usize>(GamepadAxis::RightX)]       = right.x;
    out.axes[static_cast<usize>(GamepadAxis::RightY)]       = right.y;
    out.axes[static_cast<usize>(GamepadAxis::LeftTrigger)]  = applyAxisDeadzone(raw.axis(GamepadAxis::LeftTrigger), deadzones.trigger);
    out.axes[static_cast<usize>(GamepadAxis::RightTrigger)] = applyAxisDeadzone(raw.axis(GamepadAxis::RightTrigger), deadzones.trigger);
    return out;
}

const GamepadState& Gamepad::poll(f32 frameDt, const GamepadDeadzones& deadzones) {
    if (!m_state.connected) {
        m_retryTimer -= std::isfinite(frameDt) ? std::max(frameDt, 0.0f) : 0.0f;
        if (m_retryTimer > 0.0f) {
            return m_state;
        }
    }
    XINPUT_STATE xs{};
    if (m_index >= XUSER_MAX_COUNT || XInputGetState(m_index, &xs) != ERROR_SUCCESS) {
        m_state      = GamepadState{};
        m_retryTimer = 1.0f;
        return m_state;
    }

    GamepadState raw{};
    raw.connected = true;
    const WORD b  = xs.Gamepad.wButtons;
    raw.setButton(GamepadButton::A, (b & XINPUT_GAMEPAD_A) != 0);
    raw.setButton(GamepadButton::B, (b & XINPUT_GAMEPAD_B) != 0);
    raw.setButton(GamepadButton::X, (b & XINPUT_GAMEPAD_X) != 0);
    raw.setButton(GamepadButton::Y, (b & XINPUT_GAMEPAD_Y) != 0);
    raw.setButton(GamepadButton::LeftShoulder, (b & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
    raw.setButton(GamepadButton::RightShoulder, (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    raw.setButton(GamepadButton::Back, (b & XINPUT_GAMEPAD_BACK) != 0);
    raw.setButton(GamepadButton::Start, (b & XINPUT_GAMEPAD_START) != 0);
    raw.setButton(GamepadButton::LeftThumb, (b & XINPUT_GAMEPAD_LEFT_THUMB) != 0);
    raw.setButton(GamepadButton::RightThumb, (b & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
    raw.setButton(GamepadButton::DpadUp, (b & XINPUT_GAMEPAD_DPAD_UP) != 0);
    raw.setButton(GamepadButton::DpadDown, (b & XINPUT_GAMEPAD_DPAD_DOWN) != 0);
    raw.setButton(GamepadButton::DpadLeft, (b & XINPUT_GAMEPAD_DPAD_LEFT) != 0);
    raw.setButton(GamepadButton::DpadRight, (b & XINPUT_GAMEPAD_DPAD_RIGHT) != 0);
    // Thumb range is [-32768, 32767]: dividing by 32767 and clamping keeps +-1 symmetric.
    auto stick = [](SHORT v) noexcept { return std::max(static_cast<f32>(v) / 32767.0f, -1.0f); };
    raw.axes[static_cast<usize>(GamepadAxis::LeftX)]        = stick(xs.Gamepad.sThumbLX);
    raw.axes[static_cast<usize>(GamepadAxis::LeftY)]        = stick(xs.Gamepad.sThumbLY);
    raw.axes[static_cast<usize>(GamepadAxis::RightX)]       = stick(xs.Gamepad.sThumbRX);
    raw.axes[static_cast<usize>(GamepadAxis::RightY)]       = stick(xs.Gamepad.sThumbRY);
    raw.axes[static_cast<usize>(GamepadAxis::LeftTrigger)]  = static_cast<f32>(xs.Gamepad.bLeftTrigger) / 255.0f;
    raw.axes[static_cast<usize>(GamepadAxis::RightTrigger)] = static_cast<f32>(xs.Gamepad.bRightTrigger) / 255.0f;
    m_state = shapeGamepadState(raw, deadzones);
    return m_state;
}

} // namespace agi
