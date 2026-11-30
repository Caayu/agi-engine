#include "agi/motion/AdaptiveQuantizedClip.hpp"
#include "agi/math/Math.hpp"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <utility>

std::atomic<unsigned> allocations{0};
void* operator new(std::size_t n) { if (void* p=std::malloc(n)) { ++allocations; return p; } throw std::bad_alloc(); }
void* operator new[](std::size_t n) { if (void* p=std::malloc(n)) { ++allocations; return p; } throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }
void operator delete[](void* p,std::size_t) noexcept { std::free(p); }
struct CachedView {
    const agi::motion::AdaptiveQuantizedClip& clip;
    agi::motion::AdaptiveQuantizedClip::SamplingContext& context;
    [[nodiscard]] agi::u64 skeletonId() const noexcept { return clip.skeletonId(); }
    [[nodiscard]] agi::motion::SampleError sample(const agi::motion::Skeleton& rig,
        agi::motion::Pose& pose,agi::f32 time,agi::motion::TimeMode mode) const noexcept {
        return clip.sample(rig,pose,time,mode,context);
    }
};
bool equivalentPose(const agi::motion::Pose& a,const agi::motion::Pose& b) {
    if (a.locals().size()!=b.locals().size() || !a.modelsValid() || !b.modelsValid()) return false;
    for (agi::usize joint=0;joint<a.locals().size();++joint) {
        const auto& x=a.locals()[joint]; const auto& y=b.locals()[joint];
        const agi::f32 componentsA[]{x.translation.x,x.translation.y,x.translation.z,
            x.rotation.x,x.rotation.y,x.rotation.z,x.rotation.w,x.scale.x,x.scale.y,x.scale.z};
        const agi::f32 componentsB[]{y.translation.x,y.translation.y,y.translation.z,
            y.rotation.x,y.rotation.y,y.rotation.z,y.rotation.w,y.scale.x,y.scale.y,y.scale.z};
        for (agi::usize i=0;i<10;++i)
            if (std::fabs(componentsA[i]-componentsB[i])>2e-5f) return false;
        for (agi::usize row=0;row<3;++row) for (agi::usize col=0;col<4;++col)
            if (std::fabs(a.models()[joint].m[row][col]-b.models()[joint].m[row][col])>1e-4f)
                return false;
    }
    return true;
}
int main() {
    using namespace agi; using namespace agi::motion;
    for (usize count:{usize{77},usize{128}}) {
        std::vector<JointInput> joints(count);
        for (usize i=0;i<count;++i) joints[i].parent=i?static_cast<u32>((i-1)/2):kNoParent;
        const auto skeleton=Skeleton::build(joints); if (!skeleton) return 1;
        std::vector<std::vector<Vec3Key>> translations(count),scales(count);
        std::vector<std::vector<QuatKey>> rotations(count);
        std::vector<JointTrackInput> tracks;
        for (usize joint=0;joint<count;++joint) {
            JointTrackInput track; track.joint=static_cast<u32>(joint);
            if (joint%5) {
                for (int key=0;key<30;++key) {
                    const f32 t=static_cast<f32>(key)/29;
                    translations[joint].push_back({t,{0.01f*key,0.001f*key,0}});
                    scales[joint].push_back({t,{joint%7==0?-1.0f-0.001f*key:1.0f+0.001f*key,1,1}});
                    rotations[joint].push_back({t,math::Quat::fromAxisAngle({0,1,0},
                        (joint%11==0?math::radians(179.9f):0.01f)+0.0001f*key)});
                }
                track.translation=translations[joint]; track.scale=scales[joint]; track.rotation=rotations[joint];
            } else if (joint%2==0) {
                translations[joint].push_back({0.4f,{0.2f,0,0}});
                track.translation=translations[joint];
            }
            tracks.push_back(track);
        }
        const auto original=AnimationClip::build(*skeleton,1,tracks); if (!original) return 1;
        QuantizedError error=QuantizedError::None;
        auto quant=AdaptiveQuantizedClip::build(*skeleton,*original,{},&error);
        if (!quant || quant->fallbackUsed()) {
            std::cerr << "quantized build failed or fell back " << static_cast<int>(error) << '\n'; return 1;
        }
        Pose a(*skeleton),b(*skeleton),candidate(*skeleton),visual(*skeleton);
        if (!visual.evaluate(*skeleton)) return 1;
        AdaptiveQuantizedClip::SamplingContext context,otherContext;
        if (!context.prepare(*quant) || !otherContext.prepare(*quant)) return 1;
        Pose cached(*skeleton),independent(*skeleton),legacy(*skeleton);
        if (!cached.evaluate(*skeleton)) return 1;
        auto movedContext=std::move(context);
        const unsigned beforeMovedSample=allocations.load();
        if (quant->sample(*skeleton,cached,0.2f,TimeMode::Clamp,context)!=
                SampleError::IncompatibleRig ||
            cached.modelsValid() ||
            beforeMovedSample!=allocations.load() ||
            quant->sample(*skeleton,cached,0.2f,TimeMode::Clamp,movedContext)!=
                SampleError::None) return 1;
        if (!context.prepare(*quant) ||
            quant->sample(*skeleton,cached,0.2f,TimeMode::Clamp,context)!=SampleError::None)
            return 1;
        context=std::move(movedContext);
        for (TimeMode mode:{TimeMode::Clamp,TimeMode::Loop})
            for (f32 t:{-0.3f,std::nextafter(0.0f,-1.0f),0.0f,0.011f,
                        1.0f/29,0.5f,0.9f,std::nextafter(1.0f,0.0f),1.0f,
                        1.7f,0.8f,0.4f,0.2f,0.98f,-3.4f,3.8f}) {
                if (original->sample(*skeleton,a,t,mode)!=SampleError::None ||
                    quant->sample(*skeleton,b,t,mode)!=SampleError::None ||
                    quant->sample(*skeleton,cached,t,mode,context)!=SampleError::None ||
                    quant->sample(*skeleton,independent,t+0.125f,mode,otherContext)!=SampleError::None ||
                    quant->sampleReference(*skeleton,legacy,t,mode)!=SampleError::None ||
                    !b.evaluate(*skeleton) || !cached.evaluate(*skeleton) ||
                    !legacy.evaluate(*skeleton) ||
                    !equivalentPose(b,cached) || !equivalentPose(b,legacy)) return 1;
            }
        const auto report=AnimationErrorOracle::measure(*skeleton,*original,*quant,TimeMode::Clamp);
        const auto cachedReport=AnimationErrorOracle::measure(*skeleton,*original,
            CachedView{*quant,context},TimeMode::Loop);
        if (!report || !cachedReport || report->rotationDegrees.maximum>0.1 ||
            report->modelDisplacement.maximum>0.005 ||
            cachedReport->rotationDegrees.maximum>0.1 ||
            cachedReport->modelDisplacement.maximum>0.005) return 1;
        // A context must rebind without allocation when an asset with the same rig replaces it.
        translations[1][0].value.x+=0.02f;
        const auto replacementSource=AnimationClip::build(*skeleton,1,tracks);
        if (!replacementSource) return 1;
        const auto replacement=AdaptiveQuantizedClip::build(*skeleton,*replacementSource);
        if (!replacement || replacement->fallbackUsed() ||
            replacement->sample(*skeleton,b,0.23f,TimeMode::Loop)!=SampleError::None ||
            replacement->sample(*skeleton,cached,0.23f,TimeMode::Loop,context)!=SampleError::None ||
            std::fabs(b.locals()[1].translation.x-cached.locals()[1].translation.x)>1e-6f ||
            quant->sample(*skeleton,b,0.77f,TimeMode::Loop)!=SampleError::None ||
            quant->sample(*skeleton,cached,0.77f,TimeMode::Loop,context)!=SampleError::None ||
            std::fabs(b.locals()[1].translation.x-cached.locals()[1].translation.x)>1e-6f)
            return 1;
        QuantizationBudget strict; strict.translation=0; strict.rotationDegrees=0;
        strict.scaleRelative=0; strict.model=0; strict.probe=0; strict.criticalModel=0; strict.criticalProbe=0;
        const auto fallback=AdaptiveQuantizedClip::build(*skeleton,*original,strict,&error);
        if (!fallback || !fallback->fallbackUsed() || error!=QuantizedError::FallbackReference ||
            fallback->fallbackChannels()!=fallback->animatedChannels() ||
            fallback->fallbackCause()!=QuantizedFallbackCause::ErrorBudget) return 1;
        // Fallback delegates to the reference codec and never indexes context buffers.
        AdaptiveQuantizedClip::SamplingContext emptyContext;
        if (fallback->sample(*skeleton,cached,0.25f,TimeMode::Clamp,emptyContext)!=
                SampleError::None || !cached.evaluate(*skeleton) ||
            fallback->sample(*skeleton,cached,0.25f,TimeMode::Clamp,movedContext)!=
                SampleError::None || !cached.evaluate(*skeleton) ||
            fallback->sample(*skeleton,b,0.25f,TimeMode::Clamp)!=SampleError::None ||
            !b.evaluate(*skeleton) || !equivalentPose(b,cached)) return 1;
        const std::array<u32,1> criticalJoint{{1}};
        QuantizationBudget critical; critical.criticalJoints=criticalJoint;
        critical.criticalModel=0;
        const auto criticalFallback=AdaptiveQuantizedClip::build(*skeleton,*original,critical);
        if (!criticalFallback || !criticalFallback->fallbackUsed()) return 1;
        const std::array<f32,1> invalidExtra{{std::numeric_limits<f32>::quiet_NaN()}};
        QuantizationBudget invalidBudget; invalidBudget.extraTimes=invalidExtra;
        if (AdaptiveQuantizedClip::build(*skeleton,*original,invalidBudget,&error) ||
            error!=QuantizedError::InvalidValue) return 1;
        if (quant->publish(*skeleton,candidate,visual,std::numeric_limits<f32>::quiet_NaN(),
                           TimeMode::Clamp)!=SampleError::InvalidTime || !visual.modelsValid()) return 1;
        if (quant->publish(*skeleton,candidate,visual,0.5f,TimeMode::Clamp)!=SampleError::None) return 1;
        if (!quant->fallbackUsed()) {
            auto raw=std::vector<std::byte>(quant->bytes().begin(),quant->bytes().end());
            const auto restored=AdaptiveQuantizedClip::read(*skeleton,raw,&error);
            if (!restored || error!=QuantizedError::None ||
                restored->animatedChannels()!=quant->animatedChannels() ||
                restored->sample(*skeleton,b,0.5f,TimeMode::Clamp)!=SampleError::None) return 1;
            if (AdaptiveQuantizedClip::read(*skeleton,std::span<const std::byte>(raw).first(4),&error) ||
                error!=QuantizedError::Truncated) return 1;
            raw[0]=std::byte{0};
            if (AdaptiveQuantizedClip::read(*skeleton,raw,&error)) return 1;
            raw.assign(quant->bytes().begin(),quant->bytes().end());
            AdaptiveQuantizedClip::Channels channels;
            std::memcpy(&channels,raw.data()+sizeof(AdaptiveQuantizedClip::Header)+
                sizeof(channels),sizeof(channels)); // animated joint 1
            const usize rotationCode=quant->metadataBytes()+channels.rotation.offset+4;
            raw[rotationCode]=std::byte{7};
            if (AdaptiveQuantizedClip::read(*skeleton,raw,&error) ||
                error!=QuantizedError::InvalidPacket) return 1;
            raw.assign(quant->bytes().begin(),quant->bytes().end());
            const f32 invalidTime=std::numeric_limits<f32>::quiet_NaN();
            std::memcpy(raw.data()+quant->metadataBytes()+channels.translation.offset+24,
                        &invalidTime,sizeof(invalidTime));
            if (AdaptiveQuantizedClip::read(*skeleton,raw,&error) ||
                error!=QuantizedError::InvalidPacket) return 1;
            raw.assign(quant->bytes().begin(),quant->bytes().end());
            math::Vec3 invalidMinimum{-1,1,1};
            std::memcpy(raw.data()+quant->metadataBytes()+channels.scale.offset,
                        &invalidMinimum,sizeof(invalidMinimum));
            if (AdaptiveQuantizedClip::read(*skeleton,raw,&error) ||
                error!=QuantizedError::InvalidValue) return 1;
        }
        const unsigned before=allocations.load();
        for (int i=0;i<100;++i) {
            const auto& chosen=i%2?*quant:*replacement;
            if (chosen.sample(*skeleton,b,static_cast<f32>((i*37)%101)/100,TimeMode::Loop)!=SampleError::None ||
                chosen.sample(*skeleton,cached,static_cast<f32>((i*37)%101)/100,
                              TimeMode::Loop,context)!=SampleError::None ||
                !b.evaluate(*skeleton) || !cached.evaluate(*skeleton)) return 1;
        }
        if (before!=allocations.load()) return 1;
        if (!quant->fallbackUsed()) {
            auto owner=std::move(*quant);
            if (quant->sample(*skeleton,b,0.3f,TimeMode::Clamp)==SampleError::None ||
                owner.sample(*skeleton,b,0.3f,TimeMode::Clamp)!=SampleError::None ||
                owner.sample(*skeleton,cached,0.3f,TimeMode::Clamp,context)!=SampleError::None)
                return 1;
        }
        std::cout << count << " quantized bytes=" << replacement->encodedBytes() <<
            " context=" << context.allocatedBytes() << '\n';
    }
    const auto one=Skeleton::build(std::array<JointInput,1>{{{kNoParent,{}}}});
    if (!one) return 1;
    const std::array<QuatKey,3> qkeys{{
        {0.0f,math::Quat::fromAxisAngle({1,0,0},math::radians(179.9f))},
        {0.1f,math::Quat::fromAxisAngle({0,1,0},math::radians(179.9f))},
        {1.0f,math::Quat::fromAxisAngle({1,0,0},math::radians(-179.9f))}}};
    auto opposite=qkeys;
    for (auto& key:opposite)
        key.value={-key.value.x,-key.value.y,-key.value.z,-key.value.w};
    const std::array<JointTrackInput,1> aTrack{{{0,{},qkeys,{}}}};
    const std::array<JointTrackInput,1> bTrack{{{0,{},opposite,{}}}};
    const auto clipA=AnimationClip::build(*one,1,aTrack);
    const auto clipB=AnimationClip::build(*one,1,bTrack);
    if (!clipA || !clipB) return 1;
    const auto codecA=AdaptiveQuantizedClip::build(*one,*clipA);
    const auto codecB=AdaptiveQuantizedClip::build(*one,*clipB);
    if (!codecA || !codecB || codecA->fallbackUsed() || codecB->fallbackUsed()) return 1;
    Pose qa(*one),qb(*one);
    for (f32 t:{0.0f,0.05f,0.1f,0.55f,1.0f}) {
        if (codecA->sample(*one,qa,t,TimeMode::Clamp)!=SampleError::None ||
            codecB->sample(*one,qb,t,TimeMode::Clamp)!=SampleError::None) return 1;
        const auto x=qa.locals()[0].rotation,y=qb.locals()[0].rotation;
        const f32 dot=std::fabs(x.x*y.x+x.y*y.y+x.z*y.z+x.w*y.w);
        if (dot<0.99999f) return 1;
    }
    const std::array<Vec3Key,2> huge{{{0,{1000000,0,0}},{1,{1000001,0,0}}}};
    const std::array<Vec3Key,2> tinyNegative{{{0,{-1e-7f,1,1}},
                                               {1,{-1.1e-7f,1,1}}}};
    const std::array<JointTrackInput,1> extreme{{{0,huge,{},tinyNegative}}};
    const auto extremeClip=AnimationClip::build(*one,1,extreme);
    if (!extremeClip) return 1;
    const auto extremeQuant=AdaptiveQuantizedClip::build(*one,*extremeClip);
    if (!extremeQuant) return 1;
    Pose extremePose(*one);
    for (f32 t:{0.0f,0.01f,0.5f,0.99f,1.0f})
        if (extremeQuant->sample(*one,extremePose,t,TimeMode::Clamp)!=SampleError::None ||
            !extremePose.evaluate(*one) || extremePose.locals()[0].scale.x>=0) return 1;
    // Relative 180-degree interpolation with a changing omitted component.
    const std::array<QuatKey,2> halfTurn{{
        {0,math::Quat{}},
        {1,math::Quat::fromAxisAngle({1,0,0},math::radians(179.99f))}}};
    const std::array<JointTrackInput,1> halfTurnTrack{{{0,{},halfTurn,{}}}};
    const auto halfTurnSource=AnimationClip::build(*one,1,halfTurnTrack);
    if (!halfTurnSource) return 1;
    const auto halfTurnCodec=AdaptiveQuantizedClip::build(*one,*halfTurnSource);
    if (!halfTurnCodec || halfTurnCodec->fallbackUsed()) {
        std::cerr << "half turn fallback " << (halfTurnCodec?static_cast<int>(halfTurnCodec->fallbackCause()):-1) << '\n';
        return 1;
    }
    AdaptiveQuantizedClip::SamplingContext halfTurnContext;
    if (!halfTurnContext.prepare(*halfTurnCodec)) return 1;
    Pose halfTurnPose(*one),halfTurnCached(*one);
    for (f32 time:{0.0f,0.1f,0.5f,0.9f,1.0f,0.4f,-0.2f,1.2f})
        if (halfTurnCodec->sample(*one,halfTurnPose,time,TimeMode::Loop)!=SampleError::None ||
            halfTurnCodec->sample(*one,halfTurnCached,time,TimeMode::Loop,
                                  halfTurnContext)!=SampleError::None ||
            std::fabs(halfTurnPose.locals()[0].rotation.w-
                      halfTurnCached.locals()[0].rotation.w)>1e-6f) {
            std::cerr << "half turn sample " << time << '\n'; return 1;
        }
    const std::array<math::Vec3,1> hugeProbe{{{3e38f,3e38f,3e38f}}};
    const std::array<f32,1> overflowTime{{0.25f}};
    OracleOptions oracleOptions; oracleOptions.jointLocalProbes=hugeProbe;
    oracleOptions.extraTimes=overflowTime;
    if (AnimationErrorOracle::measure(*one,*halfTurnSource,*halfTurnCodec,
                                     TimeMode::Clamp,oracleOptions)) {
        std::cerr << "oracle accepted overflow" << '\n'; return 1;
    }
    // A one-joint context cannot silently grow or serve another rig.
    const std::array<JointInput,2> twoRoots{{{kNoParent,{}},{kNoParent,{}}}};
    const auto two=Skeleton::build(twoRoots);
    if (!two) return 1;
    const auto twoSource=AnimationClip::build(*two,1,{});
    if (!twoSource) return 1;
    const auto twoCodec=AdaptiveQuantizedClip::build(*two,*twoSource);
    if (!twoCodec) return 1;
    Pose twoPose(*two);
    if (halfTurnCodec->sample(*two,twoPose,0.5f,TimeMode::Clamp,halfTurnContext)!=
            SampleError::IncompatibleRig ||
        twoCodec->sample(*two,twoPose,0.5f,TimeMode::Clamp,halfTurnContext)!=
            SampleError::IncompatibleRig ||
        !halfTurnContext.prepare(*twoCodec) ||
        twoCodec->sample(*two,twoPose,0.5f,TimeMode::Clamp,halfTurnContext)!=
            SampleError::None ||
        halfTurnCodec->sample(*one,halfTurnPose,0.5f,TimeMode::Clamp,halfTurnContext)!=
            SampleError::IncompatibleRig) return 1;

    // Root angular quantization error is amplified at the end of a long chain.
    std::vector<JointInput> chain(32);
    for (usize i=0;i<chain.size();++i) {
        chain[i].parent=i?static_cast<u32>(i-1):kNoParent;
        chain[i].bindLocal.translation={10,0,0};
    }
    const auto longRig=Skeleton::build(chain);
    if (!longRig) return 1;
    const std::array<QuatKey,2> tinyTurn{{
        {0,math::Quat{}},
        {1,math::Quat::fromAxisAngle({0,0,1},0.0001f)}}};
    const std::array<JointTrackInput,1> chainTrack{{{0,{},tinyTurn,{}}}};
    const auto chainSource=AnimationClip::build(*longRig,1,chainTrack);
    if (!chainSource) return 1;
    QuantizationBudget chainBudget; chainBudget.rotationDegrees=1;
    chainBudget.model=1e-5; chainBudget.criticalModel=1e-5;
    const auto chainCodec=AdaptiveQuantizedClip::build(*longRig,*chainSource,chainBudget);
    if (!chainCodec || !chainCodec->fallbackUsed() ||
        chainCodec->fallbackCause()!=QuantizedFallbackCause::ErrorBudget) return 1;
}
