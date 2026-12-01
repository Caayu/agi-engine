#include "ValleyAmbience.hpp"

#include "agi/core/Log.hpp"
#include "agi/core/StartupTrace.hpp"

#include <algorithm>
#include <cmath>

namespace agi::village {

namespace {
[[nodiscard]] f32 smooth01(f32 t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

bool ValleyAmbience::start(const std::filesystem::path& soundDir, const SceneManifest& manifest) {
    StartupScope audioScope{StartupPhase::Audio};
    m_sounds = manifest.sounds();
    const EnvironmentSettings& env = manifest.environment();
    m_zones.assign(env.ambientZones, env.ambientZones + env.ambientZoneCount);
    if (m_sounds.empty() || !m_mixer.initialize()) {
        return false;
    }
    std::string error;
    for (const SceneSoundDesc& s : m_sounds) {
        if (std::none_of(m_beds.begin(), m_beds.end(), [&](const Bed& b) { return b.clip == s.clip; })) {
            Bed bed{};
            bed.clip = s.clip;
            const audio::AudioMixer::ClipId clip = m_mixer.load(soundDir / (s.clip + ".wav"), &error);
            if (clip == 0) {
                AGI_LOG_WARN("Ambience: {}", error);
                continue;
            }
            bed.loop = m_mixer.startLoop(clip);
            m_beds.push_back(std::move(bed));
        }
    }
    m_soundZone.clear();
    for (const SceneSoundDesc& s : m_sounds) {
        m_soundZone.push_back(zoneOf(s.position));
    }
    if (const audio::AudioMixer::ClipId wind = m_mixer.load(soundDir / "wind.wav", &error)) {
        m_wind = m_mixer.startLoop(wind);
    }
    const char* sides[] = {"l1", "l2", "l3", "r1", "r2", "r3"};
    for (usize i = 0; i < 6; ++i) {
        m_earth[i] = m_mixer.load(soundDir / (std::string("step_earth_") + sides[i] + ".wav"));
        m_stone[i] = m_mixer.load(soundDir / (std::string("step_stone_") + sides[i] + ".wav"));
    }
    m_active = true;
    AGI_LOG_INFO("Ambience: {} sounds of the scene, {} loops.", m_sounds.size(), m_beds.size());
    return true;
}

i32 ValleyAmbience::zoneOf(const math::Vec3& p) const noexcept {
    for (usize i = 0; i < m_zones.size(); ++i) {
        const auto& z = m_zones[i];
        if (p.x >= z.min.x && p.y >= z.min.y && p.z >= z.min.z && p.x <= z.max.x && p.y <= z.max.y && p.z <= z.max.z) {
            return static_cast<i32>(i);
        }
    }
    return -1;
}

void ValleyAmbience::update(f32 dt, const math::Vec3& ear, bool paused) {
    if (!m_active) {
        return;
    }
    m_mixer.setPaused(paused);
    const i32 earZone = zoneOf(ear);
    for (Bed& bed : m_beds) {
        f32 loudest = 0.0f;
        for (usize i = 0; i < m_sounds.size(); ++i) {
            const SceneSoundDesc& s = m_sounds[i];
            if (s.clip != bed.clip) continue;
            const f32 d = (s.position - ear).length();
            f32 v = s.volume * (1.0f - smooth01(d / std::max(s.radius, 0.1f)));
            if (m_soundZone[i] != earZone) v *= 0.28f; // a wall between: through the door and the logs
            loudest = std::max(loudest, v);
        }
        m_mixer.setLoopVolume(bed.loop, loudest);
    }
    // Wind: the valley floor is sheltered; the shoulder above it and the ridge are not.
    const f32 height = smooth01((ear.y - 4.0f) / 26.0f);
    f32 wind = 0.10f + 0.42f * height;
    if (earZone >= 0) wind *= 0.25f;
    m_mixer.setLoopVolume(m_wind, wind);
    m_mixer.update(dt);
}

void ValleyAmbience::step(Surface surface, f32 loudness) {
    if (!m_active) {
        return;
    }
    m_seed = m_seed * 1664525u + 1013904223u;
    const u32 side   = (m_stepIndex++ & 1u) * 3u;
    const u32 take   = side + (m_seed >> 16) % 3u;
    const f32 jitter = 0.94f + 0.12f * static_cast<f32>((m_seed >> 8) & 255u) / 255.0f;
    switch (surface) {
    case Surface::Earth: m_mixer.play(m_earth[take], 0.55f * loudness, jitter); break;
    case Surface::Stone: m_mixer.play(m_stone[take], 0.5f * loudness, jitter); break;
    // Boards: the stone takes, lower and duller (no wooden steps among the sources yet).
    case Surface::Wood: m_mixer.play(m_stone[take], 0.6f * loudness, 0.72f * jitter); break;
    }
}

} // namespace agi::village
