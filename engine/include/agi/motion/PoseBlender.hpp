#pragma once

#include "agi/motion/Skeleton.hpp"
#include <cmath>
#include <span>

namespace agi::motion {

struct WeightedPose {
    const Pose* pose{};
    f32 weight{};
};

enum class BlendError {
    None, IncompatibleRig, InvalidInput, InvalidWeight, ZeroWeight,
    DegenerateRotation, DegenerateScale, InvalidResult
};

// Scalar reference path. Reads source locals and writes a preallocated Pose.
// Output may alias an input; a failed call invalidates output even in that case.
class PoseBlender {
public:
    // weight in [0,1], with exact source copies at 0 and 1. No extrapolation.
    [[nodiscard]] static BlendError two(const Skeleton& skeleton, const Pose& a,
                                        const Pose& b, f32 weightB, Pose& output) noexcept {
        if (!outputCompatible(skeleton, output)) return fail(output, BlendError::IncompatibleRig);
        if (!std::isfinite(weightB) || weightB < 0.0f || weightB > 1.0f)
            return fail(output, BlendError::InvalidWeight);
        if (!compatible(skeleton, a) || !compatible(skeleton, b))
            return fail(output, BlendError::IncompatibleRig);
        if (!validInput(a) || !validInput(b)) return fail(output, BlendError::InvalidInput);
        prepare(output);
        for (usize i = 0; i < skeleton.size(); ++i) {
            const LocalTransform left = a.m_local[i];
            const LocalTransform right = b.m_local[i];
            if (weightB == 0.0f || weightB == 1.0f) {
                output.m_local[i] = weightB == 0.0f ? left : right;
                continue;
            }
            LocalTransform mixed;
            mixed.translation = lerp(left.translation, right.translation, weightB);
            mixed.scale = lerp(left.scale, right.scale, weightB);
            mixed.rotation = math::Quat::slerp(left.rotation, right.rotation, weightB);
            if (!validScale(mixed.scale)) return fail(output, BlendError::DegenerateScale);
            if (!Skeleton::valid(mixed)) return fail(output, BlendError::InvalidResult);
            output.m_local[i] = mixed;
        }
        finish(output);
        return BlendError::None;
    }

