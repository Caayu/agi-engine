// Reproducible scalar AGI Motion baseline. CSV contains raw per-character samples.
#include "agi/motion/AnimationClip.hpp"
#include "agi/motion/PoseBlender.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

std::atomic<agi::u64> g_allocations{0};
void* operator new(std::size_t n) {
    if (void* p = std::malloc(n)) { ++g_allocations; return p; }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p = std::malloc(n)) { ++g_allocations; return p; }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
using namespace agi;
using namespace agi::motion;
using Clock = std::chrono::steady_clock;
volatile u64 g_checksumSink = 0;

[[nodiscard]] Skeleton makeSkeleton(int joints) {
    std::vector<JointInput> input(static_cast<usize>(joints));
    for (int i = 0; i < joints; ++i) {
        input[static_cast<usize>(i)].parent = i == 0 ? kNoParent : static_cast<u32>((i-1)/2);
        input[static_cast<usize>(i)].bindLocal.translation = {
            0.01f*static_cast<float>(i%7), 0.08f, 0.02f*static_cast<float>(i%5)};
    }
    auto result = Skeleton::build(input);
    if (!result) throw std::runtime_error("skeleton build failed");
    return std::move(*result);
}

[[nodiscard]] AnimationClip makeClip(const Skeleton& skeleton, bool dense) {
    const usize n = skeleton.size();
    std::vector<std::array<Vec3Key,4>> positions(n), scales(n);
    std::vector<std::array<QuatKey,4>> rotations(n);
    std::vector<JointTrackInput> tracks;
    tracks.reserve(n);
    constexpr f32 times[4]{0.0f, 0.5f, 1.0f, 2.0f};
    for (usize j = 0; j < n; ++j) {
        const f32 base = static_cast<f32>(j%11)*0.003f;
        for (usize k = 0; k < 4; ++k) {
            const f32 phase = static_cast<f32>(k);
            positions[j][k] = {times[k], {base + phase*0.02f, phase*0.015f, -base}};
            rotations[j][k] = {times[k], math::Quat::fromAxisAngle(
                math::Vec3::unitY(), base + phase*0.04f)};
            scales[j][k] = {times[k], {1.0f + phase*0.01f,
                                             1.0f + base, 1.0f - phase*0.005f}};
        }
        JointTrackInput track;
        track.joint = static_cast<u32>(j);
        if (dense || j%4 == 0) track.translation = positions[j];
        if (dense || j%8 == 0) track.rotation = rotations[j];
        if (dense || j%16 == 0) track.scale = scales[j];
        if (!track.translation.empty() || !track.rotation.empty() || !track.scale.empty())
            tracks.push_back(track);
    }
    auto result = AnimationClip::build(skeleton, 2.0f, tracks);
    if (!result) throw std::runtime_error("clip build failed");
    return std::move(*result);
}

struct Instance {
    Pose a, b, c, d, out;
    explicit Instance(const Skeleton& s) : a(s), b(s), c(s), d(s), out(s) {}
    [[nodiscard]] usize poseHeapBytes() const noexcept {
        return a.memoryBytes()+b.memoryBytes()+c.memoryBytes()+d.memoryBytes()+out.memoryBytes()
               - 5*sizeof(Pose);
    }
};

struct Scenario {
    Skeleton skeleton;
    AnimationClip clip;
    std::vector<Instance> instances;
    int joints;
    int characters;
    bool dense;

    Scenario(int jointCount, int characterCount, bool isDense)
        : skeleton(makeSkeleton(jointCount)), clip(makeClip(skeleton, isDense)),
          joints(jointCount), characters(characterCount), dense(isDense) {
        instances.reserve(static_cast<usize>(characters));
        for (int i = 0; i < characters; ++i) {
            instances.emplace_back(skeleton);
            Instance& x = instances.back();
            const f32 offset = static_cast<f32>(i%13)*0.007f;
            if (clip.sample(skeleton,x.a,0.15f+offset,TimeMode::Clamp) != SampleError::None ||
                clip.sample(skeleton,x.b,0.45f+offset,TimeMode::Clamp) != SampleError::None ||
                clip.sample(skeleton,x.c,0.85f+offset,TimeMode::Clamp) != SampleError::None ||
                clip.sample(skeleton,x.d,1.45f+offset,TimeMode::Clamp) != SampleError::None ||
                clip.sample(skeleton,x.out,0.65f+offset,TimeMode::Clamp) != SampleError::None)
                throw std::runtime_error("pose preparation failed");
        }
    }
    [[nodiscard]] usize sharedBytes() const noexcept {
        return skeleton.memoryBytes() + clip.memoryBytes();
    }
    [[nodiscard]] usize instanceBytes() const noexcept {
        return sizeof(Instance) + instances[0].poseHeapBytes();
    }
};

