#include "agi/core/MemoryStats.hpp"
#include <atomic>

namespace agi {

namespace {

struct alignas(64) AtomicMemoryCounters {
    std::atomic<u64> totalAllocations{0};
    std::atomic<u64> totalDeallocations{0};
    std::atomic<u64> totalBytesAllocated{0};
    std::atomic<u64> totalBytesFreed{0};
    std::atomic<u64> liveBytes{0};
    std::atomic<u64> peakLiveBytes{0};
    u64              cacheLinePadding[2]{};
};

// Zero-initialized static storage (constinit) so allocation hooks are safe
// before dynamic initializers run and after static destructors complete.
constinit AtomicMemoryCounters g_counters{};
constinit CpuMemorySnapshot    g_frameBaseline{};
constinit CpuFrameMemoryStats  g_lastFrameStats{};

} // namespace

void MemoryTracker::recordAllocation(usize bytes) noexcept {
#if AGI_ENABLE_PROFILING
    g_counters.totalAllocations.fetch_add(1u, std::memory_order_relaxed);
    g_counters.totalBytesAllocated.fetch_add(static_cast<u64>(bytes), std::memory_order_relaxed);
    const u64 newLive = g_counters.liveBytes.fetch_add(static_cast<u64>(bytes), std::memory_order_relaxed) +
                        static_cast<u64>(bytes);

    u64 prevPeak = g_counters.peakLiveBytes.load(std::memory_order_relaxed);
    while (newLive > prevPeak &&
           !g_counters.peakLiveBytes.compare_exchange_weak(
               prevPeak, newLive, std::memory_order_relaxed, std::memory_order_relaxed)) {
    }
#else
    (void)bytes;
#endif
}

void MemoryTracker::recordDeallocation(usize bytes) noexcept {
#if AGI_ENABLE_PROFILING
    g_counters.totalDeallocations.fetch_add(1u, std::memory_order_relaxed);
    g_counters.totalBytesFreed.fetch_add(static_cast<u64>(bytes), std::memory_order_relaxed);

    const auto subBytes = static_cast<u64>(bytes);
    u64 currentLive = g_counters.liveBytes.load(std::memory_order_relaxed);
    for (;;) {
        const u64 nextLive = (currentLive >= subBytes) ? (currentLive - subBytes) : 0u;
        if (g_counters.liveBytes.compare_exchange_weak(
                currentLive, nextLive, std::memory_order_relaxed, std::memory_order_relaxed)) {
            break;
        }
    }
#else
    (void)bytes;
#endif
}

CpuMemorySnapshot MemoryTracker::captureSnapshot() noexcept {
#if AGI_ENABLE_PROFILING
    return CpuMemorySnapshot{
        .totalAllocations    = g_counters.totalAllocations.load(std::memory_order_relaxed),
        .totalDeallocations  = g_counters.totalDeallocations.load(std::memory_order_relaxed),
        .totalBytesAllocated = g_counters.totalBytesAllocated.load(std::memory_order_relaxed),
        .totalBytesFreed      = g_counters.totalBytesFreed.load(std::memory_order_relaxed),
        .liveBytes           = g_counters.liveBytes.load(std::memory_order_relaxed),
        .peakLiveBytes       = g_counters.peakLiveBytes.load(std::memory_order_relaxed)
    };
#else
    return {};
#endif
}

CpuMemoryDelta MemoryTracker::diff(const CpuMemorySnapshot& before, const CpuMemorySnapshot& after) noexcept {
    return CpuMemoryDelta{
        .allocations    = (after.totalAllocations >= before.totalAllocations)
                            ? (after.totalAllocations - before.totalAllocations) : 0u,
        .deallocations  = (after.totalDeallocations >= before.totalDeallocations)
                            ? (after.totalDeallocations - before.totalDeallocations) : 0u,
        .bytesAllocated = (after.totalBytesAllocated >= before.totalBytesAllocated)
                            ? (after.totalBytesAllocated - before.totalBytesAllocated) : 0u,
        .bytesFreed     = (after.totalBytesFreed >= before.totalBytesFreed)
                            ? (after.totalBytesFreed - before.totalBytesFreed) : 0u
    };
}

void MemoryTracker::beginFrame() noexcept {
#if AGI_ENABLE_PROFILING
    g_frameBaseline = captureSnapshot();
#endif
}

void MemoryTracker::endFrame() noexcept {
#if AGI_ENABLE_PROFILING
    const CpuMemorySnapshot now = captureSnapshot();
    const CpuMemoryDelta delta  = diff(g_frameBaseline, now);
    g_lastFrameStats = CpuFrameMemoryStats{
        .frameAllocations      = delta.allocations,
        .frameDeallocations    = delta.deallocations,
        .frameBytesAllocated   = delta.bytesAllocated,
        .frameBytesFreed       = delta.bytesFreed,
        .liveBytes             = now.liveBytes,
        .peakLiveBytes         = now.peakLiveBytes,
        .cumulativeAllocations = now.totalAllocations
    };
#endif
}

void MemoryTracker::resetPeak() noexcept {
#if AGI_ENABLE_PROFILING
    const u64 current = g_counters.liveBytes.load(std::memory_order_relaxed);
    g_counters.peakLiveBytes.store(current, std::memory_order_relaxed);
#endif
}

CpuFrameMemoryStats MemoryTracker::lastFrameStats() noexcept {
#if AGI_ENABLE_PROFILING
    return g_lastFrameStats;
#else
    return {};
#endif
}

} // namespace agi
