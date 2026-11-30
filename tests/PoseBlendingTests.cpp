// M3: analytic two/multi-pose blending, validity, order, continuity, no allocation.
#include "agi/motion/PoseBlender.hpp"
#include "agi/math/Math.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>

std::atomic<unsigned> g_allocations{0};
void* operator new(std::size_t n) {
    if (void* p = std::malloc(n)) { ++g_allocations; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p = std::malloc(n)) { ++g_allocations; return p; }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int failures = 0;
void check(bool ok, const char* expression, int line) {
    if (!ok) { std::cerr << "[FAIL] line " << line << ": " << expression << '\n'; ++failures; }
}
#define AGI_EXPECT(x) check((x), #x, __LINE__)
bool near(float a, float b, float eps = 3e-4f) { return std::fabs(a-b) <= eps; }
bool near(agi::math::Vec3 a, agi::math::Vec3 b, float eps = 3e-4f) {
    return near(a.x,b.x,eps) && near(a.y,b.y,eps) && near(a.z,b.z,eps);
}
agi::motion::LocalTransform local(agi::math::Vec3 p = {}) {
    return {p, agi::math::Quat::identity(), agi::math::Vec3::one()};
}
void set(agi::motion::Pose& pose, agi::usize joint, agi::motion::LocalTransform value) {
    AGI_EXPECT(pose.setLocal(joint, value));
}
void testTwo() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent, local()}}});
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    Pose a(*skeleton), b(*skeleton), out(*skeleton);
    auto target = local({10,0,0});
    target.scale = {3,3,3};
    target.rotation = math::Quat::fromAxisAngle(math::Vec3::unitY(), math::radians(90));
    set(b, 0, target);
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0, out) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].translation, {0,0,0}));
    AGI_EXPECT(near(out.locals()[0].scale, {1,1,1}));
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 1, out) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].translation, target.translation));
    AGI_EXPECT(near(out.locals()[0].scale, target.scale));
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}), target.rotation.rotate({1,0,0})));
    const unsigned before = g_allocations.load();
    const auto blended = PoseBlender::two(*skeleton, a, b, 0.5f, out);
    const auto evaluated = out.evaluate(*skeleton);
    const unsigned after = g_allocations.load();
    AGI_EXPECT(blended == BlendError::None && evaluated && before == after);
    constexpr float c = 0.70710678118f;
    AGI_EXPECT(near(out.locals()[0].translation, {5,0,0}));
    AGI_EXPECT(near(out.locals()[0].scale, {2,2,2}));
    AGI_EXPECT(near(out.models()[0].transformPoint({1,0,0}), {5+2*c,0,-2*c}));

    auto antipodal = target;
    antipodal.rotation = {-target.rotation.x, -target.rotation.y,
                           -target.rotation.z, -target.rotation.w};
    set(b, 0, antipodal);
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0.5f, out) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}), {c,0,-c}));

    // Nearby weights should give nearby orientations and translations.
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0.49f, out) == BlendError::None);
    const auto beforeLocal = out.locals()[0];
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0.51f, out) == BlendError::None);
    AGI_EXPECT(near(beforeLocal.translation.x, out.locals()[0].translation.x, 0.21f));
    AGI_EXPECT(near(beforeLocal.rotation.rotate({1,0,0}),
                    out.locals()[0].rotation.rotate({1,0,0}), 0.04f));
}

void testWeighted() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent, local()}}});
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    Pose a(*skeleton), b(*skeleton), c(*skeleton), out(*skeleton), reverse(*skeleton);
    auto middle = local({4,0,0});
    middle.scale = {2,2,2};
    middle.rotation = math::Quat::fromAxisAngle(math::Vec3::unitY(), math::radians(45));
    auto end = local({8,0,0});
    end.scale = {3,3,3};
    end.rotation = math::Quat::fromAxisAngle(math::Vec3::unitY(), math::radians(90));
    set(b, 0, middle); set(c, 0, end);
    const std::array<WeightedPose,3> inputs{{{&a,1},{&b,2},{&c,1}}};
    const unsigned before = g_allocations.load();
    const auto blended = PoseBlender::weighted(*skeleton, inputs, out);
    const auto evaluated = out.evaluate(*skeleton);
    const unsigned after = g_allocations.load();
    AGI_EXPECT(blended == BlendError::None && evaluated && before == after);
    constexpr float r = 0.70710678118f;
    AGI_EXPECT(near(out.locals()[0].translation, {4,0,0}));
    AGI_EXPECT(near(out.locals()[0].scale, {2,2,2}));
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}), {r,0,-r}));
    const std::array<WeightedPose,3> reordered{{{&c,1},{&a,1},{&b,2}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, reordered, reverse) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}),
                    reverse.locals()[0].rotation.rotate({1,0,0})));
    AGI_EXPECT(near(out.locals()[0].translation, reverse.locals()[0].translation));
    const std::array<WeightedPose,3> scaledWeights{{{&a,10},{&b,20},{&c,10}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, scaledWeights, reverse) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}),
                    reverse.locals()[0].rotation.rotate({1,0,0})));
    Pose antipodal(*skeleton);
    auto sameMiddle = middle;
    sameMiddle.rotation = {-middle.rotation.x, -middle.rotation.y,
                           -middle.rotation.z, -middle.rotation.w};
    set(antipodal, 0, sameMiddle);
    const std::array<WeightedPose,3> flipped{{{&a,1},{&antipodal,2},{&c,1}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, flipped, reverse) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}),
                    reverse.locals()[0].rotation.rotate({1,0,0})));

    const std::array<WeightedPose,3> onePositive{{{&a,0},{&b,5},{&c,0}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, onePositive, out) == BlendError::None);
    AGI_EXPECT(near(out.locals()[0].translation, middle.translation));
    AGI_EXPECT(near(out.locals()[0].rotation.rotate({1,0,0}), middle.rotation.rotate({1,0,0})));
    AGI_EXPECT(PoseBlender::weighted(*skeleton, inputs, b) == BlendError::None); // output aliases input
    AGI_EXPECT(near(b.locals()[0].translation, {4,0,0}));
}

