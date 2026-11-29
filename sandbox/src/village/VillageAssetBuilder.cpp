#include "VillageAssetBuilder.hpp"
#include "agi/core/Log.hpp"
#include "agi/math/Math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <unordered_map>
#include <vector>

namespace agi::village {

namespace {

using math::Quat;
using math::Vec2;
using math::Vec3;
using math::Vec4;

[[nodiscard]] u32 packRgba(f32 r, f32 g, f32 b, f32 a = 1.0f) noexcept {
    const auto ri = static_cast<u32>(math::clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f);
    const auto gi = static_cast<u32>(math::clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f);
    const auto bi = static_cast<u32>(math::clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f);
    const auto ai = static_cast<u32>(math::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (ai << 24u) | (bi << 16u) | (gi << 8u) | ri;
}

[[nodiscard]] f32 hash2D(u32 x, u32 y, u32 seed) noexcept {
    u32 h = x * 374761393u + y * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    return static_cast<f32>(h & 0xFFFFu) / 65535.0f;
}

[[nodiscard]] f32 smoothNoise2D(f32 x, f32 y, u32 seed) noexcept {
    const f32 xi = std::floor(x);
    const f32 yi = std::floor(y);
    const f32 xf = x - xi;
    const f32 yf = y - yi;
    const u32 x0 = static_cast<u32>( static_cast<i32>(xi));
    const u32 y0 = static_cast<u32>( static_cast<i32>(yi));
    const f32 u  = xf * xf * (3.0f - 2.0f * xf);
    const f32 v  = yf * yf * (3.0f - 2.0f * yf);

    const f32 n00 = hash2D(x0,      y0,      seed);
    const f32 n10 = hash2D(x0 + 1u, y0,      seed);
    const f32 n01 = hash2D(x0,      y0 + 1u, seed);
    const f32 n11 = hash2D(x0 + 1u, y0 + 1u, seed);

    const f32 nx0 = n00 + (n10 - n00) * u;
    const f32 nx1 = n01 + (n11 - n01) * u;
    return nx0 + (nx1 - nx0) * v;
}

// ----------------------------------------------------------------------------
// Procedural Texture Generators (embedded as PNG inside the generated .glb files)
// ----------------------------------------------------------------------------

[[nodiscard]] GltfImageData makeTimberPlankTexture(std::string name, const Vec3& baseA, const Vec3& baseB, u32 seed) {
    constexpr u32 kSize = 128;
    GltfImageData img{};
    img.name   = std::move(name);
    img.width  = kSize;
    img.height = kSize;
    img.rgbaPixels.resize(static_cast<usize>(kSize) * kSize);

    for (u32 y = 0; y < kSize; ++y) {
        const u32 plankIndex = y / 16u;
        const u32 plankLocal = y % 16u;
        const f32 plankBias  = hash2D(plankIndex, 0u, seed) * 0.14f - 0.07f;
        for (u32 x = 0; x < kSize; ++x) {
            const f32 grain = smoothNoise2D(static_cast<f32>(x) * 0.08f, static_cast<f32>(y) * 0.45f, seed);
            const f32 fine  = smoothNoise2D(static_cast<f32>(x) * 0.35f, static_cast<f32>(y) * 0.85f, seed + 17u);
            f32 t = math::clamp(grain * 0.72f + fine * 0.28f + plankBias, 0.0f, 1.0f);
            Vec3 c = baseA + (baseB - baseA) * t;

            // Horizontal plank gap & vertical joint
            const u32 jointX = ((plankIndex * 43u + 19u) % kSize);
            if (plankLocal == 0u || plankLocal == 15u || (x == jointX && plankLocal > 1u && plankLocal < 14u)) {
                c = c * 0.45f;
            }
            img.rgbaPixels[static_cast<usize>(y) * kSize + x] = packRgba(c.x, c.y, c.z, 1.0f);
        }
    }
    return img;
}

[[nodiscard]] GltfImageData makeStoneWallTexture(std::string name, const Vec3& stoneA, const Vec3& stoneB, u32 seed) {
    constexpr u32 kSize = 128;
    GltfImageData img{};
    img.name   = std::move(name);
    img.width  = kSize;
    img.height = kSize;
    img.rgbaPixels.resize(static_cast<usize>(kSize) * kSize);

    for (u32 y = 0; y < kSize; ++y) {
        const u32 row = y / 16u;
        const u32 ry  = y % 16u;
        const u32 xShift = (row % 2u) * 16u;
        for (u32 x = 0; x < kSize; ++x) {
            const u32 sx  = (x + xShift) % kSize;
            const u32 col = sx / 32u;
            const u32 rx  = sx % 32u;

            const f32 blockTint = hash2D(col, row, seed);
            const f32 detail    = smoothNoise2D(static_cast<f32>(x) * 0.22f, static_cast<f32>(y) * 0.22f, seed + 5u);
            Vec3 c = stoneA + (stoneB - stoneA) * math::clamp(blockTint * 0.55f + detail * 0.45f, 0.0f, 1.0f);

            // Mortar lines
            if (ry <= 1u || rx <= 1u) {
                c = c * 0.52f;
            }
            img.rgbaPixels[static_cast<usize>(y) * kSize + x] = packRgba(c.x, c.y, c.z, 1.0f);
        }
    }
    return img;
}

[[nodiscard]] GltfImageData makeShingleRoofTexture(std::string name) {
    constexpr u32 kSize = 128;
    GltfImageData img{};
    img.name   = std::move(name);
    img.width  = kSize;
    img.height = kSize;
    img.rgbaPixels.resize(static_cast<usize>(kSize) * kSize);

    const Vec3 darkSlate{0.19f, 0.16f, 0.14f};
    const Vec3 warmShingle{0.34f, 0.26f, 0.20f};
    const Vec3 mossHint{0.24f, 0.31f, 0.18f};

    for (u32 y = 0; y < kSize; ++y) {
        const u32 row = y / 16u;
        const u32 ry  = y % 16u;
        for (u32 x = 0; x < kSize; ++x) {
            const u32 sx  = (x + (row % 2u) * 8u) % kSize;
            const u32 col = sx / 16u;
            const u32 rx  = sx % 16u;

            const f32 n = smoothNoise2D(static_cast<f32>(x) * 0.25f, static_cast<f32>(y) * 0.35f, 99u);
            const f32 tileVar = hash2D(col, row, 101u);
            Vec3 c = darkSlate + (warmShingle - darkSlate) * (0.4f * tileVar + 0.6f * n);
            if (tileVar > 0.78f) {
                c = c * 0.75f + mossHint * 0.25f;
            }
            // Overlap shadow at bottom of each shingle row
            const f32 shade = 0.72f + 0.28f * (static_cast<f32>(ry) / 15.0f);
            c = c * shade;
            if (ry == 0u || rx == 0u) {
                c = c * 0.48f;
            }
            img.rgbaPixels[static_cast<usize>(y) * kSize + x] = packRgba(c.x, c.y, c.z, 1.0f);
        }
    }
    return img;
}

[[nodiscard]] GltfImageData makeFoliageOrGroundTexture(std::string name, const Vec3& colorA, const Vec3& colorB, u32 seed) {
    constexpr u32 kSize = 128;
    GltfImageData img{};
    img.name   = std::move(name);
    img.width  = kSize;
    img.height = kSize;
    img.rgbaPixels.resize(static_cast<usize>(kSize) * kSize);

    for (u32 y = 0; y < kSize; ++y) {
        for (u32 x = 0; x < kSize; ++x) {
            const f32 n1 = smoothNoise2D(static_cast<f32>(x) * 0.12f, static_cast<f32>(y) * 0.12f, seed);
            const f32 n2 = smoothNoise2D(static_cast<f32>(x) * 0.38f, static_cast<f32>(y) * 0.38f, seed + 31u);
            const f32 t  = math::clamp(n1 * 0.65f + n2 * 0.35f, 0.0f, 1.0f);
            const Vec3 c = colorA + (colorB - colorA) * t;
            img.rgbaPixels[static_cast<usize>(y) * kSize + x] = packRgba(c.x, c.y, c.z, 1.0f);
        }
    }
    return img;
}

[[nodiscard]] GltfImageData makeRunestoneTexture(std::string name) {
    constexpr u32 kSize = 128;
    GltfImageData img = makeStoneWallTexture(std::move(name), {0.22f, 0.24f, 0.28f}, {0.36f, 0.39f, 0.44f}, 777u);
    const u32 glow = packRgba(0.30f, 0.88f, 0.98f, 1.0f);

    // Carve glowing Nordic bind-rune bands in the center of the texture
    for (u32 y = 20; y < 108; ++y) {
        for (u32 x = 58; x <= 62; ++x) {
            img.rgbaPixels[static_cast<usize>(y) * kSize + x] = glow;
        }
        // Diagonal rune branches
        if ((y >= 28 && y < 48) || (y >= 56 && y < 76) || (y >= 82 && y < 100)) {
            const u32 offset = (y % 20u);
            const u32 lx = 58u - std::min(offset, 16u);
            const u32 rx = 62u + std::min(offset, 16u);
            for (u32 dx = 0; dx < 3; ++dx) {
                img.rgbaPixels[static_cast<usize>(y) * kSize + lx + dx] = glow;
                img.rgbaPixels[static_cast<usize>(y) * kSize + rx - dx] = glow;
            }
        }
    }
    return img;
}

// ----------------------------------------------------------------------------
// Mesh Geometry Helpers
// ----------------------------------------------------------------------------

void appendQuad(
    MeshData& mesh,
    const Vec3& p0,
    const Vec3& p1,
    const Vec3& p2,
    const Vec3& p3,
    const Vec2& uvScale = {1.0f, 1.0f},
    const Vec4& color = {1.0f, 1.0f, 1.0f, 1.0f}) {
    const Vec3 n = Vec3::cross(p1 - p0, p2 - p0).normalized();
    const auto base = static_cast<u32>(mesh.vertices.size());
    mesh.vertices.push_back(Vertex{p0, n, {0.0f, uvScale.y}, color});
    mesh.vertices.push_back(Vertex{p1, n, {0.0f, 0.0f},      color});
    mesh.vertices.push_back(Vertex{p2, n, {uvScale.x, 0.0f}, color});
    mesh.vertices.push_back(Vertex{p3, n, {uvScale.x, uvScale.y}, color});

    mesh.indices.push_back(base + 0u);
    mesh.indices.push_back(base + 1u);
    mesh.indices.push_back(base + 2u);
    mesh.indices.push_back(base + 0u);
    mesh.indices.push_back(base + 2u);
    mesh.indices.push_back(base + 3u);
}

void appendBox(
    MeshData& mesh,
    const Vec3& center,
    const Vec3& half,
    const Vec2& uvScale = {1.0f, 1.0f},
    const Vec4& color = {1.0f, 1.0f, 1.0f, 1.0f}) {
    const f32 x0 = center.x - half.x, x1 = center.x + half.x;
    const f32 y0 = center.y - half.y, y1 = center.y + half.y;
    const f32 z0 = center.z - half.z, z1 = center.z + half.z;

    // Front (-Z)
    appendQuad(mesh, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, uvScale, color);
    // Back (+Z)
    appendQuad(mesh, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, {x0, y0, z1}, uvScale, color);
    // Top (+Y)
    appendQuad(mesh, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, uvScale, color);
    // Bottom (-Y)
    appendQuad(mesh, {x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, uvScale, color);
    // Right (+X)
    appendQuad(mesh, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, uvScale, color);
    // Left (-X)
    appendQuad(mesh, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}, {x0, y0, z0}, uvScale, color);
}

void appendOrientedBox(
    MeshData& mesh,
    const Vec3& center,
    const Vec3& half,
    const Quat& rot,
    const Vec2& uvScale = {1.0f, 1.0f},
    const Vec4& color = {1.0f, 1.0f, 1.0f, 1.0f}) {
    MeshData local{};
    appendBox(local, Vec3::zero(), half, uvScale, color);
    const auto base = static_cast<u32>(mesh.vertices.size());
    for (Vertex v : local.vertices) {
        v.position = center + rot.rotate(v.position);
        v.normal   = rot.rotate(v.normal).normalized();
        mesh.vertices.push_back(v);
    }
    for (u32 idx : local.indices) {
        mesh.indices.push_back(base + idx);
    }
}

void appendGableRoof(
    MeshData& mesh,
    f32 halfWidthX,
    f32 eaveY,
    f32 ridgeY,
    f32 halfLengthZ,
    f32 thickness,
    const Vec2& uvScale = {3.0f, 2.0f},
    const Vec4& color = {1.0f, 1.0f, 1.0f, 1.0f}) {
    const f32 dx    = halfWidthX;
    const f32 dy    = ridgeY - eaveY;
    const f32 slopeLen = std::hypot(dx, dy);
    const f32 angle = std::atan2(dy, dx);

    // Left slope (-X to 0)
    const Vec3 leftCenter{-dx * 0.5f, (eaveY + ridgeY) * 0.5f, 0.0f};
    const Quat leftRot = Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, angle);
    appendOrientedBox(mesh, leftCenter, {slopeLen * 0.5f + 0.15f, thickness * 0.5f, halfLengthZ}, leftRot, uvScale, color);

    // Right slope (0 to +X)
    const Vec3 rightCenter{dx * 0.5f, (eaveY + ridgeY) * 0.5f, 0.0f};
    const Quat rightRot = Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, -angle);
    appendOrientedBox(mesh, rightCenter, {slopeLen * 0.5f + 0.15f, thickness * 0.5f, halfLengthZ}, rightRot, uvScale, color);
}

void appendGableTriangleWalls(
    MeshData& mesh,
    f32 halfWidthX,
    f32 baseY,
    f32 apexY,
    f32 zFront,
    f32 zBack,
    const Vec4& color = {1.0f, 1.0f, 1.0f, 1.0f}) {
    auto addTri = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec2& uva, const Vec2& uvb, const Vec2& uvc) {
        const Vec3 n = Vec3::cross(b - a, c - a).normalized();
        const auto base = static_cast<u32>(mesh.vertices.size());
        mesh.vertices.push_back(Vertex{a, n, uva, color});
        mesh.vertices.push_back(Vertex{b, n, uvb, color});
        mesh.vertices.push_back(Vertex{c, n, uvc, color});
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 1u);
        mesh.indices.push_back(base + 2u);
    };
    // Front (-Z) exterior & interior
    addTri({-halfWidthX, baseY, zFront}, {0.0f, apexY, zFront}, {halfWidthX, baseY, zFront}, {0.0f, 1.0f}, {0.5f, 0.0f}, {1.0f, 1.0f});
    addTri({halfWidthX, baseY, zFront}, {0.0f, apexY, zFront}, {-halfWidthX, baseY, zFront}, {1.0f, 1.0f}, {0.5f, 0.0f}, {0.0f, 1.0f});
    // Back (+Z) exterior & interior
    addTri({halfWidthX, baseY, zBack}, {0.0f, apexY, zBack}, {-halfWidthX, baseY, zBack}, {0.0f, 1.0f}, {0.5f, 0.0f}, {1.0f, 1.0f});
    addTri({-halfWidthX, baseY, zBack}, {0.0f, apexY, zBack}, {halfWidthX, baseY, zBack}, {1.0f, 1.0f}, {0.5f, 0.0f}, {0.0f, 1.0f});
}

