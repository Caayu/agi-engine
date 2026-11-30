#include "agi/motion/AdaptiveQuantizedClip.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <random>
#include <vector>

// Short scalar comparison. Setup, oracle and context allocation are outside timed sampling.
int main() {
    using namespace agi; using namespace agi::motion;
    using Clock=std::chrono::steady_clock;
    constexpr usize actors=8,iterations=96,repetitions=11;
    std::mt19937 rng(1337);
    std::cout << "joints,density,pattern,evaluate,original,reference,m4b2,no_context,context,aa,checksum\n";
    std::cerr << "kind,joints,density,original_bytes,reference_bytes,quant_bytes,quant_allocated,context_bytes,reference_build_us,quant_build_us,context_init_us,rotation_deg,model_units\n";
    for (usize joints:{usize{77},usize{128}}) for (int density=0;density<3;++density) {
        std::vector<JointInput> jointsIn(joints);
        for (usize j=0;j<joints;++j) jointsIn[j].parent=j?static_cast<u32>((j-1)/2):kNoParent;
        const auto skeleton=Skeleton::build(jointsIn); if (!skeleton) return 1;
        std::vector<std::vector<Vec3Key>> translations(joints),scales(joints);
        std::vector<std::vector<QuatKey>> rotations(joints);
        std::vector<JointTrackInput> tracks;
        for (usize j=0;j<joints;++j) {
            JointTrackInput track; track.joint=static_cast<u32>(j);
            if (density==0 || j%4==0) {
                const int keys=density==2?1:30;
                for (int key=0;key<keys;++key) {
                    const f32 t=keys==1?0.3f:static_cast<f32>(key)/29;
                    translations[j].push_back({t,{0.01f*key,0.001f*key,0}});
                    scales[j].push_back({t,{1+0.001f*key,1,1}});
                    rotations[j].push_back({t,math::Quat::fromAxisAngle({0,1,0},0.01f*key)});
                }
                track.translation=translations[j]; track.rotation=rotations[j]; track.scale=scales[j];
            }
            tracks.push_back(track);
        }
        const auto source=AnimationClip::build(*skeleton,1,tracks); if (!source) return 1;
        const auto start=Clock::now();
        const auto reference=ReferenceCompressedClip::encode(*skeleton,*source);
        const auto referenceDone=Clock::now();
        const auto quant=AdaptiveQuantizedClip::build(*skeleton,*source);
        const auto quantDone=Clock::now();
        if (!reference || !quant || quant->fallbackUsed()) return 1;
        const auto errors=AnimationErrorOracle::measure(*skeleton,*source,*quant,TimeMode::Loop);
        if (!errors) return 1;
        std::vector<Pose> poses; poses.reserve(actors);
        std::vector<AdaptiveQuantizedClip::SamplingContext> contexts(actors);
        for (usize actor=0;actor<actors;++actor) {
            poses.emplace_back(*skeleton);
            if (!contexts[actor].prepare(*quant)) return 1;
        }
        const auto contextDone=Clock::now();
        std::array<std::array<f32,iterations>,3> times{};
        for (usize i=0;i<iterations;++i) {
            times[0][i]=static_cast<f32>(i)/iterations;
            times[1][i]=static_cast<f32>(iterations-i)/iterations;
            times[2][i]=static_cast<f32>(rng()%2001)/1000-0.5f;
        }
        for (int pattern=0;pattern<3;++pattern) for (int evaluate=0;evaluate<2;++evaluate) {
            std::array<std::vector<double>,6> durations;
            double checksum=0;
            for (usize rep=0;rep<repetitions+3;++rep) {
                for (int slot=0;slot<6;++slot) {
                    const int variant=(slot+static_cast<int>(rep))%6; // rotate order, variant 5 is A/A
                    const auto begin=Clock::now();
                    for (usize i=0;i<iterations;++i) for (usize actor=0;actor<actors;++actor) {
                        const f32 t=times[pattern][i]+static_cast<f32>(actor)*0.071f;
                        auto& pose=poses[actor];
                        SampleError result=SampleError::InvalidResult;
                        switch (variant) {
                        case 0: result=source->sample(*skeleton,pose,t,TimeMode::Loop); break;
                        case 1: case 5: result=reference->sample(*skeleton,pose,t,TimeMode::Loop); break;
                        case 2: result=quant->sampleReference(*skeleton,pose,t,TimeMode::Loop); break;
                        case 3: result=quant->sample(*skeleton,pose,t,TimeMode::Loop); break;
                        case 4: result=quant->sample(*skeleton,pose,t,TimeMode::Loop,contexts[actor]); break;
                        }
                        if (result!=SampleError::None || (evaluate && !pose.evaluate(*skeleton))) return 1;
                        const auto& local=pose.locals()[density==0?joints-1:0];
                        checksum+=local.translation.x+local.rotation.w;
                        if (evaluate) checksum+=pose.models()[joints-1].m[0][3];
                    }
                    const auto end=Clock::now();
                    if (rep>=3) durations[variant].push_back(
                        std::chrono::duration<double,std::micro>(end-begin).count()/(iterations*actors));
                }
            }
            std::array<double,6> medians{};
            for (usize v=0;v<6;++v) {
                std::sort(durations[v].begin(),durations[v].end());
                medians[v]=durations[v][repetitions/2];
            }
            std::cout << joints << ',' << density << ',' << pattern << ',' << evaluate << ','
                << medians[0] << ',' << medians[1] << ',' << medians[2] << ','
                << medians[3] << ',' << medians[4] << ',' << medians[5] << ','
                << checksum << '\n';
        }
        std::cerr << "asset," << joints << ',' << density << ',' << source->memoryBytes() << ','
            << reference->encodedBytes() << ',' << quant->encodedBytes() << ','
            << quant->allocatedBytes() << ',' << contexts[0].allocatedBytes() << ','
            << std::chrono::duration<double,std::micro>(referenceDone-start).count() << ','
            << std::chrono::duration<double,std::micro>(quantDone-referenceDone).count() << ','
            << std::chrono::duration<double,std::micro>(contextDone-quantDone).count()/actors << ','
            << errors->rotationDegrees.maximum << ',' << errors->modelDisplacement.maximum << '\n';
    }
}
