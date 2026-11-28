#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/renderer/Vertex.hpp"
#include <memory>
#include <span>
#include <vector>

namespace agi {

class GraphicsDevice;

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<u32>    indices;
};

class Mesh final : public NonCopyable {
public:
    Mesh();
    ~Mesh();

    Mesh(Mesh&&) noexcept;
    Mesh& operator=(Mesh&&) noexcept;

    [[nodiscard]] bool upload(
        GraphicsDevice& device,
        std::span<const Vertex> vertices,
        std::span<const u32> indices
    );

    [[nodiscard]] bool upload(GraphicsDevice& device, const MeshData& data) {
        return upload(device, data.vertices, data.indices);
    }

    void draw(GraphicsDevice& device) const;

    [[nodiscard]] u32 vertexCount() const noexcept { return m_vertexCount; }
    [[nodiscard]] u32 indexCount() const noexcept { return m_indexCount; }
    [[nodiscard]] const AABB& localBounds() const noexcept { return m_localBounds; }

private:
    struct Impl;
    u32                   m_vertexCount{0};
    u32                   m_indexCount{0};
    AABB                  m_localBounds{{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
