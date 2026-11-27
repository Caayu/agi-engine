#define AGI_ENABLE_PROFILING 0
#include "agi/Engine.hpp"
#include <cstdlib>
#include <iostream>

int main() {
    static_assert(!agi::kProfilingEnabled, "AGI_ENABLE_PROFILING=0 must disable kProfilingEnabled at compile time.");
    static_assert(!agi::CpuProfiler::isEnabled(), "CpuProfiler::isEnabled() must be false when stripped.");
    static_assert(!agi::MemoryTracker::isEnabled(), "MemoryTracker::isEnabled() must be false when stripped.");

    // Verify all 11 zone macros compile cleanly to zero-overhead no-ops
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::Frame);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::SceneUpdate);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::PhysicsBroadphase);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::PhysicsNarrowphase);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::PhysicsSolver);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::PhysicsSync);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::RenderPrep);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::ShadowPass);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::ForwardPass);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::CommandSubmission);
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::FenceWait);

    agi::ProfileScope explicitDisabledScope{agi::ProfileZoneId::Frame};
    (void)explicitDisabledScope;

    std::cout << "[PASS] Distribution compile-time profiling strip verified.\n";
    return EXIT_SUCCESS;
}
