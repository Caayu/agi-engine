#include "agi/core/Time.hpp"
#include <algorithm>

namespace agi {

Clock::Clock() {
    reset();
}

void Clock::reset() {
    m_startTime      = SteadyClock::now();
    m_lastFrameTime  = m_startTime;
    m_deltaTime      = 0.0f;
    m_elapsedTime    = 0.0;
    m_fps            = 0.0f;
    m_fpsAccumulator = 0.0f;
    m_fpsFrames      = 0;
    m_frameCount     = 0;
}

void Clock::tick() {
    const TimePoint now = SteadyClock::now();
    const std::chrono::duration<f32> frameDelta = now - m_lastFrameTime;
    const std::chrono::duration<f64> totalDelta = now - m_startTime;

    m_lastFrameTime = now;
    // Clamp delta time to 100ms max to prevent physics instability after window drags/breakpoints
    m_deltaTime     = std::clamp(frameDelta.count(), 0.0f, 0.1f);
    m_elapsedTime   = totalDelta.count();
    ++m_frameCount;

    m_fpsAccumulator += frameDelta.count();
    ++m_fpsFrames;
    if (m_fpsAccumulator >= 0.25f) {
        m_fps            = static_cast<f32>(m_fpsFrames) / m_fpsAccumulator;
        m_fpsAccumulator = 0.0f;
        m_fpsFrames      = 0;
    }
}

} // namespace agi
