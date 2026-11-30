// Short Release comparison of unmasked, dense and sparse mask evaluation.
#include "agi/motion/PoseBlender.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <vector>

std::atomic<unsigned> allocationCount{0};
void* operator new(std::size_t n) {
    if (void* p=std::malloc(n)) { ++allocationCount; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p=std::malloc(n)) { ++allocationCount; return p; }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }
void operator delete[](void* p,std::size_t) noexcept { std::free(p); }

int main() {
    using namespace agi;
    using namespace agi::motion;
    using Clock=std::chrono::steady_clock;
    constexpr usize characters=100;
    constexpr int samples=40, warmup=8, frames=8;
    const std::array<const char*,6> names{{
        "two","masked_two_dense","masked_two_sparse",
        "weighted_four","masked_four_dense","masked_four_sparse"}};
    for (usize joints : {usize{77},usize{128}}) {
        std::vector<JointInput> inputs(joints);
        for (usize i=0;i<joints;++i) inputs[i].parent=i?static_cast<u32>((i-1)/2):kNoParent;
        const auto skeleton=Skeleton::build(inputs);
        if (!skeleton) return 1;
        std::array<Pose,4> source{{Pose(*skeleton),Pose(*skeleton),Pose(*skeleton),Pose(*skeleton)}};
        for (usize layer=0;layer<source.size();++layer)
            for (usize joint=0;joint<joints;++joint) {
                auto local=source[layer].locals()[joint];
                local.translation={0.005f*static_cast<f32>(joint+layer),0,0};
                local.rotation=math::Quat::fromAxisAngle({0,1,0},
                    0.01f*static_cast<f32>(layer+1)+0.0005f*static_cast<f32>(joint));
                if (!source[layer].setLocal(joint,local)) return 1;
            }
        std::vector<f32> denseWeights(joints,1), sparseWeights(joints,0);
        std::vector<f32> denseHalf(joints,0.5f), sparseHalf(joints,0);
        for (usize i=0;i<joints;i+=4) { sparseWeights[i]=1; sparseHalf[i]=0.5f; }
        const auto dense=JointMask::build(*skeleton,denseWeights);
        const auto sparse=JointMask::build(*skeleton,sparseWeights);
        const auto half=JointMask::build(*skeleton,denseHalf);
        const auto sparseHalfMask=JointMask::build(*skeleton,sparseHalf);
        if (!dense || !sparse || !half || !sparseHalfMask) return 1;
        const std::array<WeightedPose,4> weighted{{
            {&source[0],1},{&source[1],1},{&source[2],1},{&source[3],1}}};
        const std::array<MaskedWeightedPose,4> denseLayers{{
            {&source[0],&*dense,1},{&source[1],&*dense,1},
            {&source[2],&*dense,1},{&source[3],&*dense,1}}};
        const std::array<MaskedWeightedPose,4> sparseLayers{{
            {&source[0],&*sparse,1},{&source[1],&*sparse,1},
            {&source[2],&*sparse,1},{&source[3],&*sparse,1}}};
        Pose fallback(*skeleton);
        std::vector<Pose> outputs;
        outputs.reserve(characters);
        for (usize i=0;i<characters;++i) outputs.emplace_back(*skeleton);
        for (int variant=0;variant<6;++variant) {
            std::array<double,samples> timings{};
            double checksum=0;
            unsigned allocations=0;
            for (int sample=-warmup;sample<samples;++sample) {
                const unsigned before=allocationCount.load();
                const auto start=Clock::now();
                for (int frame=0;frame<frames;++frame)
                    for (Pose& output : outputs) {
                        BlendError result=BlendError::InvalidResult;
                        switch (variant) {
                        case 0: result=PoseBlender::two(*skeleton,source[0],source[1],0.5f,output); break;
                        case 1: result=PoseBlender::maskedTwo(*skeleton,source[0],source[1],*half,1,output); break;
                        case 2: result=PoseBlender::maskedTwo(*skeleton,source[0],source[1],*sparseHalfMask,1,output); break;
                        case 3: result=PoseBlender::weighted(*skeleton,weighted,output); break;
                        case 4: result=PoseBlender::maskedWeighted(*skeleton,fallback,denseLayers,output); break;
                        default: result=PoseBlender::maskedWeighted(*skeleton,fallback,sparseLayers,output); break;
                        }
                        if (result!=BlendError::None || !output.evaluate(*skeleton)) return 1;
                    }
                const auto end=Clock::now();
                if (sample>=0) {
                    timings[static_cast<usize>(sample)]=
                        std::chrono::duration<double,std::micro>(end-start).count()/(frames*characters);
                    allocations+=allocationCount.load()-before;
                    checksum+=outputs[static_cast<usize>(sample)%characters].models()[joints-1].m[0][3];
                }
            }
            std::sort(timings.begin(),timings.end());
            std::cout << joints << ',' << names[static_cast<usize>(variant)] << ','
                      << timings[samples/2] << ',' << allocations << ',' << checksum << '\n';
        }
    }
}
