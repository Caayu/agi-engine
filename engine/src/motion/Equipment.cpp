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

u32 wrapFingers(const Skeleton& sk, Pose& pose, const HandRig& rig, f32 handleRadius, f32 weight) noexcept {
    const usize n = sk.size();
    weight = std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
    if (weight <= 0.0f || rig.hand < 0 || static_cast<usize>(rig.hand) >= n || !pose.modelsValid() || !(handleRadius > 0.0f)) return 0;
    const math::Affine3x4& hm = pose.models()[static_cast<usize>(rig.hand)];
    const math::Quat handRot = jointModelRotation(sk, pose, static_cast<u32>(rig.hand));
    const math::Vec3 centre = hm.transformPoint(rig.holdPoint);
    const math::Vec3 axis = (handRot * rig.holdRotation).rotate({0.0f, 0.0f, 1.0f}).normalized();
    const f32 radius = handleRadius + rig.fingerRadius;
    // 2D coordinates in the plane across the axis.
    math::Vec3 ex = math::Vec3::cross(axis, {0.0f, 1.0f, 0.0f});
    if (ex.lengthSquared() < 1.0e-6f) ex = math::Vec3::cross(axis, {1.0f, 0.0f, 0.0f});
    ex = ex.normalized();
    const math::Vec3 ey = math::Vec3::cross(axis, ex);
    const auto flat = [&](const math::Vec3& p) {
        const math::Vec3 d = p - centre;
        return std::array<f32, 2>{math::Vec3::dot(d, ex), math::Vec3::dot(d, ey)};
    };
    const auto cross2 = [](const std::array<f32, 2>& a, const std::array<f32, 2>& b) { return a[0] * b[1] - a[1] * b[0]; };
    // Every finger joint where it is now, read before anything turns (turning a
    // joint invalidates the models; the fingers are separate subtrees of the hand).
    math::Vec3 at[4][3]{};
    bool usable[4]{};
    for (usize i = 0; i < 4; ++i) {
        const std::array<i32, 3>& f = rig.fingers[i];
        usable[i] = f[0] >= 0 && f[1] >= 0 && f[2] >= 0 && static_cast<usize>(f[0]) < n && static_cast<usize>(f[1]) < n &&
                    static_cast<usize>(f[2]) < n;
        if (usable[i])
            for (usize k = 0; k < 3; ++k) at[i][k] = translationOf(pose.models()[static_cast<usize>(f[k])]);
    }
    u32 placed = 0;
    for (usize i = 0; i < 4; ++i) {
        if (!usable[i]) continue;
        const std::array<i32, 3>& f = rig.fingers[i];
        math::Vec3 p[3] = {at[i][0], at[i][1], at[i][2]};
        // The way the finger curls about the axis: from the knuckle to the next joint.
        const std::array<f32, 2> k0 = flat(p[0]), k1 = flat(p[1]);
        const f32 sense = cross2(k0, k1) >= 0.0f ? 1.0f : -1.0f;
        f32 lastTurn = 0.0f;
        for (usize k = 0; k < 2; ++k) {
            const std::array<f32, 2> a = flat(p[k]), c = flat(p[k + 1]);
            const f32 la = std::sqrt(a[0] * a[0] + a[1] * a[1]);
            const std::array<f32, 2> v{c[0] - a[0], c[1] - a[1]};
            const f32 lv = std::sqrt(v[0] * v[0] + v[1] * v[1]);
            if (la < 1.0e-5f || lv < 1.0e-5f) break;
            // Where the child would be on the circle: |a + w| = radius with |w| = lv.
            const f32 cosPhi = (radius * radius - la * la - lv * lv) / (2.0f * la * lv);
            if (cosPhi < -1.0f || cosPhi > 1.0f) break;
            const f32 phi = std::acos(cosPhi);              // angle between a and w
            const f32 base = std::atan2(a[1], a[0]);
            // Of the two places, the one further round in the finger's own sense.
            const f32 cand[2] = {base + phi, base - phi};
            f32 best = cand[0];
            f32 bestScore = -1.0e9f;
            for (const f32 ang : cand) {
                const std::array<f32, 2> w{lv * std::cos(ang), lv * std::sin(ang)};
                const f32 score = sense * cross2(a, w);
                if (score > bestScore) { bestScore = score; best = ang; }
            }
            const f32 now = std::atan2(v[1], v[0]);
            f32 turn = std::remainder(best - now, 6.2831853f) * weight;
            lastTurn = turn;
            // The turn is about +axis (ex x ey = axis): applied to the joint, its children follow.
            const math::Quat q = math::Quat::fromAxisAngle(axis, turn);
            if (!rotateJointInModel(sk, pose, static_cast<u32>(f[k]), q)) return placed;
            for (usize j = k + 1; j < 3; ++j) p[j] = p[k] + q.rotate(p[j] - p[k]);
            ++placed;
        }
        // The last phalanx follows the middle one's curl.
        if (std::fabs(lastTurn) > 0.0f &&
            !rotateJointInModel(sk, pose, static_cast<u32>(f[2]), math::Quat::fromAxisAngle(axis, lastTurn * 0.8f)))
            return placed;
    }
    return placed;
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
