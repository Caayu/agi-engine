#include "VillageAssetBuilder.hpp"
#include "agi/core/Log.hpp"
#include "agi/math/Math.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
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

    MeshData mesh{};
    mesh.vertices.resize(static_cast<usize>(kVerts) * kVerts);
    mesh.indices.reserve(static_cast<usize>(kDivs) * kDivs * 6u);

    for (u32 iz = 0; iz < kVerts; ++iz) {
        const f32 tz = static_cast<f32>(iz) / static_cast<f32>(kDivs);
        const f32 z  = -kHalf + tz * kSize;
        for (u32 ix = 0; ix < kVerts; ++ix) {
            const f32 tx = static_cast<f32>(ix) / static_cast<f32>(kDivs);
            const f32 x  = -kHalf + tx * kSize;
            const f32 y  = sampleVillageTerrainHeight(x, z);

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

            Vertex& v  = mesh.vertices[static_cast<usize>(iz) * kVerts + ix];
            v.position = {x, y, z};
            v.uv       = {tx * kUvTile, (1.0f - tz) * kUvTile};
            v.color    = vColor;
        }
    }

    for (u32 iz = 0; iz < kDivs; ++iz) {
        for (u32 ix = 0; ix < kDivs; ++ix) {
            const u32 i0 = iz * kVerts + ix;
            const u32 i1 = (iz + 1u) * kVerts + ix;
            const u32 i2 = (iz + 1u) * kVerts + ix + 1u;
            const u32 i3 = iz * kVerts + ix + 1u;

            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);

            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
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

[[nodiscard]] std::string buildDefaultVillageSceneText() {
    std::string s;
    s.reserve(16384);
    s += R"SCENE(# ============================================================================
# AGI Engine — Nordic Living Village Scene Manifest (150 x 150 m)
# Editable without recompiling: change transforms, swap glTF/GLB paths, or
# add new objects and reload.
# ============================================================================

# Player spawn: on the south approach road looking north toward the village
# square, central well, and Jarl's Longhouse on the north terrace.
spawn 0.0 0.05 -24.0 0.0 3.0

# High-latitude Nordic sunlight + camera-following soft shadows
sun 0.42 -0.76 0.49 1.00 0.94 0.84 1.35 72.0 95.0

# Warm hearth point light inside the Jarl's Great Longhouse (north terrace)
point_light 0.0 3.45 42.5 1.00 0.64 0.26 3.8 16.0

# Hemisphere sky/ground ambient & Nordic valley atmospheric fog
ambient 0.42 0.56 0.74 0.20 0.19 0.16 0.58
fog     0.58 0.68 0.80 95.0 320.0

# ============================================================================
# 1. Asset Archetypes & Compound Simplified Colliders
# ============================================================================

# Terrain & Distant Mountains (visual meshes; terrain colliders are defined below)
archetype terrain           models/nordic_terrain.glb
archetype_shadow terrain    0

archetype mountains         models/nordic_mountains.glb
archetype_shadow mountains  0

archetype plaza             models/nordic_plaza.glb
archetype_shadow plaza      0

archetype road_segment      models/nordic_road_segment.glb
archetype_shadow road_segment 0

# Jarl's Great Longhouse (14 x 9 x 6.8 m) — Accessible Interior via South Doorway!
archetype longhouse         models/nordic_longhouse.glb
# Floor & porch step
archetype_box longhouse      0.00  0.10  0.00   7.00 0.10 4.50
archetype_box longhouse      0.00  0.10 -4.85   1.60 0.10 0.45
# Back North wall, West wall, East wall
archetype_box longhouse      0.00  2.10  4.30   6.95 1.90 0.25
archetype_box longhouse     -6.80  2.10  0.00   0.25 1.90 4.50
archetype_box longhouse      6.80  2.10  0.00   0.25 1.90 4.50
# Front South wall split around the 2.2 m wide walk-in doorway
archetype_box longhouse     -4.025 2.10 -4.30   2.925 1.90 0.25
archetype_box longhouse      4.025 2.10 -4.30   2.925 1.90 0.25
archetype_box longhouse      0.00  3.40 -4.30   1.15  0.60 0.25
# Four interior roof pillars & central stone hearth curb
archetype_box longhouse     -3.80  2.30 -1.80   0.24 2.10 0.24
archetype_box longhouse      3.80  2.30 -1.80   0.24 2.10 0.24
archetype_box longhouse     -3.80  2.30  1.80   0.24 2.10 0.24
archetype_box longhouse      3.80  2.30  1.80   0.24 2.10 0.24
archetype_box longhouse      0.00  0.30  0.50   1.15 0.18 1.15

# Nordic Timber & Stone Cottages
archetype cottage_a         models/nordic_cottage_a.glb
archetype_box cottage_a      0.00 2.10 0.00     3.85 2.10 2.85
archetype_box cottage_a      4.15 2.80 0.40     0.45 2.80 0.55

archetype cottage_b         models/nordic_cottage_b.glb
archetype_box cottage_b      0.00 2.00 0.00     3.25 2.00 2.65

# Blacksmith Forge (walk-under front shelter canopy, solid stone furnace & back wall)
archetype blacksmith        models/nordic_blacksmith.glb
archetype_box blacksmith     0.00 0.10  0.00    3.50 0.10 2.50
archetype_box blacksmith     0.00 1.75  2.25    3.40 1.55 0.25
archetype_box blacksmith    -1.80 1.50  1.45    1.10 1.40 0.85
archetype_box blacksmith     0.80 0.50 -0.20    0.45 0.40 0.35

# Watchtower & Village Well
archetype watchtower        models/nordic_watchtower.glb
archetype_box watchtower     0.00 1.30 0.00     2.20 1.30 2.20
archetype_box watchtower     0.00 5.50 0.00     2.00 3.00 2.00

archetype well              models/nordic_well.glb
archetype_box well           0.00 0.55 0.00     1.10 0.55 1.10

# Sacred Runestone Circle (prepared for future Arcana magic interactions)
archetype runestone_altar   models/nordic_runestone_altar.glb
archetype_box runestone_altar 0.00 0.11 0.00    2.80 0.11 2.80
archetype_box runestone_altar 0.00 0.33 0.00    2.05 0.11 2.05
archetype_box runestone_altar 0.00 0.99 0.00    1.25 0.55 0.80

archetype runestone_pillar  models/nordic_runestone_pillar.glb
archetype_box runestone_pillar 0.00 1.90 0.00   0.55 1.90 0.40

# Vegetation & Rocks
archetype pine_tall         models/nordic_pine_tall.glb
archetype_box pine_tall      0.00 2.20 0.00     0.38 2.20 0.38

archetype pine_med          models/nordic_pine_medium.glb
archetype_box pine_med       0.00 1.80 0.00     0.30 1.80 0.30

archetype boulder           models/nordic_boulder.glb
archetype_sphere boulder     0.00 0.65 0.00     0.95

# Poly Haven CC0 Photorealistic Props (1k glTF + JPEG Albedo)
archetype barrel            polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf
archetype_box barrel         0.00 0.44 0.00     0.33 0.44 0.33

archetype crate             polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf
archetype_box crate          0.00 0.34 0.00     0.34 0.34 0.34

archetype table             polyhaven/wooden_table_02/wooden_table_02_1k.gltf
archetype_box table          0.00 0.40 0.00     0.85 0.40 0.48

archetype stool             polyhaven/wooden_stool_01/wooden_stool_01_1k.gltf
archetype_box stool          0.00 0.26 0.00     0.22 0.26 0.22

archetype bucket            polyhaven/wooden_bucket_01/wooden_bucket_01_1k.gltf
archetype_box bucket         0.00 0.20 0.00     0.18 0.20 0.18

archetype bowl              polyhaven/wooden_bowl_01/wooden_bowl_01_1k.gltf
archetype_box bowl           0.00 0.08 0.00     0.14 0.08 0.14

archetype fire_pit          polyhaven/stone_fire_pit/stone_fire_pit_1k.gltf
archetype_box fire_pit       0.00 0.32 0.00     0.65 0.32 0.65

# Kenney CC0 Modular Town & Nature Assets (GLB + shared colormap)
archetype cart              kenney/cart.glb
archetype_box cart           0.00 0.55 0.00     0.75 0.55 1.15

archetype fence             kenney/fence.glb
archetype_box fence          0.00 0.45 0.00     0.95 0.45 0.14

archetype fence_gate        kenney/fence-gate.glb
archetype_box fence_gate     0.00 0.50 0.00     0.95 0.50 0.16

archetype stall_red         kenney/stall-red.glb
archetype_box stall_red      0.00 1.10 0.00     1.05 1.10 0.85

archetype stall_green       kenney/stall-green.glb
archetype_box stall_green    0.00 1.10 0.00     1.05 1.10 0.85

archetype bench             kenney/stall-bench.glb
archetype_box bench          0.00 0.28 0.00     0.65 0.28 0.25

archetype lantern           kenney/lantern.glb
archetype_box lantern        0.00 1.10 0.00     0.20 1.10 0.20

archetype banner_red        kenney/banner-red.glb
archetype_box banner_red     0.00 1.20 0.00     0.25 1.20 0.25

archetype windmill          kenney/windmill.glb
archetype_box windmill       0.00 2.50 0.00     1.65 2.50 1.65

archetype chest             kenney/chest.glb
archetype_box chest          0.00 0.28 0.00     0.38 0.28 0.26

archetype rock_large        kenney/rock-large.glb
archetype_sphere rock_large  0.00 0.55 0.00     0.85

archetype rock_wide         kenney/rock-wide.glb
archetype_box rock_wide      0.00 0.45 0.00     1.10 0.45 0.80
)SCENE";

    s += R"SCENE(
# ============================================================================
# 2. Compound Terrain Physics Colliders (150 x 150 m Valley Topography)
# ============================================================================

# Central Valley & South Approach Road Floor (y = 0.0 m)
collider_box terrain_valley_main   static   0.0  -0.50  -24.5   20.0 0.50 40.5   0 0 0 stone
# North Ramp (z = 16 .. 30, rising from y = 0.0 to y = 2.0 m -> 8.128 deg pitch)
collider_box terrain_north_ramp    static   0.0   0.505  23.07  20.0 0.50  7.07  0 -8.128 0 stone
# North Jarl's Terrace Plateau (z = 30 .. 75, top at y = 2.0 m)
collider_box terrain_north_terrace static   0.0   1.00   52.5   24.0 1.00 22.5   0 0 0 stone

# East Sanctuary Ramp (x = 20 .. 34, rising from y = 0.0 to y = 2.4 m -> 9.728 deg roll)
collider_box terrain_east_ramp     static  27.08  0.708   0.0    7.10 0.50 20.0  0 0 9.728 stone
# East Arcane Sanctuary Plateau (x = 34 .. 75, top at y = 2.4 m)
collider_box terrain_east_plateau  static  54.5   1.20    0.0   20.5 1.20 26.0   0 0 0 stone

# West Windmill Ramp (x = -32 .. -20, rising from y = 0.0 to y = 2.0 m -> 9.462 deg roll)
collider_box terrain_west_ramp     static -26.08  0.507   0.0    6.08 0.50 20.0  0 0 -9.462 stone
# West Windmill Plateau (x = -75 .. -32, top at y = 2.0 m)
collider_box terrain_west_plateau  static -53.5   1.00    0.0   21.5 1.00 26.0   0 0 0 stone

# Outer Quadrant Foothills (top at y = 2.0 .. 2.4 m)
collider_box terrain_ne_foothill   static  49.5   1.10   47.5   25.5 1.10 27.5   0 0 0 stone
collider_box terrain_nw_foothill   static -49.5   1.00   47.5   25.5 1.00 27.5   0 0 0 stone
collider_box terrain_se_foothill   static  47.5   1.10  -47.5   27.5 1.10 27.5   0 0 0 stone
collider_box terrain_sw_foothill   static -47.5   1.00  -47.5   27.5 1.00 27.5   0 0 0 stone

# Invisible 150 x 150 m Valley Perimeter Boundary Walls
collider_box boundary_north        static   0.0   6.0    75.5   76.0 8.0  0.5    0 0 0 stone
collider_box boundary_south        static   0.0   6.0   -75.5   76.0 8.0  0.5    0 0 0 stone
collider_box boundary_east         static  75.5   6.0     0.0    0.5 8.0 76.0    0 0 0 stone
collider_box boundary_west         static -75.5   6.0     0.0    0.5 8.0 76.0    0 0 0 stone

# ============================================================================
# 3. Visual Terrain, Mountains, Plaza & Roads
# ============================================================================

object valley_terrain    terrain       decor    0.0 0.0   0.0    0 0 0   1.0 1.0 1.0
object distant_mountains mountains     decor    0.0 0.0   0.0    0 0 0   1.0 1.0 1.0
object central_plaza     plaza         decor    0.0 0.0   0.0    0 0 0   1.0 1.0 1.0
object south_road_1      road_segment  decor    0.0 0.0 -17.0    0 0 0   1.0 1.0 1.0
object south_road_2      road_segment  decor    0.0 0.0 -29.0    0 0 0   1.0 1.0 1.0
object south_road_3      road_segment  decor    0.0 0.0 -41.0    0 0 0   1.0 1.0 1.0
object longhouse_plaza   plaza         decor    0.0 2.0  41.0    0 0 0   0.8 1.0 0.7

# ============================================================================
# 4. Jarl's Great Longhouse & Accessible Interior (North Terrace, y = 2.0 m)
# ============================================================================

object jarl_longhouse        longhouse  static   0.0 2.0 42.0     0 0 0   1.0 1.0 1.0 stone
object longhouse_banner_l    banner_red static  -2.2 2.0 37.3     0 0 0   1.6 1.6 1.6 wood
object longhouse_banner_r    banner_red static   2.2 2.0 37.3     0 0 0   1.6 1.6 1.6 wood
object longhouse_lantern_l   lantern    static  -3.4 2.0 37.1     0 0 0   1.5 1.5 1.5 wood
object longhouse_lantern_r   lantern    static   3.4 2.0 37.1     0 0 0   1.5 1.5 1.5 wood

# Interior Furniture & Props inside the Longhouse (floor at y = 2.21 m)
object lh_hearth_fire        fire_pit   static   0.0 2.42 42.5    0 0 0   1.05 1.05 1.05 stone
object lh_feast_table_west   table      static  -2.9 2.21 42.2   90 0 0   1.25 1.1 1.25 wood
object lh_feast_table_east   table      static   2.9 2.21 42.2   90 0 0   1.25 1.1 1.25 wood
object lh_table_bowl_1       bowl       decor   -2.8 3.07 41.8    0 0 0   1.2 1.2 1.2 wood
object lh_table_bowl_2       bowl       decor   -3.0 3.07 42.7   35 0 0   1.2 1.2 1.2 wood
object lh_table_bowl_3       bowl       decor    2.9 3.07 42.0   15 0 0   1.2 1.2 1.2 wood
object lh_stool_w1           stool      static  -3.8 2.21 41.6    0 0 0   1.1 1.1 1.1 wood
object lh_stool_w2           stool      dynamic -3.8 2.22 42.8   15 0 0   1.1 1.1 1.1 wood
object lh_stool_e1           stool      static   3.8 2.21 41.6    0 0 0   1.1 1.1 1.1 wood
object lh_stool_e2           stool      dynamic  3.8 2.22 42.8  -20 0 0   1.1 1.1 1.1 wood
object lh_jarl_chest         chest      static   0.0 2.21 45.4  180 0 0   0.6 0.6 0.6 wood
object lh_barrel_1           barrel     static  -5.6 2.21 45.2    0 0 0   1.0 1.0 1.0 wood
object lh_barrel_2           barrel     dynamic -4.7 2.22 45.2   20 0 0   1.0 1.0 1.0 wood
object lh_crate_1            crate      dynamic  5.4 2.22 45.1  -15 0 0   1.0 1.0 1.0 wood
object lh_bucket_1           bucket     dynamic  1.5 2.22 43.2    0 0 0   1.1 1.1 1.1 wood

# ============================================================================
# 5. Central Village Square & Market (y = 0.0 m)
# ============================================================================

object village_well          well        static   0.0 0.0  0.0     0 0 0   1.0 1.0 1.0 stone
object well_bucket_1         bucket      dynamic  1.4 0.02 -0.3   20 0 0   1.1 1.1 1.1 wood
object square_fire_pit       fire_pit    static   0.0 0.0 -5.8     0 0 0   1.25 1.25 1.25 stone
object square_bench_west     bench       static  -2.2 0.0 -5.8    90 0 0   1.4 1.4 1.4 wood
object square_bench_east     bench       static   2.2 0.0 -5.8   -90 0 0   1.4 1.4 1.4 wood

object market_stall_west     stall_red   static  -7.5 0.0  4.2    25 0 0   1.65 1.65 1.65 wood
object market_stall_east     stall_green static   7.5 0.0  4.2   -25 0 0   1.65 1.65 1.65 wood
object market_cart           cart        static   8.2 0.0 -6.5  -140 0 0   1.55 1.55 1.55 wood

object square_lantern_nw     lantern     static  -9.5 0.0  9.5     0 0 0   1.6 1.6 1.6 wood
object square_lantern_ne     lantern     static   9.5 0.0  9.5     0 0 0   1.6 1.6 1.6 wood
object square_lantern_sw     lantern     static  -9.5 0.0 -9.5     0 0 0   1.6 1.6 1.6 wood
object square_lantern_se     lantern     static   9.5 0.0 -9.5     0 0 0   1.6 1.6 1.6 wood

# Pushable Dynamic Props & Static Cargo around the Central Square
object sq_dyn_barrel_1       barrel      dynamic -5.2 0.02  2.4    0 0 0   1.0 1.0 1.0 wood
object sq_dyn_barrel_2       barrel      dynamic -4.3 0.02  2.8   35 0 0   1.0 1.0 1.0 wood
object sq_dyn_crate_1        crate       dynamic  5.2 0.02  2.3   15 0 0   1.0 1.0 1.0 wood
object sq_dyn_crate_2        crate       dynamic  6.1 0.02  2.5  -10 0 0   0.9 0.9 0.9 wood
object sq_dyn_crate_3        crate       dynamic  5.6 0.72  2.4    5 0 0   0.85 0.85 0.85 wood
object sq_dyn_stool_1        stool       dynamic -1.8 0.02 -4.0   10 0 0   1.1 1.1 1.1 wood
object sq_static_barrel_1    barrel      static  -9.2 0.0   5.0    0 0 0   1.05 1.05 1.05 wood
object sq_static_crate_1     crate       static   9.2 0.0   5.2   20 0 0   1.05 1.05 1.05 wood
)SCENE";

    s += R"SCENE(