void appendFrustumCone(
    MeshData& mesh,
    f32 yBottom,
    f32 yTop,
    f32 rBottom,
    f32 rTop,
    u32 slices,
    const Vec4& color = {1.0f, 1.0f, 1.0f, 1.0f}) {
    const f32 dy = yTop - yBottom;
    const f32 dr = rBottom - rTop;
    const f32 slopeLen = std::hypot(dr, dy);
    const f32 ny = (slopeLen > 1.0e-5f) ? (dr / slopeLen) : 0.0f;
    const f32 nr = (slopeLen > 1.0e-5f) ? (dy / slopeLen) : 1.0f;

    const auto base = static_cast<u32>(mesh.vertices.size());
    for (u32 s = 0; s <= slices; ++s) {
        const f32 u     = static_cast<f32>(s) / static_cast<f32>(slices);
        const f32 theta = u * math::kTwoPi;
        const f32 sn    = std::sin(theta);
        const f32 cs    = std::cos(theta);
        const Vec3 n    = Vec3{sn * nr, ny, cs * nr}.normalized();

        mesh.vertices.push_back(Vertex{{sn * rBottom, yBottom, cs * rBottom}, n, {u * 2.0f, 1.0f}, color});
        mesh.vertices.push_back(Vertex{{sn * rTop,    yTop,    cs * rTop},    n, {u * 2.0f, 0.0f}, color});
    }

    for (u32 s = 0; s < slices; ++s) {
        const u32 i0 = base + s * 2u;
        const u32 i1 = i0 + 1u;
        const u32 i2 = i0 + 2u;
        const u32 i3 = i0 + 3u;
        mesh.indices.push_back(i0);
        mesh.indices.push_back(i2);
        mesh.indices.push_back(i1);
        mesh.indices.push_back(i2);
        mesh.indices.push_back(i3);
        mesh.indices.push_back(i1);
    }

    if (rTop > 0.05f) {
        const auto capCenter = static_cast<u32>(mesh.vertices.size());
        const Vec3 up{0.0f, 1.0f, 0.0f};
        mesh.vertices.push_back(Vertex{{0.0f, yTop, 0.0f}, up, {0.5f, 0.5f}, color});
        for (u32 s = 0; s <= slices; ++s) {
            const f32 u     = static_cast<f32>(s) / static_cast<f32>(slices);
            const f32 theta = u * math::kTwoPi;
            const f32 sn    = std::sin(theta);
            const f32 cs    = std::cos(theta);
            mesh.vertices.push_back(Vertex{{sn * rTop, yTop, cs * rTop}, up, {0.5f + 0.5f * sn, 0.5f + 0.5f * cs}, color});
        }
        for (u32 s = 0; s < slices; ++s) {
            mesh.indices.push_back(capCenter);
            mesh.indices.push_back(capCenter + 1u + s);
            mesh.indices.push_back(capCenter + 1u + s + 1u);
        }
    }
}

void finalizeModelSingleNode(GltfModelData& model, std::string name) {
    GltfMeshGroupData group{};
    group.name = name;
    for (u32 i = 0; i < static_cast<u32>(model.primitives.size()); ++i) {
        group.primitiveIndices.push_back(i);
    }
    model.meshGroups.push_back(std::move(group));

    GltfNodeData node{};
    node.name           = std::move(name);
    node.meshGroupIndex = 0;
    model.nodes.push_back(std::move(node));
}

void addPrimitive(GltfModelData& model, MeshData&& mesh, i32 materialIndex) {
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        return;
    }
    GltfPrimitiveData prim{};
    prim.materialIndex = materialIndex;
    prim.mesh          = std::move(mesh);
    model.primitives.push_back(std::move(prim));
}

// ----------------------------------------------------------------------------
// Model Builders
// ----------------------------------------------------------------------------