    // Nonnegative finite weights are normalized by their sum. Zero weights
    // contribute nothing; all inputs (including zero-weight ones) must be valid.
    // Rotation uses a hemisphere-aligned normalized weighted quaternion sum,
    // rather than sequential slerp. It is symmetric up to FP summation error.
    [[nodiscard]] static BlendError weighted(const Skeleton& skeleton,
                                             std::span<const WeightedPose> inputs,
                                             Pose& output) noexcept {
        if (!outputCompatible(skeleton, output)) return fail(output, BlendError::IncompatibleRig);
        if (inputs.empty()) return fail(output, BlendError::ZeroWeight);
        double total = 0.0;
        const Pose* onlyPositive = nullptr;
        usize positiveCount = 0;
        for (const WeightedPose& input : inputs) {
            if (!input.pose) return fail(output, BlendError::InvalidInput);
            if (!std::isfinite(input.weight) || input.weight < 0.0f)
                return fail(output, BlendError::InvalidWeight);
            if (!compatible(skeleton, *input.pose))
                return fail(output, BlendError::IncompatibleRig);
            if (!validInput(*input.pose)) return fail(output, BlendError::InvalidInput);
            total += static_cast<double>(input.weight);
            if (input.weight > 0.0f) { onlyPositive = input.pose; ++positiveCount; }
        }
        if (!(total > 0.0) || !std::isfinite(total)) return fail(output, BlendError::ZeroWeight);
        const double invTotal = 1.0 / total;
        prepare(output);
        if (positiveCount == 1) {
            for (usize i = 0; i < skeleton.size(); ++i) output.m_local[i] = onlyPositive->m_local[i];
            finish(output);
            return BlendError::None;
        }
        for (usize joint = 0; joint < skeleton.size(); ++joint) {
            // Largest weight anchors the hemisphere; canonical quaternion
            // breaks equal-weight ties without depending on input order.
            math::Quat anchor{};
            f32 anchorWeight = -1.0f;
            for (const WeightedPose& input : inputs) {
                if (input.weight == 0.0f) continue;
                const math::Quat q = canonical(input.pose->m_local[joint].rotation.normalized());
                if (input.weight > anchorWeight ||
                    (input.weight == anchorWeight && greater(q, anchor))) {
                    anchor = q;
                    anchorWeight = input.weight;
                }
            }
            double tx = 0, ty = 0, tz = 0, sx = 0, sy = 0, sz = 0;
            double qx = 0, qy = 0, qz = 0, qw = 0;
            for (const WeightedPose& input : inputs) {
                if (input.weight == 0.0f) continue;
                const double w = static_cast<double>(input.weight) * invTotal;
                const LocalTransform& local = input.pose->m_local[joint];
                tx += w * local.translation.x; ty += w * local.translation.y; tz += w * local.translation.z;
                sx += w * local.scale.x; sy += w * local.scale.y; sz += w * local.scale.z;
                math::Quat q = canonical(local.rotation.normalized());
                if (dot(anchor, q) < 0.0) q = {-q.x, -q.y, -q.z, -q.w};
                qx += w * q.x; qy += w * q.y; qz += w * q.z; qw += w * q.w;
            }
            const double len2 = qx*qx + qy*qy + qz*qz + qw*qw;
            if (!std::isfinite(len2) || len2 <= 1.0e-12)
                return fail(output, BlendError::DegenerateRotation);
            const double invLen = 1.0 / std::sqrt(len2);
            LocalTransform mixed;
            mixed.translation = {static_cast<f32>(tx), static_cast<f32>(ty), static_cast<f32>(tz)};
            mixed.scale = {static_cast<f32>(sx), static_cast<f32>(sy), static_cast<f32>(sz)};
            mixed.rotation = {static_cast<f32>(qx*invLen), static_cast<f32>(qy*invLen),
                              static_cast<f32>(qz*invLen), static_cast<f32>(qw*invLen)};
            if (!validScale(mixed.scale)) return fail(output, BlendError::DegenerateScale);
            if (!Skeleton::valid(mixed)) return fail(output, BlendError::InvalidResult);
            output.m_local[joint] = mixed;
        }
        finish(output);
        return BlendError::None;
    }

private:
    [[nodiscard]] static bool compatible(const Skeleton& skeleton, const Pose& pose) noexcept {
        return pose.m_skeletonId == skeleton.id() && pose.m_local.size() == skeleton.size();
    }
    [[nodiscard]] static bool outputCompatible(const Skeleton& skeleton, const Pose& pose) noexcept {
        return compatible(skeleton, pose);
    }
    [[nodiscard]] static bool validInput(const Pose& pose) noexcept {
        if (pose.m_localsFailed) return false;
        if (pose.m_localsValidated) return true;
        for (const LocalTransform& local : pose.m_local)
            if (!Skeleton::valid(local)) return false;
        return true;
    }
    [[nodiscard]] static bool validScale(const math::Vec3& scale) noexcept {
        const f32 determinant = scale.x * scale.y * scale.z;
        return std::isfinite(determinant) && std::fabs(determinant) > 1.0e-8f;
    }
    static void prepare(Pose& pose) noexcept {
        pose.m_modelsValid = false;
        pose.m_localsValidated = false;
        pose.m_localsFailed = true;
    }
    static void finish(Pose& pose) noexcept {
        pose.m_localsValidated = true;
        pose.m_localsFailed = false;
    }
    [[nodiscard]] static BlendError fail(Pose& pose, BlendError error) noexcept {
        prepare(pose);
        return error;
    }
    [[nodiscard]] static math::Vec3 lerp(const math::Vec3& a, const math::Vec3& b, f32 t) noexcept {
        const double u = static_cast<double>(t);
        return {static_cast<f32>((1-u)*a.x + u*b.x),
                static_cast<f32>((1-u)*a.y + u*b.y),
                static_cast<f32>((1-u)*a.z + u*b.z)};
    }
    [[nodiscard]] static math::Quat canonical(math::Quat q) noexcept {
        if (q.w < 0 || (q.w == 0 && (q.x < 0 || (q.x == 0 &&
            (q.y < 0 || (q.y == 0 && q.z < 0))))))
            return {-q.x, -q.y, -q.z, -q.w};
        return q;
    }
    [[nodiscard]] static bool greater(const math::Quat& a, const math::Quat& b) noexcept {
        if (a.w != b.w) return a.w > b.w;
        if (a.x != b.x) return a.x > b.x;
        if (a.y != b.y) return a.y > b.y;
        return a.z > b.z;
    }
    [[nodiscard]] static double dot(const math::Quat& a, const math::Quat& b) noexcept {
        return static_cast<double>(a.x)*b.x + static_cast<double>(a.y)*b.y +
               static_cast<double>(a.z)*b.z + static_cast<double>(a.w)*b.w;
    }
};

} // namespace agi::motion
