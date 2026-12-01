#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec4.hpp"
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace agi {

enum class GraphicsBackendState : u8 { Uninitialized, Ready, Failed, Stopped };
enum class GraphicsFault : u8 {
    None, AllocatorReset, ListReset, ListClose, Signal, SetEvent, Wait,
    Present, CompletedValue, UploadAllocatorReset, UploadListReset, UploadListClose, TeardownWait
};
struct GraphicsFailure {
    GraphicsFault operation{GraphicsFault::None};
    i32 result{0};
};
struct GraphicsDiagnostics {
    bool debugLayer{false};
    bool gpuValidation{false};
    bool infoQueue{false};
    u64 errors{0};    // CORRUPTION + ERROR messages stored in the InfoQueue
    u64 warnings{0};  // WARNING messages (reported, not a gate failure by themselves)
    u64 discarded{0}; // messages dropped by the InfoQueue count limit (hides errors if > 0)
};

struct GraphicsDeviceDesc {
    void* nativeWindowHandle{nullptr}; // nullptr creates a headless/offscreen device (for tests)
    u32   width{1280};
    u32   height{720};
    bool  vsync{true};
    bool  preferWarp{false};
    bool  enableGpuProfiling{true};                      // Non-blocking D3D12 GPU timestamp queries
    bool  enableDebugLayer{false};
    bool  enableGpuValidation{false}; // Diagnostic runs only, never benchmarks
    bool  enableFaultInjection{false}; // Explicit per-device test opt-in
    usize frameUploadArenaBytes{512u * 1024u};           // Initial upload page capacity per frame-in-flight
    usize maxFrameUploadArenaBytes{64u * 1024u * 1024u}; // Maximum upload arena capacity per frame-in-flight
    bool  allowUploadArenaGrowth{true};                  // Allocate chained upload pages when initial page fills
};

enum class GpuPassId : u8 {
    TotalFrame = 0,
    ClearAndSetup,
    ShadowPass,
    ForwardPass,
    UiPass,
    SkinningPass,
    Count
};

inline constexpr usize kGpuPassCount = static_cast<usize>(GpuPassId::Count);

[[nodiscard]] constexpr std::string_view gpuPassName(GpuPassId pass) noexcept {
    switch (pass) {
        case GpuPassId::TotalFrame:    return "GpuFrame";
        case GpuPassId::ClearAndSetup: return "ClearAndSetup";
        case GpuPassId::ShadowPass:    return "ShadowPass";
        case GpuPassId::ForwardPass:   return "ForwardPass";
        case GpuPassId::UiPass:        return "UiPass";
        case GpuPassId::SkinningPass:  return "SkinningPass";
        case GpuPassId::Count:         break;
    }
    return "Unknown";
}

struct GpuPassTiming {
    GpuPassId pass{GpuPassId::TotalFrame};
    bool      active{false};
    f64       gpuDurationUs{0.0}; // Real GPU execution time from asynchronous D3D12 timestamp queries
    f64       cpuRecordUs{0.0};   // CPU command recording time for the exact same pass & frame
};

struct GpuFrameProfile {
    bool                                     valid{false};
    u64                                      completedFrameNumber{0};
    u64                                      timestampFrequencyHz{0};
    u32                                      readbackLatencyFrames{0};
    std::array<GpuPassTiming, kGpuPassCount> passes{};

    [[nodiscard]] const GpuPassTiming& pass(GpuPassId id) const noexcept {
        const auto idx = static_cast<usize>(id);
        return passes[(idx < kGpuPassCount) ? idx : 0u];
    }
};

struct FrameUploadAllocation {
    void* cpuPtr{nullptr};
    u64   gpuAddress{0};
    usize sizeBytes{0};
    usize alignedBytes{0};

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return cpuPtr != nullptr && gpuAddress != 0;
    }
};

struct UploadArenaStats {
    usize capacityBytes{0};
    usize usedBytes{0};
    usize peakUsedBytes{0};
    u32   pageCount{0};
    u32   allocationCount{0};
    u32   overflowCount{0};
    u64   totalOverflowCount{0};
};

struct GraphicsMemoryStats {
    // Upload arenas (active frame slot + aggregate across all frames-in-flight)
    UploadArenaStats activeUploadArena{};
    usize            totalUploadCapacityBytes{0};
    usize            totalUploadUsedBytes{0};
    usize            peakUploadUsedBytes{0};
    f32              activeUploadUtilization{0.0f};