[[nodiscard]] GltfModelData buildNordicLonghouseGlb() {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture("longhouse_stone", {0.34f, 0.35f, 0.37f}, {0.50f, 0.49f, 0.47f}, 11u));
    model.images.push_back(makeTimberPlankTexture("longhouse_timber", {0.34f, 0.22f, 0.13f}, {0.48f, 0.33f, 0.20f}, 22u));
    model.images.push_back(makeTimberPlankTexture("longhouse_beam", {0.20f, 0.13f, 0.08f}, {0.30f, 0.20f, 0.12f}, 33u));
    model.images.push_back(makeShingleRoofTexture("longhouse_roof"));

    for (i32 i = 0; i < 4; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("longhouse_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = (i == 0) ? 0.85f : 0.72f;
        model.materials.push_back(mat);
    }

    MeshData stoneMesh{};
    MeshData timberMesh{};
    MeshData beamMesh{};
    MeshData roofMesh{};

    // 1. Stone foundation & entrance steps + central hearth curb (14 x 9 m footprint)
    // Perimeter stone curb leaving floor at y = 0.20 m
    appendBox(stoneMesh, {0.0f, 0.10f, 0.0f},  {7.1f, 0.10f, 4.6f}, {6.0f, 1.0f});
    // Front (-Z) porch step
    appendBox(stoneMesh, {0.0f, 0.10f, -4.95f}, {1.6f, 0.10f, 0.40f}, {2.0f, 1.0f});
    // Interior stone hearth border around (0, 0.20, 0.5)
    appendBox(stoneMesh, {0.0f, 0.30f, 0.50f},  {1.15f, 0.12f, 1.15f}, {2.0f, 2.0f});

    // 2. Interior wooden plank floor (y = 0.21 m)
    appendBox(timberMesh, {0.0f, 0.11f, 0.0f}, {6.85f, 0.105f, 4.35f}, {7.0f, 4.5f});

    // 3. Exterior & Interior Timber Walls (height 0.20 .. 4.00 m)
    // Back North wall (+Z = 4.30)
    appendBox(timberMesh, {0.0f, 2.10f,  4.30f}, {6.95f, 1.90f, 0.22f}, {6.0f, 2.0f});
    // West wall (-X = -6.80)
    appendBox(timberMesh, {-6.80f, 2.10f, 0.0f}, {0.22f, 1.90f, 4.50f}, {4.5f, 2.0f});
    // East wall (+X = +6.80)
    appendBox(timberMesh, { 6.80f, 2.10f, 0.0f}, {0.22f, 1.90f, 4.50f}, {4.5f, 2.0f});
    // Front South wall (-Z = -4.30) split around 2.2 m wide doorway (x in [-1.1, +1.1])
    appendBox(timberMesh, {-4.025f, 2.10f, -4.30f}, {2.925f, 1.90f, 0.22f}, {3.0f, 2.0f});
    appendBox(timberMesh, { 4.025f, 2.10f, -4.30f}, {2.925f, 1.90f, 0.22f}, {3.0f, 2.0f});
    // Doorway lintel above y = 2.80 .. 4.00 m
    appendBox(timberMesh, { 0.0f,   3.40f, -4.30f}, {1.15f,  0.60f, 0.22f}, {1.5f, 1.0f});

    // Gable end triangles (y = 4.00 .. 6.65 m at z = -4.30 and z = +4.30)
    appendGableTriangleWalls(timberMesh, 6.90f, 4.00f, 6.65f, -4.35f, 4.35f);

    // 4. Heavy Dark Beams: corner posts, doorway posts, 4 interior pillars, roof rafters & dragon finials
    for (f32 x : {-6.85f, 6.85f}) {
        for (f32 z : {-4.35f, 0.0f, 4.35f}) {
            appendBox(beamMesh, {x, 2.15f, z}, {0.28f, 1.95f, 0.28f}, {1.0f, 3.0f});
        }
    }
    // Doorway frame posts & carved lintel beam
    appendBox(beamMesh, {-1.18f, 1.55f, -4.32f}, {0.18f, 1.35f, 0.28f}, {1.0f, 2.0f});
    appendBox(beamMesh, { 1.18f, 1.55f, -4.32f}, {0.18f, 1.35f, 0.28f}, {1.0f, 2.0f});
    appendBox(beamMesh, { 0.0f,  2.82f, -4.34f}, {1.45f, 0.16f, 0.30f}, {2.0f, 1.0f});

    // Four interior roof support pillars + cross tie beams
    for (f32 x : {-3.80f, 3.80f}) {
        for (f32 z : {-1.80f, 1.80f}) {
            appendBox(beamMesh, {x, 2.50f, z}, {0.22f, 2.30f, 0.22f}, {1.0f, 3.0f});
        }
    }
    for (f32 z : {-1.80f, 1.80f}) {
        appendBox(beamMesh, {0.0f, 4.15f, z}, {6.70f, 0.16f, 0.18f}, {4.0f, 1.0f});
    }
    // Ridge beam
    appendBox(beamMesh, {0.0f, 6.60f, 0.0f}, {0.20f, 0.20f, 5.10f}, {1.0f, 5.0f});
    // Crossed Nordic gable crest finials at front and back ridge peaks
    for (f32 z : {-4.75f, 4.75f}) {
        appendOrientedBox(beamMesh, {0.0f, 6.85f, z}, {1.10f, 0.10f, 0.10f},
                          Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(48.0f)));
        appendOrientedBox(beamMesh, {0.0f, 6.85f, z}, {1.10f, 0.10f, 0.10f},
                          Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, math::radians(-48.0f)));
    }

    // 5. Steep Shingled Gable Roof
    appendGableRoof(roofMesh, 7.35f, 3.85f, 6.75f, 4.85f, 0.24f, {5.0f, 3.5f});

    addPrimitive(model, std::move(stoneMesh),  0);
    addPrimitive(model, std::move(timberMesh), 1);
    addPrimitive(model, std::move(beamMesh),   2);
    addPrimitive(model, std::move(roofMesh),   3);
    finalizeModelSingleNode(model, "nordic_longhouse");
    return model;
}

[[nodiscard]] GltfModelData buildNordicCottageGlb(bool variantB) {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture("cottage_stone", {0.36f, 0.36f, 0.38f}, {0.52f, 0.50f, 0.48f}, variantB ? 41u : 14u));
    model.images.push_back(makeTimberPlankTexture("cottage_wall",
                                                  variantB ? Vec3{0.38f, 0.26f, 0.16f} : Vec3{0.44f, 0.30f, 0.18f},
                                                  variantB ? Vec3{0.52f, 0.37f, 0.24f} : Vec3{0.58f, 0.42f, 0.26f},
                                                  variantB ? 52u : 25u));
    model.images.push_back(makeTimberPlankTexture("cottage_beam", {0.20f, 0.14f, 0.09f}, {0.30f, 0.21f, 0.13f}, 63u));
    model.images.push_back(makeShingleRoofTexture("cottage_roof"));

    for (i32 i = 0; i < 4; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("cottage_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = 0.78f;
        model.materials.push_back(mat);
    }

    const f32 hx = variantB ? 3.2f : 3.8f;
    const f32 hz = variantB ? 2.6f : 2.8f;
    const f32 wallTop = variantB ? 3.1f : 3.3f;
    const f32 ridgeY  = variantB ? 5.1f : 5.5f;

    MeshData stoneMesh{};
    MeshData wallMesh{};
    MeshData beamMesh{};
    MeshData roofMesh{};

    // Stone foundation + porch step + side stone chimney
    appendBox(stoneMesh, {0.0f, 0.25f, 0.0f}, {hx + 0.15f, 0.25f, hz + 0.15f}, {4.0f, 1.0f});
    appendBox(stoneMesh, {0.0f, 0.15f, -hz - 0.45f}, {0.95f, 0.15f, 0.35f}, {1.5f, 1.0f});
    if (!variantB) {
        appendBox(stoneMesh, {hx + 0.35f, 2.85f, 0.4f}, {0.45f, 2.85f, 0.55f}, {1.5f, 4.0f});
    }

    // Main timber walls + gable end triangles
    appendBox(wallMesh, {0.0f, (0.5f + wallTop) * 0.5f, 0.0f}, {hx, (wallTop - 0.5f) * 0.5f, hz}, {4.0f, 2.0f});
    appendGableTriangleWalls(wallMesh, hx, wallTop, ridgeY, -hz, hz);

    // Corner posts, window frames, door panel
    for (f32 x : {-hx, hx}) {
        for (f32 z : {-hz, hz}) {
            appendBox(beamMesh, {x, wallTop * 0.5f, z}, {0.18f, wallTop * 0.5f, 0.18f}, {1.0f, 2.5f});
        }
    }
    // Front door & window shutters
    appendBox(beamMesh, {0.0f, 1.45f, -hz - 0.04f}, {0.58f, 1.05f, 0.06f}, {1.0f, 2.0f});
    appendBox(beamMesh, {-hx * 0.55f, 1.85f, -hz - 0.04f}, {0.48f, 0.45f, 0.06f}, {1.0f, 1.0f});
    appendBox(beamMesh, { hx * 0.55f, 1.85f, -hz - 0.04f}, {0.48f, 0.45f, 0.06f}, {1.0f, 1.0f});

    // Gable roof with overhang
    appendGableRoof(roofMesh, hx + 0.45f, wallTop - 0.1f, ridgeY + 0.1f, hz + 0.45f, 0.20f, {3.5f, 2.5f});

    addPrimitive(model, std::move(stoneMesh), 0);
    addPrimitive(model, std::move(wallMesh),  1);
    addPrimitive(model, std::move(beamMesh),  2);
    addPrimitive(model, std::move(roofMesh),  3);
    finalizeModelSingleNode(model, variantB ? "nordic_cottage_b" : "nordic_cottage_a");
    return model;
}

