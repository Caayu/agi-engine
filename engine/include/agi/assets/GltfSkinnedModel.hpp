#pragma once

#include "agi/assets/GltfAsset.hpp"
#include "agi/math/Affine3x4.hpp"
#include "agi/motion/AnimationClip.hpp"
#include "agi/motion/Skeleton.hpp"
#include "agi/motion/Skinning.hpp"
#include "agi/renderer/Vertex.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace agi {

// ============================================================================
// Skinned glTF 2.0 / GLB import (AGI Motion). CPU-side and immutable once
// loaded: every character that uses the file shares one SkinnedModelData.
//
// Supported subset (anything else is rejected with a message, never
// approximated): one skin; triangle primitives with POSITION, NORMAL (or
// computed), TEXCOORD_0, COLOR_0, JOINTS_0 and WEIGHTS_0 (at most four
// influences); LINEAR animation of translation, rotation and scale on joints;
// base-colour materials and textures through the static importer's rules.
// Rejected: JOINTS_1/WEIGHTS_1, morph targets, sparse accessors, STEP and
// CUBICSPLINE samplers, animated non-joint ancestors of the skeleton, a
// non-joint node between two joints, required extensions other than
// KHR_texture_transform, non-finite or singular data, weights that do not sum
// to one within 1 % (renormalised below that, and counted).
//
// Coordinates: glTF is right-handed (+Y up, +Z the model's front, +X its
// left); the engine is left-handed (+X right). The import mirrors X
// (x -> -x, q -> (x, -y, -z, w), M -> S M S) and swaps two indices of every
// triangle, so the character keeps its handedness: a right hand stays a right
// hand and printed text reads correctly. Units stay metres.
// ============================================================================

struct SkinnedSubmesh {
    std::string name;
    u32         firstIndex{0};
    u32         indexCount{0};
    i32         materialIndex{-1}; // into SkinnedModelData::materials
};

struct SkinnedClip {
    std::string          name;
    motion::AnimationClip clip;
    f32                  sourceStartTime{0.0f}; // glTF time of the clip's t = 0
    u32                  jointChannels{0};      // translation/rotation/scale channels kept
    u32                  ignoredChannels{0};    // channels on nodes that do not move the skin
};

struct SkinnedImportReport {
    u32 skinnedPrimitives{0};
    u32 renormalizedVertices{0};   // weight sum within 1 % of one, rescaled
    f32 maxWeightSumError{0.0f};   // largest |sum - 1| seen before rescaling
    u32 droppedZeroInfluences{0};  // zero-weight slots (index ignored)
    // Rest pose (node transforms) against the bind pose (inverse bind
    // matrices): the largest displacement, in metres, of any vertex skinned by
    // the rest pose. Zero when the file was exported in its bind pose.
    f32 restPoseVertexDeviation{0.0f};
    std::vector<std::string> notes;
};

struct SkinnedImportOptions {
    bool convertToLeftHanded{true};
    std::vector<std::string> clips; // empty: every animation
};

struct SkinnedModelData {
    std::string sourcePath;
    // Materials and decoded images (same conversion as the static importer).
    std::vector<GltfImageData>    images;
    std::vector<GltfMaterialData> materials;
    // One vertex stream for every primitive, in mesh bind space (converted).
    std::vector<Vertex>                vertices;
    std::vector<motion::SkinInfluence> influences;
    std::vector<u32>                   indices;
    std::vector<SkinnedSubmesh>        submeshes;
    // Skeleton in runtime order (breadth-first). Bind locals are the nodes'
    // rest transforms; skinning uses the file's inverse bind matrices.
    std::optional<motion::Skeleton> skeleton;
    std::vector<std::string>        jointNames;   // runtime order
    std::vector<math::Affine3x4>    inverseBind;  // runtime order
    math::Affine3x4                 skeletonRoot{}; // non-joint ancestors of the roots
    std::vector<motion::SkinBounds> jointBounds;  // per joint, in its bind space
    motion::SkinBounds              bindBounds;   // mesh bind space
    std::vector<SkinnedClip>        clips;
    SkinnedImportReport             report;

    [[nodiscard]] i32 findClip(std::string_view name) const noexcept;
    [[nodiscard]] i32 findJoint(std::string_view name) const noexcept;
    [[nodiscard]] usize memoryBytes() const noexcept;
};

[[nodiscard]] bool loadGltfSkinnedModel(
    const std::filesystem::path& path,
    SkinnedModelData& outData,
    std::string* outError = nullptr,
    const SkinnedImportOptions& options = {});

} // namespace agi
