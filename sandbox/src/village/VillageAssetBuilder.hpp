#pragma once

#include "agi/Engine.hpp"
#include <filesystem>
#include <string>

namespace agi::village {

// Analytical height function of the Nordic Village valley floor (180 x 180 m).
// Shared by the terrain .glb mesh generator and the compound terrain physics
// colliders so visual ground and walkable collision surfaces match closely.
[[nodiscard]] f32 sampleVillageTerrainHeight(f32 x, f32 z) noexcept;

// Generates any missing custom Nordic .glb models (longhouse with accessible
// interior, cottages, blacksmith forge, watchtower, well, pine trees,
// boulders, runestone altar & pillars, valley terrain, mountain ring, plaza)
// inside `villageAssetsDir / "models"`, and writes the default
// `nordic_village.scene` manifest if it does not yet exist.
[[nodiscard]] bool ensureVillageAssetsOnDisk(
    const std::filesystem::path& villageAssetsDir,
    std::string* outError = nullptr
);

} // namespace agi::village
