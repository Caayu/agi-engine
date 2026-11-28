#pragma once

#include <string_view>

namespace agi::physics_demo {

// Minimal metrics overlay: a borderless, non-activating Win32 popup owned by
// the render window, holding one multi-line text control in a monospace
// font. The engine renderer has no text path; a native child of the main
// window would be covered by the flip-model swap chain, an owned popup is not.
// Mouse input passes through it to the window underneath.
class DemoOverlay {
public:
    DemoOverlay() = default;
    ~DemoOverlay();
    DemoOverlay(const DemoOverlay&) = delete;
    DemoOverlay& operator=(const DemoOverlay&) = delete;

    bool create(void* ownerHwnd, int width = 600, int height = 360);
    void destroy() noexcept;
    // Changes the size of the panel (it keeps its place).
    void resize(int width, int height) noexcept;
    // Moves the popup to the owner's client top-left and replaces the text (UTF-8).
    void update(std::string_view utf8Text);
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept { return m_visible; }

private:
    void* m_owner{nullptr};
    void* m_popup{nullptr};
    void* m_label{nullptr};
    void* m_font{nullptr};
    bool  m_visible{true};
};

} // namespace agi::physics_demo
