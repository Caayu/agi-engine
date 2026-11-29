#pragma once
#include "agi/core/Types.hpp"
#include "agi/math/Vec4.hpp"
#include <array>
#include <memory>
#include <string_view>
#include <vector>

namespace agi { class GraphicsDevice; class Texture2D; }
namespace agi::ui {
struct Rect {
    f32 x{}, y{}, w{}, h{};
    [[nodiscard]] bool contains(f32 px, f32 py) const noexcept { return px >= x && py >= y && px < x+w && py < y+h; }
};
struct Glyph { Rect uv{}; f32 advance{16}; };
struct Vertex { f32 x, y, u, v; math::Vec4 color; };
struct Batch { const Texture2D* image{}; u32 first{}, count{}; };
// Retained storage, immediate drawing. Coordinates are logical pixels. Text is
// UTF-8 Latin-1; unsupported codepoints become '?'. No shaping/bidi in v0.6.3.1.
// Clip is intersected on the CPU, including UVs, so adjacent text/rects batch.
// Images must remain alive through submit; the texture wrapper retires by fence.
class Canvas {
public:
    Canvas();
    void begin(f32 width, f32 height, f32 scale = 1);
    void clip(Rect rect) noexcept;
    void resetClip() noexcept;
    void rect(Rect rect, math::Vec4 color);
    // Outline drawn inside `rect`, `thickness` logical pixels wide.
    void frame(Rect rect, f32 thickness, math::Vec4 color);
    void image(Rect rect, Rect uv, math::Vec4 color, const Texture2D* texture = nullptr);
    void text(f32 x, f32 y, std::string_view text, f32 size, math::Vec4 color);
    // Breaks at spaces to fit bounds.w and stops at bounds.h. Returns the height used.
    f32 wrappedText(Rect bounds, std::string_view text, f32 size, math::Vec4 color);
    // The height wrappedText would use, to size a backing before drawing on it.
    [[nodiscard]] f32 wrappedHeight(f32 width, std::string_view text, f32 size, f32 maxHeight) const noexcept;
    // Width of the widest line.
    [[nodiscard]] f32 textWidth(std::string_view text, f32 size) const noexcept;
    [[nodiscard]] f32 width() const noexcept { return m_width; }
    [[nodiscard]] f32 height() const noexcept { return m_height; }
    [[nodiscard]] f32 scale() const noexcept { return m_scale; }
    [[nodiscard]] const std::vector<Vertex>& vertices() const noexcept { return m_vertices; }
    [[nodiscard]] const std::vector<Batch>& batches() const noexcept { return m_batches; }
    std::array<Glyph, 256> glyphs{};
private:
    [[nodiscard]] usize lineBreak(std::string_view text, f32 width, f32 size) const noexcept;
    f32 m_width{}, m_height{}, m_scale{1};
    Rect m_clip{};
    std::vector<Vertex> m_vertices;
    std::vector<Batch> m_batches;
};
struct RenderStats { u32 draws{}, vertices{}; usize uploadBytes{}; };
// Owns the font atlas and alpha PSO, created once before the first frame.
// Submit after the world, before endFrame. Uses the existing fenced upload
// arena; no upload waits, texture creation or shader compilation in submit.
class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    bool initialize(GraphicsDevice& device, Canvas& canvas);
    bool render(GraphicsDevice& device, const Canvas& canvas);
    // Hands the atlas, the PSO and the root signature to the device's deferred
    // queue (released after the fence of the last frame that used them). Call
    // before the device shuts down; the destructor does the same.
    void shutdown() noexcept;
    [[nodiscard]] RenderStats stats() const noexcept { return m_stats; }
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    RenderStats m_stats{};
};
} // namespace agi::ui
