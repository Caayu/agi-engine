// Permanent regression: weighted rotation must not jump at a weight crossing.
#include "agi/motion/PoseBlender.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

int main() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent,{}}}});
    if (!skeleton) return 1;
    Pose a(*skeleton), b(*skeleton), identity(*skeleton), left(*skeleton), right(*skeleton);
    LocalTransform x = a.locals()[0];
    x.rotation = math::Quat::fromAxisAngle(math::Vec3::unitX(), math::radians(170));
    if (!a.setLocal(0,x)) return 1;
    x.rotation = math::Quat::fromAxisAngle(math::Vec3::unitX(), math::radians(-170));
    if (!b.setLocal(0,x)) return 1;
    const std::array<WeightedPose,3> before{{{&a,0.4501f},{&b,0.4499f},{&identity,0.1f}}};
    const std::array<WeightedPose,3> after{{{&a,0.4499f},{&b,0.4501f},{&identity,0.1f}}};
    if (PoseBlender::weighted(*skeleton,before,left) != BlendError::None ||
        PoseBlender::weighted(*skeleton,after,right) != BlendError::None) return 1;
    const auto p = left.locals()[0].rotation.rotate(math::Vec3::unitY());
    const auto q = right.locals()[0].rotation.rotate(math::Vec3::unitY());
    const float delta = (p-q).length();
    if (!std::isfinite(delta) || delta >= 0.01f) return 1;
    const auto angularDistance = [](math::Quat lhs, math::Quat rhs) {
        const double a[4]{lhs.x,lhs.y,lhs.z,lhs.w}, b[4]{rhs.x,rhs.y,rhs.z,rhs.w};
        double dot = 0, crossSquared = 0;
        for (int i=0; i<4; ++i) dot += a[i]*b[i];
        // ||a∧b||² = Σ(i<j)(a_i*b_j-a_j*b_i)², stable for nearby quaternions.
        for (int i=0; i<4; ++i)
            for (int j=i+1; j<4; ++j) {
                const double minor = a[i]*b[j]-a[j]*b[i];
                crossSquared += minor*minor;
            }
        return 2.0*std::atan2(std::sqrt(crossSquared),std::fabs(dot));
    };
    const double angle = angularDistance(left.locals()[0].rotation,right.locals()[0].rotation);
    if (!std::isfinite(angle) || angle >= 0.01) return 1;

    float maximumStep = 0.0f;
    double maximumAngularStep = 0.0;
    auto previous = p;
    auto previousRotation = left.locals()[0].rotation;
    for (int step = 0; step <= 120; ++step) {
        const float wa = 0.42f + static_cast<float>(step)*0.0005f;
        const std::array<WeightedPose,3> weights{{{&a,wa},{&b,0.9f-wa},{&identity,0.1f}}};
        if (PoseBlender::weighted(*skeleton,weights,left) != BlendError::None) return 1;
        const auto current = left.locals()[0].rotation.rotate(math::Vec3::unitY());
        if (step > 0) {
            maximumStep = std::max(maximumStep,(current-previous).length());
            maximumAngularStep = std::max(maximumAngularStep,
                angularDistance(previousRotation,left.locals()[0].rotation));
        }
        previous = current;
        previousRotation = left.locals()[0].rotation;
    }
    if (!std::isfinite(maximumStep) || maximumStep >= 0.01f ||
        !std::isfinite(maximumAngularStep) || maximumAngularStep >= 0.01) return 1;

    // q and -q must produce the same orientation for every tested weight.
    x.rotation = {-b.locals()[0].rotation.x,-b.locals()[0].rotation.y,
                  -b.locals()[0].rotation.z,-b.locals()[0].rotation.w};
    if (!b.setLocal(0,x)) return 1;
    if (PoseBlender::weighted(*skeleton,after,right) != BlendError::None) return 1;
    const auto flipped = right.locals()[0].rotation.rotate(math::Vec3::unitY());
    if ((flipped-q).length() >= 1.0e-5f) return 1;

    Pose halfTurn(*skeleton), ambiguous(*skeleton);
    x = halfTurn.locals()[0]; x.rotation = {1,0,0,0};
    if (!halfTurn.setLocal(0,x)) return 1;
    const std::array<WeightedPose,2> tie{{{&identity,0.5f},{&halfTurn,0.5f}}};
    if (PoseBlender::weighted(*skeleton,tie,ambiguous) != BlendError::DegenerateRotation ||
        !ambiguous.models().empty()) return 1;
    const std::array<WeightedPose,2> nearTie{{{&identity,0.5000001f},{&halfTurn,0.4999999f}}};
    if (PoseBlender::weighted(*skeleton,nearTie,ambiguous) != BlendError::DegenerateRotation) return 1;

    // Deterministic broad-angle cases exercise the 4x4 eigensolver. Permuting
    // layers and negating quaternion representations must preserve orientation.
    std::array<Pose,4> sources{Pose(*skeleton),Pose(*skeleton),Pose(*skeleton),Pose(*skeleton)};
    Pose reference(*skeleton), permuted(*skeleton);
    u32 seed = 0xA61E0411;
    const auto next = [&seed]() -> float {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return static_cast<float>(seed & 0xffffu)/65535.0f;
    };
    for (int trial = 0; trial < 128; ++trial) {
        for (auto& source : sources) {
            auto local = source.locals()[0];
            const math::Vec3 axis{0.5f+next(),next()-0.5f,next()-0.5f};
            local.rotation = math::Quat::fromAxisAngle(axis,(next()-0.5f)*math::kTwoPi);
            if (!source.setLocal(0,local)) return 1;
        }
        const std::array<WeightedPose,4> original{{
            {&sources[0],0.7f},{&sources[1],1.1f},{&sources[2],0.4f},{&sources[3],0.9f}}};
        const std::array<WeightedPose,4> reordered{{
            {&sources[3],0.9f},{&sources[1],1.1f},{&sources[0],0.7f},{&sources[2],0.4f}}};
        if (PoseBlender::weighted(*skeleton,original,reference) != BlendError::None ||
            PoseBlender::weighted(*skeleton,reordered,permuted) != BlendError::None) return 1;
        const auto base = reference.locals()[0].rotation.rotate(math::Vec3::unitY());
        if ((base-permuted.locals()[0].rotation.rotate(math::Vec3::unitY())).length() > 1.0e-4f)
            return 1;
        auto negated = sources[2].locals()[0];
        negated.rotation = {-negated.rotation.x,-negated.rotation.y,
                            -negated.rotation.z,-negated.rotation.w};
        if (!sources[2].setLocal(0,negated) ||
            PoseBlender::weighted(*skeleton,original,permuted) != BlendError::None) return 1;
        if ((base-permuted.locals()[0].rotation.rotate(math::Vec3::unitY())).length() > 1.0e-4f)
            return 1;
    }
    std::cout << "chord_delta=" << delta << " chord_max_step=" << maximumStep
              << " orientation_angle_rad=" << angle
              << " max_orientation_step_rad=" << maximumAngularStep << '\n';
    return 0;
}
