// Directed Release comparison: raw two-pose blend+evaluate versus transition
// advance (same SLERP/evaluation plus transactional publication).
#include "agi/motion/AnimationTransition.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <numeric>
#include <vector>

std::atomic<unsigned> hotAllocations{0};
void* operator new(std::size_t n) {
    if (void* p = std::malloc(n)) { ++hotAllocations; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p = std::malloc(n)) { ++hotAllocations; return p; }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

int main() {
    using namespace agi;
    using namespace agi::motion;
    using Clock = std::chrono::steady_clock;
    constexpr usize characters = 100;
    constexpr int samples = 60;
    constexpr int frames = 12;
    for (usize joints : {usize{77},usize{128}}) {
        std::vector<JointInput> input(joints);
        for (usize i=0; i<joints; ++i) input[i].parent = i ? static_cast<u32>(i-1) : kNoParent;
        const auto skeleton = Skeleton::build(input);
        if (!skeleton) return 1;
        Pose target(*skeleton), bind(*skeleton);
        for (usize i=0; i<joints; ++i) {
            auto local = target.locals()[i];
            local.translation = {0.01f*static_cast<f32>(i),0,0};
            local.rotation = math::Quat::fromAxisAngle({0,1,0},0.2f+0.001f*static_cast<f32>(i));
            if (!target.setLocal(i,local)) return 1;
        }
        std::vector<Pose> raw;
        std::vector<AnimationTransition> transition;
        raw.reserve(characters); transition.reserve(characters);
        for (usize c=0; c<characters; ++c) {
            raw.emplace_back(*skeleton);
            transition.emplace_back(*skeleton);
            if (transition.back().begin(*skeleton,target,1000) != TransitionError::None) return 1;
        }
        for (int variant=0; variant<2; ++variant) {
            std::array<double,samples> durations{};
            double checksum = 0;
            unsigned allocations = 0;
            // Warm both code paths before timing; time progression stays far
            // from completion and is identical across variants.
            for (int sample=-10; sample<samples; ++sample) {
                const unsigned beforeAlloc = hotAllocations.load();
                const auto start = Clock::now();
                for (int frame=0; frame<frames; ++frame)
                    for (usize c=0; c<characters; ++c) {
                        if (variant == 0) {
                            const f32 weight = static_cast<f32>(
                                (static_cast<double>((sample+10)*frames+frame+1)*0.001)/1000.0);
                            if (PoseBlender::two(*skeleton,bind,target,weight,raw[c]) != BlendError::None ||
                                !raw[c].evaluate(*skeleton)) return 1;
                        } else if (transition[c].advance(*skeleton,0.001) != TransitionError::None)
                            return 1;
                    }
                const auto end = Clock::now();
                if (sample >= 0) {
                    durations[static_cast<usize>(sample)] =
                        std::chrono::duration<double,std::micro>(end-start).count()/
                        static_cast<double>(frames*characters);
                    allocations += hotAllocations.load()-beforeAlloc;
                    const Pose& result = variant == 0 ? raw[static_cast<usize>(sample)%characters]
                                                      : transition[static_cast<usize>(sample)%characters].visual();
                    checksum += result.models()[joints-1].m[0][3];
                }
            }
            std::sort(durations.begin(),durations.end());
            std::cout << joints << ',' << (variant == 0 ? "blend_evaluate" : "transition_advance")
                      << ',' << durations[samples/2] << ',' << allocations << ',' << checksum << '\n';
        }
    }
}
