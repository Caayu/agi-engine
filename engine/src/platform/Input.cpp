#include "agi/platform/Input.hpp"

namespace agi {

void InputSystem::beginFrame() noexcept {
    m_previousKeys    = m_currentKeys;
    m_previousButtons = m_currentButtons;
    m_mouseDelta      = {0.0f, 0.0f};
    m_rawMouseDelta   = {0.0f, 0.0f};
    m_scrollDelta     = 0.0f;
}

void InputSystem::resetAll() noexcept {
    // The previous state is kept: whatever was held reads as released in
    // this frame, so actions end instead of staying down or vanishing.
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
    return (idx < kKeyCount) ? (m_currentKeys[idx] && !m_previousKeys[idx]) : false;
}

bool InputSystem::wasKeyReleased(Key key) const noexcept {
    const auto idx = static_cast<usize>(key);
    return (idx < kKeyCount) ? (!m_currentKeys[idx] && m_previousKeys[idx]) : false;
}

bool InputSystem::isMouseButtonDown(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return (idx < kButtonCount) ? m_currentButtons[idx] : false;
}

bool InputSystem::wasMouseButtonPressed(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return (idx < kButtonCount) ? (m_currentButtons[idx] && !m_previousButtons[idx]) : false;
}

bool InputSystem::wasMouseButtonReleased(MouseButton button) const noexcept {
    const auto idx = static_cast<usize>(button);
    return (idx < kButtonCount) ? (!m_currentButtons[idx] && m_previousButtons[idx]) : false;
}

void InputSystem::onKeyStateChanged(u16 virtualKey, bool isDown) noexcept {
    if (virtualKey < kKeyCount) {
        m_currentKeys[virtualKey] = isDown;
    }
}

void InputSystem::onMouseButtonChanged(MouseButton button, bool isDown) noexcept {
    const auto idx = static_cast<usize>(button);
    if (idx < kButtonCount) {
        m_currentButtons[idx] = isDown;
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
