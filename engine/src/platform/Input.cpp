#include "agi/platform/Input.hpp"

namespace agi {

void InputSystem::beginFrame() noexcept {
    m_previousKeys    = m_currentKeys;
    m_previousButtons = m_currentButtons;
    m_mouseDelta      = {0.0f, 0.0f};
    m_scrollDelta     = 0.0f;
}

void InputSystem::resetAll() noexcept {
    m_currentKeys.fill(false);
    m_previousKeys.fill(false);
    m_currentButtons.fill(false);
    m_previousButtons.fill(false);
    m_mouseDelta       = {0.0f, 0.0f};
    m_scrollDelta      = 0.0f;
    m_firstMouseSample = true;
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
