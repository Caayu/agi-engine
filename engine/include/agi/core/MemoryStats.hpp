#pragma once

#include "agi/core/BuildConfig.hpp"
#include "agi/core/Types.hpp"

namespace agi {

struct CpuMemorySnapshot {
    u64 totalAllocations{0};
    u64 totalDeallocations{0};
    u64 totalBytesAllocated{0};
    u64 totalBytesFreed{0};
    u64 liveBytes{0};
    u64 peakLiveBytes{0};
};

struct CpuMemoryDelta {
    u64 allocations{0};
    u64 deallocations{0};
    u64 bytesAllocated{0};
    u64 bytesFreed{0};
};

struct CpuFrameMemoryStats {
    u64 frameAllocations{0};
    u64 frameDeallocations{0};
    u64 frameBytesAllocated{0};
    u64 frameBytesFreed{0};
    u64 liveBytes{0};
    u64 peakLiveBytes{0};
    u64 cumulativeAllocations{0};
};

class MemoryTracker {
public:
    [[nodiscard]] static constexpr bool isEnabled() noexcept { return kProfilingEnabled; }

    // Frame lifecycle and lastFrameStats() are coordinator-thread-only.
    // captureSnapshot() is race-free but not a transactional multi-field snapshot.
    static void beginFrame() noexcept;
    static void endFrame() noexcept;
    static void resetPeak() noexcept;

    [[nodiscard]] static CpuMemorySnapshot captureSnapshot() noexcept;
    [[nodiscard]] static CpuMemoryDelta diff(const CpuMemorySnapshot& before, const CpuMemorySnapshot& after) noexcept;
    [[nodiscard]] static CpuFrameMemoryStats lastFrameStats() noexcept;

    // Internal hooks invoked by replaceable operator new / delete when AGI_ENABLE_PROFILING == 1
    static void recordAllocation(usize bytes) noexcept;
    static void recordDeallocation(usize bytes) noexcept;
};

} // namespace agi
