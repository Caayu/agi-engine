#include "agi/renderer/Primitives.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <cmath>

namespace agi::Primitives {

MeshData buildCubeData(f32 size) {
    const f32 h = size * 0.5f;
    const math::Vec4 white{1.0f, 1.0f, 1.0f, 1.0f};

    MeshData data{};
    data.vertices.reserve(24);
    data.indices.reserve(36);

    auto appendFace = [&](const math::Vec3& p0,
                          const math::Vec3& p1,
                          const math::Vec3& p2,
                          const math::Vec3& p3,
                          const math::Vec3& normal) {
        const auto base = static_cast<u32>(data.vertices.size());
        data.vertices.push_back(Vertex{p0, normal, {0.0f, 1.0f}, white});
        data.vertices.push_back(Vertex{p1, normal, {0.0f, 0.0f}, white});
        data.vertices.push_back(Vertex{p2, normal, {1.0f, 0.0f}, white});
        data.vertices.push_back(Vertex{p3, normal, {1.0f, 1.0f}, white});

        data.indices.push_back(base + 0);
        data.indices.push_back(base + 1);
        data.indices.push_back(base + 2);
        data.indices.push_back(base + 0);
        data.indices.push_back(base + 2);
        data.indices.push_back(base + 3);
    };

    // Front (-Z)
    appendFace({-h, -h, -h}, {-h, +h, -h}, {+h, +h, -h}, {+h, -h, -h}, {0.0f, 0.0f, -1.0f});
    // Back (+Z)
    appendFace({+h, -h, +h}, {+h, +h, +h}, {-h, +h, +h}, {-h, -h, +h}, {0.0f, 0.0f, +1.0f});
    // Top (+Y)
    appendFace({-h, +h, -h}, {-h, +h, +h}, {+h, +h, +h}, {+h, +h, -h}, {0.0f, +1.0f, 0.0f});
    // Bottom (-Y)
    appendFace({-h, -h, +h}, {-h, -h, -h}, {+h, -h, -h}, {+h, -h, +h}, {0.0f, -1.0f, 0.0f});
    // Right (+X)
    appendFace({+h, -h, -h}, {+h, +h, -h}, {+h, +h, +h}, {+h, -h, +h}, {+1.0f, 0.0f, 0.0f});
    // Left (-X)
    appendFace({-h, -h, +h}, {-h, +h, +h}, {-h, +h, -h}, {-h, -h, -h}, {-1.0f, 0.0f, 0.0f});

    return data;
}

MeshData buildPlaneData(f32 width, f32 depth, u32 subdivisions, f32 uvTile) {
    const u32 divs  = std::max(subdivisions, 1u);
    const u32 verts = divs + 1u;
    const f32 halfW = width * 0.5f;
    const f32 halfD = depth * 0.5f;

    MeshData data{};
    data.vertices.reserve(static_cast<usize>(verts) * verts);
    data.indices.reserve(static_cast<usize>(divs) * divs * 6u);

    const math::Vec3 upNormal{0.0f, 1.0f, 0.0f};
    const math::Vec4 white{1.0f, 1.0f, 1.0f, 1.0f};

    for (u32 z = 0; z < verts; ++z) {
        const f32 tz   = static_cast<f32>(z) / static_cast<f32>(divs);
        const f32 posZ = -halfD + tz * depth;

        for (u32 x = 0; x < verts; ++x) {
            const f32 tx   = static_cast<f32>(x) / static_cast<f32>(divs);
            const f32 posX = -halfW + tx * width;

            data.vertices.push_back(Vertex{
                {posX, 0.0f, posZ},
                upNormal,
                {tx * uvTile, (1.0f - tz) * uvTile},
                white
            });
        }
    }

    for (u32 z = 0; z < divs; ++z) {
        for (u32 x = 0; x < divs; ++x) {
            const u32 i0 = z * verts + x;
            const u32 i1 = (z + 1u) * verts + x;
            const u32 i2 = (z + 1u) * verts + x + 1u;
            const u32 i3 = z * verts + x + 1u;

            data.indices.push_back(i0);
            data.indices.push_back(i1);
            data.indices.push_back(i2);

            data.indices.push_back(i0);
            data.indices.push_back(i2);
            data.indices.push_back(i3);
        }
    }

    return data;
}

MeshData buildSphereData(f32 radius, u32 slices, u32 stacks) {
    const u32 safeSlices = std::max(slices, 6u);
    const u32 safeStacks = std::max(stacks, 4u);
    const math::Vec4 white{1.0f, 1.0f, 1.0f, 1.0f};

    MeshData data{};
    const u32 stride = safeSlices + 1u;
    data.vertices.reserve(static_cast<usize>(safeStacks + 1u) * stride);
    data.indices.reserve(static_cast<usize>(safeStacks) * safeSlices * 6u);

    for (u32 stack = 0; stack <= safeStacks; ++stack) {
        const f32 v     = static_cast<f32>(stack) / static_cast<f32>(safeStacks);
        const f32 phi   = v * math::kPi;
        const f32 cosP  = std::cos(phi);
        const f32 sinP  = std::sin(phi);

        for (u32 slice = 0; slice <= safeSlices; ++slice) {
            const f32 u     = static_cast<f32>(slice) / static_cast<f32>(safeSlices);
            const f32 theta = u * math::kTwoPi;
            const f32 sinT  = std::sin(theta);
            const f32 cosT  = std::cos(theta);

            const math::Vec3 normal{sinP * sinT, cosP, sinP * cosT};
            data.vertices.push_back(Vertex{
                normal * radius,
                normal,
                {u, v},
                white
            });
        }
    }

    for (u32 stack = 0; stack < safeStacks; ++stack) {
        for (u32 slice = 0; slice < safeSlices; ++slice) {
            const u32 i00 = stack * stride + slice;
            const u32 i10 = (stack + 1u) * stride + slice;
            const u32 i01 = stack * stride + slice + 1u;
            const u32 i11 = (stack + 1u) * stride + slice + 1u;

            if (stack != 0u) {
                data.indices.push_back(i00);
                data.indices.push_back(i10);
                data.indices.push_back(i01);
            }
            if (stack + 1u != safeStacks) {
                data.indices.push_back(i01);
                data.indices.push_back(i10);
                data.indices.push_back(i11);
            }
        }
    }

    return data;
}

MeshData buildCapsuleData(f32 radius, f32 halfHeight, u32 slices, u32 capStacks) {
    // A sphere whose two hemispheres are pulled apart by the cylinder: the
    // equator ring appears twice (at +halfHeight and -halfHeight) and the
    // quads between the two copies are the side wall.
    const u32 safeSlices = std::max(slices, 6u);
    const u32 safeCap    = std::max(capStacks, 2u);
    const u32 rings      = 2u * safeCap + 2u; // top cap, equator twice, bottom cap
    const f32 half       = std::max(halfHeight, 0.0f);
    const f32 total      = 2.0f * (half + radius);
    const math::Vec4 white{1.0f, 1.0f, 1.0f, 1.0f};

    MeshData data{};
    const u32 stride = safeSlices + 1u;
    data.vertices.reserve(static_cast<usize>(rings) * stride);
    data.indices.reserve(static_cast<usize>(rings - 1u) * safeSlices * 6u);

    for (u32 ring = 0; ring < rings; ++ring) {
        const bool top  = ring <= safeCap;
        const u32 stack = top ? ring : ring - 1u; // 0 .. 2 * safeCap over the two caps
        const f32 phi   = static_cast<f32>(stack) / static_cast<f32>(2u * safeCap) * math::kPi;
        const f32 cosP  = std::cos(phi);
        const f32 sinP  = std::sin(phi);
        const f32 yOff  = top ? half : -half;
        for (u32 slice = 0; slice <= safeSlices; ++slice) {
            const f32 u     = static_cast<f32>(slice) / static_cast<f32>(safeSlices);
            const f32 theta = u * math::kTwoPi;
            const math::Vec3 normal{sinP * std::sin(theta), cosP, sinP * std::cos(theta)};
            const math::Vec3 position = normal * radius + math::Vec3{0.0f, yOff, 0.0f};
            const f32 v = (total > 0.0f) ? (half + radius - position.y) / total : 0.0f;
            data.vertices.push_back(Vertex{position, normal, {u, v}, white});
        }
    }
    for (u32 ring = 0; ring + 1u < rings; ++ring) {
        for (u32 slice = 0; slice < safeSlices; ++slice) {
            const u32 i00 = ring * stride + slice;
            const u32 i10 = (ring + 1u) * stride + slice;
            const u32 i01 = ring * stride + slice + 1u;
            const u32 i11 = (ring + 1u) * stride + slice + 1u;
            if (ring != 0u) { // the first ring is the pole: one triangle per slice
                data.indices.push_back(i00);
                data.indices.push_back(i10);
                data.indices.push_back(i01);
            }
            if (ring + 2u != rings) {
                data.indices.push_back(i01);
                data.indices.push_back(i10);
                data.indices.push_back(i11);
            }
        }
    }
    return data;
}

std::shared_ptr<Mesh> createCapsule(GraphicsDevice& device, f32 radius, f32 halfHeight, u32 slices, u32 capStacks) {
    const MeshData data = buildCapsuleData(radius, halfHeight, slices, capStacks);
    auto mesh = std::make_shared<Mesh>();
    if (!mesh->upload(device, data)) {
        return nullptr;
    }
    return mesh;
}

std::shared_ptr<Mesh> createCube(GraphicsDevice& device, f32 size) {
    const MeshData data = buildCubeData(size);
    auto mesh = std::make_shared<Mesh>();
    if (!mesh->upload(device, data)) {
        return nullptr;
    }
    return mesh;
}

std::shared_ptr<Mesh> createPlane(GraphicsDevice& device, f32 width, f32 depth, u32 subdivisions, f32 uvTile) {
    const MeshData data = buildPlaneData(width, depth, subdivisions, uvTile);
    auto mesh = std::make_shared<Mesh>();
    if (!mesh->upload(device, data)) {
        return nullptr;
    }
    return mesh;
}

std::shared_ptr<Mesh> createSphere(GraphicsDevice& device, f32 radius, u32 slices, u32 stacks) {
    const MeshData data = buildSphereData(radius, slices, stacks);
    auto mesh = std::make_shared<Mesh>();
    if (!mesh->upload(device, data)) {
        return nullptr;
    }
    return mesh;
}

} // namespace agi::Primitives