void testOrder() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent, local()}}});
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    Pose x(*skeleton), y(*skeleton), z(*skeleton);
    Pose mixed(*skeleton), reordered(*skeleton), scratch(*skeleton), sequentialA(*skeleton), sequentialB(*skeleton);
    auto lx = local(), ly = local(), lz = local();
    lx.rotation = math::Quat::fromAxisAngle(math::Vec3::unitX(), math::radians(90));
    ly.rotation = math::Quat::fromAxisAngle(math::Vec3::unitY(), math::radians(90));
    lz.rotation = math::Quat::fromAxisAngle(math::Vec3::unitZ(), math::radians(90));
    set(x,0,lx); set(y,0,ly); set(z,0,lz);
    const std::array<WeightedPose,3> xyz{{{&x,1},{&y,1},{&z,1}}};
    const std::array<WeightedPose,3> zyx{{{&z,1},{&y,1},{&x,1}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, xyz, mixed) == BlendError::None);
    AGI_EXPECT(PoseBlender::weighted(*skeleton, zyx, reordered) == BlendError::None);
    const auto probe = math::Vec3{0.3f,0.5f,0.7f};
    AGI_EXPECT(near(mixed.locals()[0].rotation.rotate(probe),
                    reordered.locals()[0].rotation.rotate(probe), 1e-5f));
    AGI_EXPECT(PoseBlender::two(*skeleton, x, y, 0.5f, scratch) == BlendError::None);
    AGI_EXPECT(PoseBlender::two(*skeleton, scratch, z, 1.0f/3.0f, sequentialA) == BlendError::None);
    AGI_EXPECT(PoseBlender::two(*skeleton, z, y, 0.5f, scratch) == BlendError::None);
    AGI_EXPECT(PoseBlender::two(*skeleton, scratch, x, 1.0f/3.0f, sequentialB) == BlendError::None);
    const auto first = sequentialA.locals()[0].rotation.rotate(probe);
    const auto second = sequentialB.locals()[0].rotation.rotate(probe);
    AGI_EXPECT(!near(first, second, 1e-3f));
}

void testInvalid() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,2>{{
        {kNoParent, local()}, {0, local({0,1,0})}
    }});
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    Pose a(*skeleton), b(*skeleton), out(*skeleton);
    auto negative = b.locals()[1]; negative.scale.x = -1;
    set(b, 1, negative);
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0.5f, out) == BlendError::DegenerateScale);
    AGI_EXPECT(!out.modelsValid() && out.models().empty());
    AGI_EXPECT(!out.evaluate(*skeleton)); // partial locals cannot become valid
    const std::array<WeightedPose,2> balanced{{{&a,1},{&b,1}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, balanced, out) == BlendError::DegenerateScale);
    AGI_EXPECT(out.models().empty());
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0, out) == BlendError::None);
    AGI_EXPECT(out.evaluate(*skeleton)); // recover via a successful blend
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, -0.1f, out) == BlendError::InvalidWeight);
    AGI_EXPECT(out.models().empty());
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 1.1f, out) == BlendError::InvalidWeight);
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, std::numeric_limits<float>::quiet_NaN(), out)
               == BlendError::InvalidWeight);
    const std::array<WeightedPose,2> zeros{{{&a,0},{&b,0}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, zeros, out) == BlendError::ZeroWeight);
    const std::array<WeightedPose,1> negativeWeight{{{&a,-1}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, negativeWeight, out) == BlendError::InvalidWeight);
    const std::array<WeightedPose,1> infiniteWeight{{{&a,std::numeric_limits<float>::infinity()}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, infiniteWeight, out) == BlendError::InvalidWeight);
    const std::array<WeightedPose,1> nullInput{{{nullptr,1}}};
    AGI_EXPECT(PoseBlender::weighted(*skeleton, nullInput, out) == BlendError::InvalidInput);
    const auto other = Skeleton::build(std::array<JointInput,2>{{
        {kNoParent, local()}, {0, local({0,1,0})}
    }});
    AGI_EXPECT(other.has_value());
    if (other) {
        Pose foreign(*other);
        AGI_EXPECT(PoseBlender::two(*skeleton, a, foreign, 0.5f, out)
                   == BlendError::IncompatibleRig);
        AGI_EXPECT(PoseBlender::weighted(*skeleton,
                   std::array<WeightedPose,1>{{{&foreign,1}}}, out) == BlendError::IncompatibleRig);
    }
    auto invalid = a.locals()[0]; invalid.scale.x = 0;
    set(a, 0, invalid);
    AGI_EXPECT(!a.evaluate(*skeleton));
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0, out) == BlendError::InvalidInput);
    invalid = a.locals()[0];
    invalid.translation.x = std::numeric_limits<float>::quiet_NaN();
    set(a, 0, invalid);
    AGI_EXPECT(PoseBlender::two(*skeleton, a, b, 0, out) == BlendError::InvalidInput);
}
}
int main() {
    testTwo(); testWeighted(); testOrder(); testInvalid();
    std::cout << "AGI Motion blending: " << (failures ? "FAIL" : "PASS") << " (" << failures << " failures)\n";
    return failures ? 1 : 0;
}
