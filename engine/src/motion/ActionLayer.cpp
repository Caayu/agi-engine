#include "agi/motion/ActionLayer.hpp"

#include <algorithm>
#include <cmath>

namespace agi::motion {

const char* actionPhaseName(ActionPhase phase) noexcept {
    switch (phase) {
        case ActionPhase::None: return "none";
        case ActionPhase::Enter: return "enter";
        case ActionPhase::Active: return "active";
        case ActionPhase::Recover: return "recover";
        case ActionPhase::Hold: return "hold";
        case ActionPhase::Exit: return "exit";
    }
    return "?";
}

bool actionClipTime(const ActionClip& action, ActionPhase phase, f32 progress, f32 phaseTime, f32& time) noexcept {
    if (!action.clip || phase == ActionPhase::None) return false;
    const ClipWindow& w = action.windows[static_cast<usize>(phase)];
    if (!w.valid() || w.end > action.clip->duration() + 1.0e-4f) return false;
    const f32 length = w.end - w.start;
    if (phase == ActionPhase::Hold) {
        // Held for as long as the gameplay holds it: the window loops.
        const f32 t = std::isfinite(phaseTime) ? std::max(phaseTime, 0.0f) * action.holdRate : 0.0f;
        time = length > 1.0e-4f ? w.start + std::fmod(t, length) : w.start;
        return true;
    }
    const f32 p = std::isfinite(progress) ? std::clamp(progress, 0.0f, 1.0f) : 0.0f;
    time = w.start + length * p;
    return true;
}

bool ActionSet::finalize() {
    references.clear();
    gripPose.clear();
    if (!skeleton) return false;
    const Skeleton& sk = *skeleton;
    references.reserve(actions.size());
    for (const ActionClip& a : actions) {
        Pose ref(sk);
        const AnimationClip* source = a.referenceClip ? a.referenceClip : a.clip;
        if (source) {
            if (source->sample(sk, ref, a.referenceTime, TimeMode::Clamp) != SampleError::None || !ref.evaluate(sk)) return false;
        } else if (!ref.evaluate(sk)) {
            return false;
        }
        references.push_back(std::move(ref));
    }
    if (gripClip) {
        Pose g(sk);
        if (gripClip->sample(sk, g, gripClipTime, TimeMode::Clamp) != SampleError::None || !g.evaluate(sk)) return false;
        gripPose.push_back(std::move(g));
    }
    return valid();
}

bool ActionSet::valid() const noexcept {
    if (!skeleton || references.size() != actions.size()) return false;
    const auto fits = [&](const JointMask* m) { return !m || m->skeletonId() == skeleton->id(); };
    if (!fits(fadeMask) || !fits(fingerMask)) return false;
    for (const ActionClip& a : actions) {
        if (!fits(a.overrideMask) || !fits(a.additiveMask)) return false;
        if (a.clip && a.clip->skeletonId() != skeleton->id()) return false;
        if (a.referenceClip && a.referenceClip->skeletonId() != skeleton->id()) return false;
        if (!(a.additiveWeight >= 0.0f) || a.additiveWeight > 1.0f) return false;
        for (const ClipWindow& w : a.windows)
            if (w.valid() && a.clip && w.end > a.clip->duration() + 1.0e-4f) return false;
    }
    return true;
}

} // namespace agi::motion