[[nodiscard]] GltfModelData buildNordicBlacksmithGlb() {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture("forge_stone", {0.30f, 0.30f, 0.33f}, {0.46f, 0.44f, 0.43f}, 81u));
    model.images.push_back(makeTimberPlankTexture("forge_beam", {0.22f, 0.15f, 0.10f}, {0.35f, 0.24f, 0.15f}, 82u));
    model.images.push_back(makeShingleRoofTexture("forge_roof"));

    for (i32 i = 0; i < 3; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("forge_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = 0.80f;
        model.materials.push_back(mat);
    }

    MeshData stoneMesh{};
    MeshData beamMesh{};
    MeshData roofMesh{};

    // Stone floor platform (7 x 5 m), back stone wall, stone forge hearth & chimney, stone anvil block
    appendBox(stoneMesh, {0.0f, 0.10f, 0.0f},  {3.5f, 0.10f, 2.5f}, {4.0f, 3.0f});
    appendBox(stoneMesh, {0.0f, 1.75f, 2.25f}, {3.4f, 1.55f, 0.25f}, {4.0f, 2.0f});
    appendBox(stoneMesh, {-1.8f, 1.10f, 1.45f}, {1.1f, 0.90f, 0.85f}, {2.0f, 1.5f});
    appendBox(stoneMesh, {-1.8f, 3.10f, 1.65f}, {0.65f, 2.10f, 0.65f}, {1.5f, 3.0f});
    // Glowing coal bed & anvil base
    appendBox(stoneMesh, {-1.8f, 2.04f, 1.45f}, {0.65f, 0.06f, 0.55f}, {1.0f, 1.0f}, {1.0f, 0.42f, 0.12f, 1.0f});
    appendBox(stoneMesh, {0.8f, 0.55f, -0.2f},  {0.42f, 0.35f, 0.32f}, {1.0f, 1.0f});

    // Timber posts supporting open front work shelter
    for (f32 x : {-3.25f, 0.0f, 3.25f}) {
        appendBox(beamMesh, {x, 1.70f, -2.20f}, {0.18f, 1.50f, 0.18f}, {1.0f, 2.5f});
        appendBox(beamMesh, {x, 1.70f,  2.20f}, {0.18f, 1.50f, 0.18f}, {1.0f, 2.5f});
    }
    appendBox(beamMesh, {0.0f, 3.25f, -2.20f}, {3.45f, 0.16f, 0.18f}, {4.0f, 1.0f});

    appendGableRoof(roofMesh, 3.85f, 3.15f, 4.75f, 2.85f, 0.20f, {3.5f, 2.5f});

    addPrimitive(model, std::move(stoneMesh), 0);
    addPrimitive(model, std::move(beamMesh),  1);
    addPrimitive(model, std::move(roofMesh),  2);
    finalizeModelSingleNode(model, "nordic_blacksmith");
    return model;
}

[[nodiscard]] GltfModelData buildNordicWatchtowerGlb() {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture("tower_stone", {0.35f, 0.36f, 0.39f}, {0.50f, 0.49f, 0.47f}, 91u));
    model.images.push_back(makeTimberPlankTexture("tower_wood", {0.28f, 0.18f, 0.11f}, {0.42f, 0.28f, 0.18f}, 92u));
    model.images.push_back(makeShingleRoofTexture("tower_roof"));

    for (i32 i = 0; i < 3; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("tower_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = 0.78f;
        model.materials.push_back(mat);
    }

    MeshData stoneMesh{};
    MeshData woodMesh{};
    MeshData roofMesh{};

    // Heavy stone base (4.4 x 4.4 x 2.6 m)
    appendBox(stoneMesh, {0.0f, 1.30f, 0.0f}, {2.20f, 1.30f, 2.20f}, {3.0f, 2.0f});

    // Timber corner columns rising to y = 8.6 m + cross braces + lookout deck & parapet walls
    for (f32 x : {-1.85f, 1.85f}) {
        for (f32 z : {-1.85f, 1.85f}) {
            appendBox(woodMesh, {x, 5.60f, z}, {0.22f, 3.00f, 0.22f}, {1.0f, 4.0f});
        }
    }
    appendBox(woodMesh, {0.0f, 6.20f, 0.0f}, {2.45f, 0.22f, 2.45f}, {3.0f, 3.0f});
    // Parapet walls around the lookout deck
    appendBox(woodMesh, {0.0f, 7.00f, -2.30f}, {2.40f, 0.60f, 0.15f}, {3.0f, 1.0f});
    appendBox(woodMesh, {0.0f, 7.00f,  2.30f}, {2.40f, 0.60f, 0.15f}, {3.0f, 1.0f});
    appendBox(woodMesh, {-2.30f, 7.00f, 0.0f}, {0.15f, 0.60f, 2.40f}, {3.0f, 1.0f});
    appendBox(woodMesh, { 2.30f, 7.00f, 0.0f}, {0.15f, 0.60f, 2.40f}, {3.0f, 1.0f});

    // Pointed pyramidal shingle roof (y = 8.5 .. 11.2 m)
    appendFrustumCone(roofMesh, 8.45f, 11.20f, 3.15f, 0.08f, 4u);

    addPrimitive(model, std::move(stoneMesh), 0);
    addPrimitive(model, std::move(woodMesh),  1);
    addPrimitive(model, std::move(roofMesh),  2);
    finalizeModelSingleNode(model, "nordic_watchtower");
    return model;
}

[[nodiscard]] GltfModelData buildNordicWellGlb() {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture("well_stone", {0.36f, 0.37f, 0.40f}, {0.52f, 0.52f, 0.50f}, 111u));
    model.images.push_back(makeTimberPlankTexture("well_wood", {0.26f, 0.17f, 0.10f}, {0.38f, 0.26f, 0.16f}, 112u));
    model.images.push_back(makeShingleRoofTexture("well_roof"));

    for (i32 i = 0; i < 3; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("well_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = 0.78f;
        model.materials.push_back(mat);
    }

    MeshData stoneMesh{};
    MeshData woodMesh{};
    MeshData roofMesh{};

    appendFrustumCone(stoneMesh, 0.0f, 0.95f, 1.15f, 1.08f, 12u);
    appendBox(woodMesh, {-0.98f, 1.45f, 0.0f}, {0.10f, 1.00f, 0.10f}, {1.0f, 2.0f});
    appendBox(woodMesh, { 0.98f, 1.45f, 0.0f}, {0.10f, 1.00f, 0.10f}, {1.0f, 2.0f});
    appendBox(woodMesh, { 0.0f,  2.15f, 0.0f}, {1.05f, 0.08f, 0.08f}, {2.0f, 1.0f});
    appendGableRoof(roofMesh, 1.35f, 2.35f, 3.15f, 1.15f, 0.12f, {2.0f, 1.5f});

    addPrimitive(model, std::move(stoneMesh), 0);
    addPrimitive(model, std::move(woodMesh),  1);
    addPrimitive(model, std::move(roofMesh),  2);
    finalizeModelSingleNode(model, "nordic_well");
    return model;
}

// Tower of the west windmill (v0.5.3). kenney/windmill.glb is only the wheel
// of sails, centred on its hub: placed on the ground it was half buried, with
// nothing to hang from. The axle points along +X, 5.2 m up and 3.0 m from the
// tower's axis: the scene mounts the sails there.
[[nodiscard]] GltfModelData buildNordicMillTowerGlb() {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture("mill_stone", {0.40f, 0.39f, 0.37f}, {0.56f, 0.54f, 0.50f}, 121u));
    model.images.push_back(makeTimberPlankTexture("mill_wood", {0.26f, 0.17f, 0.10f}, {0.38f, 0.26f, 0.16f}, 122u));
    model.images.push_back(makeShingleRoofTexture("mill_roof"));

    for (i32 i = 0; i < 3; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("mill_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = 0.80f;
        model.materials.push_back(mat);
    }

    MeshData stoneMesh{};
    MeshData woodMesh{};
    MeshData roofMesh{};

    appendFrustumCone(stoneMesh, 0.0f, 6.2f, 2.30f, 1.55f, 16u);
    appendFrustumCone(roofMesh, 6.2f, 8.1f, 1.85f, 0.04f, 16u);
    appendBox(woodMesh, {2.2f, 5.2f, 0.0f}, {0.80f, 0.16f, 0.16f}, {2.0f, 1.0f});    // axle
    appendBox(woodMesh, {0.0f, 1.05f, -2.12f}, {0.60f, 1.05f, 0.12f}, {1.0f, 2.0f}); // door, south side

    addPrimitive(model, std::move(stoneMesh), 0);
    addPrimitive(model, std::move(woodMesh),  1);
    addPrimitive(model, std::move(roofMesh),  2);
    finalizeModelSingleNode(model, "nordic_mill_tower");
    return model;
}

