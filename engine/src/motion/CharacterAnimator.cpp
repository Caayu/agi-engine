#include "agi/motion/CharacterAnimator.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace agi::motion {

namespace {

[[nodiscard]] f64 wrap01(f64 x) noexcept {
    x -= std::floor(x);
    return x >= 1.0 ? 0.0 : x;
}

[[nodiscard]] f32 wrapPi(f32 a) noexcept {
    a = std::remainder(a, 2.0f * 3.14159265358979f);
    return a;
}

[[nodiscard]] f32 smooth01(f32 x) noexcept {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

[[nodiscard]] math::Vec3 horizontal(const math::Vec3& v, const math::Vec3& up) noexcept {
    return v - up * math::Vec3::dot(v, up);
}

[[nodiscard]] math::Vec3 translationOf(const math::Affine3x4& m) noexcept { return {m.m[0][3], m.m[1][3], m.m[2][3]}; }

// Shortest rotation taking direction a onto direction b (both non-zero).
[[nodiscard]] math::Quat fromTo(math::Vec3 a, math::Vec3 b) noexcept {
    a = a.normalized();
    b = b.normalized();
    const f32 d = math::Vec3::dot(a, b);
    if (d > 0.999999f) return math::Quat::identity();
    if (d < -0.999999f) {
        math::Vec3 axis = math::Vec3::cross({1, 0, 0}, a);
        if (axis.lengthSquared() < 1.0e-6f) axis = math::Vec3::cross({0, 1, 0}, a);
        return math::Quat::fromAxisAngle(axis.normalized(), 3.14159265f);
    }
    const math::Vec3 c = math::Vec3::cross(a, b);
    return math::Quat(c.x, c.y, c.z, 1.0f + d).normalized();
}

// Rotation of a joint in skeleton space from the locals (the rig has unit scales).
[[nodiscard]] math::Quat modelRotation(const Skeleton& sk, const Pose& pose, u32 joint) noexcept {
    const auto parents = sk.parents();
    const auto locals = pose.locals();
    math::Quat q = locals[joint].rotation;
    for (u32 k = parents[joint]; k != kNoParent; k = parents[k]) q = locals[k].rotation * q;
    return q.normalized();
}

// Turns a joint in skeleton space by q about its own position (its children follow).
[[nodiscard]] bool rotateJoint(const Skeleton& sk, Pose& pose, u32 joint, const math::Quat& q) noexcept {
    const u32 parent = sk.parents()[joint];
    const math::Quat p = parent == kNoParent ? math::Quat::identity() : modelRotation(sk, pose, parent);
    LocalTransform local = pose.locals()[joint];
    local.rotation = (p.conjugate() * q * p * local.rotation).normalized();
    return pose.setLocal(joint, local);
}

// Turns the root about the skeleton's origin (where the feet stand).
[[nodiscard]] bool rotateRoot(Pose& pose, u32 root, const math::Quat& q) noexcept {
    LocalTransform local = pose.locals()[root];
    local.rotation = (q * local.rotation).normalized();
    local.translation = q.rotate(local.translation);
    return pose.setLocal(root, local);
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
    std::array<f32, 2> lows{};
    f32 lift = 0.0f;
    for (usize s = 0; s < 2; ++s) {
        const auto& foot = feet[s];
        f32 low = foot[0].y, high = foot[0].y;
        for (const math::Vec3& p : foot) { low = std::min(low, p.y); high = std::max(high, p.y); }
        lows[s] = low;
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
    // Push-off from rest: the left foot planted and nearest under the hips.
    u32 under = heel;
    f32 best = 1.0e9f;
    for (u32 i = 0; i < samples; ++i)
        if (feet[0][i].y < lows[0] + plantedHeight) {
            const f32 along = std::fabs(math::Vec3::dot(feet[0][i], out.forward));
            if (along < best) { best = along; under = i; }
        }
    out.startPhase = static_cast<f32>(wrap01(static_cast<f64>(under) / samples - out.contactPhase));
    out.strideLength = out.groundSpeed * duration;
    out.footLift = lift;
    // An in-place locomotion cycle slides its planted foot backwards. A clip
    // that does not (idle, or one that walks away with its root) is no gait.
    out.ok = std::isfinite(out.groundSpeed) && out.groundSpeed > 0.05f;
    return out;
}

bool LocomotionRig::legs() const noexcept {
    for (usize s = 0; s < 2; ++s)
        if (thigh[s] < 0 || calf[s] < 0 || foot[s] < 0 || toe[s] < 0) return false;
    return true;
}

void LocomotionSet::finalize() {
    groups.clear();
    const usize total = gaits.size() + strafeGaits.size();
    for (u32 id = 0; id < total; ++id) {
        // Four sectors (front, right, back, left): a clip joins the one its
        // travel is nearest; what it differs from the sector is warped.
        const f32 quarter = 0.5f * 3.14159265f;
        const f32 a = id < gaits.size() ? 0.0f : wrapPi(std::round(clip(id).travelAngle / quarter) * quarter);
        Group* g = nullptr;
        for (Group& x : groups)
            if (std::fabs(wrapPi(x.angle - a)) < 0.1f) { g = &x; break; }
        if (!g) { groups.push_back({a, {}}); g = &groups.back(); }
        g->ids.push_back(id);
    }
    for (Group& g : groups)
        std::sort(g.ids.begin(), g.ids.end(), [&](u32 x, u32 y) { return clip(x).groundSpeed < clip(y).groundSpeed; });
    // Forward first.
    std::stable_sort(groups.begin(), groups.end(), [](const Group& x, const Group& y) {
        return std::fabs(x.angle) < std::fabs(y.angle);
    });
}

bool LocomotionSet::valid() const noexcept {
    if (!skeleton || !idle || gaits.empty() || idle->skeletonId() != skeleton->id()) return false;
    f32 previous = 0.0f;
    for (const GaitClip& g : gaits) {
        if (!g.clip || g.clip->skeletonId() != skeleton->id() || !(g.groundSpeed > previous) ||
            !(g.contactPhase >= 0.0f && g.contactPhase < 1.0f) || g.travelAngle != 0.0f) return false;
        previous = g.groundSpeed;
    }
    for (const GaitClip& g : strafeGaits)
        if (!g.clip || g.clip->skeletonId() != skeleton->id() || !(g.groundSpeed > 0.0f) ||
            !(g.contactPhase >= 0.0f && g.contactPhase < 1.0f) || !std::isfinite(g.travelAngle)) return false;
    if (groups.empty() || groups.front().angle != 0.0f) return false;
    usize grouped = 0;
    for (const Group& g : groups) grouped += g.ids.size();
    if (grouped != gaits.size() + strafeGaits.size()) return false;
    if (dodge && dodge->skeletonId() != skeleton->id()) return false;
    const auto inRig = [&](i32 j) { return j < 0 || static_cast<usize>(j) < skeleton->size(); };
    if (!inRig(rig.root) || !inRig(rig.pelvis)) return false;
    for (usize s = 0; s < 2; ++s)
        if (!inRig(rig.thigh[s]) || !inRig(rig.calf[s]) || !inRig(rig.foot[s]) || !inRig(rig.toe[s])) return false;
    for (const i32 j : rig.spine) if (!inRig(j)) return false;
    return minGaitRate > 0.0f && minGaitRate <= 1.0f && maxGaitRate >= 1.0f && gaitHysteresis >= 0.0f &&
           gaitHysteresis < 0.5f && gaitCrossfade >= 0.0f && directionCrossfade >= 0.0f && dodgeBlendIn >= 0.0f &&
           dodgeBlendOut >= 0.0f && maxWarp >= 0.0f && maxWarp < 1.6f && moveWeightRise > 0.0f &&
           moveWeightFall > 0.0f && maxLean >= 0.0f && leanFrequency > 0.0f && lockRelease > 0.0f &&
           releaseHeight > lockHeight && maxLockError > 0.0f;
}

CharacterAnimator::CharacterAnimator(const LocomotionSet& set)
    : m_set(&set), m_idle(*set.skeleton), m_gaitA(*set.skeleton), m_gaitB(*set.skeleton),
      m_locomotion(*set.skeleton), m_dodge(*set.skeleton), m_output(*set.skeleton), m_scratch(*set.skeleton),
      m_transition(*set.skeleton) {
    (void)m_output.evaluate(*set.skeleton);
}

usize CharacterAnimator::memoryBytes() const noexcept {
    return sizeof(*this) + m_idle.memoryBytes() + m_gaitA.memoryBytes() + m_gaitB.memoryBytes() +
           m_locomotion.memoryBytes() + m_dodge.memoryBytes() + m_output.memoryBytes() + m_scratch.memoryBytes() +
           m_transition.memoryBytes() - 7 * sizeof(Pose) - sizeof(AnimationTransition);
}

u32 CharacterAnimator::pickClip(const AnimatorInput& in, f32 speed) noexcept {
    const LocomotionSet& set = *m_set;
    // Direction: the nearest group (forward only unless the facing is held),
    // kept until another is clearly nearer.
    u32 group = in.strafe ? std::min<u32>(m_group, static_cast<u32>(set.groups.size() - 1)) : 0u;
    if (in.strafe && speed > 0.25f) {
        f32 bestDistance = std::fabs(wrapPi(in.moveAngle - set.groups[group].angle));
        for (u32 g = 0; g < set.groups.size(); ++g) {
            const f32 d = std::fabs(wrapPi(in.moveAngle - set.groups[g].angle));
            if (d + set.directionHysteresis < bestDistance) { bestDistance = d; group = g; }
        }
    }
    const auto& ids = set.groups[group].ids;
    auto changeSpeed = [&](usize lower) {
        return std::sqrt(set.clip(ids[lower]).groundSpeed * set.clip(ids[lower + 1]).groundSpeed);
    };
    usize level = 0;
    if (group == m_group) {
        for (usize i = 0; i < ids.size(); ++i) if (ids[i] == m_gait) level = i;
        while (level + 1 < ids.size() && speed > changeSpeed(level) * (1.0f + set.gaitHysteresis)) ++level;
        while (level > 0 && speed < changeSpeed(level - 1) * (1.0f - set.gaitHysteresis)) --level;
    } else {
        while (level + 1 < ids.size() && speed > changeSpeed(level)) ++level;
    }
    m_group = group;
    return ids[level];
}

bool CharacterAnimator::warp(Pose& pose, f32 angle) noexcept {
    const LocomotionRig& rig = m_set->rig;
    if (rig.pelvis < 0 || std::fabs(angle) < 1.0e-5f) return true;
    const Skeleton& sk = *m_set->skeleton;
    const math::Vec3 up = rig.skeletonToCharacter.conjugate().rotate({0, 1, 0});
    if (!rotateJoint(sk, pose, static_cast<u32>(rig.pelvis), math::Quat::fromAxisAngle(up, angle))) return false;
    // The spine turns back: the chest keeps facing where the body faces.
    static constexpr f32 kShare[3] = {0.35f, 0.35f, 0.30f};
    for (usize i = 0; i < 3; ++i)
        if (rig.spine[i] >= 0 &&
            !rotateJoint(sk, pose, static_cast<u32>(rig.spine[i]), math::Quat::fromAxisAngle(up, -angle * kShare[i])))
            return false;
    return true;
}

bool CharacterAnimator::buildLocomotion(const AnimatorInput& in, f32 speed, f32 dt) noexcept {
    const LocomotionSet& set = *m_set;
    const Skeleton& sk = *set.skeleton;
    m_idleTime += dt;
    if (set.idle->sample(sk, m_idle, static_cast<f32>(std::fmod(m_idleTime, static_cast<f64>(set.idle->duration()))),
                         TimeMode::Loop) != SampleError::None) return false;

    // 1. Which clip: direction, then speed; a change starts a crossfade in
    //    time (never a steady mix) from the clip that showed most.
    const u32 previousGroup = m_group;
    const u32 id = pickClip(in, speed);
    if (id != m_gait) {
        const u32 from = m_gaitFade >= 0.5f ? m_gait : m_gaitFrom;
        m_gaitFade = from == id ? 1.0f - m_gaitFade : 0.0f;
        m_gaitFrom = from;
        m_gait = id;
        m_fadeTime = m_group != previousGroup ? set.directionCrossfade : set.gaitCrossfade;
        // From rest nothing shows of the old clip: no fade.
        if (m_moveWeight <= 0.0f) m_gaitFade = 1.0f;
    }
    m_gaitFade = m_fadeTime > 0.0f ? std::min(1.0f, m_gaitFade + dt / m_fadeTime) : 1.0f;
    const u32 a = m_gaitFade < 1.0f ? m_gaitFrom : m_gait;
    const u32 b = m_gait;
    const f32 blend = m_gaitFade < 1.0f ? smooth01(m_gaitFade) : 1.0f;

    // 2. How fast: the planted foot moves at the ground speed asked for. Below
    //    the slowest clip's lowest rate the gait fades into idle instead of
    //    slowing further; above the fastest clip's highest rate it slides.
    const auto& ids = set.groups[m_group].ids;
    const GaitClip& g = set.clip(m_gait);
    f32 rate = speed / g.groundSpeed;
    f32 wanted = 1.0f;
    if (m_gait == ids.front() && rate < set.minGaitRate) {
        wanted = std::clamp(speed / (set.minGaitRate * g.groundSpeed), 0.0f, 1.0f);
        rate = set.minGaitRate;
    }
    if (m_gait == ids.back()) rate = std::min(rate, set.maxGaitRate);
    // A start from rest begins at the push-off; the weight never steps.
    if (m_moveWeight <= 0.0f && wanted > 0.0f) m_phase = g.startPhase;
    if (wanted > m_moveWeight) m_moveWeight = std::min(wanted, m_moveWeight + dt / set.moveWeightRise);
    else m_moveWeight = std::max(wanted, m_moveWeight - dt / set.moveWeightFall);
    // Stopping: the stride freezes where it is and settles into the idle.
    const f32 footSpeed = speed < 0.05f ? 0.0f : rate * g.groundSpeed;

    // 3. One shared phase: a cycle covers the (crossfaded) stride.
    const f32 strideA = set.clip(a).groundSpeed * set.clip(a).clip->duration();
    const f32 strideB = set.clip(b).groundSpeed * set.clip(b).clip->duration();
    const f32 stride = strideA + (strideB - strideA) * blend;
    m_phase = wrap01(m_phase + static_cast<f64>(footSpeed) * dt / stride);

    auto sampleGait = [&](u32 index, Pose& out) {
        const GaitClip& gc = set.clip(index);
        const f64 local = wrap01(m_phase + gc.contactPhase);
        return gc.clip->sample(sk, out, static_cast<f32>(local * gc.clip->duration()), TimeMode::Loop) == SampleError::None;
    };
    if (!sampleGait(a, m_gaitA) || !sampleGait(b, m_gaitB)) return false;
    if (PoseBlender::two(sk, m_gaitA, m_gaitB, blend, m_locomotion) != BlendError::None) return false;

    // 4. Direction left over: legs towards the travel, spine back (bounded,
    //    and eased so a change of clip does not snap the hips).
    f32 target = 0.0f;
    if (speed > 0.3f) {
        const f32 groupAngle = m_gaitFade < 1.0f ? set.groups[m_group].angle : set.clip(m_gait).travelAngle;
        target = std::clamp(wrapPi(in.moveAngle - groupAngle), -set.maxWarp, set.maxWarp);
    }
    const f32 step = 7.0f * dt; // rad per update at most
    m_warp += std::clamp(target - m_warp, -step, step);
    if (!warp(m_locomotion, m_warp * m_moveWeight)) return false;

    if (m_moveWeight < 1.0f &&
        PoseBlender::two(sk, m_idle, m_locomotion, m_moveWeight, m_locomotion) != BlendError::None) return false;

    m_debug.phase = static_cast<f32>(m_phase);
    m_debug.idleWeight = 1.0f - m_moveWeight;
    m_debug.gaitA = a;
    m_debug.gaitB = b;
    m_debug.gaitBlend = blend;
    m_debug.rate = rate;
    m_debug.warp = m_warp;
    return true;
}

bool CharacterAnimator::buildDodge(f32 progress) noexcept {
    const AnimationClip& clip = *m_set->dodge;
    const f32 t = std::clamp(progress, 0.0f, 1.0f) * clip.duration();
    return clip.sample(*m_set->skeleton, m_dodge, t, TimeMode::Clamp) == SampleError::None;
}

bool CharacterAnimator::lean(Pose& pose, const AnimatorInput& in, f32 dt) noexcept {
    const LocomotionSet& set = *m_set;
    const f32 targets[2] = {std::clamp(in.accelForward * set.leanPerAccel, -set.maxLean, set.maxLean),
                            std::clamp(in.accelRight * set.leanPerAccel, -set.maxLean, set.maxLean)};
    // Critically damped, in steps short enough to stay stable at any frame time.
    const f32 w = set.leanFrequency;
    f32 left = dt;
    while (left > 0.0f) {
        const f32 h = std::min(left, 1.0f / 120.0f);
        for (usize i = 0; i < 2; ++i) {
            m_leanRate[i] += (w * w * (targets[i] - m_lean[i]) - 2.0f * w * m_leanRate[i]) * h;
            m_lean[i] += m_leanRate[i] * h;
        }
        left -= h;
    }
    m_debug.leanForward = m_lean[0];
    m_debug.leanRight = m_lean[1];
    if (set.rig.root < 0 || (std::fabs(m_lean[0]) < 1.0e-5f && std::fabs(m_lean[1]) < 1.0e-5f)) return true;
    const math::Quat c2s = set.rig.skeletonToCharacter.conjugate();
    const math::Vec3 right = c2s.rotate({1, 0, 0}), front = c2s.rotate({0, 0, 1});
    const math::Quat q = math::Quat::fromAxisAngle(front, -m_lean[1]) * math::Quat::fromAxisAngle(right, m_lean[0]);
    return rotateRoot(pose, static_cast<u32>(set.rig.root), q.normalized());
}

bool CharacterAnimator::contact(Pose& pose, const AnimatorInput& in, f32 speed, f32 dt) noexcept {
    const LocomotionSet& set = *m_set;
    const LocomotionRig& rig = set.rig;
    const Skeleton& sk = *set.skeleton;
    const bool active = set.footLock && rig.legs() && in.grounded && m_state == AnimatorState::Locomotion;
    if (!active || in.resetContact) {
        for (FootContact& f : m_feet) f = {};
    }
    if (!rig.legs() || !pose.evaluate(sk)) return rig.legs() ? false : true;
    const math::Quat c2s = rig.skeletonToCharacter.conjugate();
    const math::Vec3 up = c2s.rotate({0, 1, 0});
    const math::Vec3 velocity = c2s.rotate({speed * std::sin(in.moveAngle), 0.0f, speed * std::cos(in.moveAngle)});
    const math::Quat unturn = math::Quat::fromAxisAngle(up, -in.yawDelta);
    auto groundOf = [&](f32 g) { return std::isfinite(g) && std::fabs(g) <= set.maxGroundOffset ? g : 0.0f; };
    const f32 raw[2] = {active ? groundOf(in.groundLeft) : 0.0f, active ? groundOf(in.groundRight) : 0.0f};
    f32 ground[2];
    for (usize s = 0; s < 2; ++s) {
        const f32 step = set.groundRate * dt;
        m_feet[s].ground += std::clamp(raw[s] - m_feet[s].ground, -step, step);
        ground[s] = m_feet[s].ground;
    }

    // The pelvis goes down as far as the lower foot's ground (never up: the
    // capsule already stands on what is under it), eased.
    const f32 drop = std::min({ground[0], ground[1], 0.0f});
    const f32 dropStep = 1.5f * dt;
    m_pelvisDrop += std::clamp(drop - m_pelvisDrop, -dropStep, dropStep);
    m_debug.pelvisDrop = m_pelvisDrop;
    if (rig.pelvis >= 0 && std::fabs(m_pelvisDrop) > 1.0e-5f) {
        const u32 p = static_cast<u32>(rig.pelvis);
        const u32 parent = sk.parents()[p];
        const math::Quat pr = parent == kNoParent ? math::Quat::identity() : modelRotation(sk, pose, parent);
        LocalTransform local = pose.locals()[p];
        local.translation = local.translation + pr.conjugate().rotate(up * m_pelvisDrop);
        if (!pose.setLocal(p, local) || !pose.evaluate(sk)) return false;
    }

    math::Vec3 targets[2];
    bool move[2]{false, false};
    for (usize s = 0; s < 2; ++s) {
        FootContact& f = m_feet[s];
        const auto models = pose.models();
        const math::Vec3 toe = translationOf(models[static_cast<usize>(rig.toe[s])]);
        const f32 height = math::Vec3::dot(toe, up) - rig.toeRestHeight - m_pelvisDrop;
        math::Vec3 offset = math::Vec3::zero();
        if (active) {
            if (f.locked) {
                f.lock = unturn.rotate(f.lock) - velocity * dt;
                const math::Vec3 error = horizontal(f.lock - toe, up);
                if (height > set.releaseHeight || error.length() > set.maxLockError) {
                    f.locked = false;
                    // Let go from at most the stretch allowed: a lock that a
                    // jump of the animation left far behind is not dragged along.
                    const f32 e = error.length();
                    f.offset = e > set.maxLockError ? error * (set.maxLockError / e) : error;
                    f.release = 1.0f;
                }
            }
            if (!f.locked && height < set.lockHeight && speed < 12.0f) {
                f.locked = true;
                f.lock = toe + (f.release > 0.0f ? f.offset * smooth01(f.release) : math::Vec3::zero());
                f.release = 0.0f;
            }
            if (f.locked) offset = horizontal(f.lock - toe, up);
            else if (f.release > 0.0f) {
                f.offset = unturn.rotate(f.offset);
                offset = f.offset * smooth01(f.release);
                f.release = std::max(0.0f, f.release - dt / set.lockRelease);
            }
        }
        m_debug.locked[s] = f.locked;
        m_debug.lockError[s] = offset.length();
        const math::Vec3 lift = up * (ground[s] - m_pelvisDrop);
        if (offset.lengthSquared() > 1.0e-8f || std::fabs(ground[s] - m_pelvisDrop) > 1.0e-5f) {
            targets[s] = translationOf(models[static_cast<usize>(rig.foot[s])]) + offset + lift;
            move[s] = true;
        }
    }

    // Two-bone IK: the knee bends in its own plane to the reach, the thigh
    // turns the ankle onto the target, the foot keeps its orientation.
    for (usize s = 0; s < 2; ++s) {
        if (!move[s]) continue;
        const auto models = pose.models();
        const u32 thigh = static_cast<u32>(rig.thigh[s]), calf = static_cast<u32>(rig.calf[s]),
                  foot = static_cast<u32>(rig.foot[s]);
        const math::Vec3 hip = translationOf(models[thigh]), knee = translationOf(models[calf]),
                         ankle = translationOf(models[foot]);
        const f32 la = (knee - hip).length(), lb = (ankle - knee).length();
        if (la < 1.0e-4f || lb < 1.0e-4f) continue;
        const f32 d = std::clamp((targets[s] - hip).length(), std::fabs(la - lb) + 1.0e-3f, (la + lb) * 0.999f);
        const math::Vec3 u = hip - knee, w = ankle - knee;
        const f32 current = std::acos(std::clamp(math::Vec3::dot(u, w) / (la * lb), -1.0f, 1.0f));
        const f32 wanted = std::acos(std::clamp((la * la + lb * lb - d * d) / (2.0f * la * lb), -1.0f, 1.0f));
        math::Vec3 axis = math::Vec3::cross(u, w);
        if (axis.lengthSquared() < 1.0e-10f) axis = c2s.rotate({1, 0, 0});
        const math::Quat bend = math::Quat::fromAxisAngle(axis.normalized(), wanted - current);
        const math::Vec3 ankleBent = knee + bend.rotate(w);
        const math::Quat swing = fromTo(ankleBent - hip, targets[s] - hip);
        if (!rotateJoint(sk, pose, calf, bend) || !rotateJoint(sk, pose, thigh, swing) ||
            !rotateJoint(sk, pose, foot, (swing * bend).conjugate()))
            return false;
        if (!pose.evaluate(sk)) return false;
    }
    return true;
}

bool CharacterAnimator::update(const AnimatorInput& in) noexcept {
    const Skeleton& sk = *m_set->skeleton;
    if (!std::isfinite(in.dt) || in.dt < 0.0f || !std::isfinite(in.speed) || !std::isfinite(in.dodgeProgress) ||
        !std::isfinite(in.moveAngle) || !std::isfinite(in.accelForward) || !std::isfinite(in.accelRight) ||
        !std::isfinite(in.yawDelta)) {
        ++m_debug.failures;
        return false;
    }
    const f32 speed = std::max(in.speed, 0.0f);
    // Airborne, the legs hold their stride instead of running in the air.
    const f32 gaitDt = in.grounded ? in.dt : 0.0f;
    const AnimatorState wanted = (in.dodging && m_set->dodge) ? AnimatorState::Dodge : AnimatorState::Locomotion;
    bool ok = buildLocomotion(in, in.grounded ? speed : 0.0f, gaitDt);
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
    // Procedural layers on the pose that shows, into a scratch pose: the
    // published one changes only when every layer succeeded.
    const Pose& visual = m_transition.visual();
    for (usize j = 0; j < sk.size(); ++j)
        if (!m_scratch.setLocal(j, visual.locals()[j])) { ++m_debug.failures; return false; }
    if (!lean(m_scratch, in, in.dt) || !contact(m_scratch, in, in.grounded ? speed : 0.0f, in.dt) ||
        !m_scratch.evaluate(sk)) {
        ++m_debug.failures;
        return false;
    }
    std::swap(m_output, m_scratch);
    return true;
}

} // namespace agi::motion