# ============================================================================
# 6. Medieval Nordic Houses, Blacksmith Forge & South Watchtower
# ============================================================================

# Blacksmith Forge on the West side of the square (south of the West Road corridor)
object village_blacksmith    blacksmith  static -15.5 0.0  -7.5    90 0 0   1.0 1.0 1.0 stone
object forge_table           table       static -13.2 0.0 -10.8     0 0 0   1.1 1.1 1.1 wood
object forge_barrel_1        barrel      dynamic -12.2 0.02 -4.8    0 0 0   1.0 1.0 1.0 wood
object forge_crate_1         crate       dynamic -12.0 0.02 -3.8   25 0 0   1.0 1.0 1.0 wood
object forge_bucket          bucket      dynamic -13.5 0.02 -7.2    0 0 0   1.1 1.1 1.1 wood

# Six Nordic Timber & Stone Cottages flanking the square and road (leaving East/West crossroads open)
object house_nw              cottage_a   static -15.5 0.0  11.5   75 0 0   1.0 1.0 1.0 stone
object house_ne              cottage_b   static  15.5 0.0  11.5  -75 0 0   1.0 1.0 1.0 stone
object house_east            cottage_a   static  16.0 0.0  -7.5  -90 0 0   1.0 1.0 1.0 stone
object house_sw              cottage_b   static -14.0 0.0 -16.5   80 0 0   1.0 1.0 1.0 stone
object house_se              cottage_a   static  14.5 0.0 -17.0  -80 0 0   1.0 1.0 1.0 stone
object house_north_west      cottage_b   static -14.5 2.0  34.0   45 0 0   1.0 1.0 1.0 stone
object house_north_east      cottage_a   static  15.0 2.0  34.5  -45 0 0   1.0 1.0 1.0 stone

