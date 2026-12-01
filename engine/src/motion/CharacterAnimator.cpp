#include "agi/motion/CharacterAnimator.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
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

JumpAnalysis analyseJump(const Skeleton& skeleton, const AnimationClip& clip, const math::Affine3x4& skeletonRoot,
                         u32 leftToe, u32 rightToe, u32 pelvis, u32 samples, f32 liftHeight) {
    JumpAnalysis out{};
    if (leftToe >= skeleton.size() || rightToe >= skeleton.size() || pelvis >= skeleton.size() || samples < 16 ||
        clip.skeletonId() != skeleton.id() || !(clip.duration() > 0.0f)) return out;
    Pose pose(skeleton);
    std::vector<std::array<f32, 3>> h(samples + 1);
    const f32 duration = clip.duration();
    for (u32 i = 0; i <= samples; ++i) {
        const f32 t = duration * static_cast<f32>(i) / static_cast<f32>(samples);
        if (clip.sample(skeleton, pose, t, TimeMode::Clamp) != SampleError::None || !pose.evaluate(skeleton)) return out;
        const auto m = pose.models();
        h[i] = {(skeletonRoot * m[leftToe]).m[1][3], (skeletonRoot * m[rightToe]).m[1][3], (skeletonRoot * m[pelvis]).m[1][3]};
    }
    f32 low = h[0][0];
    for (const auto& x : h) low = std::min({low, x[0], x[1]});
    const auto up = [&](u32 i) { return h[i][0] > low + liftHeight && h[i][1] > low + liftHeight; };
    u32 bestA = 0, bestN = 0;
    for (u32 i = 0; i <= samples;) {
        if (!up(i)) { ++i; continue; }
        u32 j = i;
        while (j <= samples && up(j)) ++j;
        if (j - i > bestN) { bestN = j - i; bestA = i; }
        i = j;
    }
    // The flight must begin after the clip's start and end before its end.
    if (bestN < 3 || bestA == 0 || bestA + bestN > samples) return out;
    const u32 a = bestA, b = bestA + bestN;
    out.takeoff = duration * static_cast<f32>(a) / static_cast<f32>(samples);
    out.touchdown = duration * static_cast<f32>(b) / static_cast<f32>(samples);
    out.pelvisTakeoff = h[a][2];
    out.pelvisTouchdown = h[b][2];
    out.takeoffFoot = h[a - 1][0] <= h[a - 1][1] ? 0 : 1;
    out.landingFoot = h[b][0] <= h[b][1] ? 0 : 1;
    out.ok = true;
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
    for (const JumpClip* j : {&jumpStand, &jumpRun[0], &jumpRun[1]})
        if (j->clip && j->clip->skeletonId() != skeleton->id()) return false;
    if (!(jumpRunSpeed1 > jumpRunSpeed0) || jumpBlendIn <= 0.0f || fallBlendIn <= 0.0f || landBlendOut <= 0.0f ||
        fallSpeedRef <= 0.0f || landTime <= 0.0f || dodgeFade <= 0.0f || pelvisFrequency <= 0.0f ||
        !(reachLimit > 0.5f && reachLimit < 1.0f) || maxPelvisDrop < 0.0f)
        return false;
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

CharacterAnimator::CharacterAnimator(const LocomotionSet& set, const ActionSet* actions)
    : m_set(&set), m_idle(*set.skeleton), m_gaitA(*set.skeleton), m_gaitB(*set.skeleton),
      m_locomotion(*set.skeleton), m_dodge(*set.skeleton), m_output(*set.skeleton), m_scratch(*set.skeleton),
      m_transition(*set.skeleton), m_air(*set.skeleton), m_airB(*set.skeleton), m_frozen(*set.skeleton),
      m_actions(actions && actions->skeleton == set.skeleton && actions->valid() ? actions : nullptr),
      m_action(*set.skeleton), m_frozenUpper(*set.skeleton) {
    (void)m_output.evaluate(*set.skeleton);
}

usize CharacterAnimator::memoryBytes() const noexcept {
    return sizeof(*this) + m_idle.memoryBytes() + m_gaitA.memoryBytes() + m_gaitB.memoryBytes() +
           m_locomotion.memoryBytes() + m_dodge.memoryBytes() + m_output.memoryBytes() + m_scratch.memoryBytes() +
           m_transition.memoryBytes() + m_air.memoryBytes() + m_airB.memoryBytes() + m_frozen.memoryBytes() +
           m_action.memoryBytes() + m_frozenUpper.memoryBytes() - 12 * sizeof(Pose) - sizeof(AnimationTransition);
}

u8 CharacterAnimator::lowerFoot() const noexcept {
    const LocomotionRig& rig = m_set->rig;
    if (!rig.legs() || !pose().modelsValid()) return 0;
    const math::Vec3 up = rig.skeletonToCharacter.conjugate().rotate({0, 1, 0});
    const auto m = pose().models();
    return math::Vec3::dot(translationOf(m[static_cast<usize>(rig.toe[0])]), up) <=
                   math::Vec3::dot(translationOf(m[static_cast<usize>(rig.toe[1])]), up)
               ? 0
               : 1;
}

bool CharacterAnimator::movePelvis(Pose& pose, const math::Vec3& modelDelta) noexcept {
    const LocomotionRig& rig = m_set->rig;
    const Skeleton& sk = *m_set->skeleton;
    const u32 p = static_cast<u32>(rig.pelvis);
    const u32 parent = sk.parents()[p];
    const math::Quat pr = parent == kNoParent ? math::Quat::identity() : modelRotation(sk, pose, parent);
    LocalTransform local = pose.locals()[p];
    local.translation = local.translation + pr.conjugate().rotate(modelDelta);
    return pose.setLocal(p, local);
}

f32 CharacterAnimator::landCompression() const noexcept {
    const f32 x = m_land.time / m_set->landTime;
    if (!(x >= 0.0f) || x >= 1.0f || m_land.depth <= 0.0f) return 0.0f;
    // Down quickly (a quarter of the time), back up slowly; from zero at the
    // touch (the pose the air left is continuous) to zero at the end.
    const f32 shape = x < 0.25f ? smooth01(x / 0.25f) : 1.0f - smooth01((x - 0.25f) / 0.75f);
    return m_land.depth * shape;
}

void CharacterAnimator::updateAir(const AnimatorInput& in, f32 speed, f32 dt) noexcept {
    const LocomotionSet& set = *m_set;
    Air& a = m_airState;
    const bool clips = set.rig.pelvis >= 0 && (set.jumpStand.valid() || set.jumpRun[0].valid() || set.jumpRun[1].valid());
    if (in.resetContact) {
        a = {};
        m_land = {};
    }
    // The end of the last flight first, then a new take-off (one frame may hold both).
    if (a.airborne && (in.landed || in.grounded)) {
        const f32 into = in.landed ? in.landingSpeed : std::max(0.0f, -a.lastVertical);
        m_land.time = 0.0f;
        m_land.depth = std::clamp((into - set.landMinSpeed) * set.landDepthPerSpeed, 0.0f, set.maxLandDepth);
        m_land.standClip = set.jumpStand.valid() && speed < 1.0f;
        // The gait takes over on the foot that lands (phase 0: the left heel's
        // strike), so the first step is that foot's; hidden under the air pose.
        if (a.weight > 0.9f && speed > 0.5f) m_phase = lowerFoot() == 0 ? 0.0 : 0.5;
        a.airborne = false;
    }
    if (clips && in.jumped && !in.grounded) {
        a.airborne = true;
        a.voluntary = true;
        a.time = 0.0f;
        a.v0 = std::max(in.verticalSpeed, 1.0f);
        a.runMix = smooth01((speed - set.jumpRunSpeed0) / (set.jumpRunSpeed1 - set.jumpRunSpeed0));
        a.runFoot = lowerFoot();
        m_land = {};
    } else if (clips && !in.grounded && !a.airborne) {
        a.airborne = true;
        a.voluntary = false;
        a.time = 0.0f;
        a.v0 = set.fallSpeedRef;
        a.runMix = smooth01((speed - set.jumpRunSpeed0) / (set.jumpRunSpeed1 - set.jumpRunSpeed0));
        a.runFoot = lowerFoot();
    }
    if (a.airborne) {
        a.time += dt;
        a.lastVertical = in.verticalSpeed;
        if (a.voluntary || a.time > set.fallDelay)
            a.weight = std::min(1.0f, a.weight + dt / (a.voluntary ? set.jumpBlendIn : set.fallBlendIn));
    } else {
        a.weight = std::max(0.0f, a.weight - dt / set.landBlendOut);
    }
    if (m_land.time < 1.0e8f) m_land.time += dt;
    m_debug.airVoluntary = a.voluntary;
    m_debug.airWeight = a.weight;
    m_debug.landDepth = landCompression();
    if (a.airborne) {
        const f32 v = in.verticalSpeed;
        m_debug.air = a.voluntary && a.time < set.jumpPushLead + set.jumpBlendIn ? AirPhase::Takeoff
                    : std::fabs(v) < 0.15f * a.v0 ? AirPhase::Apex
                    : v > 0.0f ? AirPhase::Rising : AirPhase::Falling;
    } else {
        m_debug.air = m_debug.landDepth > 0.0f || a.weight > 0.0f ? AirPhase::Landing : AirPhase::Ground;
    }
}

bool CharacterAnimator::sampleJump(const JumpClip& c, f32 time, const Pose& anchorPose, Pose& out) noexcept {
    const LocomotionSet& set = *m_set;
    const Skeleton& sk = *set.skeleton;
    if (c.clip->sample(sk, out, time, TimeMode::Clamp) != SampleError::None || !out.evaluate(sk)) return false;
    const math::Vec3 up = set.rig.skeletonToCharacter.conjugate().rotate({0, 1, 0});
    const math::Vec3 own = translationOf(out.models()[static_cast<usize>(set.rig.pelvis)]);
    const math::Vec3 anchor = translationOf(anchorPose.models()[static_cast<usize>(set.rig.pelvis)]);
    // Across: where the gait's pelvis is (the capture travels; the capsule
    // carries the body). Up: in the flight the capture's own arc goes (the
    // capsule's arc replaces it), before take-off and after touch-down the
    // capture's crouch stays.
    f32 want = math::Vec3::dot(own, up);
    if (time > c.at.takeoff && time < c.at.touchdown) {
        const f32 f = (time - c.at.takeoff) / (c.at.touchdown - c.at.takeoff);
        want = c.at.pelvisTakeoff + (c.at.pelvisTouchdown - c.at.pelvisTakeoff) * f;
    }
    return movePelvis(out, horizontal(anchor - own, up) + up * (want - math::Vec3::dot(own, up)));
}

bool CharacterAnimator::landingStand(Pose& idle) noexcept {
    const LocomotionSet& set = *m_set;
    const JumpClip& c = set.jumpStand;
    if (!m_land.standClip || !c.valid() || m_land.time > 1.0e8f) return true;
    const f32 length = c.clip->duration() - c.at.touchdown;
    if (!(length > 0.0f) || m_land.time >= length) {
        m_land.standClip = false;
        return true;
    }
    const Skeleton& sk = *set.skeleton;
    // Across, the capture's pelvis stays where the idle's is.
    if (!idle.evaluate(sk) || !sampleJump(c, c.at.touchdown + m_land.time, idle, m_airB)) return false;
    const f32 fade = 0.25f;
    const f32 w = 1.0f - smooth01((m_land.time - (length - fade)) / fade);
    return PoseBlender::two(sk, idle, m_airB, w, idle) == BlendError::None;
}

bool CharacterAnimator::buildAir(const AnimatorInput& in, f32) noexcept {
    const LocomotionSet& set = *m_set;
    const Air& a = m_airState;
    if (a.weight <= 0.0f || set.rig.pelvis < 0) return true;
    const Skeleton& sk = *set.skeleton;
    const LocomotionRig& rig = set.rig;
    // After touch-down the pose the air left is held while it fades.
    const f32 vs = a.airborne ? in.verticalSpeed : a.lastVertical;
    const auto timeIn = [&](const JumpClip& c) {
        const f32 to = c.at.takeoff, flight = c.at.touchdown - c.at.takeoff;
        f32 t = 0.0f;
        if (a.voluntary) {
            // The flight read by the vertical speed (the apex where it is zero);
            // the push-off's last instants in real time as the body leaves.
            const f32 s = std::clamp(0.5f - 0.5f * vs / a.v0, 0.0f, 1.0f);
            t = std::min(to - set.jumpPushLead + a.time, to + s * flight);
        } else {
            // A fall: the descending half, reaching down as it speeds up.
            t = to + (0.5f + 0.5f * std::clamp(-vs / set.fallSpeedRef, 0.0f, 1.0f)) * flight;
        }
        return std::clamp(t, 0.0f, c.clip->duration());
    };
    if (!m_locomotion.evaluate(sk)) return false;
    const JumpClip* run = set.jumpRun[a.runFoot].valid() ? &set.jumpRun[a.runFoot]
                        : set.jumpRun[1 - a.runFoot].valid() ? &set.jumpRun[1 - a.runFoot] : nullptr;
    const JumpClip* stand = set.jumpStand.valid() ? &set.jumpStand : nullptr;
    const f32 mix = run && stand ? a.runMix : run ? 1.0f : 0.0f;
    if (mix < 1.0f) {
        m_debug.airClipTime = timeIn(*stand);
        if (!sampleJump(*stand, m_debug.airClipTime, m_locomotion, m_air)) return false;
    }
    if (mix > 0.0f) {
        Pose& target = mix < 1.0f ? m_airB : m_air;
        if (!sampleJump(*run, timeIn(*run), m_locomotion, target)) return false;
        if (mix < 1.0f && PoseBlender::two(sk, m_air, m_airB, mix, m_air) != BlendError::None) return false;
    }
    // No sole under the capsule's feet while airborne: the feet touch when the
    // controller does, never before.
    if (a.airborne && rig.legs()) {
        if (!m_air.evaluate(sk)) return false;
        const math::Vec3 up = rig.skeletonToCharacter.conjugate().rotate({0, 1, 0});
        const auto m = m_air.models();
        f32 lowest = 1.0e9f;
        for (usize s = 0; s < 2; ++s) {
            lowest = std::min(lowest, math::Vec3::dot(translationOf(m[static_cast<usize>(rig.toe[s])]), up) - rig.toeRestHeight);
            lowest = std::min(lowest, math::Vec3::dot(translationOf(m[static_cast<usize>(rig.foot[s])]), up) - rig.ankleRestHeight);
        }
        if (lowest < 0.0f && !movePelvis(m_air, up * -lowest)) return false;
    }
    return PoseBlender::two(sk, m_locomotion, m_air, smooth01(a.weight), m_locomotion) == BlendError::None;
}

bool CharacterAnimator::bendSpine(Pose& pose, f32 forward) noexcept {
    const LocomotionRig& rig = m_set->rig;
    if (std::fabs(forward) < 1.0e-5f) return true;
    const math::Vec3 right = rig.skeletonToCharacter.conjugate().rotate({1, 0, 0});
    static constexpr f32 kShare[3] = {0.40f, 0.35f, 0.25f};
    for (usize i = 0; i < 3; ++i)
        if (rig.spine[i] >= 0 &&
            !rotateJoint(*m_set->skeleton, pose, static_cast<u32>(rig.spine[i]), math::Quat::fromAxisAngle(right, forward * kShare[i])))
            return false;
    return true;
}

bool CharacterAnimator::dodgeBody(Pose& pose, const AnimatorInput& in, f32 dt) noexcept {
    const LocomotionSet& set = *m_set;
    const LocomotionRig& rig = set.rig;
    // The gameplay's clock shows; a cut dodge fades from where it was cut.
    const bool procedural = !set.dodge;
    const auto profile = [&](f32 p, f32& drop, f32& lean) {
        p = std::clamp(p, 0.0f, 1.0f);
        // Down in the push, held through the burst, up as it eases out.
        drop = set.dodgeDrop * (p < 0.25f ? smooth01(p / 0.25f) : p < 0.55f ? 1.0f : 1.0f - smooth01((p - 0.55f) / 0.45f));
        // Into the dodge at the push, back as it brakes, upright at the end.
        if (p < 0.25f) lean = set.dodgeLean * smooth01(p / 0.25f);
        else if (p < 0.70f) lean = set.dodgeLean + (-set.dodgeBrakeLean - set.dodgeLean) * smooth01((p - 0.25f) / 0.45f);
        else lean = -set.dodgeBrakeLean * (1.0f - smooth01((p - 0.70f) / 0.30f));
    };
    if (in.dodging && procedural) {
        // A dodge chained onto the last starts its clock again: what the body
        // showed is carried and decays (no pop), the new dodge shows at once.
        if (m_dodgeWeight > 0.0f && in.dodgeProgress < m_dodgeShown) {
            f32 d0, l0, d1, l1;
            profile(m_dodgeShown, d0, l0);
            profile(in.dodgeProgress, d1, l1);
            m_dodgeCarry[0] = (d0 - d1) * smooth01(m_dodgeWeight) + m_dodgeCarry[0];
            m_dodgeCarry[1] = (l0 - l1) * smooth01(m_dodgeWeight) + m_dodgeCarry[1];
            m_dodgeWeight = 1.0f;
        }
        m_dodgeShown = in.dodgeProgress;
        m_dodgeWeight = std::min(1.0f, m_dodgeWeight + dt / 0.06f);
    } else {
        m_dodgeWeight = std::max(0.0f, m_dodgeWeight - dt / set.dodgeFade);
    }
    for (f32& c : m_dodgeCarry) c *= std::max(0.0f, 1.0f - dt / 0.08f);
    m_debug.dodgeWeight = m_dodgeWeight;
    m_extraDrop = landCompression() * (m_land.standClip ? m_moveWeight : 1.0f);
    f32 spine = set.landSpineBend * m_extraDrop;
    if ((m_dodgeWeight > 0.0f || m_dodgeCarry[0] != 0.0f || m_dodgeCarry[1] != 0.0f) && rig.root >= 0) {
        const f32 w = smooth01(m_dodgeWeight);
        f32 drop = 0.0f, lean = 0.0f;
        profile(m_dodgeShown, drop, lean);
        drop = drop * w + m_dodgeCarry[0];
        lean = lean * w + m_dodgeCarry[1];
        m_extraDrop += drop;
        spine += set.dodgeSpineBend * (drop / std::max(set.dodgeDrop, 1.0e-4f));
        // Lean towards where the dodge travels (in the character's frame);
        // stepping back, the chest stays over the feet and leans a little
        // forward instead (a backstep is not a fall backwards).
        const math::Quat c2s = rig.skeletonToCharacter.conjugate();
        const math::Vec3 up = c2s.rotate({0, 1, 0});
        const f32 across = std::sin(in.moveAngle), along = std::cos(in.moveAngle);
        const math::Vec3 tilt = c2s.rotate({across * lean, 0.0f, along >= 0.0f ? along * lean : -along * std::fabs(lean) * set.dodgeBackLean});
        const f32 angle = tilt.length();
        if (angle > 1.0e-5f &&
            !rotateRoot(pose, static_cast<u32>(rig.root), math::Quat::fromAxisAngle(math::Vec3::cross(up, tilt * (1.0f / angle)).normalized(), angle)))
            return false;
    }
    return bendSpine(pose, spine);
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
    // From rest, a landing plays where the idle would.
    if (!landingStand(m_idle)) return false;

    // 1. Which clip: direction, then speed; a change starts a crossfade in
    //    time (never a steady mix) from the clip that showed most.
    const u32 previousGroup = m_group;
    const u32 id = pickClip(in, speed);
    if (id != m_gait) {
        // A change that interrupts a crossfade would drop the clip it was
        // fading from: the pose of the last frame is frozen and fades out
        // instead (dead blending), so nothing shows a step.
        if (m_gaitFade < 1.0f && m_moveWeight > 0.0f && id != m_gaitFrom) {
            for (usize j = 0; j < sk.size(); ++j)
                if (!m_frozen.setLocal(j, m_locomotion.locals()[j])) return false;
            m_frozenWeight = 1.0f;
        }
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
    // A dodge outruns any stride: the legs take one lunge step at the clip's
    // own cadence (never sped up to the dodge's speed), the body carries the rest.
    if (in.dodging && !set.dodge) rate = set.dodgeGaitRate;
    // A start from rest begins at the push-off; the weight never steps.
    if (m_moveWeight <= 0.0f && wanted > 0.0f) m_phase = g.startPhase;
    if (wanted > m_moveWeight) m_moveWeight = std::min(wanted, m_moveWeight + dt / set.moveWeightRise);
    else m_moveWeight = std::max(wanted, m_moveWeight - dt / set.moveWeightFall);
    // Stopping: the stride freezes where it is and settles into the idle.
    const f32 footSpeed = speed < 0.05f && !in.dodging ? 0.0f : rate * g.groundSpeed;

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
    // 5. The air over all of it (jump, fall, the end of a landing's fade).
    if (!buildAir(in, dt)) return false;
    // 6. What an interrupted crossfade left, fading out.
    if (m_frozenWeight > 0.0f) {
        if (PoseBlender::two(sk, m_locomotion, m_frozen, smooth01(m_frozenWeight), m_locomotion) != BlendError::None)
            return false;
        m_frozenWeight = std::max(0.0f, m_frozenWeight - in.dt / set.deadBlendTime); // real time, also airborne
    }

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
    // The dodge's own lean replaces this one while it shows.
    const f32 own = 1.0f - smooth01(m_dodgeWeight);
    const f32 targets[2] = {own * std::clamp(in.accelForward * set.leanPerAccel, -set.maxLean, set.maxLean),
                            own * std::clamp(in.accelRight * set.leanPerAccel, -set.maxLean, set.maxLean)};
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
    // A dodge outruns any stride: the feet are placed on the ground, not locked.
    const bool lockable = active && !in.dodging;
    // A teleport forgets the feet; anything else (a jump, a dodge) lets the
    // locks go over lockRelease from where they hold.
    if (in.resetContact) {
        for (FootContact& f : m_feet) f = {};
    }
    if (!rig.legs()) return true;
    if (!pose.evaluate(sk)) return false;
    const math::Quat c2s = rig.skeletonToCharacter.conjugate();
    const math::Vec3 up = c2s.rotate({0, 1, 0});
    const math::Vec3 velocity = c2s.rotate({speed * std::sin(in.moveAngle), 0.0f, speed * std::cos(in.moveAngle)});
    const math::Quat unturn = math::Quat::fromAxisAngle(up, -in.yawDelta);
    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    // Airborne, the ground is only a floor: no sole is drawn under what is
    // below it (the trailing foot over the edge it just left).
    const bool floorOnly = !active && !in.grounded && in.ground != nullptr;

    // 1. Contact on the animated toe (the animation's flat ground): lock it
    //    where it touched, let it go when it lifts or the lock would stretch.
    math::Vec3 offset[2]{};
    f32 animated[2]{};
    for (usize s = 0; s < 2; ++s) {
        FootContact& f = m_feet[s];
        const auto models = pose.models();
        const math::Vec3 toe = translationOf(models[static_cast<usize>(rig.toe[s])]);
        animated[s] = math::Vec3::dot(toe, up) - rig.toeRestHeight;
        if (!lockable && f.locked) {
            f.locked = false;
            f.offset = horizontal(f.lock - toe, up);
            f.release = 1.0f;
        }
        if (lockable) {
            if (f.locked) {
                f.lock = unturn.rotate(f.lock) - velocity * dt;
                const math::Vec3 error = horizontal(f.lock - toe, up);
                if (animated[s] > set.releaseHeight || error.length() > set.maxLockError) {
                    f.locked = false;
                    // Let go from at most the stretch allowed: a lock that a
                    // jump of the animation left far behind is not dragged along.
                    const f32 e = error.length();
                    f.offset = e > set.maxLockError ? error * (set.maxLockError / e) : error;
                    f.release = 1.0f;
                }
            }
            if (!f.locked && animated[s] < set.lockHeight && speed < 12.0f) {
                f.locked = true;
                f.lock = toe + (f.release > 0.0f ? f.offset * smooth01(f.release) : math::Vec3::zero());
                f.release = 0.0f;
            }
        }
        if (f.locked) offset[s] = horizontal(f.lock - toe, up);
        else if (f.release > 0.0f) {
            f.offset = unturn.rotate(f.offset);
            offset[s] = f.offset * smooth01(f.release);
            f.release = std::max(0.0f, f.release - dt / set.lockRelease);
        }
        m_debug.locked[s] = f.locked;
        m_debug.lockError[s] = offset[s].length();
    }

    // 2. The ground under the toe and the heel of each foot where it will be
    //    drawn (this frame's pose, the lock's place). A slope pitches the foot;
    //    an edge (toe and heel on different steps) carries it on the higher.
    f32 gToe[2]{nan, nan}, gHeel[2]{nan, nan}, pitch[2]{0.0f, 0.0f}, reach[2]{0.0f, 0.0f};
    math::Vec3 target[2]{};
    for (usize s = 0; s < 2; ++s) {
        FootContact& f = m_feet[s];
        const auto models = pose.models();
        const math::Vec3 toe = translationOf(models[static_cast<usize>(rig.toe[s])]) + offset[s];
        const math::Vec3 ankle = translationOf(models[static_cast<usize>(rig.foot[s])]) + offset[s];
        const f32 legacy = s == 0 ? in.groundLeft : in.groundRight;
        const auto query = [&](const math::Vec3& p) {
            if (!active && !floorOnly) return nan;
            const f32 g = in.ground ? in.ground->groundHeight(p) : legacy;
            return std::isfinite(g) && std::fabs(g) <= set.maxGroundOffset ? g : nan;
        };
        gToe[s] = query(toe);
        gHeel[s] = query(ankle);
        const bool hasT = std::isfinite(gToe[s]), hasH = std::isfinite(gHeel[s]);
        const math::Vec3 sole = horizontal(toe - ankle, up);
        f32 support = 0.0f;
        if (!active) {
            // floor only
        } else if (hasT && hasH && std::fabs(gToe[s] - gHeel[s]) <= set.edgeStep && sole.length() > 0.02f) {
            support = gHeel[s];
            pitch[s] = std::clamp(std::atan2(gToe[s] - gHeel[s], sole.length()), -set.maxFootPitch, set.maxFootPitch);
        } else if (hasT || hasH) {
            support = std::max(hasT ? gToe[s] : -1.0e9f, hasH ? gHeel[s] : -1.0e9f);
        }
        // A foot that is down stands on what is there; one in the air meets a
        // raised step quickly and a lower one gently.
        const bool down = f.locked || animated[s] < set.lockHeight;
        const f32 rise = (down ? set.plantedGroundRate : set.groundRiseRate) * dt;
        const f32 fall = (down ? set.plantedGroundRate : set.groundRate) * dt;
        f.ground += std::clamp(support - f.ground, -fall, rise);
        // The pitch shows on a foot that is down and fades as it lifts.
        pitch[s] *= 1.0f - smooth01((animated[s] - set.lockHeight) / (set.releaseHeight - set.lockHeight));
        // Where the ankle goes, never with a point of the sole under the ground.
        target[s] = translationOf(models[static_cast<usize>(rig.foot[s])]) + offset[s] + up * f.ground;
        const f32 heelAt = math::Vec3::dot(target[s], up) - rig.ankleRestHeight;
        const f32 toeAt = math::Vec3::dot(toe, up) + f.ground + sole.length() * std::tan(pitch[s]) - rig.toeRestHeight;
        f32 raise = 0.0f;
        if (hasH) raise = std::max(raise, gHeel[s] - heelAt);
        if (hasT) raise = std::max(raise, gToe[s] - toeAt);
        target[s] = target[s] + up * raise;
        m_debug.footGround[s] = f.ground;
        m_debug.footPitch[s] = pitch[s];
        m_debug.footRaise[s] = raise;
        // How far the pelvis must go down for this leg to reach (beyond what
        // the animation already reaches, never past reachLimit of the leg).
        const math::Vec3 hip = translationOf(models[static_cast<usize>(rig.thigh[s])]);
        const math::Vec3 knee = translationOf(models[static_cast<usize>(rig.calf[s])]);
        const math::Vec3 animAnkle = translationOf(models[static_cast<usize>(rig.foot[s])]);
        const f32 length = (knee - hip).length() + (animAnkle - knee).length();
        const f32 limit = std::min(std::max((animAnkle - hip).length(), set.reachLimit * length), 0.999f * length);
        const math::Vec3 v = target[s] - hip;
        if (v.length() > limit) {
            const f32 b = math::Vec3::dot(v, up);
            const f32 disc = limit * limit - horizontal(v, up).lengthSquared();
            reach[s] = disc > 0.0f ? -b - std::sqrt(disc) : -b;
        }
    }

    // 3. The pelvis: down as far as the legs need (critically damped, never
    //    up: the capsule stands on what is under it), plus a landing's or a
    //    dodge's own compression.
    {
        const f32 wanted = active ? std::clamp(std::max(reach[0], reach[1]), 0.0f, set.maxReachDrop) : 0.0f;
        const f32 w = set.pelvisFrequency;
        f32 left = dt;
        while (left > 0.0f) {
            const f32 h = std::min(left, 1.0f / 240.0f);
            m_pelvisRate += (w * w * (wanted - m_reachDrop) - 2.0f * w * m_pelvisRate) * h;
            m_reachDrop += m_pelvisRate * h;
            left -= h;
        }
        m_reachDrop = std::clamp(m_reachDrop, 0.0f, set.maxReachDrop);
    }
    const f32 drop = std::min(m_reachDrop + (in.grounded ? m_extraDrop : 0.0f), set.maxPelvisDrop);
    m_pelvisDrop = -drop;
    m_debug.pelvisDrop = m_pelvisDrop;
    // The legs' joints as they are now; the pelvis drop moves both chains
    // rigidly and the IK of one leg never moves the other, so the pose is
    // evaluated once, at the end.
    math::Vec3 joints[2][4];
    {
        const auto models = pose.models();
        const math::Vec3 lowered = up * -drop;
        for (usize s = 0; s < 2; ++s) {
            joints[s][0] = translationOf(models[static_cast<usize>(rig.thigh[s])]) + lowered;
            joints[s][1] = translationOf(models[static_cast<usize>(rig.calf[s])]) + lowered;
            joints[s][2] = translationOf(models[static_cast<usize>(rig.foot[s])]) + lowered;
            joints[s][3] = translationOf(models[static_cast<usize>(rig.toe[s])]) + lowered;
        }
    }
    bool changed = false;
    if (rig.pelvis >= 0 && drop > 1.0e-5f) {
        if (!movePelvis(pose, up * -drop)) return false;
        changed = true;
    }

    // 4. Two-bone IK: the knee bends in its own plane to the reach, the thigh
    //    turns the ankle onto the target, the foot keeps its orientation and
    //    then follows the slope.
    for (usize s = 0; s < 2; ++s) {
        m_debug.reachShort[s] = 0.0f;
        const u32 thigh = static_cast<u32>(rig.thigh[s]), calf = static_cast<u32>(rig.calf[s]),
                  foot = static_cast<u32>(rig.foot[s]);
        const math::Vec3 hip = joints[s][0], knee = joints[s][1], ankle = joints[s][2];
        if ((target[s] - ankle).lengthSquared() < 1.0e-10f && std::fabs(pitch[s]) < 1.0e-4f) continue;
        const f32 la = (knee - hip).length(), lb = (ankle - knee).length();
        if (la < 1.0e-4f || lb < 1.0e-4f) continue;
        const f32 wantedReach = (target[s] - hip).length();
        const f32 d = std::clamp(wantedReach, std::fabs(la - lb) + 1.0e-3f, (la + lb) * 0.999f);
        m_debug.reachShort[s] = std::max(0.0f, wantedReach - d);
        const math::Vec3 u = hip - knee, w = ankle - knee;
        const f32 current = std::acos(std::clamp(math::Vec3::dot(u, w) / (la * lb), -1.0f, 1.0f));
        const f32 wanted = std::acos(std::clamp((la * la + lb * lb - d * d) / (2.0f * la * lb), -1.0f, 1.0f));
        math::Vec3 axis = math::Vec3::cross(u, w);
        if (axis.lengthSquared() < 1.0e-10f) axis = c2s.rotate({1, 0, 0});
        const math::Quat bend = math::Quat::fromAxisAngle(axis.normalized(), wanted - current);
        const math::Vec3 ankleBent = knee + bend.rotate(w);
        const math::Quat swing = fromTo(ankleBent - hip, target[s] - hip);
        if (!rotateJoint(sk, pose, calf, bend) || !rotateJoint(sk, pose, thigh, swing) ||
            !rotateJoint(sk, pose, foot, (swing * bend).conjugate()))
            return false;
        if (std::fabs(pitch[s]) > 1.0e-4f) {
            const math::Vec3 sole = horizontal(joints[s][3] - ankle, up);
            if (sole.lengthSquared() > 1.0e-6f &&
                !rotateJoint(sk, pose, foot, math::Quat::fromAxisAngle(math::Vec3::cross(sole, up).normalized(), pitch[s])))
                return false;
        }
        changed = true;
        // A leg that cannot reach its lock lets the foot go (it lifts).
        if (m_feet[s].locked && m_debug.reachShort[s] > 0.03f) {
            m_feet[s].locked = false;
            m_feet[s].offset = offset[s];
            m_feet[s].release = 1.0f;
        }
    }
    return !changed || pose.evaluate(sk);
}

bool CharacterAnimator::applyAction(Pose& pose, const AnimatorInput& in, f32 dt) noexcept {
    if (!m_actions) return true;
    const ActionSet& set = *m_actions;
    const Skeleton& sk = *m_set->skeleton;
    // What the gameplay says now: an action shows only in a phase it has a window for.
    u16 shown = kNoAction;
    f32 time = 0.0f;
    ActionPhase phase = ActionPhase::None;
    const u32 instance = in.action ? in.action->instance : 0u;
    if (in.action && in.action->action < set.actions.size() &&
        actionClipTime(set.actions[in.action->action], in.action->phase, in.action->progress, in.action->phaseTime, time)) {
        shown = in.action->action;
        phase = in.action->phase;
    }
    // Any change (begun, cut, ended, another action or another instance of
    // it): the pose on screen is frozen and fades out over the upper body.
    // The new state shows on this frame; the old one has no say in it.
    if (m_started && (shown != m_actionShown || (shown != kNoAction && instance != m_actionInstance))) {
        const Pose& onScreen = this->pose();
        for (usize j = 0; j < sk.size(); ++j)
            if (!m_frozenUpper.setLocal(j, onScreen.locals()[j])) return false;
        m_upperFade = set.fadeMask ? 1.0f : 0.0f;
        ++m_debug.actionChanges;
    }
    m_actionShown = shown;
    m_actionInstance = instance;
    m_debug.action = shown;
    m_debug.actionPhase = phase;
    m_debug.actionTime = time;
    m_debug.actionInstance = instance;
    if (shown != kNoAction) {
        const ActionClip& a = set.actions[shown];
        if (a.clip->sample(sk, m_action, time, TimeMode::Clamp) != SampleError::None) return false;
        // The torso: the clip's change from its own reference, added to the
        // locomotion's in each joint's frame, so the walk's spine stays.
        if (a.additiveMask) {
            const auto weights = a.additiveMask->weights();
            const auto ref = set.references[shown].locals();
            const auto clip = m_action.locals();
            for (usize j = 0; j < sk.size(); ++j) {
                const f32 w = weights[j] * a.additiveWeight;
                if (w <= 0.0f) continue;
                LocalTransform local = pose.locals()[j];
                const math::Quat added = (local.rotation * ref[j].rotation.conjugate() * clip[j].rotation).normalized();
                local.rotation = w >= 1.0f ? added : math::Quat::slerp(local.rotation, added, w).normalized();
                if (!pose.setLocal(j, local)) return false;
            }
        }
        // The arms: the clip's own.
        if (a.overrideMask && PoseBlender::maskedTwo(sk, pose, m_action, *a.overrideMask, 1.0f, pose) != BlendError::None)
            return false;
    }
    if (m_upperFade > 0.0f && set.fadeMask) {
        if (PoseBlender::maskedTwo(sk, pose, m_frozenUpper, *set.fadeMask, smooth01(m_upperFade), pose) != BlendError::None)
            return false;
        m_upperFade = std::max(0.0f, m_upperFade - dt / std::max(set.fadeOut, 1.0e-3f));
    }
    m_debug.upperFade = m_upperFade;
    return true;
}

bool CharacterAnimator::applyGrip(Pose& pose, const AnimatorInput& in, f32 dt) noexcept {
    if (!m_actions || !m_actions->hand.valid()) {
        m_debug.grip = {};
        return true;
    }
    const ActionSet& set = *m_actions;
    const Skeleton& sk = *m_set->skeleton;
    // Holding begins at once (the piece is in the hand on the frame the
    // gameplay puts it there); letting go is a short way back to the animation.
    const bool held = in.grip && in.grip->active;
    if (held) {
        m_gripWeight = 1.0f;
        m_lastGrip = *in.grip;
    } else {
        m_gripWeight = std::max(0.0f, m_gripWeight - dt / std::max(set.gripRelease, 1.0e-3f));
    }
    if (m_gripWeight <= 0.0f || in.resetContact) m_gripCarry.valid = false;
    if (m_gripWeight <= 0.0f) {
        m_debug.grip = {};
        return true;
    }
    m_gripCarry.follow = 1.0f - std::exp(-std::max(set.gripRollFollow, 0.0f) * dt);
    GripResult r = solveHandGrip(sk, pose, set.hand, m_lastGrip, m_gripWeight, set.grip, m_gripCarry);
    if (r.state != GripState::None) {
        m_gripCarry.hand = jointModelRotation(sk, pose, static_cast<u32>(set.hand.hand));
        m_gripCarry.valid = true;
    }
    if (r.state == GripState::None) {
        ++m_debug.gripFailures;
        m_debug.grip = {};
        return pose.modelsValid() || pose.evaluate(sk);
    }
    if (!held) r.state = GripState::Releasing;
    // The fingers close on the grip (children of the hand: the arm does not move).
    if (!set.gripPose.empty() && set.fingerMask &&
        PoseBlender::maskedTwo(sk, pose, set.gripPose[0], *set.fingerMask, m_gripWeight, pose) != BlendError::None)
        return false;
    // ...and round the handle itself (its radius is the piece's).
    if (!pose.modelsValid() && !pose.evaluate(sk)) return false;
    (void)wrapFingers(sk, pose, set.hand, m_lastGrip.handleRadius, m_gripWeight);
    m_debug.grip = r;
    return true;
}

bool CharacterAnimator::update(const AnimatorInput& in) noexcept {
    const Skeleton& sk = *m_set->skeleton;
    if (!std::isfinite(in.dt) || in.dt < 0.0f || !std::isfinite(in.speed) || !std::isfinite(in.dodgeProgress) ||
        !std::isfinite(in.moveAngle) || !std::isfinite(in.accelForward) || !std::isfinite(in.accelRight) ||
        !std::isfinite(in.yawDelta) || !std::isfinite(in.verticalSpeed) || !std::isfinite(in.landingSpeed)) {
        ++m_debug.failures;
        return false;
    }
    const f32 speed = std::max(in.speed, 0.0f);
    // The air from the controller's own state and events (take-off, flight, touch-down).
    updateAir(in, speed, in.dt);
    // Airborne, the legs hold their stride under the air pose.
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
    // The two poses take turns (an index, not a swap: moving a Pose moves its
    // vectors, and a debug STL allocates a proxy for every moved container).
    const Pose& visual = m_transition.visual();
    Pose& next = m_front == 0 ? m_scratch : m_output;
    for (usize j = 0; j < sk.size(); ++j)
        if (!next.setLocal(j, visual.locals()[j])) { ++m_debug.failures; return false; }
    // M7, the order of composition (agi/motion/ActionLayer.hpp): the action
    // over the upper body, then the body (lean, dodge), the feet, the hand last.
    if (!applyAction(next, in, in.dt) || !lean(next, in, in.dt) || !dodgeBody(next, in, in.dt) ||
        !contact(next, in, in.grounded ? speed : 0.0f, in.dt) ||
        (!next.modelsValid() && !next.evaluate(sk)) || !applyGrip(next, in, in.dt) ||
        (!next.modelsValid() && !next.evaluate(sk))) {
        ++m_debug.failures;
        return false;
    }
    m_front ^= 1u;
    return true;
}

} // namespace agi::motion
