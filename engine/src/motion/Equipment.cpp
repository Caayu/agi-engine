#include "agi/motion/Equipment.hpp"

#include <algorithm>
#include <cmath>

namespace agi::motion {

namespace {

[[nodiscard]] math::Vec3 translationOf(const math::Affine3x4& m) noexcept { return {m.m[0][3], m.m[1][3], m.m[2][3]}; }

[[nodiscard]] bool finite(const math::Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Rotation whose columns are the orthonormal axes x, y, z (right-handed).
[[nodiscard]] math::Quat quatFromAxes(const math::Vec3& x, const math::Vec3& y, const math::Vec3& z) noexcept {
    const f32 m00 = x.x, m01 = y.x, m02 = z.x;
    const f32 m10 = x.y, m11 = y.y, m12 = z.y;
    const f32 m20 = x.z, m21 = y.z, m22 = z.z;
    const f32 trace = m00 + m11 + m22;
    math::Quat q{};
    if (trace > 0.0f) {
        const f32 s = std::sqrt(trace + 1.0f) * 2.0f;
        q = math::Quat((m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s);
    } else if (m00 > m11 && m00 > m22) {
        const f32 s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = math::Quat(0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s);
    } else if (m11 > m22) {
        const f32 s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = math::Quat((m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s);
    } else {
        const f32 s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = math::Quat((m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s);
    }
    return q.normalized();
}

// The frame whose +Z is `axis` (unit) and whose +X is as near `across` as it can be.
[[nodiscard]] math::Quat frameAlong(const math::Vec3& axis, math::Vec3 across) noexcept {
    across = across - axis * math::Vec3::dot(across, axis);
    if (across.lengthSquared() < 1.0e-8f) {
        across = math::Vec3::cross(axis, {0.0f, 1.0f, 0.0f});
        if (across.lengthSquared() < 1.0e-8f) across = math::Vec3::cross(axis, {1.0f, 0.0f, 0.0f});
    }
    const math::Vec3 x = across.normalized();
    const math::Vec3 y = math::Vec3::cross(axis, x);
    return quatFromAxes(x, y, axis);
}

[[nodiscard]] f32 angleBetween(const math::Vec3& a, const math::Vec3& b) noexcept {
    // atan2 of |a x b| and a.b: exact also for small angles.
    return std::atan2(math::Vec3::cross(a, b).length(), math::Vec3::dot(a, b));
}

} // namespace

const char* gripStateName(GripState state) noexcept {
    switch (state) {
        case GripState::None: return "none";
        case GripState::Held: return "held";
        case GripState::Short: return "short";
        case GripState::Releasing: return "releasing";
    }
    return "?";
}

bool socketFrame(const Pose& pose, const Socket& socket, EquipmentFrame& out) noexcept {
    if (!socket.valid() || !pose.modelsValid() || static_cast<usize>(socket.joint) >= pose.models().size()) return false;
    const math::Affine3x4& m = pose.models()[static_cast<usize>(socket.joint)];
    out.origin = m.transformPoint(socket.position);
    // The joint's rotation from its model matrix (the rig has unit scales).
    const math::Vec3 x = m.transformDirection({1, 0, 0}).normalized();
    const math::Vec3 y = m.transformDirection({0, 1, 0}).normalized();
    const math::Vec3 z = math::Vec3::cross(x, y).normalized();
    out.rotation = (quatFromAxes(x, math::Vec3::cross(z, x), z) * socket.rotation).normalized();
    return finite(out.origin);
}

bool measureHandHold(const Skeleton& sk, const Pose& pose, const HandMeasureJoints& f, HandRig& rig, f32 forwardTilt, f32 palmDepth,
                     f32 knuckleShare) noexcept {
    const usize n = sk.size();
    const auto in = [n](i32 j) { return j >= 0 && static_cast<usize>(j) < n; };
    if (!in(rig.hand) || !in(f.index1) || !in(f.middle1) || !in(f.pinky1) || !in(f.thumb1) || !pose.modelsValid()) return false;
    const auto m = pose.models();
    const math::Vec3 wrist = translationOf(m[static_cast<usize>(rig.hand)]);
    const math::Vec3 middle = translationOf(m[static_cast<usize>(f.middle1)]);
    const math::Vec3 index = translationOf(m[static_cast<usize>(f.index1)]);
    const math::Vec3 pinky = translationOf(m[static_cast<usize>(f.pinky1)]);
    const math::Vec3 thumb = translationOf(m[static_cast<usize>(f.thumb1)]);
    const f32 palmLength = (middle - wrist).length();
    if (palmLength < 0.02f) return false;
    const math::Vec3 along = (middle - wrist) * (1.0f / palmLength);
    math::Vec3 across = (index - pinky) - along * math::Vec3::dot(index - pinky, along);
    if (across.lengthSquared() < 1.0e-6f) return false;
    across = across.normalized();
    // The palm faces the thumb's base.
    math::Vec3 palm = math::Vec3::cross(along, across);
    if (math::Vec3::dot(thumb - wrist, palm) < 0.0f) palm = palm * -1.0f;
    const math::Vec3 hold = wrist + along * (knuckleShare * palmLength) + palm * palmDepth;
    const math::Vec3 z = (across * std::cos(forwardTilt) + along * std::sin(forwardTilt)).normalized();
    const math::Quat equipment = frameAlong(z, along);
    const math::Quat handRot = jointModelRotation(sk, pose, static_cast<u32>(rig.hand));
    rig.holdPoint = handRot.conjugate().rotate(hold - wrist);
    rig.holdRotation = (handRot.conjugate() * equipment).normalized();
    return finite(rig.holdPoint);
}

GripResult solveHandGrip(const Skeleton& sk, Pose& pose, const HandRig& rig, const GripRequest& request, f32 weight,
                         const GripSettings& settings, const GripContinuity& continuity) noexcept {
    GripResult r{};
    weight = std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
    if (!request.active || weight <= 0.0f || !rig.valid() || !pose.modelsValid() || !finite(request.origin) ||
        !finite(request.axis) || request.axis.lengthSquared() < 1.0e-8f || !(request.holdMin <= request.holdMax))
        return r;
    const usize n = sk.size();
    const u32 clavicle = static_cast<u32>(rig.clavicle), upper = static_cast<u32>(rig.upper), lower = static_cast<u32>(rig.lower),
              hand = static_cast<u32>(rig.hand);
    if (clavicle >= n || upper >= n || lower >= n || hand >= n) return r;
    const math::Vec3 axis = request.axis.normalized();
    r.weight = weight;

    // The hand turned by the shortest arc from the animation's so that its
    // grip lies along the piece: the roll about the axis stays the arm's.
    const math::Quat handAnimated = jointModelRotation(sk, pose, hand);
    const auto aligned = [&](const math::Quat& from) {
        const math::Vec3 g = (from * rig.holdRotation).rotate({0.0f, 0.0f, 1.0f});
        return (rotationBetween(g, axis) * from).normalized();
    };
    math::Quat handHeld = aligned(handAnimated);
    if (continuity.valid) {
        // Carried from the last frame, pulled towards the animation's roll;
        // both already hold the grip along the axis, so the blend does too
        // (a turn about the axis), then it is aligned again for rounding.
        const math::Quat carried = aligned(continuity.hand);
        const f32 f = std::isfinite(continuity.follow) ? std::clamp(continuity.follow, 0.0f, 1.0f) : 1.0f;
        handHeld = aligned(math::Quat::slerp(carried, handHeld, f).normalized());
    }
    const math::Vec3 holdOffset = handHeld.rotate(rig.holdPoint);
    const math::Vec3 base = request.origin - holdOffset; // wrist target for the hold at 0

    const auto models0 = pose.models();
    const math::Vec3 wristAnimated = translationOf(models0[hand]);
    math::Vec3 shoulder = translationOf(models0[upper]);
    const f32 la = (translationOf(models0[lower]) - shoulder).length();
    const f32 lb = (wristAnimated - translationOf(models0[lower])).length();
    r.armLength = la + lb;
    const f32 maxReach = r.armLength * settings.arm.maxExtension;
    const f32 bendFloor = std::clamp(settings.arm.minBend, 0.0f, 3.0f);
    const f32 minReach = std::sqrt(std::max(0.0f, la * la + lb * lb - 2.0f * la * lb * std::cos(bendFloor)));
    // Where on the handle: the nominal hold if the arm reaches it. Too far:
    // the point of the handle nearest the shoulder. Too near (the elbow would
    // fold past its tightest bend): slid away from the shoulder by the deficit
    // times how much the handle points away from it. Both move continuously
    // with the sword (no jump from one end of the handle to the other).
    const auto pick = [&](const math::Vec3& s) {
        const math::Vec3 nominal = base + axis * request.holdNominal;
        const f32 dn = (nominal - s).length();
        if (dn > maxReach) return std::clamp(math::Vec3::dot(s - base, axis), request.holdMin, request.holdMax);
        if (dn < minReach && dn > 1.0e-5f) {
            const f32 away = math::Vec3::dot(axis, (nominal - s) * (1.0f / dn));
            return std::clamp(request.holdNominal + (minReach - dn) * away, request.holdMin, request.holdMax);
        }
        return request.holdNominal;
    };
    f32 hold = pick(shoulder);
    math::Vec3 wrist = base + axis * hold;
    // Beyond the arm: the clavicle turns towards it, a bounded amount.
    if ((wrist - shoulder).length() > maxReach && settings.maxClavicle > 0.0f) {
        const math::Vec3 c = translationOf(models0[clavicle]);
        const math::Vec3 from = shoulder - c, to = wrist - c;
        if (from.lengthSquared() > 1.0e-8f && to.lengthSquared() > 1.0e-8f) {
            const f32 full = angleBetween(from, to);
            const f32 turn = std::min(full, settings.maxClavicle) * weight;
            const math::Vec3 ax = math::Vec3::cross(from, to);
            if (turn > 1.0e-5f && ax.lengthSquared() > 1.0e-12f) {
                if (!rotateJointInModel(sk, pose, clavicle, math::Quat::fromAxisAngle(ax.normalized(), turn)) || !pose.evaluate(sk))
                    return GripResult{};
                r.clavicle = turn;
                shoulder = translationOf(pose.models()[upper]);
                hold = pick(shoulder);
                wrist = base + axis * hold;
            }
        }
    }
    r.hold = hold;
    r.reach = (wrist - shoulder).length();

    // The arm: wrist onto the target (blended with the animation's by weight),
    // the elbow in the plane of the animated elbow, nudged by the hint.
    const math::Vec3 target = wristAnimated + (wrist - wristAnimated) * weight;
    const math::Quat handRot = math::Quat::slerp(handAnimated, handHeld, weight).normalized();
    const math::Vec3 pole = translationOf(pose.models()[lower]) + rig.elbowHint * 0.10f;
    const TwoBoneResult arm = solveTwoBone(sk, pose, {upper, lower, hand}, target, pole, settings.arm, &handRot);
    if (!arm.applied) return GripResult{};
    r.elbow = arm.bend;

    // What the hand holds now, measured on the evaluated pose.
    const math::Vec3 wristNow = translationOf(pose.models()[hand]);
    const math::Quat handNow = jointModelRotation(sk, pose, hand);
    const math::Vec3 holdNow = wristNow + handNow.rotate(rig.holdPoint);
    const math::Vec3 onAxis = request.origin + axis * hold;
    r.shortfall = (holdNow - onAxis).length();
    const math::Quat equipment = (handNow * rig.holdRotation).normalized();
    r.axisError = angleBetween(equipment.rotate({0.0f, 0.0f, 1.0f}), axis);
    r.held.origin = request.origin;
    r.held.rotation = frameAlong(axis, equipment.rotate({1.0f, 0.0f, 0.0f}));
    r.state = weight >= 1.0f && r.shortfall > settings.heldTolerance ? GripState::Short : GripState::Held;
    if (weight < 1.0f) r.shortfall = 0.0f; // blending: the distance is the blend's, not a reach problem
    return r;
}

} // namespace agi::motion
