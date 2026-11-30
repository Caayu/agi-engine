#pragma once

#include "agi/motion/JointMask.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace agi::motion {

enum class AdditiveError {
    None, IncompatibleRig, InvalidInput, InvalidWeight, InvalidScalePath,
    InvalidDelta, InvalidResult, InvalidVisual
};

// Joint-local delta from a reference pose to a source pose, in runtime order.
// 40 bytes/joint: translation offset, left-composed rotation, scale ratio.
struct AdditiveJoint {
    math::Vec3 translation{};
    math::Quat rotation{};
    math::Vec3 scaleRatio{math::Vec3::one()};
};
static_assert(sizeof(AdditiveJoint) == 40);

class AdditiveDelta {
public:
    [[nodiscard]] static std::optional<AdditiveDelta> build(const Skeleton& skeleton,
        const Pose& reference, const Pose& source, AdditiveError* error = nullptr) {
        const auto fail = [error](AdditiveError reason) -> std::optional<AdditiveDelta> {
            if (error) *error = reason;
            return std::nullopt;
        };
        if (!matches(skeleton,reference) || !matches(skeleton,source))
            return fail(AdditiveError::IncompatibleRig);
        if (!valid(reference) || !valid(source)) return fail(AdditiveError::InvalidInput);
        AdditiveDelta result;
        result.m_skeletonId = skeleton.id();
        result.m_joints.reserve(skeleton.size());
        for (usize i=0; i<skeleton.size(); ++i) {
            const LocalTransform& a=reference.m_local[i];
            const LocalTransform& b=source.m_local[i];
            if (std::signbit(a.scale.x)!=std::signbit(b.scale.x) ||
                std::signbit(a.scale.y)!=std::signbit(b.scale.y) ||
                std::signbit(a.scale.z)!=std::signbit(b.scale.z))
                return fail(AdditiveError::InvalidScalePath);
            AdditiveJoint joint;
            joint.translation=b.translation-a.translation;
            joint.rotation=canonical((b.rotation.normalized()*
                                      a.rotation.normalized().conjugate()).normalized());
            const auto ratio=[](f32 numerator,f32 denominator) {
                return static_cast<f32>(static_cast<double>(numerator)/denominator);
            };
            joint.scaleRatio={ratio(b.scale.x,a.scale.x),ratio(b.scale.y,a.scale.y),
                              ratio(b.scale.z,a.scale.z)};
            if (!finite(joint.translation) || !finite(joint.scaleRatio) ||
                joint.scaleRatio.x<=0 || joint.scaleRatio.y<=0 || joint.scaleRatio.z<=0)
                return fail(AdditiveError::InvalidDelta);
            result.m_joints.push_back(joint);
        }
        if (error) *error=AdditiveError::None;
        return result;
    }

    [[nodiscard]] u64 skeletonId() const noexcept { return m_skeletonId; }
    [[nodiscard]] usize size() const noexcept { return m_joints.size(); }
    [[nodiscard]] usize memoryBytes() const noexcept {
        return sizeof(*this)+m_joints.capacity()*sizeof(AdditiveJoint);
    }
    [[nodiscard]] std::span<const AdditiveJoint> joints() const noexcept { return m_joints; }

private:
    AdditiveDelta()=default;
    [[nodiscard]] static bool matches(const Skeleton& skeleton,const Pose& pose) noexcept {
        return pose.m_skeletonId==skeleton.id() && pose.m_local.size()==skeleton.size();
    }
    [[nodiscard]] static bool valid(const Pose& pose) noexcept {
        if (pose.m_localsFailed) return false;
        if (pose.m_localsValidated) return true;
        for (const LocalTransform& local : pose.m_local)
            if (!Skeleton::valid(local)) return false;
        return true;
    }
    [[nodiscard]] static bool finite(const math::Vec3& v) noexcept {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    [[nodiscard]] static math::Quat canonical(math::Quat q) noexcept {
        if (q.w<0 || (q.w==0 && (q.x<0 || (q.x==0 &&
            (q.y<0 || (q.y==0 && q.z<0))))))
            return {-q.x,-q.y,-q.z,-q.w};
        return q;
    }
    u64 m_skeletonId{};
    std::vector<AdditiveJoint> m_joints;
};

struct AdditiveLayer {
    const AdditiveDelta* delta{};
    f32 weight{};
    const JointMask* mask{}; // nullptr means full weight on every joint.
};

// Scalar reference. apply() may alias base/output; a failure invalidates output
// (and thus the base if aliased). publish() and publishLayers() use a separate
// preallocated candidate and never replace visual until evaluation succeeds.
class AdditiveBlender {
public:
    [[nodiscard]] static AdditiveError apply(const Skeleton& skeleton,const Pose& base,
        const AdditiveDelta& delta,f32 weight,Pose& output,
        const JointMask* mask=nullptr) noexcept {
        if (!matches(skeleton,base) || !matches(skeleton,output) ||
            delta.skeletonId()!=skeleton.id() || delta.size()!=skeleton.size() ||
            (mask && (mask->skeletonId()!=skeleton.id() || mask->size()!=skeleton.size())))
            return fail(output,AdditiveError::IncompatibleRig);
        if (!std::isfinite(weight) || weight<0 || weight>1)
            return fail(output,AdditiveError::InvalidWeight);
        if (!valid(base)) return fail(output,AdditiveError::InvalidInput);
        prepare(output);
        for (usize i=0; i<skeleton.size(); ++i) {
            const LocalTransform source=base.m_local[i];
            const f32 effective=weight*(mask ? mask->weights()[i] : 1.0f);
            if (effective==0) { output.m_local[i]=source; continue; }
            const AdditiveJoint& change=delta.joints()[i];
            const auto scaled=[](f32 baseScale,f32 ratio,double exponent) {
                return static_cast<f32>(static_cast<double>(baseScale)*
                    std::pow(static_cast<double>(ratio),exponent));
            };
            // Check the entire [0,1] scale path, not just this timestep/weight.
            // Positive component ratios preserve sign; if the full endpoint is
            // valid, the log of |determinant| is concave along the path.
            const math::Vec3 endpoint{scaled(source.scale.x,change.scaleRatio.x,1),
                scaled(source.scale.y,change.scaleRatio.y,1),
                scaled(source.scale.z,change.scaleRatio.z,1)};
            if (!validScale(endpoint)) return fail(output,AdditiveError::InvalidScalePath);
            LocalTransform mixed;
            mixed.translation=source.translation+change.translation*effective;
            mixed.rotation=(math::Quat::slerp(math::Quat::identity(),
                change.rotation,effective)*source.rotation.normalized()).normalized();
            mixed.scale={scaled(source.scale.x,change.scaleRatio.x,effective),
                         scaled(source.scale.y,change.scaleRatio.y,effective),
                         scaled(source.scale.z,change.scaleRatio.z,effective)};
            if (!validScale(mixed.scale) || !Skeleton::valid(mixed))
                return fail(output,AdditiveError::InvalidResult);
            output.m_local[i]=mixed;
        }
        finish(output);
        return AdditiveError::None;
    }

