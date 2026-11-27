#pragma once

#include "agi/core/Types.hpp"
#include "agi/renderer/Mesh.hpp"
#include <memory>

namespace agi {

class GraphicsDevice;

namespace Primitives {

    // CPU mesh data builders (testable without a GPU device)
    [[nodiscard]] MeshData buildCubeData(f32 size = 1.0f);
    [[nodiscard]] MeshData buildPlaneData(f32 width = 20.0f, f32 depth = 20.0f, u32 subdivisions = 20, f32 uvTile = 10.0f);
    [[nodiscard]] MeshData buildSphereData(f32 radius = 0.5f, u32 slices = 28, u32 stacks = 18);

    // GPU mesh factories
    [[nodiscard]] std::shared_ptr<Mesh> createCube(GraphicsDevice& device, f32 size = 1.0f);
    [[nodiscard]] std::shared_ptr<Mesh> createPlane(
        GraphicsDevice& device,
        f32 width = 20.0f,
        f32 depth = 20.0f,
        u32 subdivisions = 20,
        f32 uvTile = 10.0f
    );
    [[nodiscard]] std::shared_ptr<Mesh> createSphere(
        GraphicsDevice& device,
        f32 radius = 0.5f,
        u32 slices = 28,
        u32 stacks = 18
    );

} // namespace Primitives

} // namespace agi
