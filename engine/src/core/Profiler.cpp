#include "agi/core/Profiler.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <mutex>

#ifdef _WIN32
#include <Windows.h>
#else
#include <chrono>
#endif

namespace agi {

namespace {

constexpr u16 kInvalidZoneIndex = std::numeric_limits<u16>::max();
constexpr u64 kUnsetMinTicks    = std::numeric_limits<u64>::max();

struct RawZoneSnapshot {
    u64  totalTicks{0};
    u64  childTicks{0};
    u64  minTicks{kUnsetMinTicks};
    u64  maxTicks{0};
    u32  callCount{0};
    bool hasSample{false};

    void reset() noexcept {
        totalTicks = 0;
        childTicks = 0;
        minTicks   = kUnsetMinTicks;
        maxTicks   = 0;
        callCount  = 0;
        hasSample  = false;
    }
};

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324) // Intentional cache-line alignment padding
#endif

// Cache-line-isolated lock-free accumulator owned by one thread and harvested
// atomically by beginFrame(), endFrame(), or thread destruction.
struct alignas(64) AtomicZoneAccumulator {
    std::atomic<u64> totalTicks{0};
    std::atomic<u64> childTicks{0};
    std::atomic<u64> minTicks{kUnsetMinTicks};
    std::atomic<u64> maxTicks{0};
    std::atomic<u32> callCount{0};
    u32              reservedPadding{0};
    u64              cacheLinePadding[3]{};

    static_assert(std::atomic<u64>::is_always_lock_free,
                  "AtomicZoneAccumulator requires lock-free 64-bit atomics.");
    static_assert(std::atomic<u32>::is_always_lock_free,
                  "AtomicZoneAccumulator requires lock-free 32-bit atomics.");

    void reset() noexcept {
        totalTicks.store(0u, std::memory_order_relaxed);
        childTicks.store(0u, std::memory_order_relaxed);
        minTicks.store(kUnsetMinTicks, std::memory_order_relaxed);
        maxTicks.store(0u, std::memory_order_relaxed);
        callCount.store(0u, std::memory_order_relaxed);
    }

    [[nodiscard]] RawZoneSnapshot exchangeAndReset() noexcept {
        RawZoneSnapshot snap{};
        // Acquire on callCount pairs with release in exitZone() for completed scopes.
        snap.callCount  = callCount.exchange(0u, std::memory_order_acquire);
        snap.totalTicks = totalTicks.exchange(0u, std::memory_order_relaxed);
        snap.childTicks = childTicks.exchange(0u, std::memory_order_relaxed);
        snap.minTicks   = minTicks.exchange(kUnsetMinTicks, std::memory_order_relaxed);
        snap.maxTicks   = maxTicks.exchange(0u, std::memory_order_relaxed);
        snap.hasSample  = (snap.callCount > 0u) ||
                          (snap.totalTicks > 0u) ||
                          (snap.minTicks != kUnsetMinTicks);
        return snap;
    }
};

struct ThreadLocalProfilerState;

struct ProfilerRegistry {
    std::mutex                                          mutex;
    std::vector<ThreadLocalProfilerState*>              activeThreads;
    std::array<RawZoneSnapshot, kProfileZoneCount>      exitedThreadCarryover{};
    std::array<u32, kProfileZoneCount>                  exitedThreadContributors{};

    u64                                                 frameCounter{0};
    CpuFrameProfile                                     lastFrame{};
    std::array<CpuFrameProfile, CpuProfiler::kMaxHistoryFrames> history{};
    usize                                               historyWriteIndex{0};
    usize                                               historyCount{0};

    ProfilerRegistry() {
        for (usize i = 0; i < kProfileZoneCount; ++i) {
            lastFrame.zones[i].id = static_cast<ProfileZoneId>(i);
        }
    }
};

const std::shared_ptr<ProfilerRegistry>& sharedRegistry() {
    static const std::shared_ptr<ProfilerRegistry> instance = std::make_shared<ProfilerRegistry>();
    return instance;
}

void mergeZoneInto(
    RawZoneSnapshot& dst,
    u32& dstContributors,
    const RawZoneSnapshot& src) noexcept {

    dst.totalTicks += src.totalTicks;
    dst.childTicks += src.childTicks;
    dst.callCount  += src.callCount;

    if (src.minTicks != kUnsetMinTicks) {
        dst.minTicks = std::min(dst.minTicks, src.minTicks);
    }
    if (src.hasSample) {
        dst.maxTicks  = std::max(dst.maxTicks, src.maxTicks);
        dst.hasSample = true;
    }
    if (src.callCount > 0u || src.hasSample) {
        ++dstContributors;
    }
}

struct alignas(64) ThreadLocalProfilerState {
    std::shared_ptr<ProfilerRegistry>                    registry;
    // Thread-private hierarchy state: never accessed by beginFrame/endFrame/other threads.
    std::array<u32, kProfileZoneCount>                   localRecursionDepth{};
    u16                                                  localActiveZone{kInvalidZoneIndex};
    // Published lock-free accumulators shared with frame harvesting.
    std::array<AtomicZoneAccumulator, kProfileZoneCount> zones{};

