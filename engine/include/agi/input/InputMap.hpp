#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/platform/Gamepad.hpp"
#include "agi/platform/Input.hpp"
#include "agi/platform/KeyCodes.hpp"
#include <array>
#include <span>
#include <vector>

namespace agi {

// Gameplay actions, separated from the devices that trigger them (v0.5).
//
// A game numbers its own actions (digital: jump, interact) and axes (analog:
// move, look) and binds each to up to four physical sources. Gameplay reads
// only actions; bindings are plain data and can be replaced at run time,
// which is all a remapping screen needs.

struct ButtonBinding {
    enum class Source : u8 { None, Key, MouseButton, PadButton, PadAxis };
    Source source{Source::None};
    u16    code{0};
    // PadAxis only: down while the axis is at or beyond this value (a
    // negative threshold means at or below it), e.g. a trigger past 0.5.
    f32    threshold{0.5f};

    [[nodiscard]] static constexpr ButtonBinding key(Key k) noexcept { return {Source::Key, static_cast<u16>(k), 0.5f}; }
    [[nodiscard]] static constexpr ButtonBinding mouse(MouseButton b) noexcept { return {Source::MouseButton, static_cast<u16>(b), 0.5f}; }
    [[nodiscard]] static constexpr ButtonBinding pad(GamepadButton b) noexcept { return {Source::PadButton, static_cast<u16>(b), 0.5f}; }
    [[nodiscard]] static constexpr ButtonBinding padAxis(GamepadAxis a, f32 threshold = 0.5f) noexcept {
        return {Source::PadAxis, static_cast<u16>(a), threshold};
    }
};

struct AxisBinding {
    // Keys and PadAxis are held sources: they give a level in [-1, 1].
    // MouseX/MouseY/MouseWheel are motion sources: they give a per-frame delta.
    enum class Source : u8 { None, Keys, PadAxis, MouseX, MouseY, MouseWheel };
    Source source{Source::None};
    u16    negative{0}; // Keys: key for -1
    u16    positive{0}; // Keys: key for +1; PadAxis: the axis
    f32    scale{1.0f};

    [[nodiscard]] static constexpr AxisBinding keys(Key negativeKey, Key positiveKey, f32 scale = 1.0f) noexcept {
        return {Source::Keys, static_cast<u16>(negativeKey), static_cast<u16>(positiveKey), scale};
    }
    [[nodiscard]] static constexpr AxisBinding padAxis(GamepadAxis a, f32 scale = 1.0f) noexcept {
        return {Source::PadAxis, 0, static_cast<u16>(a), scale};
    }
    [[nodiscard]] static constexpr AxisBinding mouseX(f32 scale = 1.0f) noexcept { return {Source::MouseX, 0, 0, scale}; }
    [[nodiscard]] static constexpr AxisBinding mouseY(f32 scale = 1.0f) noexcept { return {Source::MouseY, 0, 0, scale}; }
    [[nodiscard]] static constexpr AxisBinding mouseWheel(f32 scale = 1.0f) noexcept { return {Source::MouseWheel, 0, 0, scale}; }
};

class InputMap {
public:
    static constexpr usize kMaxBindings = 4;

    InputMap(usize actionCount, usize axisCount);

    // Bindings. Adding beyond kMaxBindings or to an unknown id returns false.
    bool bindAction(u16 action, const ButtonBinding& binding) noexcept;
    void clearAction(u16 action) noexcept;
    [[nodiscard]] std::span<const ButtonBinding> actionBindings(u16 action) const noexcept;
    bool bindAxis(u16 axis, const AxisBinding& binding) noexcept;
    void clearAxis(u16 axis) noexcept;
    [[nodiscard]] std::span<const AxisBinding> axisBindings(u16 axis) const noexcept;

    // Reads the devices once per frame, after the window's messages. With
    // `enabled` false (no focus, a menu open) every action reads as released
    // and every axis as zero; actions that were down report wasReleased in
    // that frame.
    void update(const InputSystem& input, const GamepadState& pad, f32 frameDt, bool enabled = true) noexcept;

    // isDown is the action at the end of the frame. wasPressed/wasReleased
    // say that it started/ended during the frame, from the key and button
    // events in the order they arrived (InputSystem::frameEvents), so the
    // frame rate decides when a press is seen, never whether: a tap that is
    // over before the frame ends is a press and a release with isDown false;
    // a held source released and pressed again is a release and a press with
    // isDown true. An action bound to several sources is on while any of
    // them is down: a tap of one while another holds it is not a press, and
    // one let go before another goes down is.
    // Limits: one press per action per frame (two complete taps inside one
    // frame are one press). The gamepad is polled, so a pad button pressed
    // and released between two frames is not seen, and a pad change counts
    // as happening after the keys and buttons of its frame.
    [[nodiscard]] bool isDown(u16 action) const noexcept;
    [[nodiscard]] bool wasPressed(u16 action) const noexcept;
    [[nodiscard]] bool wasReleased(u16 action) const noexcept;
    // Input buffering: true once if the action was pressed within the last
    // `window` seconds and that press was not consumed yet. Lets gameplay
    // that runs at its own rate (a fixed tick) or was not ready (still in
    // the air) act on a slightly early press.
    [[nodiscard]] bool consumePress(u16 action, f32 window) noexcept;

    [[nodiscard]] f32 axis(u16 axis) const noexcept;      // held sources, summed and clamped to [-1, 1]
    [[nodiscard]] f32 axisDelta(u16 axis) const noexcept; // motion sources of this frame, summed
    // Whether the gamepad was the last device to produce input (for prompts).
    [[nodiscard]] bool lastInputWasGamepad() const noexcept { return m_lastWasGamepad; }
    [[nodiscard]] usize actionCount() const noexcept { return m_actions.size(); }
    [[nodiscard]] usize axisCount() const noexcept { return m_axes.size(); }

private:
    struct ActionState {
        std::array<ButtonBinding, kMaxBindings> bindings{};
        u8   bindingCount{0};
        bool down{false};
        bool pressed{false};
        bool released{false};
        bool pressPending{false}; // a press not consumed yet
        u8   padHeld{0};          // bit i: pad binding i was down at the last update
        f32  sincePress{0.0f};
    };
    struct AxisState {
        std::array<AxisBinding, kMaxBindings> bindings{};
        u8  bindingCount{0};
        f32 value{0.0f};
        f32 delta{0.0f};
    };

    std::vector<ActionState> m_actions;
    std::vector<AxisState>   m_axes;
    bool                     m_lastWasGamepad{false};
};

// Turning a camera from mouse counts and a stick.
struct LookSettings {
    f32  mouseSensitivity{0.0011f}; // radians per mouse count (a full turn in 18 cm at 800 DPI)
    bool invertMouseY{false};
    f32  padYawSpeed{3.4f};         // radians per second at full deflection
    f32  padPitchSpeed{2.2f};
    bool invertPadY{false};
    f32  padExponent{1.8f};         // response curve: fine control near the centre
};

// Yaw (x) and pitch (y) change in radians for one frame. Positive yaw turns
// right, positive pitch looks down (the Camera convention). Mouse motion is
// a displacement and is not scaled by time; the stick is a rate.
[[nodiscard]] math::Vec2 computeLookDelta(const math::Vec2& mouseCounts, const math::Vec2& stick,
                                          const LookSettings& settings, f32 frameDt) noexcept;

} // namespace agi
