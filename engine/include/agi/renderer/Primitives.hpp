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
    // Capsule along Y centred at the origin: total height 2 * (halfHeight + radius).
    [[nodiscard]] MeshData buildCapsuleData(f32 radius = 0.35f, f32 halfHeight = 0.55f, u32 slices = 24, u32 capStacks = 8);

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
    [[nodiscard]] std::shared_ptr<Mesh> createCapsule(
        GraphicsDevice& device,
        f32 radius = 0.35f,
        f32 halfHeight = 0.55f,
        u32 slices = 24,
        u32 capStacks = 8
    );

} // namespace Primitives

} // namespace agi