    ThreadLocalProfilerState()
        : registry(sharedRegistry()) {
        std::scoped_lock lock(registry->mutex);
        registry->activeThreads.push_back(this);
    }

    ~ThreadLocalProfilerState() {
        if (!registry) {
            return;
        }
        std::scoped_lock lock(registry->mutex);
        for (usize i = 0; i < kProfileZoneCount; ++i) {
            const RawZoneSnapshot snap = zones[i].exchangeAndReset();
            mergeZoneInto(
                registry->exitedThreadCarryover[i],
                registry->exitedThreadContributors[i],
                snap
            );
        }
        std::erase(registry->activeThreads, this);
    }
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#if AGI_ENABLE_PROFILING
ThreadLocalProfilerState& threadState() {
    thread_local ThreadLocalProfilerState state{};
    return state;
}
#endif

} // namespace

u64 CpuProfiler::readTicks() noexcept {
#ifdef _WIN32
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return static_cast<u64>(counter.QuadPart);
#else
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
#endif
}

u64 CpuProfiler::tickFrequencyHz() noexcept {
#ifdef _WIN32
    static const u64 freq = []() noexcept -> u64 {
        LARGE_INTEGER f{};
        if (QueryPerformanceFrequency(&f) && f.QuadPart > 0) {
            return static_cast<u64>(f.QuadPart);
        }
        return 10000000ULL;
    }();
    return freq;
#else
    return 1000000000ULL;
#endif
}

f64 CpuProfiler::ticksToMicroseconds(u64 ticks) noexcept {
    const u64 freq = tickFrequencyHz();
    return (freq > 0u) ? (static_cast<f64>(ticks) * 1000000.0 / static_cast<f64>(freq)) : 0.0;
}

u16 CpuProfiler::enterZone(ProfileZoneId zone) noexcept {
#if AGI_ENABLE_PROFILING
    const auto idx = static_cast<u16>(zone);
    if (idx >= kProfileZoneCount) {
        return kInvalidZoneIndex;
    }
    ThreadLocalProfilerState& tls = threadState();
    const u16 prev                = tls.localActiveZone;
    tls.localActiveZone           = idx;
    ++tls.localRecursionDepth[idx];
    return prev;
#else
    (void)zone;
    return kInvalidZoneIndex;
#endif
}

void CpuProfiler::exitZone(ProfileZoneId zone, u16 previousZone, u64 elapsedTicks) noexcept {
#if AGI_ENABLE_PROFILING
    const auto idx = static_cast<usize>(zone);
    if (idx >= kProfileZoneCount) {
        return;
    }
    ThreadLocalProfilerState& tls = threadState();

    u32& depth = tls.localRecursionDepth[idx];
    if (depth > 0u) {
        --depth;
    }
    const bool outermost = (depth == 0u);
    tls.localActiveZone  = previousZone;

    AtomicZoneAccumulator& acc = tls.zones[idx];
    if (outermost) {
        acc.totalTicks.fetch_add(elapsedTicks, std::memory_order_relaxed);
    }

    u64 curMin = acc.minTicks.load(std::memory_order_relaxed);
    while (elapsedTicks < curMin &&
           !acc.minTicks.compare_exchange_weak(
               curMin, elapsedTicks, std::memory_order_relaxed, std::memory_order_relaxed)) {
    }

    u64 curMax = acc.maxTicks.load(std::memory_order_relaxed);
    while (elapsedTicks > curMax &&
           !acc.maxTicks.compare_exchange_weak(
               curMax, elapsedTicks, std::memory_order_relaxed, std::memory_order_relaxed)) {
    }

    if (previousZone < kProfileZoneCount && previousZone != idx) {
        tls.zones[previousZone].childTicks.fetch_add(elapsedTicks, std::memory_order_relaxed);
    }

    acc.callCount.fetch_add(1u, std::memory_order_release);
#else
    (void)zone;
    (void)previousZone;
    (void)elapsedTicks;
#endif
}

void CpuProfiler::beginFrame() noexcept {
#if AGI_ENABLE_PROFILING
    const std::shared_ptr<ProfilerRegistry> reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);
    for (ThreadLocalProfilerState* tls : reg->activeThreads) {
        for (AtomicZoneAccumulator& z : tls->zones) {
            z.reset();
        }
    }
    for (usize i = 0; i < kProfileZoneCount; ++i) {
        reg->exitedThreadCarryover[i].reset();
        reg->exitedThreadContributors[i] = 0u;
    }
#endif
}

