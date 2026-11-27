#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/scene/Scene.hpp"
#include <filesystem>
#include <memory>

namespace agi {

class GraphicsDevice;

struct RenderStats {
    u32 drawCalls{0};
    u32 shadowDrawCalls{0};
    u32 trianglesSubmitted{0};
    u32 droppedDraws{0};
};

class Renderer final : public NonCopyable {
public:
    Renderer();
    ~Renderer();

    [[nodiscard]] bool initialize(GraphicsDevice& device, const std::filesystem::path& shaderDirectory = {});
    void shutdown();

    void renderScene(GraphicsDevice& device, const Scene& scene, const math::Vec3& shadowFocusPoint = math::Vec3::zero());

    [[nodiscard]] const RenderStats& lastFrameStats() const noexcept { return m_stats; }

private:
    struct Impl;
    RenderStats           m_stats{};
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
