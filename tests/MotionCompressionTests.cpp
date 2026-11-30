// M4B.1 lossless packet, sampling equivalence, validation and hierarchical oracle.
#include "agi/motion/AnimationErrorOracle.hpp"
#include "agi/math/Math.hpp"
#include <atomic>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <utility>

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
void check(bool ok,const char* e,int line) {
    if (!ok) { std::cerr << "[FAIL] " << line << ' ' << e << '\n'; ++failures; }
}
#define EXPECT(x) check((x),#x,__LINE__)
}

int main() {
    using namespace agi;
    using namespace agi::motion;
    for (usize count : {usize{77},usize{128}}) {
        std::vector<JointInput> joints(count);
        for (usize i=0;i<count;++i) {
            joints[i].parent=(i==0 || i==count/2)?kNoParent:static_cast<u32>(i-1);
            joints[i].bindLocal.translation={1,0,0};
            if (i%11==0) joints[i].bindLocal.scale={-1,1,1};
        }
        const auto skeleton=Skeleton::build(joints);
        EXPECT(skeleton.has_value()); if (!skeleton) return 1;
        std::vector<std::array<Vec3Key,2>> translations(count);
        std::vector<std::array<QuatKey,2>> rotations(count);
        std::vector<std::array<Vec3Key,1>> scales(count);
        std::vector<JointTrackInput> tracks;
        for (usize i=0;i<count;++i) {
            JointTrackInput track; track.joint=static_cast<u32>(i);
            if (i%3==0) {
                translations[i]={Vec3Key{0.15f,{1,0,0}},Vec3Key{0.91f,{1.1f,0.2f,0}}};
                track.translation=translations[i];
            }
            if (i%4==0) {
                rotations[i]={QuatKey{0.04f,math::Quat::fromAxisAngle({0,0,1},
                    math::radians(179.8f))},QuatKey{0.83f,math::Quat::fromAxisAngle(
                    {0,0,1},math::radians(-179.7f))}};
                track.rotation=rotations[i];
            }
            if (i%7==0) {
                scales[i]={Vec3Key{0.37f,{i%11==0?-1.2f:1.2f,1,1}}};
                track.scale=scales[i];
            }
            tracks.push_back(track);
        }
        const auto original=AnimationClip::build(*skeleton,1,tracks);
        EXPECT(original.has_value()); if (!original) return 1;
        PackedClipError error=PackedClipError::None;
        auto packed=ReferenceCompressedClip::encode(*skeleton,*original,&error);
        EXPECT(packed && error==PackedClipError::None); if (!packed) return 1;
        EXPECT(packed->channel(1,0)==ChannelKind::Absent);
        EXPECT(packed->channel(0,1)==ChannelKind::Animated);
        EXPECT(packed->channel(0,2)==ChannelKind::Constant);
        EXPECT(packed->metadataBytes()==sizeof(ReferenceCompressedClip::Header)+
            count*sizeof(ReferenceCompressedClip::Channels));
        const auto decoded=ReferenceCompressedClip::read(*skeleton,packed->bytes(),&error);
        EXPECT(decoded && error==PackedClipError::None);
        Pose a(*skeleton),b(*skeleton),visual(*skeleton),candidate(*skeleton);
        EXPECT(visual.evaluate(*skeleton));
        for (TimeMode mode : {TimeMode::Clamp,TimeMode::Loop})
            for (f32 t : {-2.1f,-0.25f,0.0f,0.04f,0.15f,0.37f,0.5f,0.83f,0.91f,1.0f,1.7f}) {
                EXPECT(original->sample(*skeleton,a,t,mode)==SampleError::None);
                EXPECT(packed->sample(*skeleton,b,t,mode)==SampleError::None);
                for (usize i=0;i<count;++i) {
                    EXPECT(a.locals()[i].translation.x==b.locals()[i].translation.x);
                    EXPECT(a.locals()[i].rotation.w==b.locals()[i].rotation.w);
                    EXPECT(a.locals()[i].scale.x==b.locals()[i].scale.x);
                }
            }
        const auto report=AnimationErrorOracle::measure(*skeleton,*original,*packed,TimeMode::Clamp);
        EXPECT(report.has_value()); if (!report) return 1;
        EXPECT(report->timeSamples>=10 && report->translation.maximum==0 &&
               report->rotationRadians.maximum==0 && report->scaleAbsolute.maximum==0 &&
               report->modelDisplacement.maximum==0 && report->chainEndDisplacement.maximum==0);
        EXPECT(report->translation.percentilesValid);
        const auto loopReport=AnimationErrorOracle::measure(*skeleton,*original,*packed,TimeMode::Loop);
        EXPECT(loopReport && loopReport->modelDisplacement.maximum==0);

        std::vector<std::byte> corrupt(packed->bytes().begin(),packed->bytes().end());
        EXPECT(!ReferenceCompressedClip::read(*skeleton,std::span<const std::byte>(corrupt).first(8),&error));
        EXPECT(error==PackedClipError::Truncated);
        corrupt[0]=std::byte{0};
        EXPECT(!ReferenceCompressedClip::read(*skeleton,corrupt,&error));
        EXPECT(error==PackedClipError::InvalidHeader);
        corrupt.assign(packed->bytes().begin(),packed->bytes().end());
        auto header=ReferenceCompressedClip::Header{};
        std::memcpy(&header,corrupt.data(),sizeof(header));
        header.rig+=1; std::memcpy(corrupt.data(),&header,sizeof(header));
        EXPECT(!ReferenceCompressedClip::read(*skeleton,corrupt,&error));
        EXPECT(error==PackedClipError::IncompatibleRig);
        corrupt.assign(packed->bytes().begin(),packed->bytes().end());
        const usize vecOffset=packed->metadataBytes();
        Vec3Key bad{0.15f,{std::numeric_limits<f32>::infinity(),0,0}};
        std::memcpy(corrupt.data()+vecOffset,&bad,sizeof(bad));
        EXPECT(!ReferenceCompressedClip::read(*skeleton,corrupt,&error));
        EXPECT(error==PackedClipError::InvalidKey);
        corrupt.assign(packed->bytes().begin(),packed->bytes().end());
        const usize firstQuat=packed->metadataBytes()+
            static_cast<usize>(header.vecCount)*sizeof(Vec3Key);
        QuatKey invalidQuat;
        std::memcpy(&invalidQuat,corrupt.data()+firstQuat,sizeof(invalidQuat));
        invalidQuat.value={0,0,0,2};
        std::memcpy(corrupt.data()+firstQuat,&invalidQuat,sizeof(invalidQuat));
        EXPECT(!ReferenceCompressedClip::read(*skeleton,corrupt,&error));
        EXPECT(error==PackedClipError::InvalidKey);
        corrupt.assign(packed->bytes().begin(),packed->bytes().end());
        ReferenceCompressedClip::Channels invalidRange;
        std::memcpy(&invalidRange,corrupt.data()+sizeof(header),sizeof(invalidRange));
        invalidRange.translation.first=header.vecCount;
        std::memcpy(corrupt.data()+sizeof(header),&invalidRange,sizeof(invalidRange));
        EXPECT(!ReferenceCompressedClip::read(*skeleton,corrupt,&error));
        EXPECT(error==PackedClipError::InvalidRange);
        corrupt.assign(packed->bytes().begin(),packed->bytes().end());
        std::memcpy(&bad,corrupt.data()+vecOffset,sizeof(bad));
        bad.value.x+=0.01f;
        std::memcpy(corrupt.data()+vecOffset,&bad,sizeof(bad));
        const auto shifted=ReferenceCompressedClip::read(*skeleton,corrupt,&error);
        const auto shiftedReport=shifted?AnimationErrorOracle::measure(*skeleton,*original,*shifted,
            TimeMode::Clamp):std::nullopt;
        EXPECT(shiftedReport && shiftedReport->translation.maximum>0.009 &&
               shiftedReport->modelDisplacement.maximum>0.009);
        corrupt.assign(packed->bytes().begin(),packed->bytes().end());
        const usize scaleOffset=vecOffset+static_cast<usize>(header.vecCount)*sizeof(Vec3Key)+
            static_cast<usize>(header.quatCount)*sizeof(QuatKey);
        std::memcpy(&bad,corrupt.data()+scaleOffset,sizeof(bad));
        bad.value.x*=1.01f;
        std::memcpy(corrupt.data()+scaleOffset,&bad,sizeof(bad));
        const auto rescaled=ReferenceCompressedClip::read(*skeleton,corrupt,&error);
        const auto scaleReport=rescaled?AnimationErrorOracle::measure(*skeleton,*original,*rescaled,
            TimeMode::Clamp):std::nullopt;
        EXPECT(scaleReport && scaleReport->scaleAbsolute.maximum>0.01 &&
               scaleReport->scaleRelative.maximum>0.009);

        // Independent adversarial chain: a 0.01 rad root error displaces an
        // extremity many units away although its local angular error is small.
        std::vector<JointInput> straight(count);
        for (usize i=0;i<count;++i) {
            straight[i].parent=i?static_cast<u32>(i-1):kNoParent;
            straight[i].bindLocal.translation={1,0,0};
        }
        const auto chainSkeleton=Skeleton::build(straight);
        EXPECT(chainSkeleton.has_value()); if (!chainSkeleton) return 1;
        const std::array<QuatKey,1> rootKeys{{{0.1f,math::Quat::identity()}}};
        const std::array<JointTrackInput,1> rootTrack{{{0,{},rootKeys,{}}}};
        const auto chainClip=AnimationClip::build(*chainSkeleton,1,rootTrack);
        EXPECT(chainClip.has_value()); if (!chainClip) return 1;
        const auto chainPacked=ReferenceCompressedClip::encode(*chainSkeleton,*chainClip);
        EXPECT(chainPacked.has_value()); if (!chainPacked) return 1;
        corrupt.assign(chainPacked->bytes().begin(),chainPacked->bytes().end());
        const usize quatOffset=chainPacked->metadataBytes();
        QuatKey key{0.1f,math::Quat::fromAxisAngle({0,0,1},0.01f)};
        std::memcpy(corrupt.data()+quatOffset,&key,sizeof(key));
        const auto perturbed=ReferenceCompressedClip::read(*chainSkeleton,corrupt,&error);
        EXPECT(perturbed.has_value());
        const auto adverse=perturbed?AnimationErrorOracle::measure(*chainSkeleton,*chainClip,*perturbed,
            TimeMode::Clamp):std::nullopt;
        EXPECT(adverse && adverse->rotationRadians.maximum>0.009 &&
               adverse->chainEndDisplacement.maximum>0.1);
        std::vector<math::Vec3> probes(count,{2,0,0});
        const std::array<f32,2> extraTimes{{0.1001f,0.1002f}};
        OracleOptions options; options.interiorSamplesPerInterval=8;
        options.extraTimes=extraTimes; options.jointLocalProbes=probes;
        const auto probed=perturbed?AnimationErrorOracle::measure(*chainSkeleton,*chainClip,
            *perturbed,TimeMode::Loop,options):std::nullopt;
        EXPECT(probed && probed->probeDisplacement.maximum>0.1 &&
               probed->timeSamples>adverse->timeSamples);

        EXPECT(packed->publish(*skeleton,candidate,visual,
            std::numeric_limits<f32>::quiet_NaN(),TimeMode::Clamp)==SampleError::InvalidTime);
        EXPECT(visual.modelsValid());
        EXPECT(packed->publish(*skeleton,candidate,visual,0.5f,TimeMode::Clamp)==SampleError::None);
        EXPECT(visual.modelsValid());
        Pose movedVisual(*skeleton);
        EXPECT(movedVisual.evaluate(*skeleton));
        Pose owner(std::move(movedVisual));
        EXPECT(packed->publish(*skeleton,candidate,movedVisual,0.5f,TimeMode::Clamp)==
               SampleError::IncompatibleRig);
        EXPECT(owner.modelsValid());
        const unsigned before=allocations.load();
        for (int i=0;i<100;++i) {
            EXPECT(packed->sample(*skeleton,b,0.5f,TimeMode::Loop)==SampleError::None);
            EXPECT(b.evaluate(*skeleton));
        }
        EXPECT(before==allocations.load());
        auto moved=std::move(*packed);
        EXPECT(packed->sample(*skeleton,b,0.5f,TimeMode::Clamp)==SampleError::InvalidResult);
        EXPECT(packed->channel(0,0)==ChannelKind::Absent);
        EXPECT(moved.sample(*skeleton,b,0.5f,TimeMode::Clamp)==SampleError::None);
        std::cout << count << " orig=" << original->memoryBytes() << " packed="
                  << packed->encodedBytes() << " metadata=" << packed->metadataBytes() << '\n';
    }
    return failures?1:0;
}
