#include "agi/core/Profiler.hpp"

#include <algorithm>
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

struct RawZoneAccumulator {
    u64 totalTicks{0};
    u64 childTicks{0};
    u64 minTicks{std::numeric_limits<u64>::max()};
    u64 maxTicks{0};
    u32 callCount{0};
    u32 recursionDepth{0};

    void reset() noexcept {
        totalTicks     = 0;
        childTicks     = 0;
        minTicks       = std::numeric_limits<u64>::max();
        maxTicks       = 0;
        callCount      = 0;
        recursionDepth = 0;
    }
};

struct ThreadLocalProfilerState;

struct ProfilerRegistry {
    std::mutex                             mutex;
    std::vector<ThreadLocalProfilerState*> activeThreads;
    std::array<RawZoneAccumulator, kProfileZoneCount> exitedThreadCarryover{};
    std::array<u32, kProfileZoneCount>     exitedThreadContributors{};

    u64                                    frameCounter{0};
    CpuFrameProfile                        lastFrame{};
    std::array<CpuFrameProfile, CpuProfiler::kMaxHistoryFrames> history{};
    usize                                  historyWriteIndex{0};
    usize                                  historyCount{0};

    ProfilerRegistry() {
        for (usize i = 0; i < kProfileZoneCount; ++i) {
            lastFrame.zones[i].id = static_cast<ProfileZoneId>(i);
        }
    }
};

std::shared_ptr<ProfilerRegistry>& sharedRegistry() {
    static std::shared_ptr<ProfilerRegistry> instance = std::make_shared<ProfilerRegistry>();
    return instance;
}

void mergeZoneInto(
    RawZoneAccumulator& dst,
    u32& dstContributors,
    const RawZoneAccumulator& src) noexcept {

    if (src.callCount == 0u) {
        return;
    }
    dst.totalTicks += src.totalTicks;
    dst.childTicks += src.childTicks;
    dst.minTicks    = std::min(dst.minTicks, src.minTicks);
    dst.maxTicks    = std::max(dst.maxTicks, src.maxTicks);
    dst.callCount  += src.callCount;
    ++dstContributors;
}

struct ThreadLocalProfilerState {
    std::shared_ptr<ProfilerRegistry>                 registry;
    std::array<RawZoneAccumulator, kProfileZoneCount> zones{};
    u16                                               activeZone{kInvalidZoneIndex};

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
            mergeZoneInto(
                registry->exitedThreadCarryover[i],
                registry->exitedThreadContributors[i],
                zones[i]
            );
        }
        std::erase(registry->activeThreads, this);
    }
};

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
    const u16 prev                = tls.activeZone;
    tls.activeZone                = idx;
    ++tls.zones[idx].recursionDepth;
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
    RawZoneAccumulator& acc       = tls.zones[idx];

    if (acc.recursionDepth > 0u) {
        --acc.recursionDepth;
    }
    if (acc.recursionDepth == 0u) {
        acc.totalTicks += elapsedTicks;
    }

    ++acc.callCount;
    acc.minTicks = std::min(acc.minTicks, elapsedTicks);
    acc.maxTicks = std::max(acc.maxTicks, elapsedTicks);

    if (previousZone < kProfileZoneCount && previousZone != idx) {
        tls.zones[previousZone].childTicks += elapsedTicks;
    }
    tls.activeZone = previousZone;
#else
    (void)zone;
    (void)previousZone;
    (void)elapsedTicks;
#endif
}

void CpuProfiler::beginFrame() noexcept {
#if AGI_ENABLE_PROFILING
    auto& reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);
    for (ThreadLocalProfilerState* tls : reg->activeThreads) {
        for (RawZoneAccumulator& z : tls->zones) {
            const u32 preservedRecursion = z.recursionDepth;
            z.reset();
            z.recursionDepth = preservedRecursion;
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
    auto& reg = sharedRegistry();
    std::scoped_lock lock(reg->mutex);

    std::array<RawZoneAccumulator, kProfileZoneCount> combined = reg->exitedThreadCarryover;
    std::array<u32, kProfileZoneCount> contributors            = reg->exitedThreadContributors;

    for (ThreadLocalProfilerState* tls : reg->activeThreads) {
        for (usize i = 0; i < kProfileZoneCount; ++i) {
            mergeZoneInto(combined[i], contributors[i], tls->zones[i]);
            const u32 preservedRecursion = tls->zones[i].recursionDepth;
            tls->zones[i].reset();
            tls->zones[i].recursionDepth = preservedRecursion;
        }
    }

    for (usize i = 0; i < kProfileZoneCount; ++i) {
        reg->exitedThreadCarryover[i].reset();
        reg->exitedThreadContributors[i] = 0u;
    }

    CpuFrameProfile frame{};
    frame.frameNumber = ++reg->frameCounter;

    for (usize i = 0; i < kProfileZoneCount; ++i) {
        const RawZoneAccumulator& raw = combined[i];
        CpuZoneStats& dst             = frame.zones[i];
        dst.id                        = static_cast<ProfileZoneId>(i);
        dst.callCount                 = raw.callCount;
        dst.contributingThreads       = contributors[i];

        if (raw.callCount > 0u) {
            const u64 selfTicks = (raw.totalTicks >= raw.childTicks)
                ? (raw.totalTicks - raw.childTicks) : 0u;
            dst.totalUs = ticksToMicroseconds(raw.totalTicks);
            dst.selfUs  = ticksToMicroseconds(selfTicks);
            dst.minUs   = ticksToMicroseconds(raw.minTicks);
            dst.maxUs   = ticksToMicroseconds(raw.maxTicks);
        }
    }

    reg->lastFrame                         = frame;
    reg->history[reg->historyWriteIndex]   = frame;
    reg->historyWriteIndex                 = (reg->historyWriteIndex + 1u) % kMaxHistoryFrames;
    reg->historyCount                      = std::min(reg->historyCount + 1u, kMaxHistoryFrames);
#endif
}

void CpuProfiler::resetHistory() noexcept {
#if AGI_ENABLE_PROFILING
    auto& reg = sharedRegistry();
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
    auto& reg = sharedRegistry();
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
    auto& reg = sharedRegistry();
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