    // Live & deferred D3D12 resource inventory
    u32              liveBufferCount{0};
    u64              liveBufferLogicalBytes{0};
    u64              liveBufferPlacedBytes{0};
    u32              liveTextureCount{0};
    u64              liveTextureLogicalBytes{0};
    u64              liveTexturePlacedBytes{0};
    u32              pendingDeferredCount{0};
    u64              pendingDeferredBytes{0};

    // DXGI VRAM & Shared System Memory budget and consumption
    u64              dedicatedVideoMemoryBytes{0};
    u64              sharedSystemMemoryBytes{0};
    u64              vramUsageBytes{0};
    u64              vramBudgetBytes{0};
    u64              vramAvailableReservationBytes{0};
    u64              sharedMemoryUsageBytes{0};
    u64              sharedMemoryBudgetBytes{0};

    // Descriptor heap utilization
    u32              rtvUsed{0};
    u32              rtvCapacity{0};
    u32              dsvUsed{0};
    u32              dsvCapacity{0};
    u32              dsvPeakUsed{0};
    u32              srvUsed{0};
    u32              srvCapacity{0};
    u32              srvPeakUsed{0};
};

class GraphicsDevice final : public NonCopyable {
public:
    GraphicsDevice();
    ~GraphicsDevice();

    [[nodiscard]] bool initialize(const GraphicsDeviceDesc& desc);
    bool shutdown();

    [[nodiscard]] bool resize(u32 width, u32 height);

    bool beginFrame(const math::Vec4& clearColor);
    bool endFrame();
    bool waitIdle();
    [[nodiscard]] GraphicsBackendState state() const noexcept;
    [[nodiscard]] GraphicsFailure failure() const noexcept;
    [[nodiscard]] GraphicsDiagnostics diagnostics() const;
    // Diagnostic runs only: "SEVERITY #id: text" for stored messages at or above
    // WARNING (includeWarnings) or ERROR severity. Empty without an InfoQueue.
    [[nodiscard]] std::vector<std::string> diagnosticMessages(bool includeWarnings = true) const;
    bool injectFailureOnce(GraphicsFault operation) noexcept;
    [[nodiscard]] u64 submittedFrameNumber() const noexcept;
    // Bounded completed-sample queue; drain every frame and after waitIdle().
    [[nodiscard]] std::vector<GpuFrameProfile> takeCompletedGpuProfiles();
    [[nodiscard]] u64 droppedGpuProfileCount() const noexcept;

    void setVSync(bool enabled) noexcept { m_vsync = enabled; }
    [[nodiscard]] bool isVSyncEnabled() const noexcept { return m_vsync; }
    [[nodiscard]] bool isTearingSupported() const noexcept;

    // Allocates aligned upload memory valid for the current frame-in-flight.
    // Returns an invalid allocation (gpuAddress == 0) on overflow or invalid arguments.
    [[nodiscard]] FrameUploadAllocation allocateFrameUpload(usize sizeBytes, usize alignment = 256);

    [[nodiscard]] UploadArenaStats currentUploadArenaStats() const noexcept;
    [[nodiscard]] GraphicsMemoryStats queryMemoryStats() const noexcept;
    [[nodiscard]] GpuFrameProfile lastCompletedGpuProfile() const noexcept;
    [[nodiscard]] bool isGpuProfilingActive() const noexcept;
    [[nodiscard]] u64 gpuTimestampFrequencyHz() const noexcept;
    [[nodiscard]] u32 pendingDeferredResourceCount() const noexcept;

    // Reads back RGBA8 pixels from the current render target (useful for tests/screenshots)
    [[nodiscard]] bool readBackbufferRGBA8(std::vector<u32>& outPixels, u32& outWidth, u32& outHeight);

    [[nodiscard]] u32 width() const noexcept { return m_width; }
    [[nodiscard]] u32 height() const noexcept { return m_height; }
    [[nodiscard]] bool isWarpAdapter() const noexcept { return m_isWarp; }
    [[nodiscard]] const std::string& adapterName() const noexcept { return m_adapterName; }

    struct Impl;
    [[nodiscard]] Impl* impl() noexcept { return m_impl.get(); }
    [[nodiscard]] const Impl* impl() const noexcept { return m_impl.get(); }
    [[nodiscard]] const std::shared_ptr<Impl>& sharedImpl() const noexcept { return m_impl; }

private:
    u32                   m_width{0};
    u32                   m_height{0};
    bool                  m_vsync{true};
    bool                  m_isWarp{false};
    std::string           m_adapterName;
    std::shared_ptr<Impl> m_impl;
};

} // namespace agi
