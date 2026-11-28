#pragma once

#include "agi/Engine.hpp"
#include <filesystem>
#include <string>

namespace agi::village {

// Inner face of the boundary walls of the village (the playable square).
inline constexpr f32 kVillageBoundary = 75.0f;

// Height of the valley floor drawn by nordic_terrain.glb (180 x 180 m). Inside
// the boundary it is max(0, north ramp, east ramp, west ramp), and the
// `terrain_` colliders of nordic_village.scene are those same solids;
// agi_village_collision_tests compares the two over the playable square.
// Changing it means deleting models/nordic_terrain.glb so it is rebuilt.
[[nodiscard]] f32 sampleVillageTerrainHeight(f32 x, f32 z) noexcept;

// Generates any missing custom Nordic .glb models (longhouse with accessible
// interior, cottages, blacksmith forge, watchtower, well, pine trees,
// boulders, runestone altar & pillars, valley terrain, mountain ring, plaza)
// inside `villageAssetsDir / "models"`. Fails when `nordic_village.scene`,
// which is repository data, is not there.
[[nodiscard]] bool ensureVillageAssetsOnDisk(
    const std::filesystem::path& villageAssetsDir,
    std::string* outError = nullptr
);

} // namespace agi::village
