// M1: analytic hierarchy/bind oracles and malformed skeleton rejection.
#include "agi/motion/Skeleton.hpp"
#include "agi/math/Math.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <type_traits>

static_assert(!std::is_default_constructible_v<agi::motion::Skeleton>);

std::atomic<unsigned> g_allocations{0};
void* operator new(std::size_t size) {
    if (void* p = std::malloc(size)) { ++g_allocations; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) {
    if (void* p = std::malloc(size)) { ++g_allocations; return p; }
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
bool near(float a, float b, float eps = 2.0e-4f) { return std::fabs(a-b) <= eps; }
bool near(const agi::math::Vec3& a, const agi::math::Vec3& b) {
    return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z);
}
agi::motion::LocalTransform tr(agi::math::Vec3 t, agi::math::Vec3 s = agi::math::Vec3::one()) {
    return {t, agi::math::Quat::identity(), s};
}
void expectFailure(std::span<const agi::motion::JointInput> input, agi::motion::SkeletonError reason) {
    agi::motion::SkeletonError error = agi::motion::SkeletonError::None;
    AGI_EXPECT(!agi::motion::Skeleton::build(input, &error));
    AGI_EXPECT(error == reason);
}

void testAnalyticHierarchy() {
    using namespace agi;
    using namespace agi::motion;
    // Deliberately unordered: child(0)->parent(2), two roots(1,2).
    const std::array<JointInput, 4> source{{
        {2, tr({0, 3, 0})}, {kNoParent, tr({10, 0, 0})},
        {kNoParent, tr({1, 0, 0})}, {0, tr({0, 0, 4})}
    }};
    const auto skeleton = Skeleton::build(source);
    AGI_EXPECT(skeleton.has_value());
    if (!skeleton) return;
    AGI_EXPECT(skeleton->size() == 4);
    const auto order = skeleton->sourceIndices();
    AGI_EXPECT(order[0] == 1 && order[1] == 2 && order[2] == 0 && order[3] == 3);
    const auto parent = skeleton->parents();
    AGI_EXPECT(parent[0] == kNoParent && parent[1] == kNoParent && parent[2] == 1 && parent[3] == 2);
    const auto levels = skeleton->levelOffsets();
    AGI_EXPECT(levels.size() == 4 && levels[0] == 0 && levels[1] == 2 && levels[2] == 3 && levels[3] == 4);
    Pose pose(*skeleton);
    AGI_EXPECT(pose.evaluate(*skeleton));
    const unsigned beforeAllocations = g_allocations.load();
    const bool evaluated = pose.evaluate(*skeleton);
    const unsigned afterAllocations = g_allocations.load();
    AGI_EXPECT(evaluated && beforeAllocations == afterAllocations);
    const auto model = pose.models();
    AGI_EXPECT(near(model[0].transformPoint({0,0,0}), {10,0,0}));
    AGI_EXPECT(near(model[1].transformPoint({0,0,0}), {1,0,0}));
    AGI_EXPECT(near(model[2].transformPoint({0,0,0}), {1,3,0}));
    AGI_EXPECT(near(model[3].transformPoint({0,0,0}), {1,3,4}));
    for (usize i = 0; i < skeleton->size(); ++i) {
        const auto bindPoint = model[i].transformPoint({2,-1,3});
        AGI_EXPECT(near(skeleton->inverseBind()[i].transformPoint(bindPoint), {2,-1,3}));
    }
    auto moved = pose.locals()[2];
    moved.translation = {0, 5, 0};
    AGI_EXPECT(pose.setLocal(2, moved));
    AGI_EXPECT(!pose.modelsValid() && pose.models().empty());
    AGI_EXPECT(pose.evaluate(*skeleton));
    AGI_EXPECT(near(pose.models()[3].transformPoint({0,0,0}), {1,5,4}));
    AGI_EXPECT(pose.resetToBind(*skeleton));
    AGI_EXPECT(pose.evaluate(*skeleton));
    AGI_EXPECT(near(pose.models()[3].transformPoint({0,0,0}), {1,3,4}));
}

void testRotationScaleAndInverse() {
    using namespace agi;
    using namespace agi::motion;
    // Analytic parent: Rz(90) * S(2,3,4), translation (5,0,0).
    JointInput root{kNoParent, tr({5,0,0}, {2,3,4})};
    root.bindLocal.rotation = math::Quat::fromAxisAngle(math::Vec3::unitZ(), math::radians(90));
    const std::array<JointInput, 2> input{{root, {0, tr({1,0,0}, {-1,2,1})}}};
    const auto skeleton = Skeleton::build(input);
    AGI_EXPECT(skeleton.has_value());
    if (!skeleton) return;
    Pose pose(*skeleton);
    AGI_EXPECT(pose.evaluate(*skeleton));
    // Child origin: (5,2,0). Child x axis maps to (0,-2,0).
    AGI_EXPECT(near(pose.models()[1].transformPoint({0,0,0}), {5,2,0}));
    AGI_EXPECT(near(pose.models()[1].transformPoint({1,0,0}), {5,0,0}));
    const auto inverse = skeleton->inverseBind()[1];
    AGI_EXPECT(near(inverse.transformPoint({5,2,0}), {0,0,0}));
    AGI_EXPECT(near(inverse.transformPoint({5,0,0}), {1,0,0}));

    // Non-uniform parent scale followed by child rotation produces shear;
    // affine composition retains it without decomposing to TRS.
    auto sheared = input;
    sheared[1].bindLocal.rotation = math::Quat::fromAxisAngle(math::Vec3::unitZ(), math::radians(45));
    const auto shearSkeleton = Skeleton::build(sheared);
    AGI_EXPECT(shearSkeleton.has_value());
    if (shearSkeleton) {
        Pose shearPose(*shearSkeleton);
        AGI_EXPECT(shearPose.evaluate(*shearSkeleton));
        const math::Vec3 point{0.5f, -0.25f, 1.0f};
        AGI_EXPECT(near(shearSkeleton->inverseBind()[1].transformPoint(
                        shearPose.models()[1].transformPoint(point)), point));
    }
}

void testInvalid() {
    using namespace agi::motion;
    const std::array<JointInput, 0> empty{};
    expectFailure(empty, SkeletonError::Empty);
    expectFailure(std::array<JointInput,1>{{{1, tr({0,0,0})}}}, SkeletonError::InvalidParent);
    expectFailure(std::array<JointInput,1>{{{0, tr({0,0,0})}}}, SkeletonError::Cycle);
    expectFailure(std::array<JointInput,3>{{
        {kNoParent, tr({0,0,0})}, {2, tr({0,0,0})}, {1, tr({0,0,0})}
    }}, SkeletonError::Cycle);
    expectFailure(std::array<JointInput,1>{{{kNoParent, tr({0,0,0}, {1,0,1})}}}, SkeletonError::InvalidTransform);
    expectFailure(std::array<JointInput,1>{{{kNoParent, tr({0,0,0}, {1e-4f,1e-4f,1})}}}, SkeletonError::InvalidTransform);
    // Each local transform is invertible, but the accumulated bind model is
    // below the M0 absolute determinant threshold.
    expectFailure(std::array<JointInput,2>{{
        {kNoParent, tr({0,0,0}, {0.01f,0.01f,0.01f})},
        {0, tr({0,0,0}, {0.01f,0.01f,0.01f})}
    }}, SkeletonError::SingularBind);
    JointInput nan{kNoParent, tr({0,0,0})};
    nan.bindLocal.translation.x = std::numeric_limits<float>::quiet_NaN();
    expectFailure(std::array<JointInput,1>{{nan}}, SkeletonError::InvalidTransform);
    nan.bindLocal = tr({0,0,0}); nan.bindLocal.rotation = {0,0,0,0};
    expectFailure(std::array<JointInput,1>{{nan}}, SkeletonError::InvalidTransform);
    const auto skeleton = Skeleton::build(std::array<JointInput,1>{{{kNoParent, tr({0,0,0})}}});
    AGI_EXPECT(skeleton.has_value());
    if (!skeleton) return;
    Pose pose(*skeleton);
    AGI_EXPECT(pose.evaluate(*skeleton));
    auto singular = pose.locals()[0];
    singular.scale.y = 0;
    AGI_EXPECT(pose.setLocal(0, singular));
    AGI_EXPECT(!pose.evaluate(*skeleton));
    AGI_EXPECT(!pose.modelsValid() && pose.models().empty());
    singular.scale.y = 1;
    AGI_EXPECT(pose.setLocal(0, singular));
    AGI_EXPECT(pose.evaluate(*skeleton));

    const std::array<JointInput,4> chain{{
        {kNoParent, tr({0,0,0})}, {0, tr({0,0,0})},
        {1, tr({0,0,0})}, {2, tr({0,0,0})}
    }};
    const auto longSkeleton = Skeleton::build(chain);
    AGI_EXPECT(longSkeleton.has_value());
    if (longSkeleton) {
        Pose longPose(*longSkeleton);
        for (agi::usize i = 0; i < longSkeleton->size(); ++i) {
            auto scaled = longPose.locals()[i];
            scaled.scale = {1e10f, 1e10f, 1e10f};
            AGI_EXPECT(longPose.setLocal(i, scaled));
        }
        AGI_EXPECT(!longPose.evaluate(*longSkeleton)); // composed matrix overflows float
        AGI_EXPECT(longPose.models().empty());
    }
}
}
int main() {
    testAnalyticHierarchy(); testRotationScaleAndInverse(); testInvalid();
    std::cout << "AGI Motion skeleton: " << (failures ? "FAIL" : "PASS") << " (" << failures << " failures)\n";
    return failures ? 1 : 0;
}
