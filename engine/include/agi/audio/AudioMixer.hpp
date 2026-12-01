#pragma once

#include "agi/core/Types.hpp"

#include <filesystem>
#include <memory>
#include <string>

namespace agi::audio {

// The smallest sound the Northern Valley needs (not AGI Resonance): mono 16-bit
// PCM WAV clips played through XAudio2 as loops with a volume the game sets
// every frame (ambience beds that rise and fall with where the player is) and
// as one-shots with a volume and a pitch (footsteps). No 3D panning, no
// streaming, no effects. Owned and called by one thread.
//
// A mixer that fails to start (no audio device, no XAudio2) stays silent:
// every call is a no-op and the game runs as before.
class AudioMixer {
public:
    using ClipId = u32;   // 0 = none
    using LoopId = u32;   // 0 = none
    static constexpr u32 kMaxClips     = 64;
    static constexpr u32 kMaxLoops     = 16;
    static constexpr u32 kMaxOneShots  = 12; // the oldest is cut when all are busy

    AudioMixer();
    ~AudioMixer();
    AudioMixer(const AudioMixer&) = delete;
    AudioMixer& operator=(const AudioMixer&) = delete;

    // False (and silent from then on) when no device could be opened.
    bool initialize();
    [[nodiscard]] bool active() const noexcept;

    // Reads a WAV file (PCM 16-bit, mono or stereo). 0 when it cannot be read.
    ClipId load(const std::filesystem::path& file, std::string* error = nullptr);

    // A loop starts silent; its volume (0..1) is eased towards what is asked each update.
    LoopId startLoop(ClipId clip);
    void   setLoopVolume(LoopId loop, f32 volume) noexcept;
    void   play(ClipId clip, f32 volume, f32 pitch = 1.0f);

    // Once a frame: eases loop volumes (no clicks) and recycles finished one-shots.
    void update(f32 dt) noexcept;
    // Pauses and resumes everything (the game's pause menu).
    void setPaused(bool paused) noexcept;
    void setMasterVolume(f32 volume) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi::audio