enum class Operation { Sampling, Two, Four, Hierarchy, Pipeline };
constexpr std::array<const char*,5> kNames{"sampling","two","four","hierarchy","pipeline"};
void ensure(bool success) {
    if (!success) throw std::runtime_error("hot path failed");
}
void runBatch(Scenario& s, Operation op, u64 step, int repetitions) {
    for (int repeat = 0; repeat < repetitions; ++repeat) {
        const f32 time = 0.1f + static_cast<f32>((step + static_cast<u64>(repeat))%173)*0.009f;
        const f32 weight = 0.15f + static_cast<f32>((step + static_cast<u64>(repeat))%13)*0.045f;
        for (int i = 0; i < s.characters; ++i) {
            Instance& x = s.instances[static_cast<usize>(i)];
            const f32 t = time + static_cast<f32>(i%7)*0.003f;
            switch (op) {
            case Operation::Sampling:
                ensure(s.clip.sample(s.skeleton,x.out,t,TimeMode::Loop) == SampleError::None);
                break;
            case Operation::Two:
                ensure(PoseBlender::two(s.skeleton,x.a,x.b,weight,x.out) == BlendError::None);
                break;
            case Operation::Four: {
                const std::array<WeightedPose,4> inputs{{
                    {&x.a,1},{&x.b,2},{&x.c,3},{&x.d,4+weight}}};
                ensure(PoseBlender::weighted(s.skeleton,inputs,x.out) == BlendError::None);
                break;
            }
            case Operation::Hierarchy: {
                ensure(x.out.evaluate(s.skeleton));
                break;
            }
            case Operation::Pipeline: {
                ensure(s.clip.sample(s.skeleton,x.a,t,TimeMode::Loop) == SampleError::None &&
                       s.clip.sample(s.skeleton,x.b,t+0.2f,TimeMode::Loop) == SampleError::None &&
                       s.clip.sample(s.skeleton,x.c,t+0.4f,TimeMode::Loop) == SampleError::None &&
                       s.clip.sample(s.skeleton,x.d,t+0.6f,TimeMode::Loop) == SampleError::None);
                const std::array<WeightedPose,4> inputs{{
                    {&x.a,1},{&x.b,2},{&x.c,3},{&x.d,4+weight}}};
                ensure(PoseBlender::weighted(s.skeleton,inputs,x.out) == BlendError::None &&
                       x.out.evaluate(s.skeleton));
                break;
            }
            }
        }
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }
}
void prepareHierarchy(Scenario& s, u64 step) {
    const f32 weight = 0.2f + static_cast<f32>(step%13)*0.04f;
    for (Instance& x : s.instances)
        ensure(PoseBlender::two(s.skeleton,x.a,x.b,weight,x.out) == BlendError::None);
}
[[nodiscard]] u64 checksum(const Scenario& s, Operation op) {
    u64 hash = 14695981039346656037ULL;
    for (const Instance& x : s.instances) {
        f32 value = 0;
        if (op == Operation::Hierarchy || op == Operation::Pipeline) {
            const auto model = x.out.models();
            ensure(!model.empty());
            value = model.back().m[0][3] + model[0].m[1][1];
        } else {
            const auto locals = x.out.locals();
            value = locals.back().translation.x + locals[0].rotation.w + locals[0].scale.x;
        }
        hash = (hash ^ std::bit_cast<u32>(value))*1099511628211ULL;
    }
    return hash;
}

int integerArg(int argc, char** argv, const char* name, int fallback) {
    for (int i = 1; i+1 < argc; ++i)
        if (std::string(argv[i]) == name) return std::stoi(argv[i+1]);
    return fallback;
}
std::string stringArg(int argc, char** argv, const char* name, std::string fallback) {
    for (int i = 1; i+1 < argc; ++i)
        if (std::string(argv[i]) == name) return argv[i+1];
    return fallback;
}
}