# Outdoor tables, benches, barrels & crates beside the cottages
object yard_table_east       table       static  12.2 0.0 -11.2    0 0 0   1.1 1.1 1.1 wood
object yard_stool_east_1     stool       dynamic 11.4 0.02 -11.2   0 0 0   1.1 1.1 1.1 wood
object yard_stool_east_2     stool       dynamic 13.0 0.02 -11.2   0 0 0   1.1 1.1 1.1 wood
object yard_barrel_se        barrel      static  11.5 0.0 -14.5    0 0 0   1.0 1.0 1.0 wood
object yard_crate_sw         crate       dynamic -11.0 0.02 -14.0 15 0 0   1.0 1.0 1.0 wood

# South Entrance Watchtower, Cart & Wooden Fences
object south_watchtower      watchtower  static  -8.5 0.0 -31.0    0 0 0   1.0 1.0 1.0 stone
object south_gate_cart       cart        static   5.2 0.0 -27.5   20 0 0   1.6 1.6 1.6 wood
object south_gate_barrel_1   barrel      dynamic  3.6 0.02 -26.5   0 0 0   1.0 1.0 1.0 wood
object south_gate_crate_1    crate       dynamic  3.8 0.02 -28.0  30 0 0   1.0 1.0 1.0 wood

# Timber Fences lining the South Road and Cottage Yards
object fence_s_w1            fence       static  -5.5 0.0 -22.0   90 0 0   1.8 1.6 1.6 wood
object fence_s_w2            fence       static  -5.5 0.0 -25.4   90 0 0   1.8 1.6 1.6 wood
object fence_s_e1            fence       static   5.5 0.0 -22.0   90 0 0   1.8 1.6 1.6 wood
object fence_s_e2            fence       static   5.5 0.0 -25.4   90 0 0   1.8 1.6 1.6 wood
object fence_yard_nw1        fence       static -11.5 0.0   6.0    0 0 0   1.8 1.6 1.6 wood
object fence_yard_nw2        fence_gate  static -11.5 0.0  17.0    0 0 0   1.8 1.6 1.6 wood
object fence_yard_ne1        fence       static  11.5 0.0   6.0    0 0 0   1.8 1.6 1.6 wood
object fence_yard_ne2        fence_gate  static  11.5 0.0  17.0    0 0 0   1.8 1.6 1.6 wood

