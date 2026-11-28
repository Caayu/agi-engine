#include "agi/input/InputMap.hpp"
#include <algorithm>
#include <cmath>

namespace agi {

namespace {

[[nodiscard]] bool isKeyOrButton(const ButtonBinding& b) noexcept {
    return b.source == ButtonBinding::Source::Key || b.source == ButtonBinding::Source::MouseButton;
}

[[nodiscard]] bool isPadSource(const ButtonBinding& b) noexcept {
    return b.source == ButtonBinding::Source::PadButton || b.source == ButtonBinding::Source::PadAxis;
}

[[nodiscard]] bool matches(const ButtonBinding& b, const ButtonEvent& e) noexcept {
    return e.code == b.code && (e.mouse ? b.source == ButtonBinding::Source::MouseButton
                                        : b.source == ButtonBinding::Source::Key);
}

[[nodiscard]] bool levelNow(const InputSystem& input, const ButtonBinding& b) noexcept {
    return (b.source == ButtonBinding::Source::Key) ? input.isKeyDown(static_cast<Key>(b.code))
                                                    : input.isMouseButtonDown(static_cast<MouseButton>(b.code));
}

// The events are changes of level, so the first one of a source says what
// the source was before it.
[[nodiscard]] bool levelAtFrameStart(const InputSystem& input, std::span<const ButtonEvent> events,
                                     const ButtonBinding& b) noexcept {
    for (const ButtonEvent& e : events) {
        if (matches(b, e)) {
            return !e.down;
        }
    }
    return levelNow(input, b);
}

[[nodiscard]] bool padSourceDown(const GamepadState& pad, const ButtonBinding& b) noexcept {
    if (b.source == ButtonBinding::Source::PadButton) {
        return pad.isDown(static_cast<GamepadButton>(b.code));
    }
    const f32 v = pad.axis(static_cast<GamepadAxis>(b.code));
    return (b.threshold >= 0.0f) ? (v >= b.threshold) : (v <= b.threshold);
}

} // namespace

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

    const std::span<const ButtonEvent> events = input.frameEvents();
    for (ActionState& action : m_actions) {
        // The frame is replayed for this action: its sources as they were
        // when the frame began, then every key and button change in the order
        // it arrived, then the pad (polled once per frame, so its changes
        // have no time of their own and come last). The action is on while
        // any source is down; each time it turns on it started, each time it
        // turns off it ended. Comparing only the levels at the two ends of
        // the frame would miss whatever began and ended in between.
        std::array<bool, kMaxBindings> level{};
        u32  sourcesDown = 0;
        bool on          = false;
        bool started     = false;
        bool ended       = false;
        const auto set = [&](u8 source, bool down) noexcept {
            if (level[source] == down) {
                return;
            }
            level[source] = down;
            sourcesDown   = down ? sourcesDown + 1u : sourcesDown - 1u;
            if ((sourcesDown > 0u) != on) {
                on = !on;
                (on ? started : ended) = true;
            }
        };

        u8 padHeld = 0;
        if (enabled) {
            for (u8 i = 0; i < action.bindingCount; ++i) {
                const ButtonBinding& b = action.bindings[i];
                level[i] = isKeyOrButton(b) ? levelAtFrameStart(input, events, b)
                                            : (isPadSource(b) && ((action.padHeld >> i) & 1u) != 0u);
                sourcesDown += level[i] ? 1u : 0u;
            }
            on = sourcesDown > 0u;
            for (const ButtonEvent& e : events) {
                for (u8 i = 0; i < action.bindingCount; ++i) {
                    if (matches(action.bindings[i], e)) {
                        set(i, e.down);
                        kbmUsed = true;
                    }
                }
            }
            for (u8 i = 0; i < action.bindingCount; ++i) {
                const ButtonBinding& b = action.bindings[i];
                if (isKeyOrButton(b)) {
                    set(i, levelNow(input, b)); // no change unless the frame had more events than are kept
                    kbmUsed |= level[i];
                } else if (isPadSource(b)) {
                    set(i, padSourceDown(pad, b));
                    if (level[i]) {
                        padHeld = static_cast<u8>(padHeld | (1u << i));
                        padUsed = true;
                    }
                }
            }
        }
        action.padHeld = padHeld;

        // `on && !action.down`: sources that were already down when the map
        // was enabled again are a press, as before.
        const bool wasDown = action.down;
        action.pressed  = started || (on && !wasDown);
        action.released = ended || (!on && wasDown);
        action.down     = on;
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
