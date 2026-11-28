#include "agi/core/Profiler.hpp"
#include "agi/core/MemoryStats.hpp"
#include <array>
#include <atomic>
#include <barrier>
#include <cmath>
#include <iostream>
#include <thread>

using namespace agi;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++failures; } } while (false)
static void sample(ProfileZoneId zone, u64 ticks) {
    const auto token = CpuProfiler::enterZone(zone);
    CpuProfiler::exitZone(zone, token, ticks);
}
static bool ticksEqual(f64 us, u64 ticks) { return std::abs(us - CpuProfiler::ticksToMicroseconds(ticks)) < 1e-8; }

int main() {
    if constexpr (!CpuProfiler::isEnabled()) {
        CpuProfiler::beginFrame(); sample(ProfileZoneId::Frame, 100); CpuProfiler::endFrame();
        CHECK(CpuProfiler::lastFrameProfile().zone(ProfileZoneId::Frame).callCount == 0);
        return failures ? 1 : 0;
    }
    constexpr auto A = ProfileZoneId::SceneUpdate, B = ProfileZoneId::RenderPrep;
    CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
    auto a = CpuProfiler::enterZone(A);
    auto b = CpuProfiler::enterZone(B);
    auto inner = CpuProfiler::enterZone(A);
    CpuProfiler::exitZone(A, inner, 20); CpuProfiler::exitZone(B, b, 60);
    CHECK(!CpuProfiler::publishThread()); // cannot publish a partial stack
    CpuProfiler::collect();
    CHECK(CpuProfiler::recentHistory().back().zone(A).callCount == 0);
    CpuProfiler::exitZone(A, a, 100); CpuProfiler::endFrame();
    auto f = CpuProfiler::lastFrameProfile();
    CHECK(f.complete); CHECK(f.zone(A).callCount == 2); CHECK(f.zone(B).callCount == 1);
    CHECK(ticksEqual(f.zone(A).totalUs, 120)); CHECK(ticksEqual(f.zone(A).selfUs, 60));
    CHECK(ticksEqual(f.zone(B).selfUs, 40)); CHECK(ticksEqual(f.zone(A).minUs, 20));
    CHECK(ticksEqual(f.zone(A).maxUs, 100));

    // The collector sees no partial tuple while a worker is paused after child exit.
    CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
    const u64 epoch = CpuProfiler::currentEpoch();
    std::barrier sync(2);
    std::thread worker([&] {
        CpuProfiler::beginThreadEpoch(epoch);
        auto parent = CpuProfiler::enterZone(A);
        sample(B, 30);
        sync.arrive_and_wait(); sync.arrive_and_wait();
        CpuProfiler::exitZone(A, parent, 90);
        // TLS exit publishes and leaves registry-owned storage alive.
    });
    sync.arrive_and_wait(); CpuProfiler::endFrame();
    f = CpuProfiler::lastFrameProfile();
    CHECK(!f.complete); CHECK(f.pendingProducers == 1);
    CHECK(f.zone(A).callCount == 0 && f.zone(B).callCount == 0);
    CpuProfiler::beginFrame(); sample(A, 7); CpuProfiler::endFrame();
    sync.arrive_and_wait(); worker.join(); CpuProfiler::collect();
    const auto history = CpuProfiler::recentHistory();
    CHECK(history.size() == 2); CHECK(history[0].frameNumber == epoch);
    CHECK(history[0].complete && history[0].lateData);
    CHECK(ticksEqual(history[0].zone(A).selfUs, 60));
    CHECK(history[1].zone(A).callCount == 1 && ticksEqual(history[1].zone(A).totalUs, 7));

    // Delayed consumer: all banks fill, newest batch drops, acknowledgment permits reuse.
    CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
    for (usize i = 0; i < CpuProfiler::kBanksPerProducer; ++i) {
        sample(A, 10); CHECK(CpuProfiler::publishThread());
    }
    sample(A, 99); CHECK(CpuProfiler::droppedScopeCount() == 1);
    CpuProfiler::collect(); sample(A, 20); CpuProfiler::endFrame();
    f = CpuProfiler::lastFrameProfile();
    CHECK(!f.complete && f.droppedScopes == 1); CHECK(f.zone(A).callCount == 4);
    CHECK(ticksEqual(f.zone(A).totalUs, 50));

    CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
    std::array<u16, CpuProfiler::kMaxScopeDepth + 1> stack{};
    for (auto& token : stack) token = CpuProfiler::enterZone(A);
    for (usize i = stack.size(); i-- > 0;) CpuProfiler::exitZone(A, stack[i], stack.size() - i);
    CpuProfiler::endFrame(); f = CpuProfiler::lastFrameProfile();
    CHECK(f.zone(A).callCount == CpuProfiler::kMaxScopeDepth); CHECK(f.droppedScopes == 1);

    // Independent producers, exact tuples/counts, explicit publish and repeated slot reuse.
    for (usize workers : {1u, 2u, 4u, 8u}) {
        CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
        const auto e = CpuProfiler::currentEpoch();
        std::vector<std::thread> threads;
        for (usize w = 0; w < workers; ++w) threads.emplace_back([e] {
            CpuProfiler::beginThreadEpoch(e);
            for (u32 i = 0; i < 1000; ++i) sample(ProfileZoneId::SceneUpdate, 42);
            CpuProfiler::publishThread();
        });
        for (auto& t : threads) t.join();
        CpuProfiler::endFrame(); f = CpuProfiler::lastFrameProfile();
        CHECK(f.complete); CHECK(f.zone(A).callCount == workers * 1000);
        CHECK(f.zone(A).contributingThreads == workers);
        CHECK(ticksEqual(f.zone(A).totalUs, workers * 42000));
        CHECK(ticksEqual(f.zone(A).minUs, 42) && ticksEqual(f.zone(A).maxUs, 42));
    }
    // Concurrent publish/acknowledge cycling with no barriers between producers and the
    // collector. Every observed snapshot must be a coherent tuple (total == calls*K,
    // min == max == K), and every scope is either harvested or counted as dropped.
    for (usize workers : {2u, 8u}) {
        constexpr u64 K = 17;
        constexpr u32 kBatches = 400, kPerBatch = 25;
        CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
        const auto e = CpuProfiler::currentEpoch();
        std::atomic<usize> done{0};
        std::vector<std::thread> threads;
        for (usize w = 0; w < workers; ++w) threads.emplace_back([&] {
            for (u32 b = 0; b < kBatches; ++b) {
                CpuProfiler::beginThreadEpoch(e);
                for (u32 i = 0; i < kPerBatch; ++i) sample(A, K);
                CpuProfiler::publishThread();
            }
            done.fetch_add(1, std::memory_order_release);
        });
        u64 observations = 0, lastCalls = 0;
        bool coherent = true, monotonic = true;
        auto observe = [&] {
            CpuProfiler::collect();
            for (const auto& snap : CpuProfiler::recentHistory()) {
                if (snap.frameNumber != e) continue;
                const auto& z = snap.zone(A);
                if (z.callCount) {
                    const f64 expected = CpuProfiler::ticksToMicroseconds(K) * static_cast<f64>(z.callCount);
                    coherent &= std::abs(z.totalUs - expected) <= 1e-9 * expected + 1e-9;
                    coherent &= std::abs(z.selfUs - expected) <= 1e-9 * expected + 1e-9;
                    coherent &= ticksEqual(z.minUs, K) && ticksEqual(z.maxUs, K);
                }
                monotonic &= z.callCount >= lastCalls;
                lastCalls = z.callCount;
                ++observations;
            }
        };
        while (done.load(std::memory_order_acquire) < workers) observe();
        for (auto& t : threads) t.join();
        CpuProfiler::endFrame(); observe();
        f = CpuProfiler::lastFrameProfile();
        CHECK(observations > 0); CHECK(coherent); CHECK(monotonic);
        CHECK(f.zone(A).callCount + CpuProfiler::droppedScopeCount() == workers * kBatches * kPerBatch);
        CHECK(f.complete == (CpuProfiler::droppedScopeCount() == 0));
        CHECK(f.pendingProducers == 0);
        std::cout << "concurrent cycling workers=" << workers << " harvested=" << f.zone(A).callCount
                  << " dropped=" << CpuProfiler::droppedScopeCount() << " observations=" << observations << '\n';
    }
    // Fixed producer limit: registration overflow drops explicitly, never grows the pool.
    CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
    std::barrier capacitySync(static_cast<std::ptrdiff_t>(CpuProfiler::kMaxProducers + 1));
    std::vector<std::thread> capacityWorkers;
    for (usize i = 0; i < CpuProfiler::kMaxProducers; ++i) capacityWorkers.emplace_back([&] {
        sample(A, 1);
        capacitySync.arrive_and_wait(); capacitySync.arrive_and_wait();
    });
    capacitySync.arrive_and_wait();
    CHECK(CpuProfiler::droppedScopeCount() == 1); // coordinator occupies one slot
    capacitySync.arrive_and_wait();
    for (auto& t : capacityWorkers) t.join();
    CpuProfiler::endFrame();
    CHECK(CpuProfiler::lastFrameProfile().zone(A).callCount == CpuProfiler::kMaxProducers - 1);

    CpuProfiler::resetHistory(); CpuProfiler::beginFrame(); sample(A, 1);
    const auto before = MemoryTracker::captureSnapshot();
    for (u32 i = 0; i < 1000; ++i) sample(A, 2);
    const auto delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    CHECK(delta.allocations == 0); CpuProfiler::endFrame();

    CpuProfiler::resetHistory(); CpuProfiler::beginFrame();
    const auto oldEpoch = CpuProfiler::currentEpoch();
    std::thread late([&] {
        CpuProfiler::beginThreadEpoch(oldEpoch); sample(A, 5);
        sync.arrive_and_wait(); sync.arrive_and_wait();
    });
    sync.arrive_and_wait(); CpuProfiler::endFrame();
    for (usize i = 0; i < CpuProfiler::kMaxHistoryFrames; ++i) {
        CpuProfiler::beginFrame(); CpuProfiler::endFrame();
    }
    sync.arrive_and_wait(); late.join(); CpuProfiler::collect();
    CHECK(CpuProfiler::expiredBatchCount() == 1);
    CHECK(CpuProfiler::lastFrameProfile().zone(A).callCount == 0);
    std::cout << "Profiler publication assertions: " << failures << '\n';
    return failures ? 1 : 0;
}