void CpuProfiler::endFrame() noexcept {
#if AGI_ENABLE_PROFILING
    const std::shared_ptr<ProfilerRegistry> reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);

    std::array<RawZoneSnapshot, kProfileZoneCount> combined = reg->exitedThreadCarryover;
    std::array<u32, kProfileZoneCount> contributors         = reg->exitedThreadContributors;

    for (ThreadLocalProfilerState* tls : reg->activeThreads) {
        for (usize i = 0; i < kProfileZoneCount; ++i) {
            const RawZoneSnapshot snap = tls->zones[i].exchangeAndReset();
            mergeZoneInto(combined[i], contributors[i], snap);
        }
    }

    for (usize i = 0; i < kProfileZoneCount; ++i) {
        reg->exitedThreadCarryover[i].reset();
        reg->exitedThreadContributors[i] = 0u;
    }

    CpuFrameProfile frame{};
    frame.frameNumber = ++reg->frameCounter;

    for (usize i = 0; i < kProfileZoneCount; ++i) {
        const RawZoneSnapshot& raw    = combined[i];
        CpuZoneStats& dst             = frame.zones[i];
        dst.id                        = static_cast<ProfileZoneId>(i);
        dst.callCount                 = raw.callCount;
        dst.contributingThreads       = contributors[i];

        if (raw.callCount > 0u || raw.hasSample) {
            const u64 selfTicks = (raw.totalTicks >= raw.childTicks)
                ? (raw.totalTicks - raw.childTicks) : 0u;
            dst.totalUs = ticksToMicroseconds(raw.totalTicks);
            dst.selfUs  = ticksToMicroseconds(selfTicks);
            dst.minUs   = (raw.minTicks != kUnsetMinTicks) ? ticksToMicroseconds(raw.minTicks) : 0.0;
            dst.maxUs   = ticksToMicroseconds(raw.maxTicks);
        }
    }

    reg->lastFrame                       = frame;
    reg->history[reg->historyWriteIndex] = frame;
    reg->historyWriteIndex               = (reg->historyWriteIndex + 1u) % kMaxHistoryFrames;
    reg->historyCount                    = std::min(reg->historyCount + 1u, kMaxHistoryFrames);
#endif
}

void CpuProfiler::resetHistory() noexcept {
#if AGI_ENABLE_PROFILING
    const std::shared_ptr<ProfilerRegistry> reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);
    reg->frameCounter      = 0;
    reg->historyWriteIndex = 0;
    reg->historyCount      = 0;
    reg->lastFrame         = CpuFrameProfile{};
    for (usize i = 0; i < kProfileZoneCount; ++i) {
        reg->lastFrame.zones[i].id = static_cast<ProfileZoneId>(i);
    }
#endif
}

CpuFrameProfile CpuProfiler::lastFrameProfile() noexcept {
#if AGI_ENABLE_PROFILING
    const std::shared_ptr<ProfilerRegistry> reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);
    return reg->lastFrame;
#else
    CpuFrameProfile empty{};
    for (usize i = 0; i < kProfileZoneCount; ++i) {
        empty.zones[i].id = static_cast<ProfileZoneId>(i);
    }
    return empty;
#endif
}

std::vector<CpuFrameProfile> CpuProfiler::recentHistory() {
#if AGI_ENABLE_PROFILING
    const std::shared_ptr<ProfilerRegistry> reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);
    std::vector<CpuFrameProfile> out;
    out.reserve(reg->historyCount);
    const usize start = (reg->historyCount < kMaxHistoryFrames) ? 0u : reg->historyWriteIndex;
    for (usize i = 0; i < reg->historyCount; ++i) {
        out.push_back(reg->history[(start + i) % kMaxHistoryFrames]);
    }
    return out;
#else
    return {};
#endif
}

} // namespace agi
