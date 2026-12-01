#include "agi/audio/AudioMixer.hpp"
#include "agi/core/Log.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xaudio2.h>

namespace agi::audio {

namespace {

struct Clip {
    WAVEFORMATEX     format{};
    std::vector<u8>  data;
};

struct Voice {
    IXAudio2SourceVoice* voice{nullptr};
    u32                  clip{0};
    f32                  current{0.0f};
    f32                  target{0.0f};
    bool                 playing{false};
};

// RIFF/WAVE with a PCM 16-bit "fmt " chunk and a "data" chunk; other chunks are skipped.
bool readWav(const std::filesystem::path& file, Clip& out, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open " + file.string();
        return false;
    }
    std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        if (error) *error = "not a RIFF/WAVE file: " + file.string();
        return false;
    }
    bool haveFormat = false;
    usize at = 12;
    while (at + 8 <= bytes.size()) {
        u32 size = 0;
        std::memcpy(&size, bytes.data() + at + 4, 4);
        const usize body = at + 8;
        if (body + size > bytes.size()) {
            size = static_cast<u32>(bytes.size() - body);
        }
        if (std::memcmp(bytes.data() + at, "fmt ", 4) == 0 && size >= 16) {
            u16 tag = 0, channels = 0, bits = 0;
            u32 rate = 0;
            std::memcpy(&tag, bytes.data() + body, 2);
            std::memcpy(&channels, bytes.data() + body + 2, 2);
            std::memcpy(&rate, bytes.data() + body + 4, 4);
            std::memcpy(&bits, bytes.data() + body + 14, 2);
            if ((tag != WAVE_FORMAT_PCM && tag != 0xFFFE) || bits != 16 || channels < 1 || channels > 2 || rate < 8000 || rate > 96000) {
                if (error) *error = "only 16-bit PCM mono or stereo WAV: " + file.string();
                return false;
            }
            out.format.wFormatTag      = WAVE_FORMAT_PCM;
            out.format.nChannels       = channels;
            out.format.nSamplesPerSec  = rate;
            out.format.wBitsPerSample  = 16;
            out.format.nBlockAlign     = static_cast<WORD>(channels * 2);
            out.format.nAvgBytesPerSec = rate * channels * 2;
            haveFormat = true;
        } else if (std::memcmp(bytes.data() + at, "data", 4) == 0) {
            out.data.assign(bytes.begin() + static_cast<std::ptrdiff_t>(body), bytes.begin() + static_cast<std::ptrdiff_t>(body + size));
        }
        at = body + size + (size & 1u);
    }
    if (!haveFormat || out.data.empty()) {
        if (error) *error = "no PCM data in " + file.string();
        return false;
    }
    out.data.resize(out.data.size() - out.data.size() % out.format.nBlockAlign);
    return true;
}

} // namespace

struct AudioMixer::Impl {
    IXAudio2*               engine{nullptr};
    IXAudio2MasteringVoice* master{nullptr};
    bool                    comStarted{false};
    std::vector<Clip>       clips;   // ClipId = index + 1
    std::vector<Voice>      loops;   // LoopId = index + 1
    std::vector<Voice>      shots;
    u32                     nextShot{0};
    bool                    paused{false};

    ~Impl() {
        for (Voice& v : loops) if (v.voice) v.voice->DestroyVoice();
        for (Voice& v : shots) if (v.voice) v.voice->DestroyVoice();
        if (master) master->DestroyVoice();
        if (engine) engine->Release();
        if (comStarted) CoUninitialize();
    }

    IXAudio2SourceVoice* makeVoice(const Clip& clip, bool loop, f32 volume) {
        IXAudio2SourceVoice* voice = nullptr;
        if (FAILED(engine->CreateSourceVoice(&voice, &clip.format, 0, 4.0f))) {
            return nullptr;
        }
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(clip.data.size());
        buffer.pAudioData = clip.data.data();
        buffer.Flags      = XAUDIO2_END_OF_STREAM;
        buffer.LoopCount  = loop ? XAUDIO2_LOOP_INFINITE : 0;
        if (FAILED(voice->SubmitSourceBuffer(&buffer))) {
            voice->DestroyVoice();
            return nullptr;
        }
        voice->SetVolume(volume);
        return voice;
    }
};

