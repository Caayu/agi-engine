// M4A.4: analytic additive TRS, order, masks, transactional publication, allocation.
#include "agi/motion/AdditiveAnimation.hpp"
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
void operator delete(void* p,std::size_t) noexcept { std::free(p); }
void operator delete[](void* p,std::size_t) noexcept { std::free(p); }

namespace {
int failures=0;
void check(bool ok,const char* expr,int line) {
    if (!ok) { std::cerr << "[FAIL] " << line << ' ' << expr << '\n'; ++failures; }
}
#define EXPECT(x) check((x),#x,__LINE__)
bool near(double a,double b,double tolerance=2e-4) { return std::fabs(a-b)<=tolerance; }
bool same(const agi::motion::LocalTransform& a,const agi::motion::LocalTransform& b) {
    return a.translation.x==b.translation.x && a.translation.y==b.translation.y &&
        a.translation.z==b.translation.z && a.scale.x==b.scale.x &&
        a.scale.y==b.scale.y && a.scale.z==b.scale.z &&
        a.rotation.x==b.rotation.x && a.rotation.y==b.rotation.y &&
        a.rotation.z==b.rotation.z && a.rotation.w==b.rotation.w;
}
double angle(agi::math::Quat a,agi::math::Quat b) {
    const double x[4]{a.x,a.y,a.z,a.w},y[4]{b.x,b.y,b.z,b.w};
    double dot=0,exterior=0;
    for (int i=0;i<4;++i) dot+=x[i]*y[i];
    for (int i=0;i<4;++i) for (int j=i+1;j<4;++j) {
        const double minor=x[i]*y[j]-x[j]*y[i]; exterior+=minor*minor;
    }
    return 2*std::atan2(std::sqrt(exterior),std::fabs(dot));
}
}

