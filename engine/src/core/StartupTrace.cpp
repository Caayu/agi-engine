#include "agi/core/StartupTrace.hpp"
#include "agi/core/Log.hpp"
#include <array>
#include <atomic>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <psapi.h>
#endif

namespace agi {

namespace {

struct PhaseCounters {
    std::atomic<u64> ticks{0};
    std::atomic<u64> count{0};
    std::atomic<u64> bytes{0};
};

struct Mark {
    const char* label{nullptr};
    u64         ticks{0};
};

constexpr usize kMarkCapacity = 64;

struct TraceState {
    std::array<PhaseCounters, kStartupPhaseCount> phases{};
    std::array<Mark, kMarkCapacity>               marks{};
    std::atomic<u32>                              markCount{0};
    f64                                           tickFrequency{1.0};
    u64                                           originTicks{0};    // QPC when this state was built
    f64                                           originSeconds{0.0}; // seconds since process creation then

    TraceState() {
#ifdef _WIN32
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        tickFrequency = static_cast<f64>(freq.QuadPart);
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        originTicks = static_cast<u64>(counter.QuadPart);
        FILETIME created{}, exited{}, kernel{}, user{};
        FILETIME nowFt{};
        GetSystemTimePreciseAsFileTime(&nowFt);
        if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
            const auto toU64 = [](const FILETIME& ft) {
                return (static_cast<u64>(ft.dwHighDateTime) << 32u) | static_cast<u64>(ft.dwLowDateTime);
            };
            const u64 c = toU64(created);
            const u64 n = toU64(nowFt);
            originSeconds = n > c ? static_cast<f64>(n - c) * 1.0e-7 : 0.0; // FILETIME is in 100 ns
        }
#endif
    }
};

TraceState& state() noexcept {
    static TraceState s; // built on first use (the first scope or mark), thread-safe
    return s;
}

} // namespace

std::string_view startupPhaseName(StartupPhase phase) noexcept {
    switch (phase) {
        case StartupPhase::Window:            return "window";
        case StartupPhase::DeviceInit:        return "d3d12_device";
        case StartupPhase::RendererInit:      return "renderer_init";
        case StartupPhase::ShaderCompile:     return "shader_compile";
        case StartupPhase::PipelineCreate:    return "pso_create";
        case StartupPhase::FileRead:          return "file_read";
        case StartupPhase::ModelLoad:         return "model_load_cpu";
        case StartupPhase::ImageDecode:       return "image_decode";
        case StartupPhase::MipGenerate:       return "mip_generate";
        case StartupPhase::GpuMeshUpload:     return "gpu_mesh_upload";
        case StartupPhase::GpuTextureUpload:  return "gpu_texture_upload";
        case StartupPhase::GpuUploadWait:     return "gpu_upload_fence_wait";
        case StartupPhase::SceneParse:        return "scene_parse";
        case StartupPhase::Terrain:           return "terrain_bodies";
        case StartupPhase::Colliders:         return "collider_bodies";
        case StartupPhase::Broadphase:        return "physics_broadphase";
        case StartupPhase::Entities:          return "render_entities";
        case StartupPhase::Audio:             return "audio";
        case StartupPhase::Count:             break;
    }
    return "unknown";
}

u64 StartupTrace::now() noexcept {
#ifdef _WIN32
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return static_cast<u64>(counter.QuadPart);
#else
    return 0;
#endif
}

f64 StartupTrace::ticksToMilliseconds(u64 ticks) noexcept {
    return static_cast<f64>(ticks) * 1000.0 / state().tickFrequency;
}

f64 StartupTrace::secondsSinceProcessStart() noexcept {
    const TraceState& s = state();
    const u64 t = now();
    return s.originSeconds + static_cast<f64>(t - s.originTicks) / s.tickFrequency;
}

void StartupTrace::add(StartupPhase phase, u64 ticks, u64 bytes) noexcept {
    const usize i = static_cast<usize>(phase);
    if (i >= kStartupPhaseCount) {
        return;
    }
    PhaseCounters& c = state().phases[i];
    c.ticks.fetch_add(ticks, std::memory_order_relaxed);
    c.count.fetch_add(1, std::memory_order_relaxed);
    if (bytes != 0) {
        c.bytes.fetch_add(bytes, std::memory_order_relaxed);
    }
}

void StartupTrace::mark(const char* label) noexcept {
    TraceState& s = state();
    const u64 t   = now();
    const u32 i   = s.markCount.fetch_add(1, std::memory_order_relaxed);
    if (i < kMarkCapacity) {
        s.marks[i] = {label, t};
    }
}

void StartupTrace::markOnce(const char* label) noexcept {
    if (markSeconds(label) < 0.0) {
        mark(label);
    }
}

StartupPhaseTotals StartupTrace::totals(StartupPhase phase) noexcept {
    const usize i = static_cast<usize>(phase);
    if (i >= kStartupPhaseCount) {
        return {};
    }
    const PhaseCounters& c = state().phases[i];
    return {ticksToMilliseconds(c.ticks.load(std::memory_order_relaxed)), c.count.load(std::memory_order_relaxed),
            c.bytes.load(std::memory_order_relaxed)};
}

f64 StartupTrace::markSeconds(std::string_view label) noexcept {
    const TraceState& s = state();
    const u32 n = std::min<u32>(s.markCount.load(std::memory_order_relaxed), static_cast<u32>(kMarkCapacity));
    for (u32 i = 0; i < n; ++i) {
        if (s.marks[i].label != nullptr && label == s.marks[i].label) {
            return s.originSeconds + static_cast<f64>(s.marks[i].ticks - s.originTicks) / s.tickFrequency;
        }
    }
    return -1.0;
}

void StartupTrace::report() noexcept {
    const TraceState& s = state();
    const u32 n = std::min<u32>(s.markCount.load(std::memory_order_relaxed), static_cast<u32>(kMarkCapacity));
    f64 previous = 0.0;
    AGI_LOG_INFO("STARTUP timeline (seconds since the process was created; +step since the previous mark):");
    for (u32 i = 0; i < n; ++i) {
        const f64 at = s.originSeconds + static_cast<f64>(s.marks[i].ticks - s.originTicks) / s.tickFrequency;
        AGI_LOG_INFO("STARTUP mark {:>8.3f} s  +{:>7.3f} s  {}", at, at - previous, s.marks[i].label);
        previous = at;
    }
    AGI_LOG_INFO("STARTUP phases (summed wherever they happen; nested phases overlap):");
    for (usize i = 0; i < kStartupPhaseCount; ++i) {
        const StartupPhaseTotals t = totals(static_cast<StartupPhase>(i));
        if (t.count == 0) {
            continue;
        }
        AGI_LOG_INFO("STARTUP phase {:<22} {:>10.1f} ms  {:>6} calls  {:>8.1f} MB", startupPhaseName(static_cast<StartupPhase>(i)),
                     t.milliseconds, t.count, static_cast<f64>(t.bytes) / (1024.0 * 1024.0));
    }
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        constexpr f64 kMb = 1024.0 * 1024.0;
        AGI_LOG_INFO("STARTUP memory: private {:.1f} MB, working set {:.1f} MB, peak working set {:.1f} MB, peak private {:.1f} MB",
                     static_cast<f64>(pmc.PrivateUsage) / kMb, static_cast<f64>(pmc.WorkingSetSize) / kMb,
                     static_cast<f64>(pmc.PeakWorkingSetSize) / kMb, static_cast<f64>(pmc.PeakPagefileUsage) / kMb);
    }
#endif
}

} // namespace agi