# ============================================================================
# 7. East Arcane Sanctuary Hill (y = 2.4 m) — Prepared for Future Arcana Magic
# ============================================================================

object arcane_altar          runestone_altar  static  46.0 2.4   0.0     0 0 0   1.0 1.0 1.0 stone
object arcane_runestone_1    runestone_pillar static  46.0 2.4   8.5     0 0 0   1.0 1.0 1.0 stone
object arcane_runestone_2    runestone_pillar static  53.4 2.4   4.25   60 0 0   1.0 1.0 1.0 stone
object arcane_runestone_3    runestone_pillar static  53.4 2.4  -4.25  120 0 0   1.0 1.0 1.0 stone
object arcane_runestone_4    runestone_pillar static  46.0 2.4  -8.5   180 0 0   1.0 1.0 1.0 stone
object arcane_runestone_5    runestone_pillar static  38.6 2.4  -4.25  240 0 0   1.0 1.0 1.0 stone
object arcane_runestone_6    runestone_pillar static  38.6 2.4   4.25  300 0 0   1.0 1.0 1.0 stone

# Dynamic telekinesis / gravity-test props arranged inside the Sacred Circle
object arcane_dyn_crate_1    crate            dynamic 43.2 2.42  2.2    15 0 0   1.0 1.0 1.0 wood
object arcane_dyn_crate_2    crate            dynamic 43.2 3.12  2.2    -5 0 0   0.9 0.9 0.9 wood
object arcane_dyn_barrel_1   barrel           dynamic 48.8 2.42 -2.0     0 0 0   1.0 1.0 1.0 wood
object arcane_dyn_barrel_2   barrel           dynamic 48.8 2.42  2.0    40 0 0   1.0 1.0 1.0 wood

