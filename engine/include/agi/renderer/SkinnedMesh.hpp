#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Affine3x4.hpp"
#include "agi/motion/Skinning.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/renderer/Material.hpp"
#include "agi/renderer/Vertex.hpp"
#include "agi/scene/Transform.hpp"

#include <memory>
#include <span>
#include <vector>

namespace agi {

class GraphicsDevice;

struct SkinnedMeshRange {
    u32 firstIndex{0};
    u32 indexCount{0};
};

// Immutable GPU data of one skinned model, shared by every character that
// uses it: bind-pose vertices and influences (read by the skinning kernel),
// indices and the submesh ranges. Uploaded once at load (a blocking upload,
// never on the animation path); released through the device's fence-guarded
// retirement queue.
class SkinnedMesh final : public NonCopyable {
public:
    SkinnedMesh();
    ~SkinnedMesh();

    [[nodiscard]] bool upload(GraphicsDevice& device, std::span<const Vertex> bindVertices,
                              std::span<const motion::SkinInfluence> influences, std::span<const u32> indices,
                              std::span<const SkinnedMeshRange> submeshes, u32 jointCount);

    [[nodiscard]] u32 vertexCount() const noexcept { return m_vertexCount; }
    [[nodiscard]] u32 indexCount() const noexcept { return m_indexCount; }
    [[nodiscard]] u32 jointCount() const noexcept { return m_jointCount; }
    [[nodiscard]] std::span<const SkinnedMeshRange> submeshes() const noexcept { return m_submeshes; }
    [[nodiscard]] u64 gpuBytes() const noexcept;

    struct Impl;
    [[nodiscard]] Impl* impl() const noexcept { return m_impl.get(); }

private:
    u32                           m_vertexCount{0};
    u32                           m_indexCount{0};
    u32                           m_jointCount{0};
    std::vector<SkinnedMeshRange> m_submeshes;
    std::unique_ptr<Impl>         m_impl;
};

// Per-character GPU state: the deformed vertex buffer the GPU path writes
// (one compute dispatch per frame) and both the shadow and the colour pass
// read, so they always draw the same surface. One buffer is enough: frames are
// recorded on one queue, and the barrier into UNORDERED_ACCESS orders this
// frame's write after the previous frame's reads.
class SkinnedMeshInstance final : public NonCopyable {
public:
    SkinnedMeshInstance();
    ~SkinnedMeshInstance();

    [[nodiscard]] bool create(GraphicsDevice& device, const SkinnedMesh& mesh);
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] u64 gpuBytes() const noexcept;

    // Diagnostics and tests only: copies the deformed vertices back to the CPU
    // and blocks until the GPU is idle. Refused while a frame is open; never
    // part of the frame path.
    [[nodiscard]] bool readBackForDiagnostics(GraphicsDevice& device, std::vector<Vertex>& out) const;

    struct Impl;
    [[nodiscard]] Impl* impl() const noexcept { return m_impl.get(); }

private:
    std::unique_ptr<Impl> m_impl;
};

enum class SkinningPath : u8 {
    Cpu, // scalar reference, deformed vertices written into the frame arena
    Gpu, // compute kernel into SkinnedMeshInstance (production path)
};

// One skinned character to draw this frame. Every span must stay valid until
// Renderer::renderScene returns; nothing is kept across frames.
struct SkinnedDraw {
    const SkinnedMesh*                     mesh{nullptr};
    SkinnedMeshInstance*                   instance{nullptr};      // required by SkinningPath::Gpu
    std::span<const math::Affine3x4>       palette{};              // mesh bind space -> model space
    std::span<const Vertex>                cpuBindVertices{};      // required by SkinningPath::Cpu
    std::span<const motion::SkinInfluence> cpuInfluences{};        // required by SkinningPath::Cpu
    std::span<const Material>              materials{};            // one per submesh
    Transform                              transform{};            // model -> world
    AABB                                   modelBounds{};          // deformed mesh, model space
    SkinningPath                           path{SkinningPath::Gpu};
    bool                                   castsShadow{true};
    bool                                   visible{true};
};

} // namespace agi
