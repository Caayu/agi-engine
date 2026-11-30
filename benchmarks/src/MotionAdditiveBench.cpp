// Directed Release benchmark: delta construction, additive apply, model evaluation.
#include "agi/motion/AdditiveAnimation.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <optional>
#include <utility>
#include <vector>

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

int main() {
    using namespace agi;
    using namespace agi::motion;
    using Clock=std::chrono::steady_clock;
    constexpr usize characters=100;
    constexpr int samples=40,warmup=8,frames=8;
    for (usize joints : {usize{77},usize{128}}) {
        std::vector<JointInput> input(joints);
        for (usize i=0;i<joints;++i) input[i].parent=i?static_cast<u32>((i-1)/2):kNoParent;
        const auto skeleton=Skeleton::build(input);
        if (!skeleton) return 1;
        Pose reference(*skeleton),source(*skeleton);
        for (usize i=0;i<joints;++i) {
            auto local=reference.locals()[i];
            local.translation={0.01f*static_cast<f32>(i),0,0};
            local.rotation=math::Quat::fromAxisAngle({0,1,0},0.01f*static_cast<f32>(i));
            local.scale={1.1f,1,1};
            if (!reference.setLocal(i,local)) return 1;
            local=source.locals()[i];
            local.translation={0.01f*static_cast<f32>(i+1),0,0};
            local.rotation=math::Quat::fromAxisAngle({1,0,0},0.005f*static_cast<f32>(i+1));
            local.scale={1.2f,1.1f,1};
            if (!source.setLocal(i,local)) return 1;
        }
        std::array<double,10> construction{};
        std::optional<AdditiveDelta> delta;
        unsigned constructionAllocations=0;
        for (usize i=0;i<construction.size();++i) {
            const unsigned before=allocations.load();
            const auto start=Clock::now();
            auto built=AdditiveDelta::build(*skeleton,reference,source);
            const auto end=Clock::now();
            if (!built) return 1;
            constructionAllocations+=allocations.load()-before;
            construction[i]=std::chrono::duration<double,std::micro>(end-start).count();
            delta=std::move(built);
        }
        std::sort(construction.begin(),construction.end());
        std::cout << joints << ",construction," << construction[construction.size()/2]
                  << ',' << constructionAllocations/construction.size() << ','
                  << delta->memoryBytes() << '\n';
        std::vector<f32> dense(joints,1),sparse(joints,0);
        for (usize i=0;i<joints;i+=4) sparse[i]=1;
        const auto denseMask=JointMask::build(*skeleton,dense);
        const auto sparseMask=JointMask::build(*skeleton,sparse);
        if (!denseMask || !sparseMask) return 1;
        std::vector<Pose> output;
        output.reserve(characters);
        for (usize i=0;i<characters;++i) output.emplace_back(*skeleton);
        for (int density=0;density<2;++density) {
            const JointMask& mask=density==0?*denseMask:*sparseMask;
            const char* label=density==0?"dense":"sparse";
            for (int operation=0;operation<2;++operation) {
                std::array<double,samples> times{};
                unsigned hot=0;
                double checksum=0;
                for (int sample=-warmup;sample<samples;++sample) {
                    const unsigned before=allocations.load();
                    const auto start=Clock::now();
                    for (int frame=0;frame<frames;++frame)
                        for (Pose& pose : output) {
                            if (operation==0) {
                                if (AdditiveBlender::apply(*skeleton,reference,*delta,
                                                           0.5f,pose,&mask)!=AdditiveError::None)
                                    return 1;
                            } else if (!pose.evaluate(*skeleton)) return 1;
                        }
                    const auto end=Clock::now();
                    if (sample>=0) {
                        times[static_cast<usize>(sample)]=
                            std::chrono::duration<double,std::micro>(end-start).count()/(frames*characters);
                        hot+=allocations.load()-before;
                        const Pose& pose=output[static_cast<usize>(sample)%characters];
                        checksum+=operation==0 ? pose.locals()[joints-1].translation.x :
                                                   pose.models()[joints-1].m[0][3];
                    }
                }
                std::sort(times.begin(),times.end());
                std::cout << joints << ',' << label << '_'
                          << (operation==0?"apply":"evaluate") << ','
                          << times[samples/2] << ',' << hot << ',' << checksum << '\n';
            }
        }
    }
}