# ============================================================================
# 8. West Windmill & Overlook Ridge (y = 2.0 m)
# ============================================================================

object west_windmill         windmill    static -42.0 2.0  -4.0   110 0 0   2.4 2.4 2.4 stone
object windmill_cart         cart        static -37.5 2.0   2.5    35 0 0   1.5 1.5 1.5 wood
object windmill_barrel_1     barrel      dynamic -38.5 2.02 -1.2    0 0 0   1.0 1.0 1.0 wood
object windmill_crate_1      crate       dynamic -38.2 2.02 -2.4   20 0 0   1.0 1.0 1.0 wood

# ============================================================================
# 9. Boreal Pine Forest & Granite Boulders across the 150 x 150 m Valley
# ============================================================================

# Pine trees along the South Road, Village Perimeter, North Terrace & Hills
object pine_s_w1             pine_tall   static -14.5 0.0 -35.0    15 0 0   1.1 1.15 1.1 wood
object pine_s_w2             pine_med    static -11.0 0.0 -42.0    80 0 0   1.0 1.05 1.0 wood
object pine_s_w3             pine_tall   static -18.0 0.0 -26.0   140 0 0   1.2 1.25 1.2 wood
object pine_s_e1             pine_tall   static  13.5 0.0 -33.0    45 0 0   1.1 1.15 1.1 wood
object pine_s_e2             pine_med    static  10.5 0.0 -41.0   210 0 0   1.0 1.00 1.0 wood
object pine_s_e3             pine_tall   static  18.5 0.0 -25.0   300 0 0   1.15 1.2 1.15 wood