int main(int argc, char** argv) {
    try {
        const int samples = integerArg(argc,argv,"--samples",60);
        const int warmupMs = integerArg(argc,argv,"--warmup-ms",30);
        const int run = integerArg(argc,argv,"--run",1);
        const int onlyJoints = integerArg(argc,argv,"--only-joints",0);
        const int onlyCharacters = integerArg(argc,argv,"--only-characters",0);
        const std::string onlyDensity = stringArg(argc,argv,"--only-density","all");
        const std::string onlyOperation = stringArg(argc,argv,"--only-operation","all");
        const std::string csvPath = stringArg(argc,argv,"--csv","motion-raw.csv");
        const std::string metaPath = stringArg(argc,argv,"--meta","motion-meta.csv");
        if (samples < 2 || warmupMs < 1 || run < 1) return 2;
        std::ofstream csv(csvPath), meta(metaPath);
        if (!csv || !meta) return 2;
        csv << "run,joints,characters,density,operation,sample,us_per_character,checksum,hot_allocations\n";
        meta << "run,joints,characters,density,preparation_ms,shared_bytes,per_instance_bytes,total_bytes\n";
        u64 step = 0;
        int cases = 0;
        const bool reverse = run%2 == 0;
        constexpr int jointSizes[2]{77,128};
        constexpr int characterSizes[4]{1,100,500,1000};
        for (int ji = 0; ji < 2; ++ji) for (int di = 0; di < 2; ++di)
            for (int ci = 0; ci < 4; ++ci) {
                const int joints = jointSizes[reverse ? 1-ji : ji];
                const bool dense = reverse ? di == 0 : di == 1;
                const int characters = characterSizes[reverse ? 3-ci : ci];
                if ((onlyJoints && joints != onlyJoints) ||
                    (onlyCharacters && characters != onlyCharacters) ||
                    (onlyDensity != "all" && onlyDensity != (dense?"dense":"sparse"))) continue;
                const auto prepStart = Clock::now();
                Scenario scenario(joints,characters,dense);
                const auto prepEnd = Clock::now();
                const double prepMs = std::chrono::duration<double,std::milli>(prepEnd-prepStart).count();
                meta << run << ',' << joints << ',' << characters << ',' << (dense?"dense":"sparse")
                     << ',' << prepMs << ',' << scenario.sharedBytes() << ',' << scenario.instanceBytes()
                     << ',' << scenario.sharedBytes()+scenario.instanceBytes()*static_cast<usize>(characters) << '\n';
                const int repetitions = std::max(1,(256+characters-1)/characters);
                for (int oi = 0; oi < 5; ++oi) {
                    const int opIndex = reverse ? 4-oi : oi;
                    const auto op = static_cast<Operation>(opIndex);
                    if (onlyOperation != "all" && onlyOperation != kNames[static_cast<usize>(opIndex)]) continue;
                    const auto warmupStart = Clock::now();
                    do { runBatch(scenario,op,step++,repetitions); }
                    while (std::chrono::duration<double,std::milli>(Clock::now()-warmupStart).count() < warmupMs);
                    for (int sample = 0; sample < samples; ++sample) {
                        if (op == Operation::Hierarchy) prepareHierarchy(scenario,step);
                        const u64 allocBefore = g_allocations.load();
                        std::atomic_signal_fence(std::memory_order_seq_cst);
                        const auto start = Clock::now();
                        runBatch(scenario,op,step++,repetitions);
                        const auto end = Clock::now();
                        std::atomic_signal_fence(std::memory_order_seq_cst);
                        const u64 allocations = g_allocations.load()-allocBefore;
                        const u64 hash = checksum(scenario,op);
                        g_checksumSink = g_checksumSink ^ hash;
                        const double us = std::chrono::duration<double,std::micro>(end-start).count()
                                          / static_cast<double>(repetitions*characters);
                        csv << run << ',' << joints << ',' << characters << ',' << (dense?"dense":"sparse")
                            << ',' << kNames[static_cast<usize>(opIndex)] << ',' << sample << ',' << us << ','
                            << hash << ',' << allocations << '\n';
                    }
                    ++cases;
                }
            }
        std::cout << "AGI Motion baseline: " << cases << " cases, " << samples
                  << " samples/case, checksum " << g_checksumSink << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "AGI Motion baseline failed: " << e.what() << '\n';
        return 1;
    }
}
