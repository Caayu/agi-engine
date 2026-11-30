// M4A.3: local joint masks, rig identity, hierarchy, aliasing and no allocation.
#include "agi/motion/PoseBlender.hpp"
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
    if (void* p=std::malloc(n)) { ++allocations; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p=std::malloc(n)) { ++allocations; return p; }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int failures=0;
void check(bool ok,const char* expression,int line) {
    if (!ok) { std::cerr << "[FAIL] " << line << ' ' << expression << '\n'; ++failures; }
}
#define EXPECT(x) check((x),#x,__LINE__)
bool near(float a,float b,float tolerance=1e-4f) { return std::fabs(a-b)<=tolerance; }
bool same(const agi::motion::LocalTransform& a,const agi::motion::LocalTransform& b) {
    return a.translation.x==b.translation.x && a.translation.y==b.translation.y &&
        a.translation.z==b.translation.z && a.scale.x==b.scale.x &&
        a.scale.y==b.scale.y && a.scale.z==b.scale.z &&
        a.rotation.x==b.rotation.x && a.rotation.y==b.rotation.y &&
        a.rotation.z==b.rotation.z && a.rotation.w==b.rotation.w;
}
}

int main() {
    using namespace agi;
    using namespace agi::motion;
    // Two roots, nontrivial runtime remapping, and a branch below each root.
    const std::array<JointInput,6> input{{
        {kNoParent,{}},{0,{}},{kNoParent,{}},{1,{}},{2,{}},{3,{}}}};
    const auto skeleton=Skeleton::build(input);
    EXPECT(skeleton.has_value()); if (!skeleton) return 1;
    EXPECT(skeleton->sourceIndices()[1]==2);
    Pose base(*skeleton), overlay(*skeleton), third(*skeleton), out(*skeleton);
    std::array<f32,6> weights{};
    for (usize i=0; i<skeleton->size(); ++i) {
        auto local=overlay.locals()[i];
        local.translation={static_cast<f32>(2+i),0,0};
        local.rotation=math::Quat::fromAxisAngle({0,1,0},math::radians(90));
        EXPECT(overlay.setLocal(i,local));
        local=third.locals()[i];
        local.translation={static_cast<f32>(-2-i),0,0};
        local.rotation=math::Quat::fromAxisAngle({0,1,0},math::radians(-90));
        EXPECT(third.setLocal(i,local));
    }
    JointMaskError maskError=JointMaskError::None;
    const auto empty=JointMask::uniform(*skeleton,0,&maskError);
    const auto full=JointMask::uniform(*skeleton,1,&maskError);
    EXPECT(empty && full && maskError==JointMaskError::None);
    if (!empty || !full) return 1;
    EXPECT(PoseBlender::maskedTwo(*skeleton,base,overlay,*empty,1,out)==BlendError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(out.locals()[i],base.locals()[i]));
    EXPECT(PoseBlender::maskedTwo(*skeleton,base,overlay,*full,1,out)==BlendError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(out.locals()[i],overlay.locals()[i]));
    EXPECT(PoseBlender::maskedTwo(*skeleton,base,overlay,*full,0,out)==BlendError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(out.locals()[i],base.locals()[i]));

    // Joint 0 moves an unmasked descendant in model space; the other root is
    // isolated. Fractional authoring makes an explicit soft boundary.
    weights={1,0,0,0.5f,0,0};
    const auto partial=JointMask::build(*skeleton,weights,&maskError);
    EXPECT(partial && maskError==JointMaskError::None); if (!partial) return 1;
    EXPECT(PoseBlender::maskedTwo(*skeleton,base,overlay,*partial,1,out)==BlendError::None);
    EXPECT(near(out.locals()[0].translation.x,2));
    EXPECT(same(out.locals()[1],base.locals()[1]));
    EXPECT(near(out.locals()[3].translation.x,2.5f));
    EXPECT(out.evaluate(*skeleton));
    EXPECT(near(out.models()[2].m[0][3],2)); // child of first root follows it
    EXPECT(near(out.models()[1].m[0][3],0)); // second root stays isolated

    // Continuous weights in local space; rotation follows two-pose SLERP.
    for (int step=0;step<=20;++step) {
        weights[3]=static_cast<f32>(step)/20.0f;
        const auto soft=JointMask::build(*skeleton,weights);
        EXPECT(soft.has_value()); if (!soft) break;
        EXPECT(PoseBlender::maskedTwo(*skeleton,base,overlay,*soft,1,out)==BlendError::None);
        EXPECT(near(out.locals()[3].translation.x,5*weights[3]));
        const auto expected=math::Quat::slerp(base.locals()[3].rotation,
                                              overlay.locals()[3].rotation,weights[3]);
        EXPECT(near(out.locals()[3].rotation.rotate({1,0,0}).x,
                    expected.rotate({1,0,0}).x));
    }

    // Aliasing either input is defined; zero weights exactly copy fallback.
    EXPECT(PoseBlender::maskedTwo(*skeleton,base,overlay,*partial,1,base)==BlendError::None);
    EXPECT(near(base.locals()[0].translation.x,2));
    EXPECT(PoseBlender::maskedTwo(*skeleton,third,overlay,*empty,1,overlay)==BlendError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(overlay.locals()[i],third.locals()[i]));

    // Multi-layer masks normalize effective weights per joint. No layer at a
    // joint means exact fallback; one active layer is an exact source copy.
    Pose fallback(*skeleton), a(*skeleton), b(*skeleton);
    auto value=a.locals()[0]; value.translation={4,0,0};
    EXPECT(a.setLocal(0,value));
    value=b.locals()[0]; value.translation={-2,0,0};
    EXPECT(b.setLocal(0,value));
    weights={1,0,0,0,0,0};
    const auto rootMask=JointMask::build(*skeleton,weights);
    EXPECT(rootMask.has_value()); if (!rootMask) return 1;
    const std::array<MaskedWeightedPose,2> layers{{{&a,&*rootMask,1},{&b,&*rootMask,3}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,layers,out)==BlendError::None);
    EXPECT(near(out.locals()[0].translation.x,-0.5f));
    for (usize i=1;i<skeleton->size();++i) EXPECT(same(out.locals()[i],fallback.locals()[i]));
    const std::array<MaskedWeightedPose,1> one{{{&a,&*rootMask,2}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,one,out)==BlendError::None);
    EXPECT(same(out.locals()[0],a.locals()[0]));
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,{},out)==BlendError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(out.locals()[i],fallback.locals()[i]));
    Pose aliased(*skeleton);
    const std::array<MaskedWeightedPose,1> aliasLayer{{{&aliased,&*rootMask,1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,aliasLayer,aliased)==BlendError::None);
    EXPECT(same(aliased.locals()[0],fallback.locals()[0]));

    // The masked multi-pose rotation keeps Markley semantics: q/-q is
    // invariant and a genuinely ambiguous leading eigenspace is rejected.
    Pose half(*skeleton), antipodal(*skeleton);
    value=half.locals()[0]; value.rotation={1,0,0,0};
    EXPECT(half.setLocal(0,value));
    value=antipodal.locals()[0]; value.rotation={-1,0,0,0};
    EXPECT(antipodal.setLocal(0,value));
    const std::array<MaskedWeightedPose,2> equalTurns{{
        {&half,&*rootMask,1},{&antipodal,&*rootMask,1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,equalTurns,out)==BlendError::None);
    EXPECT(near(std::fabs(out.locals()[0].rotation.x),1));
    const std::array<MaskedWeightedPose,2> reversedTurns{{
        {&antipodal,&*rootMask,1},{&half,&*rootMask,1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,reversedTurns,out)==BlendError::None);
    EXPECT(near(std::fabs(out.locals()[0].rotation.x),1));
    const std::array<MaskedWeightedPose,2> tie{{
        {&fallback,&*rootMask,1},{&half,&*rootMask,1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,tie,out)==BlendError::DegenerateRotation);
    EXPECT(out.models().empty() && !out.evaluate(*skeleton));

    // Invalid size/weights/rig, including an equal-looking independent rig.
    EXPECT(!JointMask::build(*skeleton,std::array<f32,1>{0},&maskError));
    EXPECT(maskError==JointMaskError::WrongSize);
    weights[0]=std::numeric_limits<f32>::quiet_NaN();
    EXPECT(!JointMask::build(*skeleton,weights,&maskError));
    EXPECT(maskError==JointMaskError::InvalidWeight);
    EXPECT(!JointMask::uniform(*skeleton,1.01f,&maskError));
    const auto other=Skeleton::build(input);
    EXPECT(other.has_value()); if (!other) return 1;
    const auto foreign=JointMask::uniform(*other,1);
    Pose alien(*other);
    EXPECT(foreign.has_value()); if (!foreign) return 1;
    EXPECT(PoseBlender::maskedTwo(*skeleton,fallback,a,*foreign,1,out)==BlendError::IncompatibleRig);
    EXPECT(PoseBlender::maskedTwo(*skeleton,fallback,alien,*full,1,out)==BlendError::IncompatibleRig);
    EXPECT(PoseBlender::maskedTwo(*skeleton,fallback,a,*full,-0.1f,out)==BlendError::InvalidWeight);
    EXPECT(PoseBlender::maskedTwo(*skeleton,fallback,a,*full,
        std::numeric_limits<f32>::infinity(),out)==BlendError::InvalidWeight);
    EXPECT(out.models().empty() && !out.evaluate(*skeleton));
    const std::array<MaskedWeightedPose,1> badLayer{{{&a,&*full,-1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,badLayer,out)==BlendError::InvalidWeight);
    const std::array<MaskedWeightedPose,1> badRig{{{&a,&*foreign,1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,badRig,out)==BlendError::IncompatibleRig);
    const std::array<MaskedWeightedPose,1> nullLayer{{{nullptr,&*full,1}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,nullLayer,out)==BlendError::InvalidInput);
    const std::array<MaskedWeightedPose,1> nonfiniteLayer{{
        {&a,&*full,std::numeric_limits<f32>::quiet_NaN()}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,nonfiniteLayer,out)==BlendError::InvalidWeight);

    Pose negative(*skeleton);
    value=negative.locals()[3]; value.scale={-1,1,1};
    EXPECT(negative.setLocal(3,value));
    weights={0,0,0,0.5f,0,0};
    const auto singularMask=JointMask::build(*skeleton,weights);
    EXPECT(singularMask.has_value()); if (!singularMask) return 1;
    EXPECT(PoseBlender::maskedTwo(*skeleton,fallback,negative,*singularMask,1,out)==
           BlendError::DegenerateScale);
    EXPECT(out.models().empty() && !out.evaluate(*skeleton));

    const unsigned before=allocations.load();
    for (int i=0;i<100;++i) {
        EXPECT(PoseBlender::maskedTwo(*skeleton,fallback,a,*partial,0.5f,out)==BlendError::None);
        EXPECT(out.evaluate(*skeleton));
        EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,layers,out)==BlendError::None);
        EXPECT(out.evaluate(*skeleton));
    }
    EXPECT(before==allocations.load());
    return failures ? 1 : 0;
}
