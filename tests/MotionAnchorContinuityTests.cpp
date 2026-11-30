// Directed probe: weighted quaternion hemisphere anchor changes at a weight tie.
#include "agi/motion/PoseBlender.hpp"
#include "agi/math/Math.hpp"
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
    std::cout << "anchor_switch_probe_delta=" << delta << " (weight change 0.0002)\n";
    return std::isfinite(delta) ? 0 : 1;
}
