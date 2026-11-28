#pragma once

#include "agi/core/BuildConfig.hpp"
#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include <array>
#include <string_view>
#include <vector>

namespace agi {

enum class ProfileZoneId : u16 {
    Frame = 0,
    SceneUpdate,
    PhysicsBroadphase,
    PhysicsNarrowphase,
    PhysicsSolver,
    PhysicsSync,
    RenderPrep,
    ShadowPass,
    ForwardPass,
    CommandSubmission,
    FenceWait,
    Count
};

inline constexpr usize kProfileZoneCount = static_cast<usize>(ProfileZoneId::Count);

[[nodiscard]] constexpr std::string_view profileZoneName(ProfileZoneId zone) noexcept {
    switch (zone) {
        case ProfileZoneId::Frame:              return "Frame";
        case ProfileZoneId::SceneUpdate:        return "SceneUpdate";
        case ProfileZoneId::PhysicsBroadphase:  return "PhysicsBroadphase";
        case ProfileZoneId::PhysicsNarrowphase: return "PhysicsNarrowphase";
        case ProfileZoneId::PhysicsSolver:      return "PhysicsSolver";
        case ProfileZoneId::PhysicsSync:        return "PhysicsSync";
        case ProfileZoneId::RenderPrep:         return "RenderPrep";
        case ProfileZoneId::ShadowPass:         return "ShadowPass";
        case ProfileZoneId::ForwardPass:        return "ForwardPass";
        case ProfileZoneId::CommandSubmission:  return "CommandSubmission";
        case ProfileZoneId::FenceWait:          return "FenceWait";
        case ProfileZoneId::Count:              break;
    }
    return "Unknown";
}

struct CpuZoneStats {
    ProfileZoneId id{ProfileZoneId::Frame};
    f64           totalUs{0.0};
    f64           selfUs{0.0};
    f64           minUs{0.0};
    f64           maxUs{0.0};
    u32           callCount{0};
    u32           contributingThreads{0};
};

struct CpuFrameProfile {
    u64                                         frameNumber{0};
    std::array<CpuZoneStats, kProfileZoneCount> zones{};

    [[nodiscard]] const CpuZoneStats& zone(ProfileZoneId id) const noexcept {
        const auto idx = static_cast<usize>(id);
        return zones[(idx < kProfileZoneCount) ? idx : 0u];
    }
};

// ============================================================================
// CpuProfiler — Synchronization & Metric Publication Contract
// ============================================================================
// 1. Lock-Free Scope Path (enterZone / exitZone / AGI_PROFILE_SCOPE):
//    - Zero locks and zero heap allocations per scope after one-time thread_local
//      registration on a thread's first profiled scope.
//    - Scope nesting state (active zone stack index & per-zone recursion depth) is
//      strictly private to the owning thread and never accessed cross-thread.
//    - Completed scope metrics (totalTicks, childTicks, minTicks, maxTicks, callCount)
//      are published into cache-line-aligned lock-free std::atomic accumulators.
//
// 2. Frame Lifecycle & Readers (beginFrame / endFrame / lastFrameProfile / recentHistory):
//    - Registry mutations, thread registration/exit carryover, and history reads are
//      serialized by an internal mutex; they are memory-safe (data-race-free) even when
//      background threads execute AGI_PROFILE_SCOPE concurrently with beginFrame/endFrame.
//    - A single coordinator thread (main loop) should sequence beginFrame() -> endFrame().
//
// 3. Attribution Semantics & Known Boundary Limitations:
//    - Frame-synchronized workers (all scopes opened after beginFrame() and closed
//      before endFrame()) yield coherent per-zone counts/inclusive timings.
//      Mutual recursion across zone IDs does not provide exact self time.
//    - Free-running background threads crossing frame boundaries remain race-free, with:
//      (a) beginFrame() resetting unharvested inter-frame accumulators;
//      (b) scopes spanning frames are not split by time; fields are collected
//          independently while exitZone() publishes them (selfUs is clamped);
//      (c) an exitZone() racing at the exact instant of endFrame() potentially splitting
//          individual atomic counter updates across frame N and frame N+1 without losing
//          cumulative calls or ticks across consecutive endFrame() harvests ONLY
//          when no beginFrame() resets intervene. Min/max are not transactional;
//      (d) totalUs/selfUs representing aggregate CPU work summed across threads.
//    - These limitations block exact asynchronous frame attribution. See
//      docs/adr/0002-profiler-publication.md before integrating a Job System.
class CpuProfiler {
public:
    static constexpr usize kMaxHistoryFrames = 128;

    [[nodiscard]] static constexpr bool isEnabled() noexcept { return kProfilingEnabled; }

    static void beginFrame() noexcept;
    static void endFrame() noexcept;
    static void resetHistory() noexcept;

    [[nodiscard]] static u64 readTicks() noexcept;
    [[nodiscard]] static u64 tickFrequencyHz() noexcept;
    [[nodiscard]] static f64 ticksToMicroseconds(u64 ticks) noexcept;

    [[nodiscard]] static CpuFrameProfile lastFrameProfile() noexcept;
    [[nodiscard]] static std::vector<CpuFrameProfile> recentHistory();

    // Low-overhead thread-local scope hooks (invoked by ProfileScope when AGI_ENABLE_PROFILING == 1)
    [[nodiscard]] static u16 enterZone(ProfileZoneId zone) noexcept;
    static void exitZone(ProfileZoneId zone, u16 previousZone, u64 elapsedTicks) noexcept;
};

class ProfileScope final : public NonCopyable {
public:
    explicit ProfileScope(ProfileZoneId zone) noexcept
#if AGI_ENABLE_PROFILING
        : m_zone(zone)
        , m_previousZone(CpuProfiler::enterZone(zone))
        , m_startTicks(CpuProfiler::readTicks())
#endif
    {
#if !AGI_ENABLE_PROFILING
        (void)zone;
#endif
    }

    ~ProfileScope() noexcept {
#if AGI_ENABLE_PROFILING
        const u64 endTicks = CpuProfiler::readTicks();
        const u64 elapsed  = (endTicks >= m_startTicks) ? (endTicks - m_startTicks) : 0u;
        CpuProfiler::exitZone(m_zone, m_previousZone, elapsed);
#endif
    }

private:
#if AGI_ENABLE_PROFILING
    ProfileZoneId m_zone;
    u16           m_previousZone;
    u64           m_startTicks;
#endif
};

} // namespace agi

#define AGI_PROFILE_JOIN_INNER(a, b) a##b
#define AGI_PROFILE_JOIN(a, b) AGI_PROFILE_JOIN_INNER(a, b)

#if AGI_ENABLE_PROFILING
    #define AGI_PROFILE_SCOPE(zoneId) \
        const ::agi::ProfileScope AGI_PROFILE_JOIN(_agiCpuProfileScope_, __LINE__)(zoneId)
#else
    #define AGI_PROFILE_SCOPE(zoneId) ((void)0)
#endif
