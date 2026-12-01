#pragma once

#include "agi/math/Affine3x4.hpp"
#include "agi/motion/Skeleton.hpp"

#include <cmath>
#include <limits>
#include <span>

namespace agi::motion {

// Linear blend skinning: up to four influences per vertex, joint indices in
// Skeleton runtime order. 24 bytes; also the GPU layout (uint2 + float4).
struct SkinInfluence {
    u16 joint[4]{0, 0, 0, 0};
    f32 weight[4]{1.0f, 0.0f, 0.0f, 0.0f};
};
static_assert(sizeof(SkinInfluence) == 24);

// Axis-aligned box as two corners; empty when min > max on any axis.
struct SkinBounds {
    math::Vec3 min{std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max()};
    math::Vec3 max{-std::numeric_limits<f32>::max(), -std::numeric_limits<f32>::max(), -std::numeric_limits<f32>::max()};
    [[nodiscard]] bool empty() const noexcept { return min.x > max.x || min.y > max.y || min.z > max.z; }
    void add(const math::Vec3& p) noexcept {
        min = {std::fmin(min.x, p.x), std::fmin(min.y, p.y), std::fmin(min.z, p.z)};
        max = {std::fmax(max.x, p.x), std::fmax(max.y, p.y), std::fmax(max.z, p.z)};
    }
    void add(const SkinBounds& b) noexcept { if (!b.empty()) { add(b.min); add(b.max); } }
};

// Skinning matrix of joint j, mesh bind space -> model space:
//   palette[j] = skeletonRoot * model[j] * inverseBind[j]
// (glTF 2.0: the skinned mesh node's own transform is ignored; skeletonRoot is
// the global transform of the non-joint ancestors of the skeleton's roots).
// Optional jointBoxes are per-joint boxes in that joint's bind space (the space
// inverseBind maps to); their transformed corners bound every vertex the joint
// influences, and a convex combination of such points stays inside the union,
// so outBounds bounds the deformed mesh. Allocation-free; false (and nothing
// trusted) when the pose has no valid models or a size disagrees.
[[nodiscard]] inline bool buildSkinningPalette(const Skeleton& skeleton, const Pose& pose,
                                               const math::Affine3x4& skeletonRoot,
                                               std::span<const math::Affine3x4> inverseBind,
                                               std::span<math::Affine3x4> palette,
                                               std::span<const SkinBounds> jointBoxes = {},
                                               SkinBounds* outBounds = nullptr) noexcept {
    const auto models = pose.models();
    const usize count = skeleton.size();
    if (pose.skeletonId() != skeleton.id() || models.size() != count ||
        inverseBind.size() != count || palette.size() != count ||
        (!jointBoxes.empty() && jointBoxes.size() != count)) return false;
    SkinBounds bounds;
    for (usize j = 0; j < count; ++j) {
        const math::Affine3x4 jointToModel = skeletonRoot * models[j];
        palette[j] = jointToModel * inverseBind[j];
        if (!jointBoxes.empty() && !jointBoxes[j].empty()) {
            const SkinBounds& b = jointBoxes[j];
            for (u32 corner = 0; corner < 8; ++corner) {
                const math::Vec3 p{(corner & 1u) ? b.max.x : b.min.x,
                                   (corner & 2u) ? b.max.y : b.min.y,
                                   (corner & 4u) ? b.max.z : b.min.z};
                bounds.add(jointToModel.transformPoint(p));
            }
        }
    }
    if (outBounds) *outBounds = bounds;
    return true;
}

// Blended skinning matrix of one vertex: sum of w_i * palette[joint_i], always
// all four terms in order (the GPU kernel does the same arithmetic).
[[nodiscard]] inline math::Affine3x4 blendSkinMatrix(const SkinInfluence& influence,
                                                     std::span<const math::Affine3x4> palette) noexcept {
    math::Affine3x4 out;
    for (usize r = 0; r < 3; ++r)
        for (usize c = 0; c < 4; ++c) out.m[r][c] = 0.0f;
    for (usize i = 0; i < 4; ++i) {
        const math::Affine3x4& p = palette[influence.joint[i]];
        const f32 w = influence.weight[i];
        for (usize r = 0; r < 3; ++r)
            for (usize c = 0; c < 4; ++c) out.m[r][c] += w * p.m[r][c];
    }
    return out;
}

// Normal under the blended matrix: cofactor(M) * n, i.e. det(M) * M^-T * n,
// normalised. Exact for non-uniform scale and consistent with the triangle
// winding under a mirror; a degenerate blend keeps the bind normal.
[[nodiscard]] inline math::Vec3 skinNormal(const math::Affine3x4& m, const math::Vec3& n) noexcept {
    const math::Vec3 c0{m.m[0][0], m.m[1][0], m.m[2][0]};
    const math::Vec3 c1{m.m[0][1], m.m[1][1], m.m[2][1]};
    const math::Vec3 c2{m.m[0][2], m.m[1][2], m.m[2][2]};
    const math::Vec3 out = math::Vec3::cross(c1, c2) * n.x + math::Vec3::cross(c2, c0) * n.y +
                           math::Vec3::cross(c0, c1) * n.z;
    const f32 len2 = out.x * out.x + out.y * out.y + out.z * out.z;
    if (!(len2 > 1.0e-30f) || !std::isfinite(len2)) return n;
    return out * (1.0f / std::sqrt(len2));
}

// Scalar reference: the oracle of every optimised path (CPU or GPU). Joint
// indices must be < palette.size() (the importer guarantees it).
inline void skinVertex(const math::Vec3& position, const math::Vec3& normal, const SkinInfluence& influence,
                       std::span<const math::Affine3x4> palette, math::Vec3& outPosition,
                       math::Vec3& outNormal) noexcept {
    const math::Affine3x4 m = blendSkinMatrix(influence, palette);
    outPosition = m.transformPoint(position);
    outNormal = skinNormal(m, normal);
}

} // namespace agi::motion
