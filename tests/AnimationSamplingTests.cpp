// M2: analytic sampling, time boundaries, validation, rig identity and no allocations.
#include "agi/motion/AnimationClip.hpp"
#include "agi/math/Math.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

static_assert(!std::is_default_constructible_v<agi::motion::Skeleton>);
static_assert(!std::is_default_constructible_v<agi::motion::AnimationClip>);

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
void check(bool ok, const char* expr, int line) {
    if (!ok) { std::cerr << "[FAIL] line " << line << ": " << expr << '\n'; ++failures; }
}
#define AGI_EXPECT(x) check((x), #x, __LINE__)
bool near(float a, float b, float eps = 3e-4f) { return std::fabs(a-b) <= eps; }
bool near(agi::math::Vec3 a, agi::math::Vec3 b) {
    return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z);
}
agi::motion::LocalTransform local(agi::math::Vec3 p) {
    return {p, agi::math::Quat::identity(), agi::math::Vec3::one()};
}
void expectBuildFailure(const agi::motion::Skeleton& s, float duration,
                        std::span<const agi::motion::JointTrackInput> input,
                        agi::motion::ClipError expected) {
    agi::motion::ClipError error = agi::motion::ClipError::None;
    AGI_EXPECT(!agi::motion::AnimationClip::build(s, duration, input, &error));
    AGI_EXPECT(error == expected);
}

void testAnalytic() {
    using namespace agi;
    using namespace agi::motion;
    const std::array<JointInput,3> joints{{
        {kNoParent, local({10,0,0})}, {0, local({0,2,0})},
        {kNoParent, local({-3,0,0})}
    }};
    const auto skeleton = Skeleton::build(joints);
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    const std::array<Vec3Key,2> positions{{{0,{0,0,0}}, {2,{4,0,0}}}};
    const std::array<QuatKey,2> rotations{{
        {0, math::Quat::identity()},
        {2, math::Quat::fromAxisAngle(math::Vec3::unitZ(), math::radians(90))}
    }};
    const std::array<Vec3Key,2> scales{{{0,{1,1,1}}, {2,{3,5,7}}}};
    const std::array<JointTrackInput,1> tracks{{{0, positions, rotations, scales}}};
    const auto clip = AnimationClip::build(*skeleton, 2, tracks);
    AGI_EXPECT(clip.has_value()); if (!clip) return;
    Pose a(*skeleton), b(*skeleton);
    AGI_EXPECT(skeleton->sourceIndices()[0] == 0 && skeleton->sourceIndices()[1] == 2 &&
               skeleton->sourceIndices()[2] == 1);
    const unsigned before = g_allocations.load();
    const auto sampled = clip->sample(*skeleton, a, 1, TimeMode::Clamp);
    const auto evaluated = a.evaluate(*skeleton);
    const unsigned after = g_allocations.load();
    AGI_EXPECT(sampled == SampleError::None && evaluated && before == after);
    AGI_EXPECT(near(std::as_const(a).locals()[0].translation, {2,0,0}));
    AGI_EXPECT(near(std::as_const(a).locals()[0].scale, {2,3,4}));
    constexpr float c = 0.70710678118f;
    AGI_EXPECT(near(a.models()[0].transformPoint({1,0,0}), {2+2*c,2*c,0}));
    AGI_EXPECT(near(a.models()[2].transformPoint({0,0,0}), {2-6*c,6*c,0}));
    AGI_EXPECT(near(a.models()[1].transformPoint({0,0,0}), {-3,0,0}));
    AGI_EXPECT(near(std::as_const(a).locals()[2].translation, {0,2,0})); // absent track = bind
    AGI_EXPECT(clip->sample(*skeleton, b, 1, TimeMode::Clamp) == SampleError::None);
    AGI_EXPECT(b.evaluate(*skeleton)); // same immutable clip shared by two poses
    AGI_EXPECT(near(b.models()[2].transformPoint({0,0,0}), {2-6*c,6*c,0}));

    AGI_EXPECT(clip->sample(*skeleton, a, -3, TimeMode::Clamp) == SampleError::None);
    AGI_EXPECT(near(std::as_const(a).locals()[0].translation, {0,0,0}));
    AGI_EXPECT(clip->sample(*skeleton, a, 3, TimeMode::Clamp) == SampleError::None);
    AGI_EXPECT(near(std::as_const(a).locals()[0].translation, {4,0,0}));
    AGI_EXPECT(clip->sample(*skeleton, a, 2, TimeMode::Loop) == SampleError::None);
    AGI_EXPECT(near(std::as_const(a).locals()[0].translation, {0,0,0}));
    AGI_EXPECT(clip->sample(*skeleton, a, -0.5f, TimeMode::Loop) == SampleError::None);
    AGI_EXPECT(near(std::as_const(a).locals()[0].translation, {3,0,0}));
    AGI_EXPECT(clip->sample(*skeleton, a, 2.5f, TimeMode::Loop) == SampleError::None);
    AGI_EXPECT(near(std::as_const(a).locals()[0].translation, {1,0,0}));
    AGI_EXPECT(clip->sample(*skeleton, a, std::numeric_limits<float>::infinity(), TimeMode::Clamp)
               == SampleError::InvalidTime);
    AGI_EXPECT(a.models().empty());

    // A different skeleton with the same size is incompatible by identity.
    const auto other = Skeleton::build(joints);
    AGI_EXPECT(other.has_value());
    if (other) {
        Pose foreign(*other);
        AGI_EXPECT(clip->sample(*other, foreign, 0, TimeMode::Clamp) == SampleError::IncompatibleRig);
        AGI_EXPECT(!foreign.evaluate(*skeleton));
        AGI_EXPECT(!a.resetToBind(*other));
        AGI_EXPECT(foreign.models().empty());
    }
}

