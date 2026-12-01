#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Vec4.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/renderer/SkinnedMesh.hpp"
#include "agi/scene/Scene.hpp"
#include <array>
#include <filesystem>
#include <memory>

namespace agi {

class GraphicsDevice;

// Six clip-space planes extracted from a Direct3D left-handed view-projection
// matrix (z in [0, 1]), inward-pointing: n.x*x + n.y*y + n.z*z + d >= 0.
struct Frustum {
    std::array<math::Vec4, 6> planes{};

    [[nodiscard]] static Frustum fromViewProj(const math::Mat4& vp) noexcept;
    [[nodiscard]] bool intersectsAabb(const AABB& box) const noexcept;
};

// View-projection of the directional light's shadow map: an orthographic box
// light.shadowOrthoSize wide, seen from shadowDistance behind `focusPoint`.
// The box follows the focus point in steps of one texel of a
// `shadowMapResolution`-wide map, so moving the focus never moves a point of
// the world inside its texel (stable shadow edges while the player walks).
// Resolution 0 does not snap.
[[nodiscard]] math::Mat4 computeDirectionalShadowViewProj(
    const DirectionalLight& light, const math::Vec3& focusPoint, u32 shadowMapResolution) noexcept;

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
    u32 culledDraws{0};           // forward draws skipped by view-frustum culling
    // AGI Motion: skinned characters (one SkinnedDraw, one draw per submesh and pass).
    u32 skinnedDraws{0};          // characters skinned and drawn this frame
    u32 skinnedCulled{0};         // characters outside both frusta: not skinned at all
    u32 skinnedVerticesCpu{0};    // vertices deformed by the scalar CPU path
    u32 skinnedVerticesGpu{0};    // vertices deformed by the compute kernel
    u32 skinningDispatches{0};
    u64 skinningUploadBytes{0};   // palettes (GPU path) and deformed vertices (CPU path) in the arena
    u32 skinnedRejected{0};       // SkinnedDraw with inconsistent data (never drawn)
};

class Renderer final : public NonCopyable {
public:
    Renderer();
    ~Renderer();

    [[nodiscard]] bool initialize(GraphicsDevice& device, const std::filesystem::path& shaderDirectory = {});
    void shutdown();

    // skinned: characters deformed this frame (CPU reference or GPU kernel),
    // drawn after the static entities in the shadow and in the colour pass
    // from the same deformed vertices.
    void renderScene(GraphicsDevice& device, const Scene& scene, const math::Vec3& shadowFocusPoint = math::Vec3::zero(),
                     std::span<const SkinnedDraw> skinned = {});
    [[nodiscard]] bool gpuSkinningAvailable() const noexcept;

    void setFrustumCullingEnabled(bool enabled) noexcept { m_frustumCullingEnabled = enabled; }
    [[nodiscard]] bool isFrustumCullingEnabled() const noexcept { return m_frustumCullingEnabled; }

    [[nodiscard]] const RenderStats& lastFrameStats() const noexcept { return m_stats; }

private:
    struct Impl;
    RenderStats           m_stats{};
    bool                  m_frustumCullingEnabled{false};
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
