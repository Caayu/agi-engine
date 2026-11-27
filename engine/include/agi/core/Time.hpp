#pragma once

#include "agi/core/Types.hpp"
#include <chrono>

namespace agi {

class Clock {
public:
    using SteadyClock = std::chrono::steady_clock;
    using TimePoint   = SteadyClock::time_point;

    Clock();

    void reset();
    void tick();

    [[nodiscard]] f32 deltaTime() const noexcept { return m_deltaTime; }
    [[nodiscard]] f64 elapsedTime() const noexcept { return m_elapsedTime; }
    [[nodiscard]] f32 fps() const noexcept { return m_fps; }
    [[nodiscard]] u64 frameCount() const noexcept { return m_frameCount; }

private:
    TimePoint m_startTime{};
    TimePoint m_lastFrameTime{};
    f32       m_deltaTime{0.0f};
    f64       m_elapsedTime{0.0};
    f32       m_fps{0.0f};
    f32       m_fpsAccumulator{0.0f};
    u32       m_fpsFrames{0};
    u64       m_frameCount{0};
};

} // namespace agi
