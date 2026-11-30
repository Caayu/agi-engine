// Short reference packet construction/reconstruction and memory comparison.
#include "agi/motion/ReferenceCompressedClip.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

int main() {
    using namespace agi;
    using namespace agi::motion;
    using Clock=std::chrono::steady_clock;
    for (usize joints:{usize{77},usize{128}}) {
        std::vector<JointInput> jointInput(joints);
        for (usize i=0;i<joints;++i) jointInput[i].parent=i?static_cast<u32>(i-1):kNoParent;
        const auto skeleton=Skeleton::build(jointInput);
        if (!skeleton) return 1;
        std::vector<std::array<Vec3Key,2>> translations(joints);
        std::vector<std::array<QuatKey,2>> rotations(joints);
        std::vector<JointTrackInput> input;
        for (usize i=0;i<joints;++i) {
            JointTrackInput track; track.joint=static_cast<u32>(i);
            if (i%2==0) {
                translations[i]={Vec3Key{0.1f,{0,0,0}},Vec3Key{0.9f,{0.01f,0,0}}};
                track.translation=translations[i];
            }
            if (i%3==0) {
                rotations[i]={QuatKey{0.2f,math::Quat::identity()},
                    QuatKey{0.8f,math::Quat::fromAxisAngle({0,1,0},0.2f)}};
                track.rotation=rotations[i];
            }
            input.push_back(track);
        }
        const auto original=AnimationClip::build(*skeleton,1,input);
        if (!original) return 1;
        std::array<double,20> construction{};
        std::optional<ReferenceCompressedClip> encoded;
        for (usize i=0;i<construction.size();++i) {
            const auto start=Clock::now();
            auto candidate=ReferenceCompressedClip::encode(*skeleton,*original);
            const auto end=Clock::now();
            if (!candidate) return 1;
            construction[i]=std::chrono::duration<double,std::micro>(end-start).count();
            encoded=std::move(candidate);
        }
        std::sort(construction.begin(),construction.end());
        std::cout << joints << ",construct," << construction[construction.size()/2]
                  << ',' << original->memoryBytes() << ',' << encoded->encodedBytes()
                  << ',' << encoded->metadataBytes() << ',' << encoded->allocatedBytes() << '\n';
        Pose pose(*skeleton);
        for (int variant=0;variant<2;++variant) {
            std::array<double,40> timings{};
            double checksum=0;
            for (int sample=-8;sample<40;++sample) {
                const auto start=Clock::now();
                for (int repeat=0;repeat<100;++repeat) {
                    const f32 time=static_cast<f32>(repeat%91)/90;
                    const SampleError status=variant==0 ? original->sample(*skeleton,pose,time,TimeMode::Loop)
                        : encoded->sample(*skeleton,pose,time,TimeMode::Loop);
                    if (status!=SampleError::None) return 1;
                }
                const auto end=Clock::now();
                if (sample>=0) {
                    timings[static_cast<usize>(sample)]=
                        std::chrono::duration<double,std::micro>(end-start).count()/100;
                    checksum+=pose.locals()[joints-1].translation.x;
                }
            }
            std::sort(timings.begin(),timings.end());
            std::cout << joints << ',' << (variant==0?"original_sample":"reference_sample")
                      << ',' << timings[20] << ',' << original->memoryBytes() << ','
                      << encoded->encodedBytes() << ',' << encoded->metadataBytes() << ','
                      << checksum << '\n';
        }
    }
}
