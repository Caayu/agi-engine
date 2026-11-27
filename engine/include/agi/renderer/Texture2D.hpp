#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec4.hpp"
#include <memory>
#include <vector>

namespace agi {

class GraphicsDevice;

class Texture2D final : public NonCopyable {
public:
    Texture2D();
    ~Texture2D();

    Texture2D(Texture2D&&) noexcept;
    Texture2D& operator=(Texture2D&&) noexcept;

    [[nodiscard]] bool createRGBA8(GraphicsDevice& device, u32 width, u32 height, const u32* rgbaPixels);

    // Procedural textures for clean out-of-the-box visuals
    [[nodiscard]] static std::shared_ptr<Texture2D> createWhite(GraphicsDevice& device);
    [[nodiscard]] static std::shared_ptr<Texture2D> createCheckerboard(
        GraphicsDevice& device,
        u32 size,
        u32 cells,
        const math::Vec4& colorA,
        const math::Vec4& colorB,
        bool drawGridBorder = true
    );

    [[nodiscard]] u32 width() const noexcept { return m_width; }
    [[nodiscard]] u32 height() const noexcept { return m_height; }

    struct Impl;
    [[nodiscard]] Impl* impl() noexcept { return m_impl.get(); }
    [[nodiscard]] const Impl* impl() const noexcept { return m_impl.get(); }

private:
    u32                   m_width{0};
    u32                   m_height{0};
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
