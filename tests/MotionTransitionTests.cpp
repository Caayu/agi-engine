// M4A.2: interruption, transactional recovery, time boundaries and no allocations.
#include "agi/motion/AnimationTransition.hpp"
#include "agi/math/Math.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>

std::atomic<unsigned> allocations{0};
void* operator new(std::size_t n) {
    if (void* p = std::malloc(n)) { ++allocations; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p = std::malloc(n)) { ++allocations; return p; }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int failures = 0;
void check(bool ok, const char* what, int line) {
    if (!ok) { std::cerr << "[FAIL] " << line << ' ' << what << '\n'; ++failures; }
}
#define EXPECT(x) check((x), #x, __LINE__)
bool near(double a, double b, double tolerance = 1e-4) {
    return std::fabs(a-b) <= tolerance;
}
double angle(agi::math::Quat a, agi::math::Quat b) {
    const double x[4]{a.x,a.y,a.z,a.w}, y[4]{b.x,b.y,b.z,b.w};
    double dot = 0, exterior = 0;
    for (int i=0; i<4; ++i) dot += x[i]*y[i];
    for (int i=0; i<4; ++i)
        for (int j=i+1; j<4; ++j) {
            const double minor = x[i]*y[j]-x[j]*y[i];
            exterior += minor*minor;
        }
    return 2*std::atan2(std::sqrt(exterior),std::fabs(dot));
}
}

