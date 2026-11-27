#pragma once

#ifndef AGI_ENABLE_PROFILING
    #ifdef AGI_PROFILING_DEFAULT
        #define AGI_ENABLE_PROFILING AGI_PROFILING_DEFAULT
    #else
        #define AGI_ENABLE_PROFILING 1
    #endif
#endif

namespace agi {

inline constexpr bool kProfilingEnabled = (AGI_ENABLE_PROFILING != 0);

} // namespace agi