    [[nodiscard]] static AdditiveError publish(const Skeleton& skeleton,const Pose& base,
        const AdditiveDelta& delta,f32 weight,Pose& candidate,Pose& visual,
        const JointMask* mask=nullptr) noexcept {
        if (&candidate==&visual || &candidate==&base || !matches(skeleton,visual) ||
            !visual.m_modelsValid || visual.m_localsFailed)
            return AdditiveError::InvalidVisual;
        const AdditiveError result=apply(skeleton,base,delta,weight,candidate,mask);
        if (result!=AdditiveError::None) return result;
        if (!candidate.evaluate(skeleton)) return AdditiveError::InvalidResult;
        copyValid(candidate,visual);
        return AdditiveError::None;
    }

    // Layers are applied in span order; rotations do not commute. Empty layers
    // leave the visual untouched. The candidate is disposable on failure.
    [[nodiscard]] static AdditiveError publishLayers(const Skeleton& skeleton,
        std::span<const AdditiveLayer> layers,Pose& candidate,Pose& visual) noexcept {
        if (!matches(skeleton,candidate) || !matches(skeleton,visual) ||
            &candidate==&visual || !visual.m_modelsValid || visual.m_localsFailed)
            return AdditiveError::InvalidVisual;
        if (layers.empty()) return AdditiveError::None;
        copyLocals(visual,candidate);
        for (const AdditiveLayer& layer : layers) {
            if (!layer.delta) { prepare(candidate); return AdditiveError::InvalidInput; }
            const AdditiveError result=apply(skeleton,candidate,*layer.delta,
                                              layer.weight,candidate,layer.mask);
            if (result!=AdditiveError::None) return result;
        }
        if (!candidate.evaluate(skeleton)) return AdditiveError::InvalidResult;
        copyValid(candidate,visual);
        return AdditiveError::None;
    }

private:
    [[nodiscard]] static bool matches(const Skeleton& skeleton,const Pose& pose) noexcept {
        return pose.m_skeletonId==skeleton.id() && pose.m_local.size()==skeleton.size();
    }
    [[nodiscard]] static bool valid(const Pose& pose) noexcept {
        if (pose.m_localsFailed) return false;
        if (pose.m_localsValidated) return true;
        for (const LocalTransform& local : pose.m_local)
            if (!Skeleton::valid(local)) return false;
        return true;
    }
    [[nodiscard]] static bool validScale(const math::Vec3& v) noexcept {
        const f32 determinant=v.x*v.y*v.z;
        return std::isfinite(determinant) && std::fabs(determinant)>1.0e-8f;
    }
    static void prepare(Pose& pose) noexcept {
        pose.m_modelsValid=false; pose.m_localsValidated=false; pose.m_localsFailed=true;
    }
    static void finish(Pose& pose) noexcept {
        pose.m_localsValidated=true; pose.m_localsFailed=false;
    }
    [[nodiscard]] static AdditiveError fail(Pose& pose,AdditiveError error) noexcept {
        prepare(pose); return error;
    }
    static void copyLocals(const Pose& source,Pose& target) noexcept {
        std::copy(source.m_local.begin(),source.m_local.end(),target.m_local.begin());
        target.m_modelsValid=false; target.m_localsValidated=true; target.m_localsFailed=false;
    }
    static void copyValid(const Pose& source,Pose& target) noexcept {
        std::copy(source.m_local.begin(),source.m_local.end(),target.m_local.begin());
        std::copy(source.m_model.begin(),source.m_model.end(),target.m_model.begin());
        target.m_modelsValid=true; target.m_localsValidated=true; target.m_localsFailed=false;
    }
};

} // namespace agi::motion