object pine_w_1              pine_tall   static -22.0 0.4 -10.0    25 0 0   1.1 1.15 1.1 wood
object pine_w_2              pine_med    static -21.0 0.3   5.0   110 0 0   1.0 1.05 1.0 wood
object pine_w_3              pine_tall   static -22.5 0.5  18.0   195 0 0   1.2 1.25 1.2 wood
object pine_e_1              pine_tall   static  21.5 0.4  -9.0    65 0 0   1.1 1.15 1.1 wood
object pine_e_2              pine_med    static  21.0 0.3   7.5   155 0 0   1.0 1.05 1.0 wood
object pine_e_3              pine_tall   static  22.5 0.5  18.5   245 0 0   1.15 1.2 1.15 wood

# North Terrace Forest Backdrop (behind the Jarl's Longhouse)
object pine_n_1              pine_tall   static -18.0 2.0  48.0    10 0 0   1.25 1.3 1.25 wood
object pine_n_2              pine_tall   static -11.0 2.0  52.0    85 0 0   1.15 1.2 1.15 wood
object pine_n_3              pine_med    static  -5.0 2.0  54.0   160 0 0   1.1 1.15 1.1 wood
object pine_n_4              pine_tall   static   4.5 2.0  53.5   220 0 0   1.3 1.35 1.3 wood
object pine_n_5              pine_tall   static  11.5 2.0  51.5   290 0 0   1.2 1.25 1.2 wood
object pine_n_6              pine_med    static  18.5 2.0  47.5    35 0 0   1.1 1.15 1.1 wood