void testSingleKeyAndSingularInterpolation() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent, local({0,0,0})}}});
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    const auto bindOnly = AnimationClip::build(*skeleton, 2, {});
    AGI_EXPECT(bindOnly.has_value());
    if (bindOnly) {
        Pose bindPose(*skeleton);
        AGI_EXPECT(bindOnly->sample(*skeleton, bindPose, 1, TimeMode::Clamp) == SampleError::None);
        AGI_EXPECT(near(bindPose.locals()[0].translation, {0,0,0}));
    }
    const std::array<Vec3Key,1> one{{{0.75f,{7,8,9}}}};
    const std::array<JointTrackInput,1> oneTrack{{{0, one, {}, {}}}};
    const auto constant = AnimationClip::build(*skeleton, 2, oneTrack);
    AGI_EXPECT(constant.has_value()); if (!constant) return;
    Pose pose(*skeleton);
    AGI_EXPECT(constant->sample(*skeleton, pose, 0, TimeMode::Clamp) == SampleError::None);
    AGI_EXPECT(near(std::as_const(pose).locals()[0].translation, {7,8,9}));

    const std::array<QuatKey,2> antipodal{{
        {0, math::Quat::identity()}, {2, {0,0,0,-1}}
    }};
    const auto sameRotation = AnimationClip::build(*skeleton, 2,
        std::array<JointTrackInput,1>{{{0, {}, antipodal, {}}}});
    AGI_EXPECT(sameRotation.has_value());
    if (sameRotation) {
        AGI_EXPECT(sameRotation->sample(*skeleton, pose, 1, TimeMode::Clamp) == SampleError::None);
        AGI_EXPECT(near(std::as_const(pose).locals()[0].rotation.rotate({1,0,0}), {1,0,0}));
    }
    AGI_EXPECT(constant->sample(*skeleton, pose, 2, TimeMode::Clamp) == SampleError::None);
    AGI_EXPECT(near(std::as_const(pose).locals()[0].translation, {7,8,9}));

    const std::array<Vec3Key,2> signChange{{{0,{1,1,1}}, {2,{-1,1,1}}}};
    const std::array<JointTrackInput,1> scaleTrack{{{0, {}, {}, signChange}}};
    const auto clip = AnimationClip::build(*skeleton, 2, scaleTrack);
    AGI_EXPECT(clip.has_value()); if (!clip) return;
    AGI_EXPECT(pose.evaluate(*skeleton));
    AGI_EXPECT(clip->sample(*skeleton, pose, 1, TimeMode::Clamp) == SampleError::InvalidResult);
    AGI_EXPECT(!pose.modelsValid() && pose.models().empty());
    AGI_EXPECT(!pose.evaluate(*skeleton)); // partial sampling cannot become valid
    AGI_EXPECT(clip->sample(*skeleton, pose, 1.5f, TimeMode::Clamp) == SampleError::None);
    AGI_EXPECT(pose.evaluate(*skeleton));
    AGI_EXPECT(near(std::as_const(pose).locals()[0].scale, {-0.5f,1,1}));
}

void testInvalidAssets() {
    using namespace agi;
    using namespace agi::motion;
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent, local({0,0,0})}}});
    AGI_EXPECT(skeleton.has_value()); if (!skeleton) return;
    expectBuildFailure(*skeleton, 0, {}, ClipError::InvalidDuration);
    expectBuildFailure(*skeleton, std::numeric_limits<float>::quiet_NaN(), {}, ClipError::InvalidDuration);
    const std::array<Vec3Key,2> duplicate{{{0,{0,0,0}}, {0,{1,0,0}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,duplicate,{},{}}}}, ClipError::InvalidTimestamp);
    const std::array<Vec3Key,1> late{{{3,{0,0,0}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,late,{},{}}}}, ClipError::InvalidTimestamp);
    const std::array<Vec3Key,2> descending{{{1,{0,0,0}}, {0.5f,{1,0,0}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,descending,{},{}}}}, ClipError::InvalidTimestamp);
    const std::array<Vec3Key,1> nanTime{{{std::numeric_limits<float>::infinity(),{0,0,0}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,nanTime,{},{}}}}, ClipError::InvalidTimestamp);
    const std::array<Vec3Key,1> nanValue{{{0,{std::numeric_limits<float>::quiet_NaN(),0,0}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,nanValue,{},{}}}}, ClipError::InvalidValue);
    const std::array<QuatKey,1> zeroQuat{{{0,{0,0,0,0}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,{},zeroQuat,{}}}}, ClipError::InvalidValue);
    const std::array<Vec3Key,1> zeroScale{{{0,{1,0,1}}}};
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{0,{},{},zeroScale}}}, ClipError::InvalidValue);
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,1>{{{1,{},{},{}}}}, ClipError::InvalidJoint);
    expectBuildFailure(*skeleton, 2, std::array<JointTrackInput,2>{{{0,{},{},{}},{0,{},{},{}}}}, ClipError::DuplicateJoint);
}
}
int main() {
    testAnalytic(); testSingleKeyAndSingularInterpolation(); testInvalidAssets();
    std::cout << "AGI Motion sampling: " << (failures ? "FAIL" : "PASS") << " (" << failures << " failures)\n";
    return failures ? 1 : 0;
}
