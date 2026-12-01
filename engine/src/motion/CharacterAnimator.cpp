#include "agi/motion/CharacterAnimator.hpp"

#include <algorithm>
#include <cmath>

namespace agi::motion {

namespace {

[[nodiscard]] f64 wrap01(f64 x) noexcept {
    x -= std::floor(x);
    return x >= 1.0 ? 0.0 : x;
}

} // namespace

GaitAnalysis analyseGait(const Skeleton& skeleton, const AnimationClip& clip, const math::Affine3x4& skeletonRoot,
                         u32 leftFoot, u32 rightFoot, u32 samples, f32 plantedHeight,
                         std::vector<math::Vec3>* traceLeft, std::vector<math::Vec3>* traceRight) {
    GaitAnalysis out{};
    if (leftFoot >= skeleton.size() || rightFoot >= skeleton.size() || samples < 16 ||
        clip.skeletonId() != skeleton.id()) return out;
    Pose pose(skeleton);
    std::array<std::vector<math::Vec3>, 2> feet;
    for (auto& f : feet) f.resize(samples);
    const f32 duration = clip.duration();
    for (u32 i = 0; i < samples; ++i) {
        const f32 t = duration * static_cast<f32>(i) / static_cast<f32>(samples);
        if (clip.sample(skeleton, pose, t, TimeMode::Loop) != SampleError::None || !pose.evaluate(skeleton)) return out;
        const auto models = pose.models();
        for (usize f = 0; f < 2; ++f) {
            const math::Affine3x4 m = skeletonRoot * models[f == 0 ? leftFoot : rightFoot];
            feet[f][i] = {m.m[0][3], m.m[1][3], m.m[2][3]};
        }
    }
    if (traceLeft) *traceLeft = feet[0];
    if (traceRight) *traceRight = feet[1];
    const f32 dt = duration / static_cast<f32>(samples);
    std::vector<math::Vec3> plantedVelocity;
    f32 lift = 0.0f;
    for (const auto& foot : feet) {
        f32 low = foot[0].y, high = foot[0].y;
        for (const math::Vec3& p : foot) { low = std::min(low, p.y); high = std::max(high, p.y); }
        lift = std::max(lift, high - low);
        for (u32 i = 0; i < samples; ++i) {
            const math::Vec3& a = foot[i];
            const math::Vec3& b = foot[(i + 1) % samples];
            if (a.y < low + plantedHeight && b.y < low + plantedHeight)
                plantedVelocity.push_back({(b.x - a.x) / dt, 0.0f, (b.z - a.z) / dt});
        }
    }
    if (plantedVelocity.size() < samples / 8) return out;
    math::Vec3 mean = math::Vec3::zero();
    f32 meanLength = 0.0f;
    for (const math::Vec3& v : plantedVelocity) { mean = mean + v; meanLength += v.length(); }
    mean = mean * (1.0f / static_cast<f32>(plantedVelocity.size()));
    meanLength /= static_cast<f32>(plantedVelocity.size());
    if (!(mean.lengthSquared() > 1.0e-8f)) return out;
    out.forward = mean.normalized() * -1.0f;
    out.forwardAgreement = meanLength > 0.0f ? mean.length() / meanLength : 0.0f;
    std::vector<f32> planted;
    planted.reserve(plantedVelocity.size());
    for (const math::Vec3& v : plantedVelocity) planted.push_back(-math::Vec3::dot(v, out.forward));
    std::nth_element(planted.begin(), planted.begin() + planted.size() / 2, planted.end());
    out.groundSpeed = planted[planted.size() / 2];
    u32 heel = 0;
    for (u32 i = 1; i < samples; ++i)
        if (math::Vec3::dot(feet[0][i], out.forward) > math::Vec3::dot(feet[0][heel], out.forward)) heel = i;
    out.contactPhase = static_cast<f32>(heel) / static_cast<f32>(samples);
    out.strideLength = out.groundSpeed * duration;
    out.footLift = lift;
    // An in-place locomotion cycle slides its planted foot backwards. A clip
    // that does not (idle, or one that walks away with its root) is no gait.
    out.ok = std::isfinite(out.groundSpeed) && out.groundSpeed > 0.05f;
    return out;
}

bool LocomotionSet::valid() const noexcept {
    if (!skeleton || !idle || gaits.empty() || idle->skeletonId() != skeleton->id()) return false;
    f32 previous = 0.0f;
    for (const GaitClip& g : gaits) {
        if (!g.clip || g.clip->skeletonId() != skeleton->id() || !(g.groundSpeed > previous) ||
            !(g.contactPhase >= 0.0f && g.contactPhase < 1.0f)) return false;
        previous = g.groundSpeed;
    }
    if (dodge && dodge->skeletonId() != skeleton->id()) return false;
    return minGaitRate > 0.0f && minGaitRate <= 1.0f && maxGaitRate >= 1.0f && gaitHysteresis >= 0.0f &&
           gaitHysteresis < 0.5f && gaitCrossfade >= 0.0f && dodgeBlendIn >= 0.0f &&
           dodgeBlendOut >= 0.0f;
}

CharacterAnimator::CharacterAnimator(const LocomotionSet& set)
    : m_set(&set), m_idle(*set.skeleton), m_gaitA(*set.skeleton), m_gaitB(*set.skeleton),
      m_locomotion(*set.skeleton), m_dodge(*set.skeleton), m_transition(*set.skeleton) {}

usize CharacterAnimator::memoryBytes() const noexcept {
    return sizeof(*this) + m_idle.memoryBytes() + m_gaitA.memoryBytes() + m_gaitB.memoryBytes() +
           m_locomotion.memoryBytes() + m_dodge.memoryBytes() + m_transition.memoryBytes() - 6 * sizeof(Pose) -
           sizeof(AnimationTransition);
}

bool CharacterAnimator::buildLocomotion(f32 speed, f32 dt) noexcept {
    const LocomotionSet& set = *m_set;
    const Skeleton& sk = *set.skeleton;
    m_idleTime += dt;
    if (set.idle->sample(sk, m_idle, static_cast<f32>(std::fmod(m_idleTime, static_cast<f64>(set.idle->duration()))),
                         TimeMode::Loop) != SampleError::None) return false;

    const auto& gaits = set.gaits;
    const usize last = gaits.size() - 1;

    // 1. Which gait: the one for this speed, with hysteresis around each change
    //    point; a change starts a crossfade in time (never a steady mix).
    const u32 previousGait = m_gait;
    auto changeSpeed = [&](u32 lower) { return std::sqrt(gaits[lower].groundSpeed * gaits[lower + 1].groundSpeed); };
    while (m_gait + 1 < gaits.size() && speed > changeSpeed(m_gait) * (1.0f + set.gaitHysteresis)) ++m_gait;
    while (m_gait > 0 && speed < changeSpeed(m_gait - 1) * (1.0f - set.gaitHysteresis)) --m_gait;
    if (m_gait != previousGait) {
        // A change during a change starts from the gait that showed most.
        const u32 from = m_gaitFade >= 0.5f ? previousGait : m_gaitFrom;
        m_gaitFade = from == m_gait ? 1.0f - m_gaitFade : 0.0f;
        m_gaitFrom = from;
    }
    m_gaitFade = set.gaitCrossfade > 0.0f ? std::min(1.0f, m_gaitFade + dt / set.gaitCrossfade) : 1.0f;
    const u32 a = m_gaitFade < 1.0f ? m_gaitFrom : m_gait;
    const u32 b = m_gait;
    const f32 blend = m_gaitFade < 1.0f ? m_gaitFade * m_gaitFade * (3.0f - 2.0f * m_gaitFade) : 1.0f;

    // 2. How fast: the planted foot moves at the ground speed asked for. Below
    //    the slowest gait's lowest rate it fades into idle instead of slowing
    //    further; above the fastest gait's highest rate it slides.
    const GaitClip& g = gaits[m_gait];
    f32 rate = speed / g.groundSpeed;
    f32 gaitWeight = 1.0f;
    if (m_gait == 0 && rate < set.minGaitRate) {
        rate = set.minGaitRate;
        gaitWeight = std::clamp(speed / (rate * g.groundSpeed), 0.0f, 1.0f);
    }
    if (m_gait == last) rate = std::min(rate, set.maxGaitRate);
    const f32 footSpeed = rate * g.groundSpeed;

    // 3. One shared phase: a cycle covers the (crossfaded) stride.
    const f32 strideA = gaits[a].groundSpeed * gaits[a].clip->duration();
    const f32 strideB = gaits[b].groundSpeed * gaits[b].clip->duration();
    const f32 stride = strideA + (strideB - strideA) * blend;
    m_phase = wrap01(m_phase + static_cast<f64>(footSpeed) * dt / stride);

    auto sampleGait = [&](u32 index, Pose& out) {
        const GaitClip& gc = gaits[index];
        const f64 local = wrap01(m_phase + gc.contactPhase);
        return gc.clip->sample(sk, out, static_cast<f32>(local * gc.clip->duration()), TimeMode::Loop) == SampleError::None;
    };
    if (!sampleGait(a, m_gaitA) || !sampleGait(b, m_gaitB)) return false;
    if (PoseBlender::two(sk, m_gaitA, m_gaitB, blend, m_locomotion) != BlendError::None) return false;
    if (gaitWeight < 1.0f &&
        PoseBlender::two(sk, m_idle, m_locomotion, gaitWeight, m_locomotion) != BlendError::None) return false;

    m_debug.phase = static_cast<f32>(m_phase);
    m_debug.idleWeight = 1.0f - gaitWeight;
    m_debug.gaitA = a;
    m_debug.gaitB = b;
    m_debug.gaitBlend = blend;
    m_debug.rate = rate;
    return true;
}

bool CharacterAnimator::buildDodge(f32 progress) noexcept {
    const AnimationClip& clip = *m_set->dodge;
    const f32 t = std::clamp(progress, 0.0f, 1.0f) * clip.duration();
    return clip.sample(*m_set->skeleton, m_dodge, t, TimeMode::Clamp) == SampleError::None;
}

bool CharacterAnimator::update(const AnimatorInput& in) noexcept {
    const Skeleton& sk = *m_set->skeleton;
    if (!std::isfinite(in.dt) || in.dt < 0.0f || !std::isfinite(in.speed) || !std::isfinite(in.dodgeProgress)) {
        ++m_debug.failures;
        return false;
    }
    const f32 speed = std::max(in.speed, 0.0f);
    // Airborne, the legs hold their stride instead of running in the air.
    const f32 gaitDt = in.grounded ? in.dt : 0.0f;
    const AnimatorState wanted = (in.dodging && m_set->dodge) ? AnimatorState::Dodge : AnimatorState::Locomotion;
    bool ok = buildLocomotion(in.grounded ? speed : 0.0f, gaitDt);
    if (ok && wanted == AnimatorState::Dodge) ok = buildDodge(in.dodgeProgress);
    if (!ok) {
        ++m_debug.failures;
        return false;
    }
    const Pose& destination = wanted == AnimatorState::Dodge ? m_dodge : m_locomotion;
    TransitionError error = TransitionError::None;
    if (!m_started || wanted != m_state) {
        const double blend = !m_started ? 0.0
            : wanted == AnimatorState::Dodge ? m_set->dodgeBlendIn : m_set->dodgeBlendOut;
        // From the pose on screen; the destination keeps animating during the
        // blend (it is rebuilt every frame and read by advance()).
        error = m_transition.begin(sk, destination, blend);
        if (error == TransitionError::None && blend > 0.0)
            error = m_transition.advance(sk, in.dt);
        m_started = true;
        m_state = wanted;
    } else if (m_transition.active()) {
        error = m_transition.advance(sk, in.dt);
    } else {
        error = m_transition.begin(sk, destination, 0.0);
    }
    m_debug.state = m_state;
    m_debug.transitioning = m_transition.active();
    if (error != TransitionError::None || !m_transition.visual().modelsValid()) {
        ++m_debug.failures;
        return false;
    }
    return true;
}

} // namespace agi::motion