# East Sanctuary Grove
object pine_arcane_1         pine_tall   static  38.0 2.4  14.5    50 0 0   1.2 1.25 1.2 wood
object pine_arcane_2         pine_med    static  48.0 2.4  16.0   130 0 0   1.05 1.1 1.05 wood
object pine_arcane_3         pine_tall   static  57.5 2.4   9.0   210 0 0   1.25 1.3 1.25 wood
object pine_arcane_4         pine_tall   static  57.5 2.4  -9.5   270 0 0   1.15 1.2 1.15 wood
object pine_arcane_5         pine_med    static  47.5 2.4 -16.0   330 0 0   1.1 1.15 1.1 wood
object pine_arcane_6         pine_tall   static  37.5 2.4 -14.0    20 0 0   1.2 1.25 1.2 wood

# West Ridge Grove
object pine_west_1           pine_tall   static -36.0 2.0  15.0    40 0 0   1.2 1.25 1.2 wood
object pine_west_2           pine_med    static -48.0 2.0  14.0   120 0 0   1.1 1.15 1.1 wood
object pine_west_3           pine_tall   static -54.0 2.0   2.0   200 0 0   1.25 1.3 1.25 wood
object pine_west_4           pine_tall   static -52.0 2.0 -14.0   280 0 0   1.15 1.2 1.15 wood
object pine_west_5           pine_med    static -38.0 2.0 -16.5   340 0 0   1.05 1.1 1.05 wood

# Outer Valley Forest Ring
object pine_outer_ne1        pine_tall   static  34.0 2.2  36.0    15 0 0   1.3 1.35 1.3 wood
object pine_outer_ne2        pine_med    static  44.0 2.2  42.0    95 0 0   1.15 1.2 1.15 wood
object pine_outer_nw1        pine_tall   static -34.0 2.0  36.0   175 0 0   1.3 1.35 1.3 wood
object pine_outer_nw2        pine_med    static -44.0 2.0  42.0   255 0 0   1.15 1.2 1.15 wood
object pine_outer_se1        pine_tall   static  32.0 2.2 -34.0    45 0 0   1.25 1.3 1.25 wood
object pine_outer_se2        pine_med    static  42.0 2.2 -42.0   135 0 0   1.1 1.15 1.1 wood
object pine_outer_sw1        pine_tall   static -32.0 2.0 -34.0   225 0 0   1.25 1.3 1.25 wood
object pine_outer_sw2        pine_med    static -42.0 2.0 -42.0   315 0 0   1.1 1.15 1.1 wood

