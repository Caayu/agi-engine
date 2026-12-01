#pragma once

#include "agi/core/Types.hpp"
#include <string_view>

namespace agi {

// What a program does before its first playable frame, measured always (also in
// Release and Distribution): a scope costs two QueryPerformanceCounter reads and
// a few relaxed atomic adds, and startup work is counted in milliseconds.
//
// Two views of the same run:
//  - phases: time summed per kind of work wherever it happens (decoding an image
//    inside a model load counts as ImageDecode too). Phases nest (FileRead and
//    ImageDecode happen inside ModelLoad), so they do not add up to the total.
//  - marks: points of the timeline, in seconds since the process was created,
//    in the order they happened. The gaps between marks are the critical path.
enum class StartupPhase : u8 {
    Window = 0,        // Win32 window class and window
    DeviceInit,        // D3D12 device, queue, swap chain, heaps
    RendererInit,      // root signatures, shaders, pipelines, shadow map
    ShaderCompile,     // D3DCompile (inside RendererInit and UI)
    PipelineCreate,    // CreateGraphicsPipelineState
    FileRead,          // bytes read from disk (models, buffers, images)
    ModelLoad,         // a glTF/GLB turned into CPU data (includes its reads and decodes)
    ImageDecode,       // PNG/JPG to RGBA8
    MipGenerate,       // CPU mip chains of textures
    GpuMeshUpload,     // a mesh made on the GPU: buffers, staging copy and the upload wait
    GpuTextureUpload,  // a texture made on the GPU: resource, staging copy, view and the upload wait
    GpuUploadWait,     // upload command list executed and the CPU waiting for its fence
    SceneParse,        // .scene text to SceneManifest
    Terrain,           // heightfield cells to compound bodies
    Colliders,         // bodies of objects and standalone colliders
    Broadphase,        // the broadphase built over every body
    Entities,          // renderable entities created from models
    Audio,             // device, decoding and voices
    Count
};

inline constexpr usize kStartupPhaseCount = static_cast<usize>(StartupPhase::Count);

[[nodiscard]] std::string_view startupPhaseName(StartupPhase phase) noexcept;

struct StartupPhaseTotals {
    f64 milliseconds{0.0};
    u64 count{0};
    u64 bytes{0};
};

class StartupTrace {
public:
    static void add(StartupPhase phase, u64 ticks, u64 bytes = 0) noexcept;
    // Records a point of the timeline. `label` must outlive the process (a string literal).
    static void mark(const char* label) noexcept;
    // Records a point once: later calls with the same label are ignored.
    static void markOnce(const char* label) noexcept;

    [[nodiscard]] static u64 now() noexcept;
    [[nodiscard]] static f64 ticksToMilliseconds(u64 ticks) noexcept;
    // Seconds since the process was created (includes loading the executable).
    [[nodiscard]] static f64 secondsSinceProcessStart() noexcept;
    [[nodiscard]] static StartupPhaseTotals totals(StartupPhase phase) noexcept;
    // Seconds since process start of the first mark with this label, or a negative value.
    [[nodiscard]] static f64 markSeconds(std::string_view label) noexcept;

    // Logs the timeline, the phases and the process memory. Every line starts with "STARTUP".
    static void report() noexcept;
};

class StartupScope {
public:
    explicit StartupScope(StartupPhase phase) noexcept : m_phase(phase), m_start(StartupTrace::now()) {}
    ~StartupScope() { StartupTrace::add(m_phase, StartupTrace::now() - m_start, m_bytes); }
    StartupScope(const StartupScope&)            = delete;
    StartupScope& operator=(const StartupScope&) = delete;
    void setBytes(u64 bytes) noexcept { m_bytes = bytes; }

private:
    StartupPhase m_phase;
    u64          m_start;
    u64          m_bytes{0};
};

} // namespace agi
