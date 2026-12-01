#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Time.hpp"
#include "agi/core/Types.hpp"
#include "agi/platform/Input.hpp"
#include "agi/platform/Window.hpp"
#include "agi/renderer/GraphicsDevice.hpp"
#include "agi/renderer/Renderer.hpp"
#include <string>

namespace agi {

struct ApplicationConfig {
    std::string title{"AGI Engine 3D"};
    u32         width{1280};
    u32         height{720};
    bool        vsync{true};
    bool        resizable{true};
    // Diagnostic runs only (never for timing): D3D12 Debug Layer and GPU-based validation.
    bool        d3d12DebugLayer{false};
    bool        d3d12GpuValidation{false};
};

class Application : public NonCopyable {
public:
    explicit Application(ApplicationConfig config = {});
    virtual ~Application();

    [[nodiscard]] int run();

protected:
    virtual bool onInit() = 0;
    virtual void onUpdate(f32 dt) = 0;
    virtual void onRender() = 0;
    virtual void onShutdown() {}
    virtual void onResize(u32 width, u32 height);

    [[nodiscard]] Window& window() noexcept { return m_window; }
    [[nodiscard]] InputSystem& input() noexcept { return m_input; }
    [[nodiscard]] GraphicsDevice& device() noexcept { return m_device; }
    [[nodiscard]] Renderer& renderer() noexcept { return m_renderer; }
    [[nodiscard]] const Clock& clock() const noexcept { return m_clock; }

private:
    ApplicationConfig m_config;
    InputSystem       m_input;
    Window            m_window;
    GraphicsDevice    m_device;
    Renderer          m_renderer;
    Clock             m_clock;
};

} // namespace agi
