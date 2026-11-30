#include "agi/motion/AdaptiveQuantizedClip.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <vector>

int main() {
    using namespace agi; using namespace agi::motion;
    using Clock=std::chrono::steady_clock;
    for (usize joints:{usize{77},usize{128}}) for (int density=0;density<3;++density) {
        std::vector<JointInput> input(joints);
        for (usize i=0;i<joints;++i) input[i].parent=i?static_cast<u32>((i-1)/2):kNoParent;
        const auto skeleton=Skeleton::build(input); if (!skeleton) return 1;
        std::vector<std::vector<Vec3Key>> translations(joints),scales(joints);
        std::vector<std::vector<QuatKey>> rotations(joints);
        std::vector<JointTrackInput> tracks;
        for (usize j=0;j<joints;++j) {
            JointTrackInput track; track.joint=static_cast<u32>(j);
            if (density==0 || (density==1 && j%4==0) || (density==2 && j%4==0)) {
                const int keys=density==2?1:30;
                for (int k=0;k<keys;++k) {
                    const f32 t=keys==1?0.3f:static_cast<f32>(k)/29;
                    translations[j].push_back({t,{0.01f*k,0.001f*k,0}});
                    scales[j].push_back({t,{1.0f+0.001f*k,1,1}});
                    rotations[j].push_back({t,math::Quat::fromAxisAngle({0,1,0},0.01f*k)});
                }
                track.translation=translations[j]; track.scale=scales[j]; track.rotation=rotations[j];
            }
            tracks.push_back(track);
        }
        const auto original=AnimationClip::build(*skeleton,1,tracks); if (!original) return 1;
        const auto before=Clock::now();
        const auto reference=ReferenceCompressedClip::encode(*skeleton,*original);
        const auto middle=Clock::now();
        const auto quant=AdaptiveQuantizedClip::build(*skeleton,*original);
        const auto after=Clock::now();
        if (!reference || !quant) return 1;
        const auto errors=AnimationErrorOracle::measure(*skeleton,*original,*quant,TimeMode::Clamp);
        if (!errors) return 1;
        std::array<double,3> medians{};
        Pose pose(*skeleton);
        for (int variant=0;variant<3;++variant) {
            std::array<double,30> samples{};
            double checksum=0;
            for (int sample=-6;sample<30;++sample) {
                const auto start=Clock::now();
                for (int i=0;i<100;++i) {
                    const f32 t=static_cast<f32>(i%91)/90;
                    const SampleError status=variant==0?original->sample(*skeleton,pose,t,TimeMode::Loop):
                        variant==1?reference->sample(*skeleton,pose,t,TimeMode::Loop):
                                   quant->sample(*skeleton,pose,t,TimeMode::Loop);
                    if (status!=SampleError::None) return 1;
                }
                const auto end=Clock::now();
                if (sample>=0) {
                    samples[static_cast<usize>(sample)]=
                        std::chrono::duration<double,std::micro>(end-start).count()/100;
                    checksum+=pose.locals()[joints-1].translation.x;
                }
            }
            std::sort(samples.begin(),samples.end()); medians[static_cast<usize>(variant)]=samples[15];
            if (!std::isfinite(checksum)) return 1;
        }
        std::cout << joints << ',' << density << ',' << original->memoryBytes() << ','
                  << reference->encodedBytes() << ',' << reference->allocatedBytes() << ','
                  << quant->encodedBytes() << ',' << quant->allocatedBytes() << ','
                  << quant->metadataBytes() << ',' << quant->fallbackChannels() << ','
                  << quant->animatedChannels() << ','
                  << std::chrono::duration<double,std::micro>(middle-before).count() << ','
                  << std::chrono::duration<double,std::micro>(after-middle).count() << ','
                  << medians[0] << ',' << medians[1] << ',' << medians[2] << ','
                  << errors->rotationDegrees.maximum << ',' << errors->modelDisplacement.maximum << '\n';
    }
}