[[nodiscard]] GltfModelData buildNordicPineGlb(bool tall) {
    GltfModelData model{};
    model.images.push_back(makeTimberPlankTexture("pine_bark", {0.22f, 0.14f, 0.09f}, {0.34f, 0.22f, 0.14f}, 201u));
    model.images.push_back(makeFoliageOrGroundTexture("pine_needles", {0.09f, 0.22f, 0.11f}, {0.19f, 0.38f, 0.18f}, 202u));

    for (i32 i = 0; i < 2; ++i) {
        GltfMaterialData mat{};
        mat.name                = std::format("pine_mat_{}", i);
        mat.baseColorImageIndex = i;
        mat.roughnessFactor     = 0.88f;
        model.materials.push_back(mat);
    }

    MeshData trunkMesh{};
    MeshData foliageMesh{};

    const f32 totalH = tall ? 10.2f : 7.0f;
    const f32 rTrunk = tall ? 0.34f : 0.25f;
    appendFrustumCone(trunkMesh, 0.0f, totalH * 0.45f, rTrunk, rTrunk * 0.45f, 8u);

    const int tiers = tall ? 6 : 5;
    for (int t = 0; t < tiers; ++t) {
        const f32 frac  = static_cast<f32>(t) / static_cast<f32>(tiers);
        const f32 y0    = totalH * (0.20f + frac * 0.62f);
        const f32 y1    = y0 + totalH * (0.28f * (1.0f - frac * 0.45f));
        const f32 rBase = (tall ? 2.45f : 1.85f) * (1.0f - frac * 0.68f);
        const f32 rTop  = (t + 1 == tiers) ? 0.04f : rBase * 0.22f;
        appendFrustumCone(foliageMesh, y0, y1, rBase, rTop, 10u);
    }

    addPrimitive(model, std::move(trunkMesh),   0);
    addPrimitive(model, std::move(foliageMesh), 1);
    finalizeModelSingleNode(model, tall ? "nordic_pine_tall" : "nordic_pine_medium");
    return model;
}

[[nodiscard]] GltfModelData buildNordicBoulderGlb() {
    GltfModelData model{};
    model.images.push_back(makeFoliageOrGroundTexture("boulder_granite", {0.32f, 0.33f, 0.35f}, {0.50f, 0.51f, 0.47f}, 301u));

    GltfMaterialData mat{};
    mat.name                = "boulder_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = 0.86f;
    model.materials.push_back(mat);

    MeshData sphere = Primitives::buildSphereData(1.0f, 14, 10);
    for (Vertex& v : sphere.vertices) {
        const f32 n1 = std::sin(v.position.x * 3.1f + v.position.z * 2.4f) * 0.14f;
        const f32 n2 = std::cos(v.position.y * 3.7f - v.position.x * 1.9f) * 0.11f;
        const f32 scale = 1.0f + n1 + n2;
        v.position.x *= 1.15f * scale;
        v.position.y *= 0.80f * scale;
        v.position.z *= 0.95f * scale;
    }
    // Recompute normals after deformation
    for (Vertex& v : sphere.vertices) {
        v.normal = Vec3::zero();
    }
    for (usize i = 0; i + 2 < sphere.indices.size(); i += 3) {
        const u32 i0 = sphere.indices[i], i1 = sphere.indices[i + 1], i2 = sphere.indices[i + 2];
        const Vec3 fn = Vec3::cross(sphere.vertices[i1].position - sphere.vertices[i0].position,
                                    sphere.vertices[i2].position - sphere.vertices[i0].position);
        sphere.vertices[i0].normal += fn;
        sphere.vertices[i1].normal += fn;
        sphere.vertices[i2].normal += fn;
    }
    for (Vertex& v : sphere.vertices) {
        v.normal = v.normal.normalized();
    }

    addPrimitive(model, std::move(sphere), 0);
    finalizeModelSingleNode(model, "nordic_boulder");
    return model;
}

// v0.6.2: plain blocks for the Elements yard. A cube of side `size` standing
// on its origin. What it is made of is not the model's business: the scene
// gives the object its material, and the same shape could be anything.
[[nodiscard]] GltfModelData buildNordicBlockGlb(const char* name, const Vec3& colorA, const Vec3& colorB, u32 seed, f32 size,
                                                f32 roughness, f32 specular) {
    GltfModelData model{};
    model.images.push_back(makeFoliageOrGroundTexture(std::string(name) + "_tex", colorA, colorB, seed));

    GltfMaterialData mat{};
    mat.name                = std::string(name) + "_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = roughness;
    mat.specularStrength    = specular;
    model.materials.push_back(mat);

    MeshData mesh{};
    const f32 half = 0.5f * size;
    appendBox(mesh, {0.0f, half, 0.0f}, {half, half, half}, {1.0f, 1.0f});
    addPrimitive(model, std::move(mesh), 0);
    finalizeModelSingleNode(model, name);
    return model;
}

// v0.6.4: what an item looks like lying in the world. Plain coloured boxes,
// a few per item, lying on their origin: enough to tell a sword from a
// potion from across a yard, and nothing more. These are stand-ins for the
// representation AGI Forge will author; the item's definition only names a
// visual, and which model that is belongs to sandbox/src/arcana/InventoryContent.cpp
// and to the archetypes of the .scene.
struct ItemColor {
    Vec3 color;
    f32  roughness;
    f32  specular;
};
struct ItemBox {
    Vec3 center;
    Vec3 half;
    u32  material;
};

[[nodiscard]] GltfModelData buildItemGlb(const char* name, std::initializer_list<ItemColor> colors, std::initializer_list<ItemBox> boxes) {
    GltfModelData model{};
    std::vector<MeshData> meshes(colors.size());
    for (const ItemColor& c : colors) {
        GltfMaterialData mat{};
        mat.name             = std::format("{}_mat_{}", name, model.materials.size());
        mat.baseColor        = {c.color.x, c.color.y, c.color.z, 1.0f};
        mat.roughnessFactor  = c.roughness;
        mat.specularStrength = c.specular;
        model.materials.push_back(mat);
    }
    for (const ItemBox& b : boxes) {
        appendBox(meshes[b.material], b.center, b.half);
    }
    for (usize i = 0; i < meshes.size(); ++i) {
        addPrimitive(model, std::move(meshes[i]), static_cast<i32>(i));
    }
    finalizeModelSingleNode(model, name);
    return model;
}

constexpr ItemColor kSteel{{0.66f, 0.68f, 0.72f}, 0.30f, 0.65f};
constexpr ItemColor kIron{{0.33f, 0.34f, 0.37f}, 0.45f, 0.45f};
constexpr ItemColor kDarkIron{{0.17f, 0.18f, 0.20f}, 0.55f, 0.35f};
constexpr ItemColor kLeather{{0.38f, 0.25f, 0.14f}, 0.85f, 0.08f};
constexpr ItemColor kDarkLeather{{0.20f, 0.13f, 0.08f}, 0.85f, 0.08f};
constexpr ItemColor kWood{{0.42f, 0.29f, 0.17f}, 0.80f, 0.10f};

// v0.6.5: a person of the social yard. Boxes again: legs, body, arms, a head
// with a nose that says where it looks (+z), a belt. A representation for
// trying witnesses and reputation, not a character's appearance: only the
// colours tell one role from another across the yard. Feet on the origin.
[[nodiscard]] GltfModelData buildPersonGlb(const char* name, const ItemColor& tunic, const ItemColor& trousers, const ItemColor& accent) {
    constexpr ItemColor skin{{0.78f, 0.62f, 0.50f}, 0.75f, 0.10f};
    return buildItemGlb(name, {tunic, trousers, skin, accent},
                        {{{-0.11f, 0.43f, 0.0f}, {0.09f, 0.43f, 0.10f}, 1},
                         {{0.11f, 0.43f, 0.0f}, {0.09f, 0.43f, 0.10f}, 1},
                         {{0.0f, 1.20f, 0.0f}, {0.24f, 0.36f, 0.14f}, 0},
                         {{0.0f, 0.88f, 0.0f}, {0.25f, 0.04f, 0.15f}, 3},
                         {{-0.33f, 1.18f, 0.0f}, {0.07f, 0.32f, 0.08f}, 0},
                         {{0.33f, 1.18f, 0.0f}, {0.07f, 0.32f, 0.08f}, 0},
                         {{0.0f, 1.70f, 0.0f}, {0.12f, 0.13f, 0.12f}, 2},
                         {{0.0f, 1.86f, -0.02f}, {0.13f, 0.04f, 0.13f}, 3},
                         {{0.0f, 1.68f, 0.15f}, {0.04f, 0.05f, 0.04f}, 3},  // the nose: where it looks
                         {{-0.06f, 1.74f, 0.125f}, {0.025f, 0.015f, 0.01f}, 3},
                         {{0.06f, 1.74f, 0.125f}, {0.025f, 0.015f, 0.01f}, 3}});
}

[[nodiscard]] GltfModelData buildItemSwordGlb(const char* name, const ItemColor& blade, const ItemColor& guard, const ItemColor& grip) {
    return buildItemGlb(name, {blade, guard, grip},
                        {{{0.0f, 0.035f, 0.17f}, {0.035f, 0.012f, 0.36f}, 0},
                         {{0.0f, 0.035f, -0.21f}, {0.135f, 0.022f, 0.025f}, 1},
                         {{0.0f, 0.035f, -0.33f}, {0.022f, 0.022f, 0.095f}, 2},
                         {{0.0f, 0.035f, -0.455f}, {0.035f, 0.035f, 0.03f}, 1}});
}

[[nodiscard]] GltfModelData buildItemHelmGlb(const char* name, const ItemColor& dome, const ItemColor& trim, bool nose) {
    if (nose) {
        return buildItemGlb(name, {dome, trim},
                            {{{0.0f, 0.10f, 0.0f}, {0.13f, 0.10f, 0.15f}, 0},
                             {{0.0f, 0.02f, 0.0f}, {0.145f, 0.02f, 0.165f}, 1},
                             {{0.0f, 0.07f, 0.16f}, {0.018f, 0.07f, 0.012f}, 1}});
    }
    return buildItemGlb(name, {dome, trim}, {{{0.0f, 0.10f, 0.0f}, {0.13f, 0.10f, 0.15f}, 0}, {{0.0f, 0.02f, 0.0f}, {0.145f, 0.02f, 0.165f}, 1}});
}

