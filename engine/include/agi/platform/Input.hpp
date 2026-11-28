#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/platform/KeyCodes.hpp"
#include <array>

namespace agi {

// Keyboard and mouse state of one window, fed by the platform layer.
// Gameplay should read actions through InputMap (agi/input/InputMap.hpp)
// rather than keys from here.
class InputSystem {
public:
    static constexpr usize kKeyCount    = static_cast<usize>(Key::MaxKeys);
    static constexpr usize kButtonCount = static_cast<usize>(MouseButton::Count);

    void beginFrame() noexcept;
    // Releases every key and button and drops pending motion (focus loss).
    void resetAll() noexcept;

    [[nodiscard]] bool isKeyDown(Key key) const noexcept;
    [[nodiscard]] bool wasKeyPressed(Key key) const noexcept;
    [[nodiscard]] bool wasKeyReleased(Key key) const noexcept;

    [[nodiscard]] bool isMouseButtonDown(MouseButton button) const noexcept;
    [[nodiscard]] bool wasMouseButtonPressed(MouseButton button) const noexcept;
    [[nodiscard]] bool wasMouseButtonReleased(MouseButton button) const noexcept;

    [[nodiscard]] math::Vec2 mousePosition() const noexcept { return m_mousePos; }
    // Cursor movement in client pixels (stops at the screen edges).
    [[nodiscard]] math::Vec2 mouseDelta() const noexcept { return m_mouseDelta; }
    // Device movement in counts, unaffected by cursor position, clipping or
    // pointer acceleration. Only reported while the window has the cursor captured.
    [[nodiscard]] math::Vec2 rawMouseDelta() const noexcept { return m_rawMouseDelta; }
    // Movement to steer a camera with: raw counts while the cursor is
    // captured, cursor pixels otherwise.
    [[nodiscard]] math::Vec2 lookDelta() const noexcept { return m_relativeMouse ? m_rawMouseDelta : m_mouseDelta; }
    [[nodiscard]] f32 scrollDelta() const noexcept { return m_scrollDelta; }
    [[nodiscard]] bool hasFocus() const noexcept { return m_hasFocus; }
    [[nodiscard]] bool isRelativeMouse() const noexcept { return m_relativeMouse; }

    // Internal event feed from platform window
    void onKeyStateChanged(u16 virtualKey, bool isDown) noexcept;
    void onMouseButtonChanged(MouseButton button, bool isDown) noexcept;
    void onMouseMoved(f32 x, f32 y) noexcept;
    void onMouseWheel(f32 delta) noexcept;
    void onRawMouseMoved(f32 dx, f32 dy) noexcept;
    void onFocusChanged(bool focused) noexcept { m_hasFocus = focused; }
    void setRelativeMouse(bool relative) noexcept;

private:
    std::array<bool, kKeyCount>    m_currentKeys{};
    std::array<bool, kKeyCount>    m_previousKeys{};
    std::array<bool, kButtonCount> m_currentButtons{};
    std::array<bool, kButtonCount> m_previousButtons{};

    math::Vec2 m_mousePos{0.0f, 0.0f};
    math::Vec2 m_mouseDelta{0.0f, 0.0f};
    math::Vec2 m_rawMouseDelta{0.0f, 0.0f};
    f32        m_scrollDelta{0.0f};
    bool       m_firstMouseSample{true};
    bool       m_relativeMouse{false};
    bool       m_hasFocus{true};
};

} // namespace agi
