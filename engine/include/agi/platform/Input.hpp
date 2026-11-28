#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/platform/KeyCodes.hpp"
#include <array>
#include <span>

namespace agi {

// One change of a key or mouse button, as the window reported it.
struct ButtonEvent {
    u16  code{0};      // Key, or MouseButton when `mouse` is set
    bool mouse{false};
    bool down{false};
};

// Keyboard and mouse state of one window, fed by the platform layer.
// Gameplay should read actions through InputMap (agi/input/InputMap.hpp)
// rather than keys from here.
//
// A frame is beginFrame(), then the window's messages (the on* calls), then
// the reads. isKeyDown/isMouseButtonDown are the level after the last
// message. Every change of level since beginFrame() is kept, in order, in
// frameEvents(), and the edges are read from it: a key that goes down and up
// between two frames was pressed and was released and is not down; a held key
// released and pressed again was released and was pressed and is down.
// Sampling the level once per frame would lose both.
class InputSystem {
public:
    static constexpr usize kKeyCount    = static_cast<usize>(Key::MaxKeys);
    static constexpr usize kButtonCount = static_cast<usize>(MouseButton::Count);
    // Changes kept per frame. Past this many in one frame (no person does
    // that) the later ones still move the level but leave no event.
    static constexpr usize kMaxFrameEvents = 64;

    void beginFrame() noexcept;
    // Releases every key and button (each one that was down reports a
    // release) and drops pending motion. Called on focus loss.
    void resetAll() noexcept;

    [[nodiscard]] bool isKeyDown(Key key) const noexcept;
    [[nodiscard]] bool wasKeyPressed(Key key) const noexcept;
    [[nodiscard]] bool wasKeyReleased(Key key) const noexcept;

    [[nodiscard]] bool isMouseButtonDown(MouseButton button) const noexcept;
    [[nodiscard]] bool wasMouseButtonPressed(MouseButton button) const noexcept;
    [[nodiscard]] bool wasMouseButtonReleased(MouseButton button) const noexcept;
    // Key and button changes since beginFrame(), oldest first. Keyboard
    // auto-repeat is not a change.
    [[nodiscard]] std::span<const ButtonEvent> frameEvents() const noexcept { return {m_events.data(), m_eventCount}; }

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
    void pushEvent(u16 code, bool mouse, bool down) noexcept;
    [[nodiscard]] bool hasEvent(u16 code, bool mouse, bool down) const noexcept;

    std::array<bool, kKeyCount>              m_currentKeys{};
    std::array<bool, kButtonCount>           m_currentButtons{};
    std::array<ButtonEvent, kMaxFrameEvents> m_events{};
    usize                                    m_eventCount{0};

    math::Vec2 m_mousePos{0.0f, 0.0f};
    math::Vec2 m_mouseDelta{0.0f, 0.0f};
    math::Vec2 m_rawMouseDelta{0.0f, 0.0f};
    f32        m_scrollDelta{0.0f};
    bool       m_firstMouseSample{true};
    bool       m_relativeMouse{false};
    bool       m_hasFocus{true};
};

} // namespace agi