[[nodiscard]] GltfModelData buildItemTorsoGlb(const char* name, const ItemColor& body, const ItemColor& trim) {
    return buildItemGlb(name, {body, trim},
                        {{{0.0f, 0.10f, 0.0f}, {0.21f, 0.10f, 0.26f}, 0},
                         {{-0.20f, 0.17f, 0.19f}, {0.07f, 0.035f, 0.07f}, 1},
                         {{0.20f, 0.17f, 0.19f}, {0.07f, 0.035f, 0.07f}, 1},
                         {{0.0f, 0.10f, -0.20f}, {0.215f, 0.105f, 0.03f}, 1}});
}

[[nodiscard]] GltfModelData buildItemPotionGlb(const char* name, const Vec3& liquid) {
    return buildItemGlb(name, {ItemColor{liquid, 0.12f, 0.80f}, kWood},
                        {{{0.0f, 0.07f, 0.0f}, {0.055f, 0.07f, 0.055f}, 0},
                         {{0.0f, 0.165f, 0.0f}, {0.022f, 0.025f, 0.022f}, 0},
                         {{0.0f, 0.20f, 0.0f}, {0.027f, 0.012f, 0.027f}, 1}});
}

[[nodiscard]] GltfModelData buildNordicRunestonePillarGlb() {
    GltfModelData model{};
    model.images.push_back(makeRunestoneTexture("runestone_tex"));

    GltfMaterialData mat{};
    mat.name                = "runestone_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = 0.55f;
    model.materials.push_back(mat);

    MeshData mesh{};
    // Stepped stone plinth + tapered monolith obelisk
    appendBox(mesh, {0.0f, 0.20f, 0.0f}, {0.75f, 0.20f, 0.55f}, {1.0f, 1.0f});
    appendBox(mesh, {0.0f, 1.90f, 0.0f}, {0.48f, 1.50f, 0.26f}, {1.0f, 1.0f});
    appendFrustumCone(mesh, 3.40f, 4.10f, 0.48f, 0.05f, 4u);

    addPrimitive(model, std::move(mesh), 0);
    finalizeModelSingleNode(model, "nordic_runestone_pillar");
    return model;
}

[[nodiscard]] GltfModelData buildNordicRunestoneAltarGlb() {
    GltfModelData model{};
    model.images.push_back(makeRunestoneTexture("altar_tex"));

    GltfMaterialData mat{};
    mat.name                = "altar_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = 0.50f;
    model.materials.push_back(mat);

    MeshData mesh{};
    // Circular dais steps + carved altar table block
    appendFrustumCone(mesh, 0.0f,  0.22f, 3.20f, 3.05f, 16u);
    appendFrustumCone(mesh, 0.22f, 0.44f, 2.30f, 2.15f, 16u);
    appendBox(mesh, {0.0f, 0.92f, 0.0f}, {1.15f, 0.48f, 0.72f}, {1.0f, 1.0f});
    appendBox(mesh, {0.0f, 1.44f, 0.0f}, {1.30f, 0.10f, 0.85f}, {1.0f, 1.0f});

    addPrimitive(model, std::move(mesh), 0);
    finalizeModelSingleNode(model, "nordic_runestone_altar");
    return model;
}

[[nodiscard]] GltfModelData buildNordicPlazaOrRoadGlb(bool isPlaza) {
    GltfModelData model{};
    model.images.push_back(makeStoneWallTexture(
        isPlaza ? "plaza_cobble" : "road_cobble",
        isPlaza ? Vec3{0.35f, 0.34f, 0.33f} : Vec3{0.34f, 0.28f, 0.22f},
        isPlaza ? Vec3{0.49f, 0.47f, 0.44f} : Vec3{0.46f, 0.40f, 0.32f},
        isPlaza ? 401u : 402u));

    GltfMaterialData mat{};
    mat.name                = isPlaza ? "plaza_mat" : "road_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = 0.88f;
    model.materials.push_back(mat);

    MeshData mesh{};
    if (isPlaza) {
        appendBox(mesh, {0.0f, 0.02f, 0.0f}, {11.0f, 0.02f, 11.0f}, {11.0f, 11.0f});
    } else {
        appendBox(mesh, {0.0f, 0.02f, 0.0f}, {2.6f, 0.02f, 6.0f}, {2.5f, 6.0f});
    }

    addPrimitive(model, std::move(mesh), 0);
    finalizeModelSingleNode(model, isPlaza ? "nordic_plaza" : "nordic_road_segment");
    return model;
}

// The ground inside the boundary walls is the highest of these: the valley
// floor and the three ramps with their plateaus. The `terrain_` colliders of
// the scene are these same four solids.
using TerrainTerms = std::array<f32, 4>;
[[nodiscard]] TerrainTerms villageTerrainTerms(f32 x, f32 z) noexcept {
    return {
        0.0f,
        2.0f * math::clamp((z - 16.0f) / 14.0f, 0.0f, 1.0f),  // north: z = 16 .. 30 up to 2.0 m
        2.4f * math::clamp((x - 20.0f) / 14.0f, 0.0f, 1.0f),  // east:  x = 20 .. 34 up to 2.4 m
        2.0f * math::clamp((-20.0f - x) / 12.0f, 0.0f, 1.0f)  // west:  x = -20 .. -32 up to 2.0 m
    };
}
// First row of terrain vertices behind the walls: where the hills may start.
constexpr f32 kTerrainHillStart = kVillageBoundary + 1.0f;
[[nodiscard]] GltfModelData buildNordicTerrainGlb() {
    GltfModelData model{};
    model.images.push_back(makeFoliageOrGroundTexture("valley_grass", {0.22f, 0.30f, 0.16f}, {0.34f, 0.41f, 0.23f}, 501u));

    GltfMaterialData mat{};
    mat.name                = "valley_terrain_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = 0.92f;
    model.materials.push_back(mat);

    constexpr u32 kDivs  = 90;
    constexpr u32 kVerts = kDivs + 1u;
    constexpr f32 kSize  = 180.0f;
    constexpr f32 kHalf  = kSize * 0.5f;
    constexpr f32 kUvTile = 36.0f;

    // One vertex per (x, z), so neighbouring triangles share it and the
    // normals below come out smooth.
    MeshData mesh{};
    mesh.vertices.reserve(static_cast<usize>(kVerts) * kVerts + 512u);
    mesh.indices.reserve(static_cast<usize>(kDivs) * kDivs * 6u + 2048u);
    std::unordered_map<u64, u32> welded;
    welded.reserve(static_cast<usize>(kVerts) * kVerts + 512u);
    auto vertexAt = [&mesh, &welded](f32 x, f32 z) -> u32 {
        const u64 key = (static_cast<u64>(static_cast<u32>(std::lround(x * 1024.0f))) << 32u) |
                        static_cast<u64>(static_cast<u32>(std::lround(z * 1024.0f)));
        if (const auto it = welded.find(key); it != welded.end()) {
            return it->second;
        }
        const f32 y = sampleVillageTerrainHeight(x, z);

        // Tint dirt paths, grassy terraces, and rocky higher elevations via vertex color
        Vec4 vColor{1.0f, 1.0f, 1.0f, 1.0f};
        if (std::fabs(x) < 3.4f && z >= -52.0f && z <= 32.0f) {
            vColor = {0.82f, 0.72f, 0.60f, 1.0f}; // Main south-north road earth tint
        } else if (std::fabs(z) < 3.2f && x >= -34.0f && x <= 38.0f) {
            vColor = {0.82f, 0.72f, 0.60f, 1.0f}; // West-east crossroad earth tint
        } else if (y > 2.1f) {
            const f32 rockBlend = math::clamp((y - 2.1f) / 3.5f, 0.0f, 1.0f);
            vColor = {
                1.0f - 0.12f * rockBlend,
                1.0f - 0.08f * rockBlend,
                1.0f + 0.05f * rockBlend,
                1.0f
            };
        }

        Vertex v{};
        v.position = {x, y, z};
        v.uv       = {(x + kHalf) / kSize * kUvTile, (1.0f - (z + kHalf) / kSize) * kUvTile};
        v.color    = vColor;
        const u32 index = static_cast<u32>(mesh.vertices.size());
        mesh.vertices.push_back(v);
        welded.emplace(key, index);
        return index;
    };

    // Inside the boundary the ground is the highest of four planes per cell
    // (the ramps start and end on cell borders). Two triangles per cell cut
    // the corner wherever two ramps cross inside it, by up to 14 cm against
    // the box colliders, which follow the crease exactly (v0.5.3). So each
    // cell is drawn as the regions where each plane is the highest one: flat
    // cells stay one quad, cells with a crease are split along it.
    struct Point {
        f32 x, z;
    };
    for (u32 iz = 0; iz < kDivs; ++iz) {
        for (u32 ix = 0; ix < kDivs; ++ix) {
            const f32 x0 = -kHalf + static_cast<f32>(ix) * (kSize / static_cast<f32>(kDivs));
            const f32 z0 = -kHalf + static_cast<f32>(iz) * (kSize / static_cast<f32>(kDivs));
            const f32 x1 = -kHalf + static_cast<f32>(ix + 1u) * (kSize / static_cast<f32>(kDivs));
            const f32 z1 = -kHalf + static_cast<f32>(iz + 1u) * (kSize / static_cast<f32>(kDivs));
            const std::array<Point, 4> corners{{{x0, z0}, {x0, z1}, {x1, z1}, {x1, z0}}};

            if (std::max({std::fabs(x0), std::fabs(x1), std::fabs(z0), std::fabs(z1)}) > kTerrainHillStart) {
                // Hills behind the walls: not planes, nobody walks there.
                const u32 i0 = vertexAt(x0, z0), i1 = vertexAt(x0, z1), i2 = vertexAt(x1, z1), i3 = vertexAt(x1, z0);
                mesh.indices.insert(mesh.indices.end(), {i0, i1, i2, i0, i2, i3});
                continue;
            }

            // Each term as a plane over this cell: value at (x0, z0) and slopes.
            const TerrainTerms at00 = villageTerrainTerms(x0, z0);
            const TerrainTerms at10 = villageTerrainTerms(x1, z0);
            const TerrainTerms at01 = villageTerrainTerms(x0, z1);
            auto plane = [&](usize k, const Point& p) {
                return at00[k] + (at10[k] - at00[k]) * (p.x - x0) / (x1 - x0) + (at01[k] - at00[k]) * (p.z - z0) / (z1 - z0);
            };
            constexpr f32 kEps = 1.0e-5f;
            for (usize k = 0; k < at00.size(); ++k) {
                std::vector<Point> region(corners.begin(), corners.end());
                for (usize j = 0; j < at00.size() && region.size() >= 3u; ++j) {
                    if (j == k) {
                        continue;
                    }
                    // Keep the part of the region where plane k is not below plane j.
                    std::vector<f32> lead(region.size());
                    bool same = true;
                    for (usize i = 0; i < region.size(); ++i) {
                        lead[i] = plane(k, region[i]) - plane(j, region[i]);
                        same   &= std::fabs(lead[i]) <= kEps;
                    }
                    if (same) {
                        if (j < k) {
                            region.clear(); // equal planes: the first one draws the region
                        }
                        continue;
                    }
                    std::vector<Point> kept;
                    for (usize i = 0; i < region.size(); ++i) {
                        const usize n = (i + 1u) % region.size();
                        if (lead[i] >= -kEps) {
                            kept.push_back(region[i]);
                        }
                        if ((lead[i] > kEps && lead[n] < -kEps) || (lead[i] < -kEps && lead[n] > kEps)) {
                            const f32 t = lead[i] / (lead[i] - lead[n]);
                            kept.push_back({region[i].x + (region[n].x - region[i].x) * t,
                                            region[i].z + (region[n].z - region[i].z) * t});
                        }
                    }
                    region = std::move(kept);
                }
                for (usize i = 1; i + 1u < region.size(); ++i) {
                    const Point& a = region[0];
                    const Point& b = region[i];
                    const Point& c = region[i + 1u];
                    if (std::fabs((b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)) < 1.0e-6f) {
                        continue; // a crease through a corner leaves a sliver of no area
                    }
                    const u32 ia = vertexAt(a.x, a.z), ib = vertexAt(b.x, b.z), ic = vertexAt(c.x, c.z);
                    if (ia != ib && ib != ic && ia != ic) {
                        mesh.indices.insert(mesh.indices.end(), {ia, ib, ic});
                    }
                }
            }
        }
    }
    // Smooth vertex normals
    for (Vertex& v : mesh.vertices) {
        v.normal = Vec3::zero();
    }
    for (usize i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const u32 i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
        const Vec3 fn = Vec3::cross(mesh.vertices[i1].position - mesh.vertices[i0].position,
                                    mesh.vertices[i2].position - mesh.vertices[i0].position);
        mesh.vertices[i0].normal += fn;
        mesh.vertices[i1].normal += fn;
        mesh.vertices[i2].normal += fn;
    }
    for (Vertex& v : mesh.vertices) {
        v.normal = (v.normal.lengthSquared() > 1.0e-10f) ? v.normal.normalized() : Vec3::up();
    }

    addPrimitive(model, std::move(mesh), 0);
    finalizeModelSingleNode(model, "nordic_terrain");
    return model;
}

