#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec4.hpp"
#include <memory>
#include <string>
#include <vector>

namespace agi {

struct GraphicsDeviceDesc {
    void* nativeWindowHandle{nullptr}; // nullptr creates a headless/offscreen device (for tests)
    u32   width{1280};
    u32   height{720};
    bool  vsync{true};
    bool  preferWarp{false};
};

class GraphicsDevice final : public NonCopyable {
public:
    GraphicsDevice();
    ~GraphicsDevice();

    [[nodiscard]] bool initialize(const GraphicsDeviceDesc& desc);
    void shutdown();

    [[nodiscard]] bool resize(u32 width, u32 height);

    void beginFrame(const math::Vec4& clearColor);
    void endFrame();
    void waitIdle();

    // Reads back RGBA8 pixels from the current render target (useful for tests/screenshots)
    [[nodiscard]] bool readBackbufferRGBA8(std::vector<u32>& outPixels, u32& outWidth, u32& outHeight);

    [[nodiscard]] u32 width() const noexcept { return m_width; }
    [[nodiscard]] u32 height() const noexcept { return m_height; }
    [[nodiscard]] bool isWarpAdapter() const noexcept { return m_isWarp; }
    [[nodiscard]] const std::string& adapterName() const noexcept { return m_adapterName; }

    struct Impl;
    [[nodiscard]] Impl* impl() noexcept { return m_impl.get(); }
    [[nodiscard]] const Impl* impl() const noexcept { return m_impl.get(); }

private:
    u32                   m_width{0};
    u32                   m_height{0};
    bool                  m_vsync{true};
    bool                  m_isWarp{false};
    std::string           m_adapterName;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