int main() {
    using namespace agi;
    using namespace agi::motion;
    const std::array<JointInput,2> joints{{{kNoParent,{}},{0,{}}}};
    const auto skeleton = Skeleton::build(joints);
    EXPECT(skeleton.has_value()); if (!skeleton) return 1;
    Pose a(*skeleton), b(*skeleton), c(*skeleton), invalid(*skeleton);
    auto local = a.locals()[0];
    local.translation = {10,0,0};
    local.rotation = math::Quat::fromAxisAngle({0,1,0},math::radians(90));
    EXPECT(a.setLocal(0,local));
    local.translation = {-6,0,0};
    local.rotation = math::Quat::fromAxisAngle({0,1,0},math::radians(-90));
    EXPECT(b.setLocal(0,local));
    local.translation = {3,0,0};
    local.rotation = math::Quat::fromAxisAngle({0,1,0},math::radians(135));
    EXPECT(c.setLocal(0,local));
    AnimationTransition transition(*skeleton);
    EXPECT(transition.visual().modelsValid());
    EXPECT(transition.begin(*skeleton,a,1.0) == TransitionError::None);
    EXPECT(transition.advance(*skeleton,0.25) == TransitionError::None);
    const auto before = transition.visual().locals()[0];
    EXPECT(near(before.translation.x,2.5));
    EXPECT(transition.begin(*skeleton,b,0.8) == TransitionError::None);
    EXPECT(near(transition.visual().locals()[0].translation.x,before.translation.x));
    EXPECT(angle(transition.visual().locals()[0].rotation,before.rotation) < 1e-4);
    EXPECT(transition.advance(*skeleton,0.2) == TransitionError::None);
    EXPECT(near(transition.visual().locals()[0].translation.x,0.375));
    const auto second = transition.visual().locals()[0];
    EXPECT(transition.begin(*skeleton,c,0.5) == TransitionError::None);
    EXPECT(angle(transition.visual().locals()[0].rotation,second.rotation) < 1e-4);
    EXPECT(transition.advance(*skeleton,0.5) == TransitionError::None);
    EXPECT(!transition.active() && near(transition.visual().locals()[0].translation.x,3));
    EXPECT(angle(transition.visual().locals()[0].rotation,c.locals()[0].rotation) < 1e-4);

    // Equivalent elapsed time with different steps (linear time and SLERP).
    AnimationTransition once(*skeleton), divided(*skeleton);
    EXPECT(once.begin(*skeleton,a,1) == TransitionError::None);
    EXPECT(divided.begin(*skeleton,a,1) == TransitionError::None);
    EXPECT(once.advance(*skeleton,0.6) == TransitionError::None);
    for (int i=0; i<3; ++i) EXPECT(divided.advance(*skeleton,0.2) == TransitionError::None);
    EXPECT(near(once.visual().locals()[0].translation.x,divided.visual().locals()[0].translation.x));
    EXPECT(angle(once.visual().locals()[0].rotation,divided.visual().locals()[0].rotation) < 1e-4);
    EXPECT(once.advance(*skeleton,100) == TransitionError::None && !once.active());

    // Invalid requests must not interrupt the current valid transition.
    const auto other = Skeleton::build(joints);
    EXPECT(other.has_value()); if (!other) return 1;
    Pose alien(*other);
    EXPECT(divided.begin(*skeleton,alien,1) == TransitionError::IncompatibleRig);
    EXPECT(divided.begin(*skeleton,b,-1) == TransitionError::InvalidDuration);
    EXPECT(divided.begin(*skeleton,b,std::numeric_limits<double>::infinity()) ==
           TransitionError::InvalidDuration);
    EXPECT(divided.advance(*skeleton,-1) == TransitionError::InvalidDelta);
    EXPECT(divided.advance(*skeleton,std::numeric_limits<double>::quiet_NaN()) ==
           TransitionError::InvalidDelta);
    EXPECT(divided.active() && near(divided.elapsed(),0.6));

    // Markley ambiguity yields an invalid pose. Its rejection retains visual
    // state and ongoing work, without blocking the next command.
    Pose half(*skeleton);
    local = half.locals()[0]; local.rotation = {1,0,0,0};
    EXPECT(half.setLocal(0,local));
    const std::array<WeightedPose,2> ambiguous{{{&invalid,0.5f},{&half,0.5f}}};
    EXPECT(PoseBlender::weighted(*skeleton,ambiguous,invalid) == BlendError::DegenerateRotation);
    const auto retained = divided.visual().locals()[0];
    EXPECT(divided.begin(*skeleton,invalid,1) == TransitionError::InvalidSource);
    EXPECT(divided.active() && near(divided.visual().locals()[0].translation.x,retained.translation.x));
    EXPECT(divided.begin(*skeleton,b,0) == TransitionError::None);
    EXPECT(!divided.active() && near(divided.visual().locals()[0].translation.x,-6));

    // Simulate a caller violating destination immutability mid-flight: failure
    // cancels and preserves the last evaluated pose. Recovery starts from it.
    EXPECT(divided.begin(*skeleton,a,1) == TransitionError::None);
    EXPECT(divided.advance(*skeleton,0.2) == TransitionError::None);
    const auto last = divided.visual().locals()[0];
    local = a.locals()[0]; local.scale = {0,1,1};
    EXPECT(a.setLocal(0,local));
    EXPECT(divided.advance(*skeleton,0.1) == TransitionError::BlendFailed);
    EXPECT(!divided.active() && divided.visual().modelsValid());
    EXPECT(near(divided.visual().locals()[0].translation.x,last.translation.x));
    EXPECT(angle(divided.visual().locals()[0].rotation,last.rotation) < 1e-4);
    EXPECT(divided.begin(*skeleton,c,1) == TransitionError::None);
    EXPECT(near(divided.visual().locals()[0].translation.x,last.translation.x));
    EXPECT(divided.advance(*skeleton,0.1) == TransitionError::None);

    // Both endpoints are valid, but their interpolated scale is singular.
    // Reject before any timestep can skip over the singular progress.
    Pose mirrored(*skeleton);
    local = mirrored.locals()[0]; local.scale = {-1,1,1};
    EXPECT(mirrored.setLocal(0,local));
    const auto visualBeforeSingularity = divided.visual().locals()[0];
    EXPECT(divided.begin(*skeleton,mirrored,1) == TransitionError::SingularScalePath);
    EXPECT(divided.active() && divided.visual().modelsValid());
    EXPECT(near(divided.visual().locals()[0].translation.x,
                visualBeforeSingularity.translation.x));
    AnimationTransition coarse(*skeleton), fine(*skeleton);
    EXPECT(coarse.begin(*skeleton,mirrored,1) == TransitionError::SingularScalePath);
    EXPECT(fine.advance(*skeleton,0.01) == TransitionError::None);
    EXPECT(fine.begin(*skeleton,mirrored,1) == TransitionError::SingularScalePath);
    EXPECT(!coarse.active() && !fine.active());
    EXPECT(coarse.begin(*skeleton,mirrored,0) == TransitionError::None);
    EXPECT(near(coarse.visual().locals()[0].scale.x,-1));
    EXPECT(divided.begin(*skeleton,c,0.2) == TransitionError::None);
    EXPECT(divided.advance(*skeleton,0.1) == TransitionError::None);

    const unsigned allocationBefore = allocations.load();
    for (int i=0; i<100; ++i) {
        EXPECT(divided.begin(*skeleton,b,0.1) == TransitionError::None);
        EXPECT(divided.advance(*skeleton,0.05) == TransitionError::None);
        EXPECT(divided.begin(*skeleton,c,0.1) == TransitionError::None);
        EXPECT(divided.advance(*skeleton,0.1) == TransitionError::None);
    }
    const unsigned allocationAfter = allocations.load();
    EXPECT(allocationBefore == allocationAfter);
    return failures ? 1 : 0;
}
