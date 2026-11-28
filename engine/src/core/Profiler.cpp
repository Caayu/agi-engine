#include "agi/core/Profiler.hpp"
#include <algorithm>
#include <atomic>
#include <limits>
#include <mutex>
#ifdef _WIN32
#include <Windows.h>
#else
#include <chrono>
#endif

namespace agi {
namespace {
constexpr u16 invalid = UINT16_MAX;
#if AGI_ENABLE_PROFILING
struct RawZone {
    u64 total{0}, self{0}, minimum{UINT64_MAX}, maximum{0}, calls{0};
};
enum class BankState : u8 { Free, Writing, Published };
struct Bank {
    std::atomic<BankState> state{BankState::Free};
    std::atomic<u64> epoch{0};
    std::array<RawZone, kProfileZoneCount> zones{};
};
struct Producer {
    u64 generation{0};
    bool reserved{false}; // registry mutex only
    std::atomic<bool> active{false};
    std::atomic<u64> writingEpoch{0};
    std::array<Bank, CpuProfiler::kBanksPerProducer> banks{};
};
struct Frame {
    CpuFrameProfile profile{};
    std::array<std::array<u64, CpuProfiler::kMaxProducers>, kProfileZoneCount> contributors{};
    bool closed{false};
};
// Scopes lost in one retained epoch (v0.5.1). Producers add without the
// registry mutex; the coordinator re-tags the cell when the history slot is
// given to a new epoch.
struct DropCell {
    std::atomic<u64> epoch{0};
    std::atomic<u64> count{0};
};
struct Registry {
    std::mutex mutex;
    std::array<Producer, CpuProfiler::kMaxProducers> producers{};
    std::array<Frame, CpuProfiler::kMaxHistoryFrames> frames{};
    std::array<DropCell, CpuProfiler::kMaxHistoryFrames> drops{};
    std::atomic<u64> epoch{0};
    std::atomic<u64> dropped{0}; // every loss since the last resetHistory(), whatever its epoch
    u64 nextGeneration{0};
    u64 expired{0};
    u64 lastClosed{0};
    u64 firstEpoch{1};
};
Registry& registry() { static Registry r; return r; }
// A lost scope counts against the epoch it was meant for, and only that one:
// a loss before the first frame (epoch 0) or in an epoch no longer retained
// has no frame to mark and stays in the cumulative counter alone. If the
// history slot is handed to a new epoch between the check and the add (a
// producer 128 frames late), the new frame is marked instead: the error is on
// the side of "incomplete", never of claiming an exactness that was lost.
void recordDrop(u64 epoch) noexcept {
    auto& r = registry();
    r.dropped.fetch_add(1, std::memory_order_relaxed);
    if (!epoch) return;
    auto& cell = r.drops[epoch % CpuProfiler::kMaxHistoryFrames];
    if (cell.epoch.load(std::memory_order_acquire) == epoch) cell.count.fetch_add(1, std::memory_order_relaxed);
}
Frame* findFrame(Registry& r, u64 epoch) {
    auto& f = r.frames[epoch % CpuProfiler::kMaxHistoryFrames];
    return epoch && f.profile.frameNumber == epoch ? &f : nullptr;
}
struct StackEntry { u16 zone; u64 children; };
struct ThreadState {
    Producer* producer{nullptr};
    Bank* writing{nullptr};
    u64 explicitEpoch{0};
    u16 depth{0};
    std::array<StackEntry, CpuProfiler::kMaxScopeDepth> stack{};
    ThreadState() {
        auto& r = registry();
        std::scoped_lock lock(r.mutex);
        for (auto& p : r.producers) {
            if (!p.reserved) {
                p.reserved = true;
                p.generation = ++r.nextGeneration;
                p.active.store(true, std::memory_order_release);
                producer = &p;
                break;
            }
        }
    }
    bool publish() noexcept {
        if (depth) return false;
        if (writing) {
            writing->state.store(BankState::Published, std::memory_order_release);
            writing = nullptr;
        }
        if (producer) producer->writingEpoch.store(0, std::memory_order_release);
        return true;
    }
    Bank* acquire(u64 epoch) noexcept {
        if (!producer || !epoch) return nullptr;
        if (writing && writing->epoch != epoch) publish();
        if (writing) return writing;
        producer->writingEpoch.store(epoch, std::memory_order_release);
        for (auto& b : producer->banks) {
            // Sole producer, only consumer can change Published -> Free.
            if (b.state.load(std::memory_order_acquire) == BankState::Free) {
                b.state.store(BankState::Writing, std::memory_order_relaxed);
                b.epoch = epoch;
                b.zones = {};
                writing = &b;
                return writing;
            }
        }
        return nullptr; // drop newest, never overwrite unacknowledged data
    }
    ~ThreadState() {
        publish();
        if (producer) producer->active.store(false, std::memory_order_release);
    }
};
ThreadState& threadState() { thread_local ThreadState tls; return tls; }
void collectLocked(Registry& r) {
    for (auto& f : r.frames) f.profile.pendingProducers = 0;
    for (usize pi = 0; pi < r.producers.size(); ++pi) {
        auto& p = r.producers[pi];
        if (!p.reserved) continue;
        const bool active = p.active.load(std::memory_order_acquire);
        for (auto& b : p.banks) {
            if (b.state.load(std::memory_order_acquire) != BankState::Published) continue;
            if (auto* f = findFrame(r, b.epoch)) {
                if (f->closed) f->profile.lateData = true;
                for (usize z = 0; z < kProfileZoneCount; ++z) {
                    const auto& src = b.zones[z];
                    if (!src.calls) continue;
                    auto& dst = f->profile.zones[z];
                    const f64 minUs = CpuProfiler::ticksToMicroseconds(src.minimum);
                    dst.minUs = dst.callCount ? std::min(dst.minUs, minUs) : minUs;
                    dst.maxUs = std::max(dst.maxUs, CpuProfiler::ticksToMicroseconds(src.maximum));
                    dst.totalUs += CpuProfiler::ticksToMicroseconds(src.total);
                    dst.selfUs += CpuProfiler::ticksToMicroseconds(src.self);
                    dst.callCount += src.calls;
                    if (f->contributors[z][pi] != p.generation) {
                        ++dst.contributingThreads; f->contributors[z][pi] = p.generation;
                    }
                }
            } else ++r.expired;
            b.state.store(BankState::Free, std::memory_order_release); // acknowledgment
        }
        const u64 pending = p.writingEpoch.load(std::memory_order_acquire);
        // Recheck ownership after harvesting: publication can race the first scan.
        // Atomic epoch metadata is safe to read even while a bank is Writing.
        for (auto& f : r.frames) {
            const u64 e = f.profile.frameNumber;
            if (!e) continue;
            bool owns = pending == e;
            for (auto& b : p.banks) {
                if (b.state.load(std::memory_order_acquire) != BankState::Free &&
                    b.epoch.load(std::memory_order_acquire) == e) owns = true;
            }
            if (owns) ++f.profile.pendingProducers;
        }
        if (!active) {
            bool empty = true;
            for (auto& b : p.banks) empty &= b.state.load(std::memory_order_acquire) == BankState::Free;
            if (empty) p.reserved = false;
        }
    }
    // Loss is per epoch (v0.5.1): a frame is incomplete when a scope meant for
    // it was dropped, including one dropped after it closed. Losses of other
    // epochs, or from before the first frame, do not mark it. Never silently
    // claim exactness.
    for (auto& f : r.frames) {
        const u64 e = f.profile.frameNumber;
        u64 lost = 0;
        if (e) {
            const auto& cell = r.drops[e % CpuProfiler::kMaxHistoryFrames];
            if (cell.epoch.load(std::memory_order_acquire) == e) lost = cell.count.load(std::memory_order_relaxed);
        }
        f.profile.droppedScopes = lost;
        f.profile.complete = f.closed && !f.profile.pendingProducers && !lost;
    }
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


u64 CpuProfiler::currentEpoch() noexcept {
#if AGI_ENABLE_PROFILING
    return registry().epoch.load(std::memory_order_acquire);
#else
    return 0;
#endif
}
bool CpuProfiler::beginThreadEpoch(u64 epoch) noexcept {
#if AGI_ENABLE_PROFILING
    auto& tls = threadState();
    if (!epoch || !tls.publish()) return false;
    tls.explicitEpoch = epoch;
    return tls.acquire(epoch) != nullptr;
#else
    (void)epoch; return true;
#endif
}
bool CpuProfiler::publishThread() noexcept {
#if AGI_ENABLE_PROFILING
    auto& tls = threadState();
    if (!tls.publish()) return false;
    tls.explicitEpoch = 0;
#endif
    return true;
}
u16 CpuProfiler::enterZone(ProfileZoneId zone) noexcept {
#if AGI_ENABLE_PROFILING
    if (static_cast<usize>(zone) >= kProfileZoneCount) return invalid;
    auto& tls = threadState();
    u64 target = 0;
    if (tls.depth == 0) {
        target = tls.explicitEpoch ? tls.explicitEpoch : currentEpoch();
        tls.acquire(target);
    }
    if (!tls.writing || tls.depth == kMaxScopeDepth) {
        recordDrop(tls.writing ? tls.writing->epoch.load(std::memory_order_relaxed) : target);
        return invalid;
    }
    const u16 token = tls.depth++;
    tls.stack[token] = {static_cast<u16>(zone), 0};
    return token;
#else
    (void)zone; return invalid;
#endif
}
void CpuProfiler::exitZone(ProfileZoneId zone, u16 token, u64 ticks) noexcept {
#if AGI_ENABLE_PROFILING
    if (token == invalid) return;
    auto& tls = threadState();
    if (!tls.writing || tls.depth != token + 1 || tls.stack[token].zone != static_cast<u16>(zone)) {
        recordDrop(tls.writing ? tls.writing->epoch.load(std::memory_order_relaxed) : 0); return;
    }
    auto& raw = tls.writing->zones[static_cast<usize>(zone)];
    const u64 children = tls.stack[token].children;
    // Inclusive counts every invocation, including recursion; exclusive is per instance.
    if (UINT64_MAX - raw.total < ticks || raw.calls == UINT64_MAX) {
        recordDrop(tls.writing->epoch.load(std::memory_order_relaxed));
    } else {
        raw.total += ticks;
        raw.self += ticks >= children ? ticks - children : 0;
        raw.minimum = std::min(raw.minimum, ticks);
        raw.maximum = std::max(raw.maximum, ticks);
        ++raw.calls;
    }
    --tls.depth;
    if (tls.depth) {
        auto& parent = tls.stack[tls.depth - 1].children;
        parent = UINT64_MAX - parent < ticks ? UINT64_MAX : parent + ticks;
    }
#else
    (void)zone; (void)token; (void)ticks;
#endif
}
void CpuProfiler::beginFrame() noexcept {
#if AGI_ENABLE_PROFILING
    publishThread();
    auto& r = registry();
    std::scoped_lock lock(r.mutex);
    collectLocked(r);
    const u64 epoch = r.epoch.load(std::memory_order_relaxed) + 1;
    auto& f = r.frames[epoch % kMaxHistoryFrames];
    f = {};
    f.profile.frameNumber = epoch;
    for (usize z = 0; z < kProfileZoneCount; ++z) f.profile.zones[z].id = static_cast<ProfileZoneId>(z);
    // The loss cell is tagged before the epoch is published, so every producer
    // that can see the new epoch finds its cell.
    auto& cell = r.drops[epoch % kMaxHistoryFrames];
    cell.count.store(0, std::memory_order_relaxed);
    cell.epoch.store(epoch, std::memory_order_release);
    r.epoch.store(epoch, std::memory_order_release);
#endif
}
void CpuProfiler::endFrame() noexcept {
#if AGI_ENABLE_PROFILING
    publishThread();
    auto& r = registry();
    std::scoped_lock lock(r.mutex);
    collectLocked(r);
    r.lastClosed = r.epoch.load(std::memory_order_relaxed);
    if (auto* f = findFrame(r, r.lastClosed)) {
        f->closed = true;
        f->profile.complete = !f->profile.pendingProducers && !f->profile.droppedScopes;
    }
#endif
}
void CpuProfiler::collect() noexcept {
#if AGI_ENABLE_PROFILING
    auto& r = registry(); std::scoped_lock lock(r.mutex); collectLocked(r);
#endif
}
void CpuProfiler::resetHistory() noexcept {
#if AGI_ENABLE_PROFILING
    publishThread();
    auto& r = registry(); std::scoped_lock lock(r.mutex);
    collectLocked(r);
    for (auto& frame : r.frames) frame = {};
    for (auto& cell : r.drops) {
        cell.epoch.store(0, std::memory_order_relaxed);
        cell.count.store(0, std::memory_order_relaxed);
    }
    r.lastClosed = 0; r.expired = 0;
    r.firstEpoch = r.epoch.load(std::memory_order_relaxed) + 1;
    r.dropped.store(0, std::memory_order_relaxed);
#endif
}
u64 CpuProfiler::droppedScopeCount() noexcept {
#if AGI_ENABLE_PROFILING
    return registry().dropped.load(std::memory_order_relaxed);
#else
    return 0;
#endif
}
u64 CpuProfiler::expiredBatchCount() noexcept {
#if AGI_ENABLE_PROFILING
    auto& r = registry(); std::scoped_lock lock(r.mutex); return r.expired;
#else
    return 0;
#endif
}
CpuFrameProfile CpuProfiler::lastFrameProfile() noexcept {
#if AGI_ENABLE_PROFILING
    auto& r = registry(); std::scoped_lock lock(r.mutex);
    if (auto* f = findFrame(r, r.lastClosed)) return f->profile;
#endif
    return {};
}
std::vector<CpuFrameProfile> CpuProfiler::recentHistory() {
#if AGI_ENABLE_PROFILING
    auto& r = registry(); std::scoped_lock lock(r.mutex);
    std::vector<CpuFrameProfile> out;
    const u64 last = r.epoch.load(std::memory_order_relaxed);
    const u64 first = std::max(r.firstEpoch, last >= kMaxHistoryFrames ? last - kMaxHistoryFrames + 1 : 1);
    for (u64 e = first; e <= last; ++e) if (auto* f = findFrame(r, e)) out.push_back(f->profile);
    return out;
#else
    return {};
#endif
}
} // namespace agi