int main() {
    using namespace agi;
    using namespace agi::motion;
    const std::array<JointInput,4> joints{{{kNoParent,{}},{0,{}},{kNoParent,{}},{1,{}}}};
    const auto skeleton=Skeleton::build(joints);
    EXPECT(skeleton.has_value()); if (!skeleton) return 1;
    EXPECT(skeleton->sourceIndices()[1]==2); // runtime order differs from input
    Pose reference(*skeleton),source(*skeleton),out(*skeleton),base(*skeleton);
    auto local=reference.locals()[0];
    local.translation={1,2,3}; local.scale={2,3,4};
    local.rotation=math::Quat::fromAxisAngle({0,1,0},math::radians(35));
    EXPECT(reference.setLocal(0,local));
    local=source.locals()[0];
    local.translation={4,1,5}; local.scale={4,6,8};
    local.rotation=math::Quat::fromAxisAngle({1,0,0},math::radians(65));
    EXPECT(source.setLocal(0,local));
    local=source.locals()[2]; local.translation={0,2,0};
    EXPECT(source.setLocal(2,local));
    const auto delta=AdditiveDelta::build(*skeleton,reference,source);
    EXPECT(delta.has_value()); if (!delta) return 1;
    EXPECT(sizeof(AdditiveJoint)==40 && delta->size()==skeleton->size());
    EXPECT(near(delta->joints()[0].translation.x,3));
    EXPECT(near(delta->joints()[0].scaleRatio.y,2));
    const auto identityDelta=AdditiveDelta::build(*skeleton,reference,reference);
    EXPECT(identityDelta.has_value()); if (!identityDelta) return 1;
    EXPECT(AdditiveBlender::apply(*skeleton,reference,*identityDelta,0.7f,out)==
           AdditiveError::None);
    EXPECT(near(out.locals()[0].translation.x,reference.locals()[0].translation.x));
    EXPECT(near(out.locals()[0].scale.y,reference.locals()[0].scale.y));
    EXPECT(angle(out.locals()[0].rotation,reference.locals()[0].rotation)<1e-4);

    EXPECT(AdditiveBlender::apply(*skeleton,base,*delta,0,out)==AdditiveError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(out.locals()[i],base.locals()[i]));
    EXPECT(AdditiveBlender::apply(*skeleton,reference,*delta,1,out)==AdditiveError::None);
    for (usize i=0;i<skeleton->size();++i) {
        EXPECT(near(out.locals()[i].translation.x,source.locals()[i].translation.x));
        EXPECT(near(out.locals()[i].translation.y,source.locals()[i].translation.y));
        EXPECT(near(out.locals()[i].scale.x,source.locals()[i].scale.x));
        EXPECT(angle(out.locals()[i].rotation,source.locals()[i].rotation)<1e-4);
    }
    EXPECT(out.evaluate(*skeleton));
    EXPECT(near(out.models()[2].m[1][3],1+12*std::cos(math::radians(65))));
    EXPECT(near(out.models()[1].m[0][3],0)); // other root unaffected

    // Left delta order: D = Qsource * inverse(Qref), Qout = D * Qbase.
    const math::Quat rotatedBase=math::Quat::fromAxisAngle({0,0,1},math::radians(40));
    local=base.locals()[0]; local.rotation=rotatedBase;
    EXPECT(base.setLocal(0,local));
    EXPECT(AdditiveBlender::apply(*skeleton,base,*delta,1,out)==AdditiveError::None);
    const math::Quat expected=delta->joints()[0].rotation*rotatedBase;
    const math::Quat wrong=rotatedBase*delta->joints()[0].rotation;
    EXPECT(angle(out.locals()[0].rotation,expected)<1e-4);
    EXPECT(angle(out.locals()[0].rotation,wrong)>0.1);

    // Sign changes in either input representation produce the same delta.
    Pose negativeRepresentation(*skeleton);
    for (usize i=0;i<skeleton->size();++i) {
        local=source.locals()[i];
        local.rotation={-local.rotation.x,-local.rotation.y,
                        -local.rotation.z,-local.rotation.w};
        EXPECT(negativeRepresentation.setLocal(i,local));
    }
    const auto negated=AdditiveDelta::build(*skeleton,reference,negativeRepresentation);
    EXPECT(negated.has_value()); if (!negated) return 1;
    for (int step=0;step<=20;++step) {
        const f32 weight=static_cast<f32>(step)/20;
        EXPECT(AdditiveBlender::apply(*skeleton,reference,*delta,weight,out)==AdditiveError::None);
        const auto beforeRotation=out.locals()[0].rotation;
        EXPECT(AdditiveBlender::apply(*skeleton,reference,*negated,weight,out)==AdditiveError::None);
        EXPECT(angle(out.locals()[0].rotation,beforeRotation)<1e-4);
        if (step>0) {
            const auto previous=math::Quat::slerp(math::Quat::identity(),
                delta->joints()[0].rotation,static_cast<f32>(step-1)/20)*
                reference.locals()[0].rotation;
            EXPECT(angle(out.locals()[0].rotation,previous)<0.2);
        }
    }

    const auto empty=JointMask::uniform(*skeleton,0);
    const auto full=JointMask::uniform(*skeleton,1);
    const std::array<f32,4> fractions{{0.5f,0,1,0}};
    const auto soft=JointMask::build(*skeleton,fractions);
    EXPECT(empty && full && soft); if (!empty || !full || !soft) return 1;
    EXPECT(AdditiveBlender::apply(*skeleton,reference,*delta,1,out,&*empty)==AdditiveError::None);
    for (usize i=0;i<skeleton->size();++i) EXPECT(same(out.locals()[i],reference.locals()[i]));
    EXPECT(AdditiveBlender::apply(*skeleton,reference,*delta,1,out,&*full)==AdditiveError::None);
    EXPECT(near(out.locals()[0].translation.x,4));
    EXPECT(AdditiveBlender::apply(*skeleton,reference,*delta,1,out,&*soft)==AdditiveError::None);
    EXPECT(near(out.locals()[0].translation.x,2.5));
    EXPECT(near(out.locals()[0].scale.x,2*std::sqrt(2.0)));
    EXPECT(same(out.locals()[1],reference.locals()[1]));
    EXPECT(near(out.locals()[2].translation.y,source.locals()[2].translation.y));

    // Two noncommuting additive rotations must respect layer order.
    Pose identity(*skeleton),xTurn(*skeleton),yTurn(*skeleton);
    local=xTurn.locals()[0]; local.rotation=math::Quat::fromAxisAngle({1,0,0},1);
    EXPECT(xTurn.setLocal(0,local));
    local=yTurn.locals()[0]; local.rotation=math::Quat::fromAxisAngle({0,1,0},1);
    EXPECT(yTurn.setLocal(0,local));
    const auto dx=AdditiveDelta::build(*skeleton,identity,xTurn);
    const auto dy=AdditiveDelta::build(*skeleton,identity,yTurn);
    EXPECT(dx && dy); if (!dx || !dy) return 1;
    Pose visual(*skeleton),candidate(*skeleton);
    EXPECT(visual.evaluate(*skeleton));
    const std::array<AdditiveLayer,2> xy{{{&*dx,1,nullptr},{&*dy,1,nullptr}}};
    const std::array<AdditiveLayer,2> yx{{{&*dy,1,nullptr},{&*dx,1,nullptr}}};
    EXPECT(AdditiveBlender::publishLayers(*skeleton,xy,candidate,visual)==AdditiveError::None);
    EXPECT(angle(visual.locals()[0].rotation,
        dy->joints()[0].rotation*dx->joints()[0].rotation)<1e-4);
    const auto xyResult=visual.locals()[0].rotation;
    EXPECT(visual.resetToBind(*skeleton) && visual.evaluate(*skeleton));
    EXPECT(AdditiveBlender::publishLayers(*skeleton,yx,candidate,visual)==AdditiveError::None);
    EXPECT(angle(visual.locals()[0].rotation,xyResult)>0.1);

    // Negative scales with identical signs have positive ratios and no zero
    // crossing. Opposite signs, singular endpoints and nonfinite input fail.
    Pose negativeRef(*skeleton),negativeSource(*skeleton);
    local=negativeRef.locals()[0]; local.scale={-2,1,1};
    EXPECT(negativeRef.setLocal(0,local));
    local=negativeSource.locals()[0]; local.scale={-4,1,1};
    EXPECT(negativeSource.setLocal(0,local));
    const auto negativeDelta=AdditiveDelta::build(*skeleton,negativeRef,negativeSource);
    EXPECT(negativeDelta.has_value()); if (!negativeDelta) return 1;
    EXPECT(AdditiveBlender::apply(*skeleton,negativeRef,*negativeDelta,0.5f,out)==AdditiveError::None);
    EXPECT(near(out.locals()[0].scale.x,-2*std::sqrt(2.0)));
    local.scale={2,1,1}; EXPECT(negativeSource.setLocal(0,local));
    AdditiveError buildError=AdditiveError::None;
    EXPECT(!AdditiveDelta::build(*skeleton,negativeRef,negativeSource,&buildError));
    EXPECT(buildError==AdditiveError::InvalidScalePath);
    local.scale={0,1,1}; EXPECT(negativeSource.setLocal(0,local));
    EXPECT(!AdditiveDelta::build(*skeleton,negativeRef,negativeSource,&buildError));
    EXPECT(buildError==AdditiveError::InvalidInput);
    local.translation.x=0; local.scale={-4,1,1};
    local.rotation={0,0,0,0}; EXPECT(negativeSource.setLocal(0,local));
    EXPECT(!AdditiveDelta::build(*skeleton,negativeRef,negativeSource,&buildError));
    EXPECT(buildError==AdditiveError::InvalidInput);
    local.rotation=math::Quat::identity();
    local.scale={std::numeric_limits<f32>::infinity(),1,1};
    EXPECT(negativeSource.setLocal(0,local));
    EXPECT(!AdditiveDelta::build(*skeleton,negativeRef,negativeSource,&buildError));
    EXPECT(buildError==AdditiveError::InvalidInput);

    Pose extremeRef(*skeleton),extremeSource(*skeleton);
    local=extremeRef.locals()[0]; local.scale={1e-20f,1e20f,1};
    EXPECT(extremeRef.setLocal(0,local));
    local=extremeSource.locals()[0]; local.scale={1e20f,1,1};
    EXPECT(extremeSource.setLocal(0,local));
    EXPECT(!AdditiveDelta::build(*skeleton,extremeRef,extremeSource,&buildError));
    EXPECT(buildError==AdditiveError::InvalidDelta);
    local.scale={-4,1,1}; local.translation.x=std::numeric_limits<f32>::infinity();
    EXPECT(negativeSource.setLocal(0,local));
    EXPECT(!AdditiveDelta::build(*skeleton,negativeRef,negativeSource,&buildError));
    EXPECT(buildError==AdditiveError::InvalidInput);

    // An otherwise valid base may have an invalid full scale endpoint.
    Pose small(*skeleton),smallSource(*skeleton),smallBase(*skeleton);
    local=smallSource.locals()[0]; local.scale={0.0001f,1,1};
    EXPECT(smallSource.setLocal(0,local));
    const auto shrink=AdditiveDelta::build(*skeleton,small,smallSource);
    EXPECT(shrink.has_value()); if (!shrink) return 1;
    local=smallBase.locals()[0]; local.scale={0.0001f,1,1};
    EXPECT(smallBase.setLocal(0,local));
    EXPECT(AdditiveBlender::apply(*skeleton,smallBase,*shrink,0.1f,out)==
           AdditiveError::InvalidScalePath);
    EXPECT(out.models().empty() && !out.evaluate(*skeleton));

    // Low-level alias works, but an error invalidates the aliased source.
    Pose aliased(*skeleton);
    EXPECT(AdditiveBlender::apply(*skeleton,aliased,*dx,1,aliased)==AdditiveError::None);
    EXPECT(angle(aliased.locals()[0].rotation,xTurn.locals()[0].rotation)<1e-4);
    EXPECT(AdditiveBlender::apply(*skeleton,aliased,*shrink,0.1f,aliased)==AdditiveError::None);
    EXPECT(aliased.evaluate(*skeleton));
    EXPECT(AdditiveBlender::apply(*skeleton,aliased,*dx,-1,aliased)==AdditiveError::InvalidWeight);
    EXPECT(!aliased.evaluate(*skeleton));
    Pose lateSource(*skeleton),lateBase(*skeleton);
    local=lateSource.locals()[3]; local.scale={0.0001f,1,1};
    EXPECT(lateSource.setLocal(3,local));
    const auto lateDelta=AdditiveDelta::build(*skeleton,identity,lateSource);
    EXPECT(lateDelta.has_value()); if (!lateDelta) return 1;
    local=lateBase.locals()[3]; local.scale={0.0001f,1,1};
    EXPECT(lateBase.setLocal(3,local));
    EXPECT(AdditiveBlender::apply(*skeleton,lateBase,*lateDelta,0.1f,lateBase)==
           AdditiveError::InvalidScalePath);
    EXPECT(!lateBase.evaluate(*skeleton)); // earlier joints may have been written
    EXPECT(lateBase.resetToBind(*skeleton) && lateBase.evaluate(*skeleton));

    const auto other=Skeleton::build(joints);
    EXPECT(other.has_value()); if (!other) return 1;
    Pose foreign(*other);
    const auto foreignMask=JointMask::uniform(*other,1);
    EXPECT(foreignMask.has_value()); if (!foreignMask) return 1;
    EXPECT(AdditiveBlender::apply(*skeleton,foreign,*dx,1,out)==AdditiveError::IncompatibleRig);
    EXPECT(AdditiveBlender::apply(*skeleton,identity,*dx,1,out,&*foreignMask)==
           AdditiveError::IncompatibleRig);
    EXPECT(AdditiveBlender::apply(*skeleton,identity,*dx,
        std::numeric_limits<f32>::quiet_NaN(),out)==AdditiveError::InvalidWeight);

    // Transactional publication retains the last valid visual on error and
    // accepts a new valid command without rebuilding its buffers.
    EXPECT(visual.resetToBind(*skeleton) && visual.evaluate(*skeleton));
    const auto retained=visual.locals()[0];
    EXPECT(AdditiveBlender::publish(*skeleton,smallBase,*shrink,0.1f,candidate,visual)==
           AdditiveError::InvalidScalePath);
    EXPECT(visual.modelsValid() && same(visual.locals()[0],retained));
    Pose overflowing(*skeleton);
    local=overflowing.locals()[0]; local.translation={2e38f,0,0};
    EXPECT(overflowing.setLocal(0,local));
    local=overflowing.locals()[2]; local.translation={2e38f,0,0};
    EXPECT(overflowing.setLocal(2,local));
    EXPECT(AdditiveBlender::publish(*skeleton,overflowing,*identityDelta,0,
                                    candidate,visual)==AdditiveError::InvalidResult);
    EXPECT(visual.modelsValid() && same(visual.locals()[0],retained));
    EXPECT(AdditiveBlender::publish(*skeleton,identity,*dx,1,visual,visual)==
           AdditiveError::InvalidVisual);
    EXPECT(visual.modelsValid() && same(visual.locals()[0],retained));
    const std::array<AdditiveLayer,2> badLayers{{{&*dx,1,nullptr},{nullptr,1,nullptr}}};
    EXPECT(AdditiveBlender::publishLayers(*skeleton,badLayers,candidate,visual)==
           AdditiveError::InvalidInput);
    EXPECT(visual.modelsValid() && same(visual.locals()[0],retained));
    EXPECT(AdditiveBlender::publish(*skeleton,identity,*dx,1,candidate,visual)==AdditiveError::None);
    EXPECT(visual.modelsValid() && angle(visual.locals()[0].rotation,xTurn.locals()[0].rotation)<1e-4);

    // maskedWeighted is a normalized composition: the last nonzero layer
    // remains fully active until exactly zero, then fallback is copied.
    Pose fallback(*skeleton),offset(*skeleton),normalizedOut(*skeleton);
    local=offset.locals()[0]; local.translation={5,0,0}; EXPECT(offset.setLocal(0,local));
    const std::array<MaskedWeightedPose,1> tiny{{{&offset,&*full,0.000001f}}};
    const std::array<MaskedWeightedPose,1> zero{{{&offset,&*full,0}}};
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,tiny,normalizedOut)==BlendError::None);
    EXPECT(near(normalizedOut.locals()[0].translation.x,5));
    EXPECT(PoseBlender::maskedWeighted(*skeleton,fallback,zero,normalizedOut)==BlendError::None);
    EXPECT(same(normalizedOut.locals()[0],fallback.locals()[0]));

    const unsigned before=allocations.load();
    for (int i=0;i<100;++i) {
        EXPECT(AdditiveBlender::apply(*skeleton,reference,*delta,0.4f,out,&*soft)==AdditiveError::None);
        EXPECT(out.evaluate(*skeleton));
        EXPECT(AdditiveBlender::publish(*skeleton,identity,*dx,0.3f,candidate,visual)==
               AdditiveError::None);
    }
    EXPECT(before==allocations.load());
    return failures ? 1 : 0;
}
