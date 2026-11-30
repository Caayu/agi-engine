#include "agi/motion/AdaptiveQuantizedClip.hpp"
#include "agi/math/Math.hpp"
#include <atomic>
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
        if (!quant) { std::cerr << "build failed " << static_cast<int>(error) << '\n'; return 1; }
        Pose a(*skeleton),b(*skeleton),candidate(*skeleton),visual(*skeleton);
        if (!visual.evaluate(*skeleton)) return 1;
        for (TimeMode mode:{TimeMode::Clamp,TimeMode::Loop})
            for (f32 t:{-0.3f,0.0f,0.011f,0.5f,0.9f,1.0f,1.7f}) {
                if (original->sample(*skeleton,a,t,mode)!=SampleError::None ||
                    quant->sample(*skeleton,b,t,mode)!=SampleError::None) return 1;
            }
        const auto report=AnimationErrorOracle::measure(*skeleton,*original,*quant,TimeMode::Clamp);
        if (!report || report->rotationDegrees.maximum>0.1 ||
            report->modelDisplacement.maximum>0.005) return 1;
        QuantizationBudget strict; strict.translation=0; strict.rotationDegrees=0;
        strict.scaleRelative=0; strict.model=0; strict.probe=0; strict.criticalModel=0; strict.criticalProbe=0;
        const auto fallback=AdaptiveQuantizedClip::build(*skeleton,*original,strict,&error);
        if (!fallback || !fallback->fallbackUsed() || error!=QuantizedError::FallbackReference ||
            fallback->fallbackChannels()!=fallback->animatedChannels() ||
            fallback->fallbackCause()!=QuantizedFallbackCause::ErrorBudget) return 1;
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
        for (int i=0;i<100;++i)
            if (quant->sample(*skeleton,b,0.37f,TimeMode::Loop)!=SampleError::None ||
                !b.evaluate(*skeleton)) return 1;
        if (before!=allocations.load()) return 1;
        if (!quant->fallbackUsed()) {
            auto owner=std::move(*quant);
            if (quant->sample(*skeleton,b,0.3f,TimeMode::Clamp)==SampleError::None ||
                owner.sample(*skeleton,b,0.3f,TimeMode::Clamp)!=SampleError::None) return 1;
        }
        std::cout << count << " fallback=" << quant->fallbackUsed() << " bytes="
                  << quant->encodedBytes() << " reference=" << original->memoryBytes() << '\n';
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
    if (!codecA || !codecB) return 1;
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
}
