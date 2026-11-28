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
    // v0.3: per-object constants are built and uploaded once per frame and
    // shared by every pass (ADR 0005).
    u32 transformBuilds{0};       // world+normal pairs computed this frame
    u32 objectConstantUploads{0}; // PerObjectCB allocations this frame
    u64 objectConstantBytes{0};   // aligned upload bytes for PerObjectCB
    // v0.3.0 closure: state that is already bound is not sent again.
    u32 geometryBinds{0};         // vertex+index buffer bindings sent (<= draws)
    u32 textureBinds{0};          // albedo descriptor tables sent (<= forward draws)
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
