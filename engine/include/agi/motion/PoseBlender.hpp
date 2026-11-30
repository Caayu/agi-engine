#pragma once

#include "agi/motion/Skeleton.hpp"
#include "agi/motion/JointMask.hpp"
#include <cmath>
#include <span>

namespace agi::motion {

struct WeightedPose {
    const Pose* pose{};
    f32 weight{};
};

struct MaskedWeightedPose {
    const Pose* pose{};
    const JointMask* mask{};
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
    // Rotation uses the leading eigenvector of sum(w*q*q^T), invariant under
    // q -> -q and independent of a weight-selected hemisphere anchor.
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
            double tx = 0, ty = 0, tz = 0, sx = 0, sy = 0, sz = 0;
            double covariance[4][4]{};
            for (const WeightedPose& input : inputs) {
                if (input.weight == 0.0f) continue;
                const double w = static_cast<double>(input.weight) * invTotal;
                const LocalTransform& local = input.pose->m_local[joint];
                tx += w * local.translation.x; ty += w * local.translation.y; tz += w * local.translation.z;
                sx += w * local.scale.x; sy += w * local.scale.y; sz += w * local.scale.z;
                const math::Quat q = local.rotation.normalized();
                const double v[4]{q.x,q.y,q.z,q.w};
                for (usize row = 0; row < 4; ++row)
                    for (usize col = row; col < 4; ++col)
                        covariance[row][col] += w*v[row]*v[col];
            }
            math::Quat rotation;
            if (!principalQuaternion(covariance, rotation))
                return fail(output, BlendError::DegenerateRotation);
            LocalTransform mixed;
            mixed.translation = {static_cast<f32>(tx), static_cast<f32>(ty), static_cast<f32>(tz)};
            mixed.scale = {static_cast<f32>(sx), static_cast<f32>(sy), static_cast<f32>(sz)};
            mixed.rotation = rotation;
            if (!validScale(mixed.scale)) return fail(output, BlendError::DegenerateScale);
            if (!Skeleton::valid(mixed)) return fail(output, BlendError::InvalidResult);
            output.m_local[joint] = mixed;
        }
        finish(output);
        return BlendError::None;
    }

    // Local-space overlay. Effective weight = layerWeight * mask[joint].
    // Zero and one copy the selected source exactly. No implicit propagation
    // of weights to children; parent model motion propagates on evaluation.
    [[nodiscard]] static BlendError maskedTwo(const Skeleton& skeleton, const Pose& base,
                                              const Pose& overlay, const JointMask& mask,
                                              f32 layerWeight, Pose& output) noexcept {
        if (!outputCompatible(skeleton,output) || !compatible(skeleton,base) ||
            !compatible(skeleton,overlay) || !compatible(skeleton,mask))
            return fail(output,BlendError::IncompatibleRig);
        if (!std::isfinite(layerWeight) || layerWeight < 0.0f || layerWeight > 1.0f)
            return fail(output,BlendError::InvalidWeight);
        if (!validInput(base) || !validInput(overlay))
            return fail(output,BlendError::InvalidInput);
        prepare(output);
        for (usize i=0; i<skeleton.size(); ++i) {
            const LocalTransform a = base.m_local[i], b = overlay.m_local[i];
            const f32 weight = layerWeight*mask.weights()[i];
            if (weight == 0.0f || weight == 1.0f) {
                output.m_local[i] = weight == 0.0f ? a : b;
                continue;
            }
            LocalTransform mixed;
            mixed.translation = lerp(a.translation,b.translation,weight);
            mixed.rotation = math::Quat::slerp(a.rotation,b.rotation,weight);
            mixed.scale = lerp(a.scale,b.scale,weight);
            if (!validScale(mixed.scale)) return fail(output,BlendError::DegenerateScale);
            if (!Skeleton::valid(mixed)) return fail(output,BlendError::InvalidResult);
            output.m_local[i] = mixed;
        }
        finish(output);
        return BlendError::None;
    }

    // Independent local-space layers. Per-joint effective weights are
    // layer.weight * layer.mask[joint], normalized by their joint sum.
    // A zero sum copies fallback exactly. Multiple active layers use the
    // same Markley rotation mean as weighted(), never sequential SLERP.
    [[nodiscard]] static BlendError maskedWeighted(const Skeleton& skeleton,
        const Pose& fallback, std::span<const MaskedWeightedPose> layers,
        Pose& output) noexcept {
        if (!outputCompatible(skeleton,output) || !compatible(skeleton,fallback))
            return fail(output,BlendError::IncompatibleRig);
        if (!validInput(fallback)) return fail(output,BlendError::InvalidInput);
        for (const MaskedWeightedPose& layer : layers) {
            if (!layer.pose || !layer.mask) return fail(output,BlendError::InvalidInput);
            if (!compatible(skeleton,*layer.pose) || !compatible(skeleton,*layer.mask))
                return fail(output,BlendError::IncompatibleRig);
            if (!std::isfinite(layer.weight) || layer.weight < 0.0f)
                return fail(output,BlendError::InvalidWeight);
            if (!validInput(*layer.pose)) return fail(output,BlendError::InvalidInput);
        }
        prepare(output);
        for (usize joint=0; joint<skeleton.size(); ++joint) {
            double total = 0.0;
            const Pose* only = nullptr;
            usize count = 0;
            for (const MaskedWeightedPose& layer : layers) {
                const double effective = static_cast<double>(layer.weight)*layer.mask->weights()[joint];
                total += effective;
                if (effective > 0.0) { only = layer.pose; ++count; }
            }
            if (!std::isfinite(total)) return fail(output,BlendError::InvalidWeight);
            if (count == 0) { output.m_local[joint] = fallback.m_local[joint]; continue; }
            if (count == 1) { output.m_local[joint] = only->m_local[joint]; continue; }
            const double inverse = 1.0/total;
            double tx=0,ty=0,tz=0,sx=0,sy=0,sz=0;
            double covariance[4][4]{};
            for (const MaskedWeightedPose& layer : layers) {
                const double effective = static_cast<double>(layer.weight)*layer.mask->weights()[joint];
                if (effective == 0.0) continue;
                const double w = effective*inverse;
                const LocalTransform& local = layer.pose->m_local[joint];
                tx += w*local.translation.x; ty += w*local.translation.y; tz += w*local.translation.z;
                sx += w*local.scale.x; sy += w*local.scale.y; sz += w*local.scale.z;
                const math::Quat q = local.rotation.normalized();
                const double v[4]{q.x,q.y,q.z,q.w};
                for (usize row=0; row<4; ++row)
                    for (usize col=row; col<4; ++col)
                        covariance[row][col] += w*v[row]*v[col];
            }
            math::Quat rotation;
            if (!principalQuaternion(covariance,rotation))
                return fail(output,BlendError::DegenerateRotation);
            LocalTransform mixed;
            mixed.translation = {static_cast<f32>(tx),static_cast<f32>(ty),static_cast<f32>(tz)};
            mixed.scale = {static_cast<f32>(sx),static_cast<f32>(sy),static_cast<f32>(sz)};
            mixed.rotation = rotation;
            if (!validScale(mixed.scale)) return fail(output,BlendError::DegenerateScale);
            if (!Skeleton::valid(mixed)) return fail(output,BlendError::InvalidResult);
            output.m_local[joint] = mixed;
        }
        finish(output);
        return BlendError::None;
    }

