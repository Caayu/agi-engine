#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/platform/KeyCodes.hpp"
#include <array>

namespace agi {

class InputSystem {
public:
    static constexpr usize kKeyCount    = static_cast<usize>(Key::MaxKeys);
    static constexpr usize kButtonCount = static_cast<usize>(MouseButton::Count);

    void beginFrame() noexcept;
    void resetAll() noexcept;

    [[nodiscard]] bool isKeyDown(Key key) const noexcept;
    [[nodiscard]] bool wasKeyPressed(Key key) const noexcept;
    [[nodiscard]] bool wasKeyReleased(Key key) const noexcept;

    [[nodiscard]] bool isMouseButtonDown(MouseButton button) const noexcept;
    [[nodiscard]] bool wasMouseButtonPressed(MouseButton button) const noexcept;
    [[nodiscard]] bool wasMouseButtonReleased(MouseButton button) const noexcept;

    [[nodiscard]] math::Vec2 mousePosition() const noexcept { return m_mousePos; }
    [[nodiscard]] math::Vec2 mouseDelta() const noexcept { return m_mouseDelta; }
    [[nodiscard]] f32 scrollDelta() const noexcept { return m_scrollDelta; }

    // Internal event feed from platform window
    void onKeyStateChanged(u16 virtualKey, bool isDown) noexcept;
    void onMouseButtonChanged(MouseButton button, bool isDown) noexcept;
    void onMouseMoved(f32 x, f32 y) noexcept;
    void onMouseWheel(f32 delta) noexcept;

private:
    std::array<bool, kKeyCount>    m_currentKeys{};
    std::array<bool, kKeyCount>    m_previousKeys{};
    std::array<bool, kButtonCount> m_currentButtons{};
    std::array<bool, kButtonCount> m_previousButtons{};

    math::Vec2 m_mousePos{0.0f, 0.0f};
    math::Vec2 m_mouseDelta{0.0f, 0.0f};
    f32        m_scrollDelta{0.0f};
    bool       m_firstMouseSample{true};
};

} // namespace agi
