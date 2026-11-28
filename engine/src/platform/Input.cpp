#include "agi/platform/Input.hpp"

namespace agi {

void InputSystem::beginFrame() noexcept {
    m_eventCount      = 0;
    m_mouseDelta      = {0.0f, 0.0f};
    m_rawMouseDelta   = {0.0f, 0.0f};
    m_scrollDelta     = 0.0f;
}

void InputSystem::resetAll() noexcept {
    // Whatever is held is released as an event of this frame, so actions end
    // instead of staying down or vanishing.
    for (usize i = 0; i < kKeyCount; ++i) {
        if (m_currentKeys[i]) {
            pushEvent(static_cast<u16>(i), false, false);
        }
    }
    for (usize i = 0; i < kButtonCount; ++i) {
        if (m_currentButtons[i]) {
            pushEvent(static_cast<u16>(i), true, false);
        }
    }
    m_currentKeys.fill(false);
    m_currentButtons.fill(false);
    m_mouseDelta       = {0.0f, 0.0f};
    m_rawMouseDelta    = {0.0f, 0.0f};
    m_scrollDelta      = 0.0f;
    m_firstMouseSample = true;
}

void InputSystem::onRawMouseMoved(f32 dx, f32 dy) noexcept {
    if (m_relativeMouse) {
        m_rawMouseDelta += math::Vec2{dx, dy};
    }
}

void InputSystem::setRelativeMouse(bool relative) noexcept {
    m_relativeMouse    = relative;
    m_rawMouseDelta    = {0.0f, 0.0f};
    m_mouseDelta       = {0.0f, 0.0f};
    m_firstMouseSample = true; // the cursor jumps when it is released or re-clipped
}

bool InputSystem::isKeyDown(Key key) const noexcept {
    const auto idx = static_cast<usize>(key);
    return (idx < kKeyCount) ? m_currentKeys[idx] : false;
}

bool InputSystem::wasKeyPressed(Key key) const noexcept {
    const auto idx = static_cast<usize>(key);
    return (idx < kKeyCount) ? hasEvent(static_cast<u16>(idx), false, true) : false;
}

bool InputSystem::wasKeyReleased(Key key) const noexcept {
    const auto idx = static_cast<usize>(key);
    return (idx < kKeyCount) ? hasEvent(static_cast<u16>(idx), false, false) : false;
}

bool InputSystem::isMouseButtonDown(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return (idx < kButtonCount) ? m_currentButtons[idx] : false;
}

bool InputSystem::wasMouseButtonPressed(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return (idx < kButtonCount) ? hasEvent(static_cast<u16>(idx), true, true) : false;
}

bool InputSystem::wasMouseButtonReleased(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return (idx < kButtonCount) ? hasEvent(static_cast<u16>(idx), true, false) : false;
}

void InputSystem::pushEvent(u16 code, bool mouse, bool down) noexcept {
    if (m_eventCount < kMaxFrameEvents) {
        m_events[m_eventCount++] = ButtonEvent{code, mouse, down};
    }
}

bool InputSystem::hasEvent(u16 code, bool mouse, bool down) const noexcept {
    for (usize i = 0; i < m_eventCount; ++i) {
        const ButtonEvent& e = m_events[i];
        if (e.code == code && e.mouse == mouse && e.down == down) {
            return true;
        }
    }
    return false;
}

void InputSystem::onKeyStateChanged(u16 virtualKey, bool isDown) noexcept {
    // Only a change of level is an event: the keyboard repeats "down" while
    // a key is held.
    if (virtualKey < kKeyCount && m_currentKeys[virtualKey] != isDown) {
        m_currentKeys[virtualKey] = isDown;
        pushEvent(virtualKey, false, isDown);
    }
}

void InputSystem::onMouseButtonChanged(MouseButton button, bool isDown) noexcept {
    const auto idx = static_cast<usize>(button);
    if (idx < kButtonCount && m_currentButtons[idx] != isDown) {
        m_currentButtons[idx] = isDown;
        pushEvent(static_cast<u16>(idx), true, isDown);
    }
}

void InputSystem::onMouseMoved(f32 x, f32 y) noexcept {
    const math::Vec2 newPos{x, y};
    if (m_firstMouseSample) {
        m_mousePos         = newPos;
        m_firstMouseSample = false;
        return;
    }
    m_mouseDelta += (newPos - m_mousePos);
    m_mousePos = newPos;
}

void InputSystem::onMouseWheel(f32 delta) noexcept {
    m_scrollDelta += delta;
}

} // namespace agi
