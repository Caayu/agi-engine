#include "agi/input/InputMap.hpp"
#include <algorithm>
#include <cmath>

namespace agi {

InputMap::InputMap(usize actionCount, usize axisCount)
    : m_actions(actionCount), m_axes(axisCount) {}

bool InputMap::bindAction(u16 action, const ButtonBinding& binding) noexcept {
    if (action >= m_actions.size() || m_actions[action].bindingCount >= kMaxBindings) {
        return false;
    }
    ActionState& state                    = m_actions[action];
    state.bindings[state.bindingCount++] = binding;
    return true;
}

void InputMap::clearAction(u16 action) noexcept {
    if (action < m_actions.size()) {
        m_actions[action].bindingCount = 0;
    }
}

std::span<const ButtonBinding> InputMap::actionBindings(u16 action) const noexcept {
    if (action >= m_actions.size()) {
        return {};
    }
    return {m_actions[action].bindings.data(), m_actions[action].bindingCount};
}

bool InputMap::bindAxis(u16 axis, const AxisBinding& binding) noexcept {
    if (axis >= m_axes.size() || m_axes[axis].bindingCount >= kMaxBindings) {
        return false;
    }
    AxisState& state                      = m_axes[axis];
    state.bindings[state.bindingCount++] = binding;
    return true;
}

void InputMap::clearAxis(u16 axis) noexcept {
    if (axis < m_axes.size()) {
        m_axes[axis].bindingCount = 0;
    }
}

std::span<const AxisBinding> InputMap::axisBindings(u16 axis) const noexcept {
    if (axis >= m_axes.size()) {
        return {};
    }
    return {m_axes[axis].bindings.data(), m_axes[axis].bindingCount};
}

void InputMap::update(const InputSystem& input, const GamepadState& pad, f32 frameDt, bool enabled) noexcept {
    const f32 dt = (std::isfinite(frameDt) && frameDt > 0.0f) ? frameDt : 0.0f;
    bool padUsed = false;
    bool kbmUsed = false;

    for (ActionState& action : m_actions) {
        bool down = false;
        if (enabled) {
            for (u8 i = 0; i < action.bindingCount; ++i) {
                const ButtonBinding& b = action.bindings[i];
                switch (b.source) {
                    case ButtonBinding::Source::Key:
                        if (input.isKeyDown(static_cast<Key>(b.code))) { down = true; kbmUsed = true; }
                        break;
                    case ButtonBinding::Source::MouseButton:
                        if (input.isMouseButtonDown(static_cast<MouseButton>(b.code))) { down = true; kbmUsed = true; }
                        break;
                    case ButtonBinding::Source::PadButton:
                        if (pad.isDown(static_cast<GamepadButton>(b.code))) { down = true; padUsed = true; }
                        break;
                    case ButtonBinding::Source::PadAxis: {
                        const f32 v = pad.axis(static_cast<GamepadAxis>(b.code));
                        if ((b.threshold >= 0.0f) ? (v >= b.threshold) : (v <= b.threshold)) { down = true; padUsed = true; }
                        break;
                    }
                    case ButtonBinding::Source::None:
                        break;
                }
            }
        }
        action.pressed  = down && !action.down;
        action.released = !down && action.down;
        action.down     = down;
        if (action.pressed) {
            action.pressPending = true;
            action.sincePress   = 0.0f;
        } else if (action.pressPending) {
            action.sincePress += dt;
            if (action.sincePress > 2.0f) {
                action.pressPending = false; // nobody wanted it
            }
        }
    }

    const math::Vec2 mouse = enabled ? input.lookDelta() : math::Vec2{0.0f, 0.0f};
    const f32 wheel        = enabled ? input.scrollDelta() : 0.0f;
    for (AxisState& axis : m_axes) {
        f32 value = 0.0f;
        f32 delta = 0.0f;
        if (enabled) {
            for (u8 i = 0; i < axis.bindingCount; ++i) {
                const AxisBinding& b = axis.bindings[i];
                switch (b.source) {
                    case AxisBinding::Source::Keys: {
                        const f32 v = (input.isKeyDown(static_cast<Key>(b.positive)) ? 1.0f : 0.0f) -
                                      (input.isKeyDown(static_cast<Key>(b.negative)) ? 1.0f : 0.0f);
                        if (v != 0.0f) kbmUsed = true;
                        value += v * b.scale;
                        break;
                    }
                    case AxisBinding::Source::PadAxis: {
                        const f32 v = pad.axis(static_cast<GamepadAxis>(b.positive));
                        if (v != 0.0f) padUsed = true;
                        value += v * b.scale;
                        break;
                    }
                    case AxisBinding::Source::MouseX: delta += mouse.x * b.scale; break;
                    case AxisBinding::Source::MouseY: delta += mouse.y * b.scale; break;
                    case AxisBinding::Source::MouseWheel: delta += wheel * b.scale; break;
                    case AxisBinding::Source::None: break;
                }
            }
        }
        axis.value = std::clamp(value, -1.0f, 1.0f);
        axis.delta = delta;
    }
    if (mouse.x != 0.0f || mouse.y != 0.0f) {
        kbmUsed = true;
    }
    if (padUsed != kbmUsed) {
        m_lastWasGamepad = padUsed;
    }
}

bool InputMap::isDown(u16 action) const noexcept {
    return action < m_actions.size() && m_actions[action].down;
}

bool InputMap::wasPressed(u16 action) const noexcept {
    return action < m_actions.size() && m_actions[action].pressed;
}

bool InputMap::wasReleased(u16 action) const noexcept {
    return action < m_actions.size() && m_actions[action].released;
}

bool InputMap::consumePress(u16 action, f32 window) noexcept {
    if (action >= m_actions.size()) {
        return false;
    }
    ActionState& state = m_actions[action];
    if (!state.pressPending) {
        return false;
    }
    state.pressPending = false; // consumed, or too old to count
    return state.sincePress <= window;
}

f32 InputMap::axis(u16 axis) const noexcept {
    return axis < m_axes.size() ? m_axes[axis].value : 0.0f;
}

f32 InputMap::axisDelta(u16 axis) const noexcept {
    return axis < m_axes.size() ? m_axes[axis].delta : 0.0f;
}

math::Vec2 computeLookDelta(const math::Vec2& mouseCounts, const math::Vec2& stick, const LookSettings& settings,
                            f32 frameDt) noexcept {
    math::Vec2 look{0.0f, 0.0f};
    if (std::isfinite(mouseCounts.x) && std::isfinite(mouseCounts.y)) {
        look.x += mouseCounts.x * settings.mouseSensitivity;
        look.y += mouseCounts.y * settings.mouseSensitivity * (settings.invertMouseY ? -1.0f : 1.0f);
    }
    const f32 magnitude = std::sqrt(stick.x * stick.x + stick.y * stick.y);
    if (magnitude > 1.0e-4f && std::isfinite(magnitude) && std::isfinite(frameDt) && frameDt > 0.0f) {
        // The curve acts on the magnitude so diagonals are not slowed down.
        const f32 clamped = std::min(magnitude, 1.0f);
        const f32 curved  = std::pow(clamped, std::max(settings.padExponent, 0.1f)) / magnitude;
        look.x += stick.x * curved * settings.padYawSpeed * frameDt;
        // Stick up is positive and looks up; pitch grows downwards.
        look.y += -stick.y * curved * settings.padPitchSpeed * frameDt * (settings.invertPadY ? -1.0f : 1.0f);
    }
    return look;
}

} // namespace agi
