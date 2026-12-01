#pragma once

#include "agi/assets/SceneManifest.hpp"
#include "agi/audio/AudioMixer.hpp"
#include "agi/math/Vec3.hpp"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace agi::village {

// What the Northern Valley sounds like where the player stands (the game mode of
// agi_village). Every `sound` of the scene is a loop heard within its radius,
// louder towards its middle; the loudest of the same clip wins. Under a roof
// (inside an ambient zone of the scene) what is outside is muffled, and what is
// inside is muffled from outside. The wind rises with height above the valley
// floor. Steps are the game's (VillageApp calls step()).
class ValleyAmbience {
public:
    enum class Surface : u8 { Earth, Stone, Wood };

    // Loads assets/valley/sound/<clip>.wav for every clip the scene names, and the steps.
    // False (and silent) when there is no audio device or nothing to play.
    bool start(const std::filesystem::path& soundDir, const SceneManifest& manifest);
    void update(f32 dt, const math::Vec3& ear, bool paused);
    void step(Surface surface, f32 loudness);

private:
    struct Bed {
        std::string               clip;
        audio::AudioMixer::LoopId loop{0};
    };
    [[nodiscard]] i32 zoneOf(const math::Vec3& p) const noexcept;

    audio::AudioMixer          m_mixer;
    std::vector<Bed>           m_beds;
    std::vector<SceneSoundDesc> m_sounds;
    std::vector<i32>           m_soundZone;
    std::vector<EnvironmentSettings::AmbientZone> m_zones;
    audio::AudioMixer::LoopId  m_wind{0};
    std::array<audio::AudioMixer::ClipId, 6> m_earth{};
    std::array<audio::AudioMixer::ClipId, 6> m_stone{};
    u32                        m_stepIndex{0};
    u32                        m_seed{12345};
    bool                       m_active{false};
};

} // namespace agi::village
