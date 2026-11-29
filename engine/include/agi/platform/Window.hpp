#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/platform/Input.hpp"
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace agi {

struct WindowDesc {
    std::string title{"AGI Engine"};
    u32         width{1280};
    u32         height{720};
    bool        resizable{true};
};

class Window final : public NonCopyable {
public:
    using ResizeCallback = std::function<void(u32 width, u32 height)>;

    Window();
    ~Window();

    [[nodiscard]] bool create(const WindowDesc& desc, InputSystem& input);
    void destroy();

    // Pumps OS messages; returns false when WM_QUIT / close requested
    [[nodiscard]] bool pollEvents();
    void requestClose();

    void setTitle(std::string_view title);
    void setResizeCallback(ResizeCallback callback);
    // Asks the OS for a client area of this size (the window keeps its place).
    // The resize callback fires as for a resize by hand. False: not created, or refused.
    bool setClientSize(u32 width, u32 height);

    // Captured: the cursor is hidden and held at the centre of the client area
    // and the InputSystem reports raw mouse motion (InputSystem::lookDelta). Losing
    // focus always releases the capture; it is not taken back automatically,
    // so the application decides when (typically on the next click).
    void setCursorCaptured(bool captured);
    // False: the window stops passing the OS keyboard and mouse to the
    // InputSystem (a scripted run injects its own input and must not read what
    // a person types meanwhile). Focus, resize and close are unaffected.
    void setDeviceInputEnabled(bool enabled) noexcept;
    [[nodiscard]] bool isCursorCaptured() const noexcept;
    [[nodiscard]] bool hasFocus() const noexcept;

    [[nodiscard]] u32 width() const noexcept;
    [[nodiscard]] u32 height() const noexcept;
    [[nodiscard]] f32 aspectRatio() const noexcept;
    [[nodiscard]] bool isMinimized() const noexcept;
    [[nodiscard]] bool shouldClose() const noexcept;

    [[nodiscard]] void* nativeHandle() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