[[nodiscard]] GltfModelData buildNordicMountainsGlb() {
    GltfModelData model{};
    model.images.push_back(makeFoliageOrGroundTexture("mountain_rock", {0.28f, 0.30f, 0.34f}, {0.46f, 0.48f, 0.52f}, 601u));

    GltfMaterialData mat{};
    mat.name                = "mountain_mat";
    mat.baseColorImageIndex = 0;
    mat.roughnessFactor     = 0.90f;
    model.materials.push_back(mat);

    constexpr u32 kAngSlices = 72;
    constexpr u32 kRadRings  = 10;
    constexpr f32 kRMin      = 90.0f;
    constexpr f32 kRMax      = 255.0f;

    MeshData mesh{};
    const u32 stride = kAngSlices + 1u;
    mesh.vertices.resize(static_cast<usize>(kRadRings + 1u) * stride);

    for (u32 r = 0; r <= kRadRings; ++r) {
        const f32 tr     = static_cast<f32>(r) / static_cast<f32>(kRadRings);
        const f32 radius = kRMin + tr * (kRMax - kRMin);
        // Arch the mountain profile: rises from foothills at 90 m to high peaks around 185 m, then descends
        const f32 envelope = std::sin(tr * math::kPi);
        for (u32 a = 0; a <= kAngSlices; ++a) {
            const f32 ta    = static_cast<f32>(a) / static_cast<f32>(kAngSlices);
            const f32 theta = ta * math::kTwoPi;
            const f32 x     = std::sin(theta) * radius;
            const f32 z     = std::cos(theta) * radius;

            const f32 ridge1 = 0.55f + 0.45f * std::sin(theta * 5.0f + 0.7f);
            const f32 ridge2 = 0.50f + 0.50f * std::cos(theta * 11.0f - 1.3f + tr * 3.2f);
            const f32 ridge3 = 0.50f + 0.50f * std::sin(theta * 19.0f + tr * 6.0f);
            const f32 peakH  = (24.0f + 34.0f * ridge1 + 16.0f * ridge2 + 7.0f * ridge3) * (envelope * envelope);
            const f32 y      = -1.5f + peakH;

            // Snow caps above y = 26 m
            const f32 snow = math::clamp((y - 24.0f) / 16.0f, 0.0f, 1.0f);
            const Vec4 color{
                0.78f + 0.22f * snow,
                0.80f + 0.20f * snow,
                0.84f + 0.16f * snow,
                1.0f
            };

            Vertex& v  = mesh.vertices[static_cast<usize>(r) * stride + a];
            v.position = {x, y, z};
            v.uv       = {ta * 24.0f, tr * 8.0f};
            v.color    = color;
        }
    }

    for (u32 r = 0; r < kRadRings; ++r) {
        for (u32 a = 0; a < kAngSlices; ++a) {
            const u32 i0 = r * stride + a;
            const u32 i1 = (r + 1u) * stride + a;
            const u32 i2 = (r + 1u) * stride + a + 1u;
            const u32 i3 = r * stride + a + 1u;
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }

    for (Vertex& v : mesh.vertices) {
        v.normal = Vec3::zero();
    }
    for (usize i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const u32 i0 = mesh.indices[i], i1 = mesh.indices[i + 1], i2 = mesh.indices[i + 2];
        const Vec3 fn = Vec3::cross(mesh.vertices[i1].position - mesh.vertices[i0].position,
                                    mesh.vertices[i2].position - mesh.vertices[i0].position);
        mesh.vertices[i0].normal += fn;
        mesh.vertices[i1].normal += fn;
        mesh.vertices[i2].normal += fn;
    }
    for (Vertex& v : mesh.vertices) {
        v.normal = (v.normal.lengthSquared() > 1.0e-10f) ? v.normal.normalized() : Vec3::up();
    }

    addPrimitive(model, std::move(mesh), 0);
    finalizeModelSingleNode(model, "nordic_mountains");
    return model;
}

} // namespace