private:
    [[nodiscard]] static bool compatible(const Skeleton& skeleton, const JointMask& mask) noexcept {
        return mask.skeletonId() == skeleton.id() && mask.size() == skeleton.size();
    }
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
    [[nodiscard]] static bool principalQuaternion(double (&a)[4][4], math::Quat& out) noexcept {
        for (usize row = 0; row < 4; ++row)
            for (usize col = row+1; col < 4; ++col)
                a[col][row] = a[row][col];
        double eigenvectors[4][4]{};
        for (usize i = 0; i < 4; ++i) eigenvectors[i][i] = 1.0;

        // Maximum-pivot Jacobi diagonalization of a symmetric 4x4 matrix.
        // Fixed bound keeps evaluation deterministic and allocation-free.
        for (int iteration = 0; iteration < 32; ++iteration) {
            usize p = 0, q = 1;
            double largest = 0.0;
            for (usize row = 0; row < 4; ++row)
                for (usize col = row+1; col < 4; ++col)
                    if (std::fabs(a[row][col]) > largest) {
                        largest = std::fabs(a[row][col]); p = row; q = col;
                    }
            if (largest <= 1.0e-13) break;
            const double tau = (a[q][q]-a[p][p])/(2.0*a[p][q]);
            const double t = std::copysign(1.0,tau)/
                             (std::fabs(tau)+std::sqrt(1.0+tau*tau));
            const double c = 1.0/std::sqrt(1.0+t*t);
            const double s = t*c;
            const double app = a[p][p], aqq = a[q][q], apq = a[p][q];
            a[p][p] = app-t*apq;
            a[q][q] = aqq+t*apq;
            a[p][q] = a[q][p] = 0.0;
            for (usize k = 0; k < 4; ++k) {
                if (k != p && k != q) {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = a[p][k] = c*akp-s*akq;
                    a[k][q] = a[q][k] = s*akp+c*akq;
                }
                const double vkp = eigenvectors[k][p], vkq = eigenvectors[k][q];
                eigenvectors[k][p] = c*vkp-s*vkq;
                eigenvectors[k][q] = s*vkp+c*vkq;
            }
        }
        for (usize row = 0; row < 4; ++row)
            for (usize col = row+1; col < 4; ++col)
                if (!std::isfinite(a[row][col]) || std::fabs(a[row][col]) > 1.0e-10)
                    return false;
        usize best = 0;
        for (usize i = 1; i < 4; ++i)
            if (a[i][i] > a[best][best]) best = i;
        double second = -1.0;
        for (usize i = 0; i < 4; ++i)
            if (i != best && a[i][i] > second) second = a[i][i];
        // The top eigenspace is not unique when the leading values coincide.
        // A small relative gap is treated as ambiguous rather than choosing
        // a basis-dependent orientation near the crossing.
        if (!std::isfinite(a[best][best]) || a[best][best]-second <= 1.0e-6)
            return false;
        double norm2 = 0.0;
        for (usize i = 0; i < 4; ++i) norm2 += eigenvectors[i][best]*eigenvectors[i][best];
        if (!std::isfinite(norm2) || norm2 <= 1.0e-12) return false;
        const double invNorm = 1.0/std::sqrt(norm2);
        out = canonical({static_cast<f32>(eigenvectors[0][best]*invNorm),
                         static_cast<f32>(eigenvectors[1][best]*invNorm),
                         static_cast<f32>(eigenvectors[2][best]*invNorm),
                         static_cast<f32>(eigenvectors[3][best]*invNorm)});
        return true;
    }
};

} // namespace agi::motion
