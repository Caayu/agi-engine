#include "agi/ui/Ui.hpp"
#include <algorithm>
#include <cmath>

namespace agi::ui {
namespace {
constexpr f32 kLineStep = 1.35f; // line height over the font size

// Decodes one UTF-8 sequence to a glyph index. The atlas holds Latin-1; the
// few typographic marks that game text uses are folded onto it, and anything
// else (or a broken sequence) is '?'.
u32 next(std::string_view s, usize& i) noexcept {
    const auto c = static_cast<u8>(s[i++]);
    if (c < 128) return c;
    u32 code = c & (c < 224 ? 31u : c < 240 ? 15u : 7u);
    const u32 count = c < 224 ? 1u : c < 240 ? 2u : 3u;
    for (u32 j = 0; j < count; ++j) {
        if (i >= s.size() || (static_cast<u8>(s[i]) & 192u) != 128u) return '?';
        code = (code << 6u) | (static_cast<u8>(s[i++]) & 63u);
    }
    if (code < 256) return code;
    switch (code) {
        case 0x2013: case 0x2014: case 0x2212: return '-';
        case 0x2018: case 0x2019:              return '\'';
        case 0x201C: case 0x201D:              return '"';
        case 0x2022:                           return 0xB7; // bullet -> middle dot
        default:                               return '?';
    }
}
} // namespace

Canvas::Canvas() { m_vertices.reserve(65536); m_batches.reserve(128); }

void Canvas::begin(f32 width, f32 height, f32 scale) {
    m_scale = std::isfinite(scale) ? std::clamp(scale, .25f, 8.f) : 1.f;
    m_width = std::max(width, 1.f) / m_scale; m_height = std::max(height, 1.f) / m_scale;
    m_vertices.clear(); m_batches.clear(); resetClip();
}

void Canvas::resetClip() noexcept { m_clip = {0, 0, m_width, m_height}; }

void Canvas::clip(Rect r) noexcept {
    const f32 x = std::max(0.f, r.x), y = std::max(0.f, r.y);
    m_clip = {x, y, std::max(0.f, std::min(m_width, r.x+r.w)-x), std::max(0.f, std::min(m_height, r.y+r.h)-y)};
}

void Canvas::rect(Rect r, math::Vec4 color) { image(r, {1.5f/1024, 1.5f/1024, 0, 0}, color); }

void Canvas::frame(Rect r, f32 thickness, math::Vec4 color) {
    if (!(r.w > 0 && r.h > 0 && thickness > 0)) return;
    const f32 t = std::min(thickness, std::min(r.w, r.h) * .5f);
    rect({r.x, r.y, r.w, t}, color);
    rect({r.x, r.y+r.h-t, r.w, t}, color);
    rect({r.x, r.y+t, t, r.h-2*t}, color);
    rect({r.x+r.w-t, r.y+t, t, r.h-2*t}, color);
}

void Canvas::image(Rect r, Rect uv, math::Vec4 color, const Texture2D* texture) {
    if (!(r.w > 0 && r.h > 0) || !(color.w > 0)) return;
    const f32 x = std::max(r.x, m_clip.x), y = std::max(r.y, m_clip.y);
    const f32 right = std::min(r.x+r.w, m_clip.x+m_clip.w), bottom = std::min(r.y+r.h, m_clip.y+m_clip.h);
    if (right <= x || bottom <= y) return;
    const f32 u0 = uv.x + uv.w * (x-r.x)/r.w, v0 = uv.y + uv.h*(y-r.y)/r.h;
    const f32 u1 = uv.x + uv.w*(right-r.x)/r.w, v1 = uv.y + uv.h*(bottom-r.y)/r.h;
    const Vertex a{x,y,u0,v0,color}, b{right,y,u1,v0,color}, c{right,bottom,u1,v1,color}, d{x,bottom,u0,v1,color};
    if (m_batches.empty() || m_batches.back().image != texture)
        m_batches.push_back({texture, static_cast<u32>(m_vertices.size()), 0});
    m_vertices.insert(m_vertices.end(), {a,b,c,a,c,d}); m_batches.back().count += 6;
}

void Canvas::text(f32 x, f32 y, std::string_view value, f32 size, math::Vec4 color) {
    const f32 start = x;
    for (usize i = 0; i < value.size();) {
        const u32 c = next(value, i);
        if (c == '\n') { x = start; y += size * kLineStep; continue; }
        if (c < 32) continue; // a control code has no glyph and no advance
        const auto& g = glyphs[c];
        if (c != ' ') image({x, y, size*1.5f, size*1.5f}, g.uv, color);
        x += g.advance * size / 32.f;
    }
}

f32 Canvas::textWidth(std::string_view value, f32 size) const noexcept {
    f32 widest = 0, width = 0;
    for (usize i = 0; i < value.size();) {
        const u32 c = next(value, i);
        if (c == '\n') { widest = std::max(widest, width); width = 0; continue; }
        if (c >= 32) width += glyphs[c].advance * size / 32.f;
    }
    return std::max(widest, width);
}

usize Canvas::lineBreak(std::string_view value, f32 width, f32 size) const noexcept {
    usize lastSpace = 0, end = 0; f32 used = 0;
    while (end < value.size()) {
        const usize before = end; const u32 code = next(value, end);
        if (code == '\n') return before;
        if (code >= 32) used += glyphs[code].advance * size / 32.f;
        if (used > width && before > 0) return lastSpace ? lastSpace : before;
        if (code == ' ') lastSpace = before;
    }
    return end;
}

f32 Canvas::wrappedText(Rect bounds, std::string_view value, f32 size, math::Vec4 color) {
    f32 y = bounds.y;
    while (!value.empty() && y + size <= bounds.y + bounds.h) {
        const usize end = lineBreak(value, bounds.w, size);
        text(bounds.x, y, value.substr(0, end), size, color);
        value.remove_prefix(end);
        while (!value.empty() && (value.front()==' ' || value.front()=='\n')) value.remove_prefix(1);
        y += size * kLineStep;
    }
    return y - bounds.y;
}

f32 Canvas::wrappedHeight(f32 width, std::string_view value, f32 size, f32 maxHeight) const noexcept {
    f32 height = 0;
    while (!value.empty() && height + size <= maxHeight) {
        value.remove_prefix(lineBreak(value, width, size));
        while (!value.empty() && (value.front()==' ' || value.front()=='\n')) value.remove_prefix(1);
        height += size * kLineStep;
    }
    return height;
}
} // namespace agi::ui