f32 sampleVillageTerrainHeight(f32 x, f32 z) noexcept {
    // Inside the boundary walls the ground is exactly the highest term, which
    // is what the box colliders of the scene are (v0.5.3): do not add a term
    // without its collider.
    const TerrainTerms terms = villageTerrainTerms(x, z);
    f32 h = *std::max_element(terms.begin(), terms.end());

    // Hills only behind the boundary walls, where nobody walks. They used to
    // start at 66 m and lifted the drawn ground up to 0.7 m above the flat
    // colliders along the walls.
    const f32 r = std::max(std::fabs(x), std::fabs(z));
    if (r > kTerrainHillStart) {
        const f32 edge = math::clamp((r - kTerrainHillStart) / 14.0f, 0.0f, 1.0f);
        const f32 hill = 4.5f * edge * edge * (0.65f + 0.35f * std::sin(x * 0.09f) * std::cos(z * 0.09f));
        h += hill;
    }
    return h;
}
bool ensureVillageAssetsOnDisk(
    const std::filesystem::path& villageAssetsDir,
    std::string* outError) {
    const std::filesystem::path modelsDir = villageAssetsDir / "models";
    std::error_code ec;
    std::filesystem::create_directories(modelsDir, ec);

    struct Entry {
        const char* filename;
        GltfModelData (*builder)();
    };

    const Entry entries[] = {
        {"nordic_longhouse.glb",        []() { return buildNordicLonghouseGlb(); }},
        {"nordic_cottage_a.glb",        []() { return buildNordicCottageGlb(false); }},
        {"nordic_cottage_b.glb",        []() { return buildNordicCottageGlb(true); }},
        {"nordic_blacksmith.glb",       []() { return buildNordicBlacksmithGlb(); }},
        {"nordic_watchtower.glb",       []() { return buildNordicWatchtowerGlb(); }},
        {"nordic_well.glb",             []() { return buildNordicWellGlb(); }},
        {"nordic_mill_tower.glb",       []() { return buildNordicMillTowerGlb(); }},
        {"nordic_pine_tall.glb",        []() { return buildNordicPineGlb(true); }},
        {"nordic_pine_medium.glb",      []() { return buildNordicPineGlb(false); }},
        {"nordic_boulder.glb",          []() { return buildNordicBoulderGlb(); }},
        {"nordic_runestone_pillar.glb", []() { return buildNordicRunestonePillarGlb(); }},
        {"nordic_runestone_altar.glb",  []() { return buildNordicRunestoneAltarGlb(); }},
        {"nordic_plaza.glb",            []() { return buildNordicPlazaOrRoadGlb(true); }},
        {"nordic_road_segment.glb",     []() { return buildNordicPlazaOrRoadGlb(false); }},
        {"nordic_terrain.glb",          []() { return buildNordicTerrainGlb(); }},
        {"nordic_mountains.glb",        []() { return buildNordicMountainsGlb(); }},
        {"nordic_ice_block.glb",        []() { return buildNordicBlockGlb("nordic_ice_block", {0.60f, 0.80f, 0.94f}, {0.88f, 0.96f, 1.00f}, 811u, 0.5f, 0.15f, 0.70f); }},
        {"nordic_iron_block.glb",       []() { return buildNordicBlockGlb("nordic_iron_block", {0.17f, 0.18f, 0.21f}, {0.36f, 0.37f, 0.41f}, 823u, 0.4f, 0.40f, 0.55f); }},
        {"nordic_stone_block.glb",      []() { return buildNordicBlockGlb("nordic_stone_block", {0.40f, 0.40f, 0.38f}, {0.60f, 0.59f, 0.54f}, 829u, 0.5f, 0.90f, 0.08f); }},
        // v0.6.4: items lying in the world
        {"item_sword.glb",     []() { return buildItemSwordGlb("item_sword", kSteel, kDarkIron, kLeather); }},
        {"item_sword_old.glb", []() { return buildItemSwordGlb("item_sword_old", ItemColor{{0.27f, 0.28f, 0.32f}, 0.40f, 0.50f}, ItemColor{{0.55f, 0.42f, 0.20f}, 0.40f, 0.55f}, kDarkLeather); }},
        {"item_axe.glb",       []() { return buildItemGlb("item_axe", {kWood, kIron}, {{{0.0f, 0.03f, 0.0f}, {0.022f, 0.022f, 0.40f}, 0}, {{0.085f, 0.03f, 0.30f}, {0.11f, 0.03f, 0.085f}, 1}}); }},
        {"item_mace.glb",      []() { return buildItemGlb("item_mace", {kWood, kIron}, {{{0.0f, 0.08f, -0.06f}, {0.022f, 0.022f, 0.32f}, 0}, {{0.0f, 0.08f, 0.30f}, {0.08f, 0.08f, 0.08f}, 1}}); }},
        {"item_dagger.glb",    []() { return buildItemGlb("item_dagger", {kSteel, kDarkIron, kLeather}, {{{0.0f, 0.025f, 0.09f}, {0.026f, 0.010f, 0.15f}, 0}, {{0.0f, 0.025f, -0.07f}, {0.07f, 0.025f, 0.018f}, 1}, {{0.0f, 0.025f, -0.145f}, {0.018f, 0.018f, 0.06f}, 2}}); }},
        {"item_helm.glb",      []() { return buildItemHelmGlb("item_helm", kIron, kDarkIron, true); }},
        {"item_cap.glb",       []() { return buildItemHelmGlb("item_cap", kLeather, kDarkLeather, false); }},
        {"item_cuirass.glb",   []() { return buildItemTorsoGlb("item_cuirass", kIron, kDarkLeather); }},
        {"item_jerkin.glb",    []() { return buildItemTorsoGlb("item_jerkin", kLeather, kDarkLeather); }},
        {"item_cloak.glb",     []() { return buildItemGlb("item_cloak", {ItemColor{{0.20f, 0.26f, 0.40f}, 0.90f, 0.05f}, ItemColor{{0.75f, 0.72f, 0.66f}, 0.90f, 0.05f}, ItemColor{{0.45f, 0.75f, 0.95f}, 0.30f, 0.60f}}, {{{0.0f, 0.03f, 0.0f}, {0.27f, 0.03f, 0.36f}, 0}, {{0.0f, 0.07f, 0.33f}, {0.12f, 0.03f, 0.04f}, 1}, {{0.0f, 0.064f, -0.30f}, {0.25f, 0.004f, 0.03f}, 2}}); }},
        {"item_gauntlets.glb", []() { return buildItemGlb("item_gauntlets", {kIron, kDarkLeather}, {{{-0.085f, 0.058f, 0.02f}, {0.06f, 0.05f, 0.11f}, 0}, {{0.085f, 0.058f, 0.02f}, {0.06f, 0.05f, 0.11f}, 0}, {{-0.085f, 0.058f, -0.10f}, {0.068f, 0.058f, 0.03f}, 1}, {{0.085f, 0.058f, -0.10f}, {0.068f, 0.058f, 0.03f}, 1}}); }},
        {"item_boots.glb",     []() { return buildItemGlb("item_boots", {kLeather, kDarkLeather}, {{{-0.08f, 0.14f, -0.05f}, {0.05f, 0.12f, 0.055f}, 0}, {{0.08f, 0.14f, -0.05f}, {0.05f, 0.12f, 0.055f}, 0}, {{-0.08f, 0.04f, 0.025f}, {0.052f, 0.04f, 0.13f}, 1}, {{0.08f, 0.04f, 0.025f}, {0.052f, 0.04f, 0.13f}, 1}}); }},
        {"item_potion_red.glb",   []() { return buildItemPotionGlb("item_potion_red", {0.72f, 0.10f, 0.10f}); }},
        {"item_potion_blue.glb",  []() { return buildItemPotionGlb("item_potion_blue", {0.14f, 0.32f, 0.80f}); }},
        {"item_potion_green.glb", []() { return buildItemPotionGlb("item_potion_green", {0.20f, 0.62f, 0.25f}); }},
        {"item_potion_amber.glb", []() { return buildItemPotionGlb("item_potion_amber", {0.86f, 0.56f, 0.12f}); }},
        {"item_bread.glb",     []() { return buildItemGlb("item_bread", {ItemColor{{0.62f, 0.42f, 0.20f}, 0.90f, 0.04f}, ItemColor{{0.45f, 0.28f, 0.12f}, 0.90f, 0.04f}}, {{{0.0f, 0.045f, 0.0f}, {0.085f, 0.045f, 0.15f}, 0}, {{0.0f, 0.094f, 0.0f}, {0.06f, 0.006f, 0.12f}, 1}}); }},
        {"item_ingot.glb",     []() { return buildItemGlb("item_ingot", {kIron, kSteel}, {{{0.0f, 0.035f, 0.0f}, {0.06f, 0.035f, 0.13f}, 0}, {{0.0f, 0.072f, 0.0f}, {0.045f, 0.003f, 0.11f}, 1}}); }},
        {"item_pouch.glb",     []() { return buildItemGlb("item_pouch", {kLeather, ItemColor{{0.80f, 0.64f, 0.22f}, 0.35f, 0.60f}}, {{{0.0f, 0.06f, 0.0f}, {0.07f, 0.06f, 0.07f}, 0}, {{0.0f, 0.138f, 0.0f}, {0.035f, 0.018f, 0.035f}, 0}, {{0.0f, 0.125f, 0.0f}, {0.046f, 0.008f, 0.046f}, 1}}); }},
        // v0.6.5: the persons of the social yard
        {"person_guard.glb",      []() { return buildPersonGlb("person_guard", ItemColor{{0.20f, 0.30f, 0.52f}, 0.80f, 0.10f}, kDarkLeather, kIron); }},
        {"person_villager.glb",   []() { return buildPersonGlb("person_villager", ItemColor{{0.28f, 0.44f, 0.26f}, 0.90f, 0.05f}, kLeather, kDarkLeather); }},
        {"person_villager_b.glb", []() { return buildPersonGlb("person_villager_b", ItemColor{{0.70f, 0.55f, 0.24f}, 0.90f, 0.05f}, kDarkLeather, kLeather); }},
        {"person_outlaw.glb",     []() { return buildPersonGlb("person_outlaw", ItemColor{{0.36f, 0.10f, 0.10f}, 0.90f, 0.05f}, kDarkIron, ItemColor{{0.06f, 0.06f, 0.07f}, 0.90f, 0.05f}); }},
        {"person_smith.glb",      []() { return buildPersonGlb("person_smith", kLeather, kDarkIron, kIron); }},
        {"item_anvil.glb",     []() { return buildItemGlb("item_anvil", {kDarkIron, kIron}, {{{0.0f, 0.05f, 0.0f}, {0.20f, 0.05f, 0.12f}, 0}, {{0.0f, 0.17f, 0.0f}, {0.10f, 0.07f, 0.07f}, 0}, {{0.0f, 0.29f, 0.0f}, {0.24f, 0.05f, 0.10f}, 1}, {{0.30f, 0.30f, 0.0f}, {0.08f, 0.03f, 0.05f}, 1}}); }},
    };

    for (const Entry& entry : entries) {
        const std::filesystem::path filePath = modelsDir / entry.filename;
        if (!std::filesystem::exists(filePath)) {
            const GltfModelData modelData = entry.builder();
            if (!writeGlbFile(filePath, modelData, outError)) {
                return false;
            }
        }
    }

    // The scene is data, kept in the repository next to the models it places.
    // Until v0.5.2 a second copy lived in this file and was written out when
    // the scene was missing; it had drifted from the real one once already.
    const std::filesystem::path scenePath = villageAssetsDir / "nordic_village.scene";
    if (!std::filesystem::exists(scenePath)) {
        if (outError != nullptr) {
            *outError = std::format("Scene file '{}' is missing (it is part of the repository).", scenePath.string());
        }
        return false;
    }

    return true;
}

} // namespace agi::village
