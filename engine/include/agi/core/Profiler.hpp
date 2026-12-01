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
    Skinning,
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
        case ProfileZoneId::Skinning:           return "Skinning";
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
    u64           callCount{0};
    u32           contributingThreads{0};
};

struct CpuFrameProfile {
    u64                                         frameNumber{0};
    bool complete{false}; // closed epoch, no unpublished producers and no scope of this epoch lost
    bool lateData{false};
    // Scopes meant for this epoch that were dropped (v0.5.1: per epoch, not
    // the process-wide total, which is CpuProfiler::droppedScopeCount()).
    u64 droppedScopes{0};
    u32 pendingProducers{0};
    std::array<CpuZoneStats, kProfileZoneCount> zones{};

    [[nodiscard]] const CpuZoneStats& zone(ProfileZoneId id) const noexcept {
        const auto idx = static_cast<usize>(id);
        return zones[(idx < kProfileZoneCount) ? idx : 0u];
    }
};

// Single coordinator owns begin/end/collect. Workers call beginThreadEpoch(epoch)
// before their batch and publishThread() after closing all scopes. Implicit scopes
// use the current epoch; thread exit publishes the last batch. Published banks
// are immutable until the consumer's release acknowledgment. Late data updates
// its original retained epoch, never the current frame. See ADR 0002.
class CpuProfiler {
public:
    static constexpr usize kMaxHistoryFrames = 128;
    static constexpr usize kMaxProducers = 64;
    static constexpr usize kBanksPerProducer = 3;
    static constexpr usize kMaxScopeDepth = 64;

    [[nodiscard]] static constexpr bool isEnabled() noexcept { return kProfilingEnabled; }

    static void beginFrame() noexcept;
    static void endFrame() noexcept;
    static void resetHistory() noexcept; // quiescent callers only; epoch IDs never reused
    [[nodiscard]] static u64 currentEpoch() noexcept;
    static bool beginThreadEpoch(u64 epoch) noexcept;
    static bool publishThread() noexcept;
    static void collect() noexcept;
    // Every scope lost since the last resetHistory(), in any epoch, including
    // scopes run before the first beginFrame() (epoch 0), which belong to no frame.
    [[nodiscard]] static u64 droppedScopeCount() noexcept;
    [[nodiscard]] static u64 expiredBatchCount() noexcept;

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