# Granite Boulders & Rock Outcrops
object boulder_s_1           boulder     static -11.5 0.0 -28.0    20 0 0   1.3 1.1 1.2 stone
object boulder_s_2           boulder     static   9.5 0.0 -32.5   110 0 0   1.5 1.2 1.4 stone
object boulder_ramp_n_w      boulder     static  -6.5 1.0  23.0    45 0 0   1.2 1.0 1.2 stone
object boulder_ramp_n_e      boulder     static   6.5 1.0  23.0   165 0 0   1.2 1.0 1.2 stone
object boulder_lh_w          boulder     static -10.5 2.0  44.0    75 0 0   1.6 1.3 1.4 stone
object boulder_lh_e          boulder     static  10.5 2.0  44.0   215 0 0   1.5 1.2 1.5 stone
object boulder_arcane_1      boulder     static  35.5 2.4   7.0    30 0 0   1.4 1.2 1.3 stone
object boulder_arcane_2      boulder     static  35.5 2.4  -7.0   150 0 0   1.3 1.1 1.4 stone
object boulder_arcane_3      boulder     static  55.5 2.4   0.0   240 0 0   1.8 1.5 1.6 stone
object boulder_west_1        boulder     static -34.5 2.0   6.0    85 0 0   1.4 1.1 1.3 stone
object boulder_west_2        boulder     static -48.5 2.0  -9.0   195 0 0   1.7 1.4 1.5 stone
object rock_cluster_1        rock_large  static -19.5 0.0   3.5    40 0 0   1.8 1.8 1.8 stone
object rock_cluster_2        rock_wide   static  19.5 0.0   4.5   130 0 0   1.8 1.8 1.8 stone
object rock_cluster_3        rock_large  static -18.5 0.0 -21.0   220 0 0   1.7 1.7 1.7 stone
object rock_cluster_4        rock_wide   static  18.5 0.0 -21.5   310 0 0   1.7 1.7 1.7 stone
)SCENE";
    return s;
}

} // namespace

f32 sampleVillageTerrainHeight(f32 x, f32 z) noexcept {
    // 1. North height contribution (rises from z = 16 to z = 30 up to 2.0 m)
    const f32 tNorth = math::clamp((z - 16.0f) / 14.0f, 0.0f, 1.0f);
    const f32 hNorth = 2.0f * tNorth;

    // 2. East height contribution (rises from x = 20 to x = 34 up to 2.4 m)
    const f32 tEast = math::clamp((x - 20.0f) / 14.0f, 0.0f, 1.0f);
    const f32 hEast = 2.4f * tEast;

    // 3. West height contribution (rises from x = -20 to x = -32 up to 2.0 m)
    const f32 tWest = math::clamp((-20.0f - x) / 12.0f, 0.0f, 1.0f);
    const f32 hWest = 2.0f * tWest;

    // 4. South-East & South-West outer foothill rise (z < -20 and |x| > 20)
    const f32 tSouthOuter = math::clamp((-20.0f - z) / 14.0f, 0.0f, 1.0f);
    const f32 hSouthOuter = std::max(hEast, hWest) * tSouthOuter;

    f32 h = std::max({hNorth, hEast, hWest, hSouthOuter});

    // Subtle natural undulation only outside the playable roads/terraces (r > 66 m)
    const f32 r = std::max(std::fabs(x), std::fabs(z));
    if (r > 66.0f) {
        const f32 edge = math::clamp((r - 66.0f) / 24.0f, 0.0f, 1.0f);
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
        {"nordic_pine_tall.glb",        []() { return buildNordicPineGlb(true); }},
        {"nordic_pine_medium.glb",      []() { return buildNordicPineGlb(false); }},
        {"nordic_boulder.glb",          []() { return buildNordicBoulderGlb(); }},
        {"nordic_runestone_pillar.glb", []() { return buildNordicRunestonePillarGlb(); }},
        {"nordic_runestone_altar.glb",  []() { return buildNordicRunestoneAltarGlb(); }},
        {"nordic_plaza.glb",            []() { return buildNordicPlazaOrRoadGlb(true); }},
        {"nordic_road_segment.glb",     []() { return buildNordicPlazaOrRoadGlb(false); }},
        {"nordic_terrain.glb",          []() { return buildNordicTerrainGlb(); }},
        {"nordic_mountains.glb",        []() { return buildNordicMountainsGlb(); }},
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

    const std::filesystem::path scenePath = villageAssetsDir / "nordic_village.scene";
    if (!std::filesystem::exists(scenePath)) {
        std::ofstream out(scenePath, std::ios::binary);
        if (!out.is_open()) {
            if (outError != nullptr) {
                *outError = std::format("Failed to create default scene file '{}'.", scenePath.string());
            }
            return false;
        }
        const std::string text = buildDefaultVillageSceneText();
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    return true;
}

} // namespace agi::village
