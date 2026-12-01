#include "agi/motion/LimbIk.hpp"

#include <algorithm>
#include <cmath>

namespace agi::motion {

namespace {

[[nodiscard]] math::Vec3 translationOf(const math::Affine3x4& m) noexcept { return {m.m[0][3], m.m[1][3], m.m[2][3]}; }

[[nodiscard]] bool finite(const math::Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Any unit vector perpendicular to v (unit).
[[nodiscard]] math::Vec3 perpendicular(const math::Vec3& v) noexcept {
    math::Vec3 p = math::Vec3::cross(v, {1, 0, 0});
    if (p.lengthSquared() < 1.0e-6f) p = math::Vec3::cross(v, {0, 1, 0});
    return p.normalized();
}

} // namespace

math::Quat rotationBetween(math::Vec3 a, math::Vec3 b) noexcept {
    a = a.normalized();
    b = b.normalized();
    const f32 d = math::Vec3::dot(a, b);
    if (d > 0.999999f) return math::Quat::identity();
    if (d < -0.999999f) return math::Quat::fromAxisAngle(perpendicular(a), 3.14159265f);
    const math::Vec3 c = math::Vec3::cross(a, b);
    return math::Quat(c.x, c.y, c.z, 1.0f + d).normalized();
}

math::Quat jointModelRotation(const Skeleton& sk, const Pose& pose, u32 joint) noexcept {
    const auto parents = sk.parents();
    const auto locals = pose.locals();
    math::Quat q = locals[joint].rotation;
    for (u32 k = parents[joint]; k != kNoParent; k = parents[k]) q = locals[k].rotation * q;
    return q.normalized();
}

bool rotateJointInModel(const Skeleton& sk, Pose& pose, u32 joint, const math::Quat& q) noexcept {
    const u32 parent = sk.parents()[joint];
    const math::Quat p = parent == kNoParent ? math::Quat::identity() : jointModelRotation(sk, pose, parent);
    LocalTransform local = pose.locals()[joint];
    local.rotation = (p.conjugate() * q * p * local.rotation).normalized();
    return pose.setLocal(joint, local);
}

bool setJointModelRotation(const Skeleton& sk, Pose& pose, u32 joint, const math::Quat& q) noexcept {
    const u32 parent = sk.parents()[joint];
    const math::Quat p = parent == kNoParent ? math::Quat::identity() : jointModelRotation(sk, pose, parent);
    LocalTransform local = pose.locals()[joint];
    local.rotation = (p.conjugate() * q).normalized();
    return pose.setLocal(joint, local);
}

TwoBoneResult solveTwoBone(const Skeleton& sk, Pose& pose, const TwoBoneChain& chain, const math::Vec3& target,
                           const math::Vec3& pole, const TwoBoneSettings& settings,
                           const math::Quat* endRotation) noexcept {
    TwoBoneResult r{};
    const usize n = sk.size();
    if (chain.upper >= n || chain.lower >= n || chain.end >= n || !pose.modelsValid() || !finite(target) || !finite(pole) ||
        !(settings.maxExtension > 0.0f) || settings.maxExtension > 1.0f)
        return r;
    // The chain must be a chain: lower under upper, end under lower.
    const auto parents = sk.parents();
    if (parents[chain.lower] != chain.upper || parents[chain.end] != chain.lower) return r;
    const auto models = pose.models();
    const math::Vec3 a = translationOf(models[chain.upper]);
    const math::Vec3 b = translationOf(models[chain.lower]);
    const math::Vec3 c = translationOf(models[chain.end]);
    const f32 la = (b - a).length(), lb = (c - b).length();
    if (la < 1.0e-4f || lb < 1.0e-4f) return r;
    r.length = la + lb;
    const math::Vec3 toTarget = target - a;
    r.wanted = toTarget.length();
    if (r.wanted < 1.0e-5f) return r;
    const math::Vec3 u = toTarget * (1.0f / r.wanted);
    // Never further than the limb straightened to maxExtension, never folded
    // closer than its two bones allow.
    const f32 bendFloor = std::clamp(settings.minBend, 0.0f, 3.0f);
    const f32 nearest = std::max(std::fabs(la - lb) + 1.0e-3f, std::sqrt(std::max(0.0f, la * la + lb * lb - 2.0f * la * lb * std::cos(bendFloor))));
    const f32 d = std::clamp(r.wanted, nearest, r.length * settings.maxExtension);
    r.shortfall = std::fabs(r.wanted - d);

    // The bend plane: through the upper joint, the target and the pole.
    math::Vec3 side = (pole - a) - u * math::Vec3::dot(pole - a, u);
    if (side.lengthSquared() < 1.0e-8f) side = (b - a) - u * math::Vec3::dot(b - a, u);
    side = side.lengthSquared() < 1.0e-8f ? perpendicular(u) : side.normalized();
    const f32 cosA = std::clamp((la * la + d * d - lb * lb) / (2.0f * la * d), -1.0f, 1.0f);
    const f32 sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));
    const math::Vec3 elbow = a + u * (la * cosA) + side * (la * sinA);
    const math::Vec3 end = a + u * d;

    // Upper bone onto the new middle joint, then the lower bone onto the end.
    const math::Quat swing = rotationBetween(b - a, elbow - a);
    if (!rotateJointInModel(sk, pose, chain.upper, swing)) return r;
    const math::Vec3 cAfter = a + swing.rotate(c - a);
    const math::Quat bend = rotationBetween(cAfter - elbow, end - elbow);
    if (!rotateJointInModel(sk, pose, chain.lower, bend)) return r;
    if (endRotation && !setJointModelRotation(sk, pose, chain.end, endRotation->normalized())) return r;
    if (!pose.evaluate(sk)) return r;
    const auto after = pose.models();
    const math::Vec3 a2 = translationOf(after[chain.upper]), b2 = translationOf(after[chain.lower]),
                     c2 = translationOf(after[chain.end]);
    const math::Vec3 u1 = a2 - b2, w1 = c2 - b2;
    r.bend = std::acos(std::clamp(math::Vec3::dot(u1, w1) / std::max(u1.length() * w1.length(), 1.0e-12f), -1.0f, 1.0f));
    r.applied = true;
    return r;
}

} // namespace agi::motion
