#pragma once

#include "agi/motion/PoseBlender.hpp"
#include <algorithm>
#include <cmath>

namespace agi::motion {

enum class TransitionError {
    None, IncompatibleRig, InvalidDuration, InvalidDelta, InvalidSource,
    SingularScalePath,
    BlendFailed, EvaluationFailed
};

// Per-instance scalar transition. Construction allocates three poses; begin/
// advance never allocate. The caller owns the skeleton and destination pose,
// which must remain alive until completion or interruption. advance() reads
// the destination on every call, so the caller may rebuild it between calls
// (a live destination: the blend runs from the frozen origin to wherever the
// destination is now, as CharacterAnimator does); never during a call.
// Gameplay owns time and commands: a transition never queues or delays them.
class AnimationTransition {
public:
    explicit AnimationTransition(const Skeleton& skeleton)
        : m_visual(skeleton), m_origin(skeleton), m_candidate(skeleton) {
        (void)m_visual.evaluate(skeleton); // validated bind pose
    }

    [[nodiscard]] const Pose& visual() const noexcept { return m_visual; }
    [[nodiscard]] bool active() const noexcept { return m_active; }
    [[nodiscard]] double elapsed() const noexcept { return m_elapsed; }
    [[nodiscard]] double duration() const noexcept { return m_duration; }
    [[nodiscard]] usize memoryBytes() const noexcept {
        return sizeof(*this) + m_visual.memoryBytes() - sizeof(Pose) +
               m_origin.memoryBytes() - sizeof(Pose) +
               m_candidate.memoryBytes() - sizeof(Pose);
    }

    // A new request interrupts immediately from the last successfully displayed
    // pose, even if the previous transition was itself interrupted. A rejected
    // request leaves that pose and any active transition unchanged. Duration is
    // finite and >= 0 seconds. Zero applies the destination immediately.
    [[nodiscard]] TransitionError begin(const Skeleton& skeleton, const Pose& destination,
                                        double durationSeconds) noexcept {
        if (!rigMatches(skeleton) || !sourceMatches(skeleton, destination))
            return TransitionError::IncompatibleRig;
        if (!std::isfinite(durationSeconds) || durationSeconds < 0.0)
            return TransitionError::InvalidDuration;
        if (&destination == &m_visual || &destination == &m_origin ||
            &destination == &m_candidate) return TransitionError::InvalidSource;
        // Validation is transactional; the candidate can be invalidated safely.
        if (PoseBlender::two(skeleton, m_visual, destination,
                             durationSeconds == 0.0 ? 1.0f : 0.0f,
                             m_candidate) != BlendError::None)
            return TransitionError::InvalidSource;
        if (!m_candidate.evaluate(skeleton)) return TransitionError::EvaluationFailed;
        // Each scale component is linearly interpolated. Opposite signs force
        // an exact zero at some progress, even if a frame skips over it.
        // Reject the entire positive-duration path before replacing its source.
        if (durationSeconds > 0.0)
            for (usize i=0; i<skeleton.size(); ++i) {
                const auto& a = m_visual.m_local[i].scale;
                const auto& b = destination.m_local[i].scale;
                if (std::signbit(a.x) != std::signbit(b.x) ||
                    std::signbit(a.y) != std::signbit(b.y) ||
                    std::signbit(a.z) != std::signbit(b.z))
                    return TransitionError::SingularScalePath;
            }
        if (durationSeconds == 0.0) {
            publish();
            m_active = false;
            m_destination = nullptr;
            m_elapsed = m_duration = 0.0;
            return TransitionError::None;
        }
        copyLocals(m_visual, m_origin);
        m_destination = &destination;
        m_elapsed = 0.0;
        m_duration = durationSeconds;
        m_active = true;
        return TransitionError::None;
    }

    // Nonnegative finite dt in seconds. On any evaluation failure, cancel the
    // transition and retain the last valid visual pose. The caller continues
    // simulation/input/time; recovery requires a new begin() from that pose.
    [[nodiscard]] TransitionError advance(const Skeleton& skeleton, double dtSeconds) noexcept {
        if (!rigMatches(skeleton)) return TransitionError::IncompatibleRig;
        if (!std::isfinite(dtSeconds) || dtSeconds < 0.0)
            return TransitionError::InvalidDelta;
        if (!m_active) return TransitionError::None;
        const double next = std::min(m_duration, m_elapsed + dtSeconds);
        // Avoid overflow of elapsed+dt; huge finite dt simply completes.
        const double bounded = std::isfinite(next) ? next : m_duration;
        const f32 weight = static_cast<f32>(bounded / m_duration);
        if (!m_destination || PoseBlender::two(skeleton, m_origin, *m_destination,
                                               weight, m_candidate) != BlendError::None) {
            cancel();
            return TransitionError::BlendFailed;
        }
        if (!m_candidate.evaluate(skeleton)) {
            cancel();
            return TransitionError::EvaluationFailed;
        }
        publish();
        m_elapsed = bounded;
        if (bounded == m_duration) { m_active = false; m_destination = nullptr; }
        return TransitionError::None;
    }

    void cancel() noexcept {
        m_active = false;
        m_destination = nullptr;
    }

private:
    [[nodiscard]] bool rigMatches(const Skeleton& skeleton) const noexcept {
        return m_visual.m_skeletonId == skeleton.id() && m_visual.m_local.size() == skeleton.size();
    }
    [[nodiscard]] static bool sourceMatches(const Skeleton& skeleton, const Pose& pose) noexcept {
        return pose.m_skeletonId == skeleton.id() && pose.m_local.size() == skeleton.size();
    }
    static void copyLocals(const Pose& source, Pose& target) noexcept {
        std::copy(source.m_local.begin(), source.m_local.end(), target.m_local.begin());
        target.m_modelsValid = false;
        target.m_localsValidated = true;
        target.m_localsFailed = false;
    }
    void publish() noexcept {
        std::copy(m_candidate.m_local.begin(), m_candidate.m_local.end(), m_visual.m_local.begin());
        std::copy(m_candidate.m_model.begin(), m_candidate.m_model.end(), m_visual.m_model.begin());
        m_visual.m_localsValidated = true;
        m_visual.m_localsFailed = false;
        m_visual.m_modelsValid = true;
    }

    Pose m_visual;
    Pose m_origin;
    Pose m_candidate;
    const Pose* m_destination{};
    double m_elapsed{};
    double m_duration{};
    bool m_active{};
};

} // namespace agi::motion
