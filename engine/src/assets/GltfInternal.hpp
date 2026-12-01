#pragma once

// Shared by the static (GltfAsset.cpp) and skinned (GltfSkinnedModel.cpp)
// glTF importers. Not a public header: cgltf stays an implementation detail.

#include "agi/assets/GltfAsset.hpp"

#include <filesystem>
#include <string>
#include <vector>

struct cgltf_data;

namespace agi {

// Decodes the images used as base colour (all of them when no material links
// one) and converts every material. Same rules for both importers.
void readGltfImagesAndMaterials(
    const cgltf_data* data,
    const std::filesystem::path& baseDir,
    const std::string& pathStr,
    std::vector<GltfImageData>& images,
    std::vector<GltfMaterialData>& materials);

} // namespace agi