AudioMixer::AudioMixer() = default;
AudioMixer::~AudioMixer() = default;

bool AudioMixer::initialize() {
    m_impl = std::make_unique<Impl>();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    m_impl->comStarted = SUCCEEDED(com);
    if (FAILED(XAudio2Create(&m_impl->engine, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
        FAILED(m_impl->engine->CreateMasteringVoice(&m_impl->master))) {
        AGI_LOG_WARN("Audio: no output device (XAudio2 did not start); the game runs silent.");
        m_impl.reset();
        return false;
    }
    m_impl->clips.reserve(kMaxClips);
    m_impl->loops.reserve(kMaxLoops);
    m_impl->shots.resize(kMaxOneShots);
    return true;
}

bool AudioMixer::active() const noexcept { return m_impl != nullptr; }

AudioMixer::ClipId AudioMixer::load(const std::filesystem::path& file, std::string* error) {
    if (!m_impl || m_impl->clips.size() >= kMaxClips) {
        return 0;
    }
    Clip clip{};
    if (!readWav(file, clip, error)) {
        return 0;
    }
    m_impl->clips.push_back(std::move(clip));
    return static_cast<ClipId>(m_impl->clips.size());
}

AudioMixer::LoopId AudioMixer::startLoop(ClipId clip) {
    if (!m_impl || clip == 0 || clip > m_impl->clips.size() || m_impl->loops.size() >= kMaxLoops) {
        return 0;
    }
    Voice v{};
    v.clip  = clip;
    v.voice = m_impl->makeVoice(m_impl->clips[clip - 1], true, 0.0f);
    if (!v.voice) {
        return 0;
    }
    if (!m_impl->paused) v.voice->Start();
    v.playing = true;
    m_impl->loops.push_back(v);
    return static_cast<LoopId>(m_impl->loops.size());
}

void AudioMixer::setLoopVolume(LoopId loop, f32 volume) noexcept {
    if (!m_impl || loop == 0 || loop > m_impl->loops.size()) {
        return;
    }
    m_impl->loops[loop - 1].target = std::clamp(volume, 0.0f, 1.0f);
}

void AudioMixer::play(ClipId clip, f32 volume, f32 pitch) {
    if (!m_impl || m_impl->paused || clip == 0 || clip > m_impl->clips.size() || volume <= 0.001f) {
        return;
    }
    Voice& slot = m_impl->shots[m_impl->nextShot];
    m_impl->nextShot = (m_impl->nextShot + 1u) % kMaxOneShots;
    if (slot.voice) {
        slot.voice->DestroyVoice();
        slot.voice = nullptr;
    }
    slot.voice = m_impl->makeVoice(m_impl->clips[clip - 1], false, std::clamp(volume, 0.0f, 1.0f));
    if (slot.voice) {
        slot.voice->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
        slot.voice->Start();
    }
}

void AudioMixer::update(f32 dt) noexcept {
    if (!m_impl) {
        return;
    }
    // About a third of a second to reach a new level: a door crossed, a clearing entered.
    const f32 k = 1.0f - std::exp(-std::max(dt, 0.0f) * 3.0f);
    for (Voice& v : m_impl->loops) {
        v.current += (v.target - v.current) * k;
        if (v.voice) v.voice->SetVolume(v.current);
    }
}

void AudioMixer::setPaused(bool paused) noexcept {
    if (!m_impl || paused == m_impl->paused) {
        return;
    }
    m_impl->paused = paused;
    for (Voice& v : m_impl->loops) {
        if (!v.voice) continue;
        if (paused) v.voice->Stop(); else v.voice->Start();
    }
    for (Voice& v : m_impl->shots) {
        if (v.voice && paused) v.voice->Stop();
    }
}

void AudioMixer::setMasterVolume(f32 volume) noexcept {
    if (m_impl && m_impl->master) {
        m_impl->master->SetVolume(std::clamp(volume, 0.0f, 1.0f));
    }
}

} // namespace agi::audio
