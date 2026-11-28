#include "agi/Engine.hpp"
#include "MathWorkloads.hpp"
#include <barrier>
#include <thread>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#include <intrin.h>
#endif

namespace {

using namespace agi;

// Volatile sink preventing dead-code elimination across /O2 and LTO (/GL)
volatile u64 g_benchmarkSink = 0;

template <typename T>
inline void doNotOptimize(const T& value) noexcept {
    u64 bits = 0;
    const usize copyBytes = std::min(sizeof(T), sizeof(u64));
    std::memcpy(&bits, &value, copyBytes);
    g_benchmarkSink = (g_benchmarkSink * 1099511628211ULL) ^ bits;
#ifdef _MSC_VER
    _ReadWriteBarrier();
#endif
}

struct BenchmarkCliOptions {
    u64         seed{0xA61E0200ULL};
    u32         overrideWarmup{0};
    u32         overrideSamples{0};
    u32         width{1280};
    u32         height{720};
    bool        vsync{false};
    bool        preferWarp{false};
    std::string filter{};
    std::string jsonPath{};
    std::string csvPath{};
};

struct HardwareEnvironment {
    std::string timestampIso8601{};
    std::string osVersion{};
    std::string cpuModel{"Unknown CPU"};
    u32         physicalCores{0};
    u32         logicalCores{0};
    u32         l1DataCacheKB{0};
    u32         l2CacheKB{0};
    u32         l3CacheKB{0};
    u64         systemRamMB{0};
    u64         qpcFrequencyHz{0};

    std::string gpuAdapterName{"Not initialized"};
    bool        gpuAvailable{false};
    bool        gpuIsWarp{false};
    bool        gpuProfilingSupported{false};
    u64         gpuDedicatedVramMB{0};
    u64         gpuSharedMemoryMB{0};
    u64         gpuVramBudgetMB{0};
    u64         gpuTimestampFrequencyHz{0};

    std::string buildConfig{};
    std::string compiler{};
    bool        profilingCompiledIn{kProfilingEnabled};
    bool        ltoEnabled{false};
    std::string pgoMode{"OFF"};
};

struct DistributionStats {
    u32 sampleCount{0};
    f64 meanUs{0.0};
    f64 medianUs{0.0};
    f64 p95Us{0.0};
    f64 p99Us{0.0};
    f64 minUs{0.0};
    f64 maxUs{0.0};
    f64 stddevUs{0.0};
    f64 cvPercent{0.0};
    f64 iqrUs{0.0};
};

struct BenchmarkResult {
    std::string       name{};
    std::string       category{};
    std::string       status{"ok"}; // "ok" or "skipped"
    std::string       limitation{};
    u64               seed{0};
    u32               warmupIterations{0};
    u64               workUnitsPerSample{1};
    std::string       workUnitLabel{"ops"};

    std::vector<f64> cpuSamplesUs;
    std::vector<GpuFrameProfile> gpuSamples;
    u64 firstFrameId{0}, expectedGpuSamples{0}, missingGpuSamples{0};
    DistributionStats cpuWall{};
    f64               throughputPerSec{0.0};

    // Memory telemetry per sample
    f64               avgHeapAllocs{0.0};
    f64               avgHeapBytes{0.0};
    u64               storageBytes{0}; // Container capacity footprint after the run (storage workloads only)

    // Optional CPU profiler internal breakdown (microseconds mean per sample)
    bool              hasPhysicsBreakdown{false};
    f64               cpuBroadphaseMeanUs{0.0};
    f64               cpuNarrowphaseMeanUs{0.0};
    f64               cpuSolverMeanUs{0.0};

    // Optional GPU & Render telemetry
    bool              hasGraphicsMetrics{false};
    DistributionStats gpuFrame{};
    f64               gpuShadowMeanUs{0.0};
    f64               gpuForwardMeanUs{0.0};
    f64               cpuShadowRecordMeanUs{0.0};
    f64               cpuForwardRecordMeanUs{0.0};
    usize             uploadArenaUsedBytes{0};
    usize             uploadArenaCapacityBytes{0};
    u64               vramUsageBytes{0};
    u64               vramBudgetBytes{0};
    u32               srvUsed{0};
    u32               dsvUsed{0};
    u32               drawCallsPerFrame{0};
    u32               trianglesPerFrame{0};
    u32               uploadAllocationsPerFrame{0}; // arena allocations of the last frame (v0.3)
    u32               transformBuildsPerFrame{0};   // world+normal pairs (v0.3)
    u32               geometryBindsPerFrame{0};     // vertex+index buffer bindings sent (schema 4)
    u32               textureBindsPerFrame{0};      // albedo descriptor tables sent (schema 4)
};

[[nodiscard]] f64 computePercentileSorted(const std::vector<f64>& sorted, f64 p) noexcept {
    if (sorted.empty()) {
        return 0.0;
    }
    if (sorted.size() == 1u) {
        return sorted[0];
    }
    const f64 clamped = std::clamp(p, 0.0, 1.0);
    const f64 pos     = clamped * static_cast<f64>(sorted.size() - 1u);
    const auto lo     = static_cast<usize>(std::floor(pos));
    const auto hi     = static_cast<usize>(std::ceil(pos));
    const f64 frac    = pos - static_cast<f64>(lo);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * frac;
}

[[nodiscard]] DistributionStats analyzeSamples(const std::vector<f64>& rawSamplesUs) {
    DistributionStats out{};
    if (rawSamplesUs.empty()) {
        return out;
    }

    std::vector<f64> sorted = rawSamplesUs;
    std::sort(sorted.begin(), sorted.end());

    out.sampleCount = static_cast<u32>(sorted.size());
    const f64 sum   = std::accumulate(sorted.begin(), sorted.end(), 0.0);
    out.meanUs      = sum / static_cast<f64>(sorted.size());
    out.medianUs    = computePercentileSorted(sorted, 0.50);
    out.p95Us       = computePercentileSorted(sorted, 0.95);
    out.p99Us       = computePercentileSorted(sorted, 0.99);
    out.minUs       = sorted.front();
    out.maxUs       = sorted.back();
    out.iqrUs       = computePercentileSorted(sorted, 0.75) - computePercentileSorted(sorted, 0.25);

    if (sorted.size() > 1u) {
        f64 sqDiffSum = 0.0;
        for (f64 v : sorted) {
            const f64 d = v - out.meanUs;
            sqDiffSum += d * d;
        }
        out.stddevUs = std::sqrt(sqDiffSum / static_cast<f64>(sorted.size() - 1u));
    }
    out.cvPercent = (out.meanUs > 1.0e-9) ? (100.0 * out.stddevUs / out.meanUs) : 0.0;
    return out;
}

std::string currentIso8601Utc() {
    const auto now        = std::chrono::system_clock::now();
    const std::time_t raw = std::chrono::system_clock::to_time_t(now);
    std::tm utcTm{};
#ifdef _WIN32
    gmtime_s(&utcTm, &raw);
#else
    gmtime_r(&raw, &utcTm);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  utcTm.tm_year + 1900, utcTm.tm_mon + 1, utcTm.tm_mday,
                  utcTm.tm_hour, utcTm.tm_min, utcTm.tm_sec);
    return buf;
}

HardwareEnvironment queryHardwareEnvironment() {
    HardwareEnvironment env{};
    env.timestampIso8601 = currentIso8601Utc();
    env.qpcFrequencyHz   = CpuProfiler::tickFrequencyHz();

#ifdef AGI_BUILD_CONFIG_STR
    env.buildConfig = AGI_BUILD_CONFIG_STR;
#else
    env.buildConfig = "Unknown";
#endif

#ifdef _MSC_FULL_VER
    env.compiler = std::format("MSVC {}", _MSC_FULL_VER);
#elif defined(__clang__)
    env.compiler = std::format("Clang {}.{}.{}", __clang_major__, __clang_minor__, __clang_patchlevel__);
#elif defined(__GNUC__)
    env.compiler = std::format("GCC {}.{}.{}", __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
#else
    env.compiler = "Unknown C++20 Compiler";
#endif

#ifdef AGI_LTO_ENABLED
    env.ltoEnabled = (AGI_LTO_ENABLED != 0);
#endif
#ifdef AGI_PGO_MODE_STR
    env.pgoMode = AGI_PGO_MODE_STR;
#endif

#ifdef _WIN32
    // CPU Brand String via CPUID
    int cpuInfo[4]{};
    __cpuid(cpuInfo, static_cast<int>(0x80000000u));
    const auto maxExtId = static_cast<unsigned int>(cpuInfo[0]);
    if (maxExtId >= 0x80000004u) {
        char brand[64]{};
        __cpuid(reinterpret_cast<int*>(brand + 0),  static_cast<int>(0x80000002u));
        __cpuid(reinterpret_cast<int*>(brand + 16), static_cast<int>(0x80000003u));
        __cpuid(reinterpret_cast<int*>(brand + 32), static_cast<int>(0x80000004u));
        std::string s(brand);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) {
            s.pop_back();
        }
        const usize firstNonSpace = s.find_first_not_of(' ');
        if (firstNonSpace != std::string::npos) {
            s.erase(0, firstNonSpace);
        }
        if (!s.empty()) {
            env.cpuModel = s;
        }
    }

    // Logical & Physical Cores + L1/L2/L3 Cache Hierarchy
    SYSTEM_INFO sysInfo{};
    GetSystemInfo(&sysInfo);
    env.logicalCores = sysInfo.dwNumberOfProcessors;

    DWORD bufferBytes = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &bufferBytes);
    if (bufferBytes > 0) {
        std::vector<u8> rawBuf(bufferBytes);
        auto* infoBase = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(rawBuf.data());
        if (GetLogicalProcessorInformationEx(RelationAll, infoBase, &bufferBytes)) {
            usize offset = 0;
            u32 physCores = 0;
            u32 maxL1D    = 0;
            u32 maxL2     = 0;
            u32 totalL3   = 0;
            while (offset < bufferBytes) {
                const auto* cur = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
                    rawBuf.data() + offset);
                if (cur->Size == 0) {
                    break;
                }
                if (cur->Relationship == RelationProcessorCore) {
                    ++physCores;
                } else if (cur->Relationship == RelationCache) {
                    const CACHE_RELATIONSHIP& c = cur->Cache;
                    const u32 sizeKB = static_cast<u32>(c.CacheSize / 1024u);
                    if (c.Level == 1 && (c.Type == CacheData || c.Type == CacheUnified)) {
                        maxL1D = std::max(maxL1D, sizeKB);
                    } else if (c.Level == 2) {
                        maxL2 = std::max(maxL2, sizeKB);
                    } else if (c.Level == 3) {
                        totalL3 += sizeKB;
                    }
                }
                offset += cur->Size;
            }
            env.physicalCores = physCores;
            env.l1DataCacheKB = maxL1D;
            env.l2CacheKB     = maxL2;
            env.l3CacheKB     = totalL3;
        }
    }

    // Physical System RAM
    MEMORYSTATUSEX memStat{};
    memStat.dwLength = sizeof(memStat);
    if (GlobalMemoryStatusEx(&memStat)) {
        env.systemRamMB = static_cast<u64>(memStat.ullTotalPhys / (1024ULL * 1024ULL));
    }

    // Real Windows OS Version via RtlGetVersion
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        const auto fn = reinterpret_cast<RtlGetVersionFn>(
            reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
        if (fn != nullptr) {
            RTL_OSVERSIONINFOW osvi{};
            osvi.dwOSVersionInfoSize = sizeof(osvi);
            if (fn(&osvi) == 0) {
                env.osVersion = std::format(
                    "Windows {}.{}.{}", osvi.dwMajorVersion, osvi.dwMinorVersion, osvi.dwBuildNumber);
            }
        }
    }
    if (env.osVersion.empty()) {
        env.osVersion = "Windows (Win32)";
    }
#endif

    return env;
}

std::string jsonEscape(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8u);
    for (char c : input) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string csvEscape(std::string_view input) {
    if (input.find_first_of(",\"\n\r") == std::string_view::npos) {
        return std::string(input);
    }
    std::string out = "\"";
    for (char c : input) {
        if (c == '"') {
            out += "\"\"";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

template <typename SetupFn, typename StepFn>
BenchmarkResult runCpuBenchmark(
    std::string name,
    std::string category,
    u64 seed,
    u32 defaultWarmup,
    u32 defaultSamples,
    u64 workUnitsPerSample,
    std::string workUnitLabel,
    const BenchmarkCliOptions& cli,
    SetupFn&& setupFn,
    StepFn&& stepFn,
    const std::function<void()>& observeFn = {},
    const std::function<void()>& prepareFn = {}) {

    const u32 warmup  = (cli.overrideWarmup > 0u)  ? cli.overrideWarmup  : defaultWarmup;
    const u32 samples = (cli.overrideSamples > 0u) ? cli.overrideSamples : defaultSamples;

    setupFn();

    // prepareFn runs before every warmup iteration and sample, outside the timed
    // interval and outside the allocation snapshot (per-sample state reset).
    for (u32 w = 0; w < warmup; ++w) {
        if (prepareFn) prepareFn();
        CpuProfiler::beginFrame();
        stepFn();
        if (observeFn) observeFn();
        CpuProfiler::endFrame();
    }

    std::vector<f64> sampleDurationsUs;
    sampleDurationsUs.reserve(samples);

    u64 totalAllocs = 0;
    u64 totalBytes  = 0;

    for (u32 s = 0; s < samples; ++s) {
        if (prepareFn) prepareFn();
        CpuProfiler::beginFrame();
        const CpuMemorySnapshot memBefore = MemoryTracker::captureSnapshot();
        const u64 t0                      = CpuProfiler::readTicks();

        stepFn();

        const u64 t1                     = CpuProfiler::readTicks();
        const CpuMemoryDelta memDelta    = MemoryTracker::diff(memBefore, MemoryTracker::captureSnapshot());
        const u64 elapsedTicks           = (t1 >= t0) ? (t1 - t0) : 0u;
        if (observeFn) observeFn();
        CpuProfiler::endFrame();

        sampleDurationsUs.push_back(CpuProfiler::ticksToMicroseconds(elapsedTicks));
        totalAllocs += memDelta.allocations;
        totalBytes  += memDelta.bytesAllocated;
    }

    BenchmarkResult res{};
    res.name               = std::move(name);
    res.category           = std::move(category);
    res.status             = "ok";
    res.seed               = seed;
    res.warmupIterations   = warmup;
    res.workUnitsPerSample = workUnitsPerSample;
    res.workUnitLabel      = std::move(workUnitLabel);
    res.cpuWall            = analyzeSamples(sampleDurationsUs);
    res.cpuSamplesUs       = sampleDurationsUs;
    res.avgHeapAllocs      = static_cast<f64>(totalAllocs) / static_cast<f64>(samples);
    res.avgHeapBytes       = static_cast<f64>(totalBytes)  / static_cast<f64>(samples);

    if (res.cpuWall.meanUs > 1.0e-9) {
        res.throughputPerSec = (static_cast<f64>(workUnitsPerSample) * 1000000.0) / res.cpuWall.meanUs;
    }
    return res;
}

bool shouldRunBenchmark(std::string_view name, const BenchmarkCliOptions& cli) {
    if (cli.filter.empty()) {
        return true;
    }
    return name.find(cli.filter) != std::string_view::npos;
}

// Same resident threads, workload and barriers for instrumented/control variants.
// Timed interval excludes publication, collection and barriers; max worker duration
// is batch latency, not the sum of CPU work or end-to-end frame latency.
void registerProfilerBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    for (u32 workers : {1u, 2u, 4u, 8u}) {
        for (bool instrumented : {false, true}) {
            const std::string name = std::format("profiler.scopes_1k_{}w_{}_v1", workers, instrumented ? "on" : "off");
            if (!shouldRunBenchmark(name, cli)) continue;
            const u32 warmup = cli.overrideWarmup ? cli.overrideWarmup : 25;
            const u32 samples = cli.overrideSamples ? cli.overrideSamples : 1000;
            std::barrier sync(static_cast<std::ptrdiff_t>(workers + 1));
            std::array<u64, 8> durations{};
            std::vector<std::thread> threads;
            std::vector<f64> times;
            times.reserve(samples);
            auto runWorker = [&]<bool Enabled>(u32 worker) {
                volatile u64 value = cli.seed + worker;
                for (u32 f = 0; f < warmup + samples; ++f) {
                    sync.arrive_and_wait();
                    CpuProfiler::beginThreadEpoch(CpuProfiler::currentEpoch());
                    const u64 t0 = CpuProfiler::readTicks();
                    for (u32 i = 0; i < 1000; ++i) {
                        if constexpr (Enabled) {
                            AGI_PROFILE_SCOPE(ProfileZoneId::SceneUpdate);
                            value = value * 1664525u + 1013904223u;
                        } else value = value * 1664525u + 1013904223u;
                    }
                    durations[worker] = CpuProfiler::readTicks() - t0;
                    CpuProfiler::publishThread();
                    sync.arrive_and_wait();
                }
            };
            for (u32 w = 0; w < workers; ++w) threads.emplace_back([&, w] {
                if (instrumented) runWorker.template operator()<true>(w);
                else runWorker.template operator()<false>(w);
            });
            CpuProfiler::resetHistory();
            for (u32 f = 0; f < warmup + samples; ++f) {
                CpuProfiler::beginFrame();
                sync.arrive_and_wait(); sync.arrive_and_wait();
                CpuProfiler::endFrame();
                if (f >= warmup) times.push_back(CpuProfiler::ticksToMicroseconds(*std::max_element(durations.begin(), durations.begin() + workers)));
            }
            for (auto& thread : threads) thread.join();
            BenchmarkResult result{};
            result.name = name; result.category = "profiler"; result.seed = cli.seed;
            result.warmupIterations = warmup; result.workUnitsPerSample = workers * 1000;
            result.workUnitLabel = "scopes"; result.cpuWall = analyzeSamples(times);
            result.cpuSamplesUs = std::move(times);
            if (CpuProfiler::droppedScopeCount()) result.status = "failed";
            results.push_back(std::move(result));
        }
    }
}

// ============================================================================
// 1. Math & Transform Benchmarks
// ============================================================================
void registerMathBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    using namespace agi::math;
    constexpr usize kBatchCount = 1000;

    if (shouldRunBenchmark("math.mat4_multiply_1k_v2", cli)) {
        std::vector<Mat4> matsA(kBatchCount);
        std::vector<Mat4> matsB(kBatchCount), output(kBatchCount);

        results.push_back(runCpuBenchmark(
            "math.mat4_multiply_1k_v2", "math", cli.seed, 25, 120, kBatchCount, "mat4_muls", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x101ULL);
                std::uniform_real_distribution<f32> posDist(-25.0f, 25.0f);
                std::uniform_real_distribution<f32> angDist(-kPi, kPi);
                std::uniform_real_distribution<f32> sclDist(0.25f, 3.5f);
                for (usize i = 0; i < kBatchCount; ++i) {
                    Transform ta{}, tb{};
                    ta.position = {posDist(rng), posDist(rng), posDist(rng)};
                    ta.rotation = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    ta.scale    = {sclDist(rng), sclDist(rng), sclDist(rng)};
                    tb.position = {posDist(rng), posDist(rng), posDist(rng)};
                    tb.rotation = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    tb.scale    = {sclDist(rng), sclDist(rng), sclDist(rng)};
                    matsA[i]    = ta.worldMatrix();
                    matsB[i]    = tb.worldMatrix();
                }
            },
            [&] {
                bench::multiply(matsA.data(), matsB.data(), output.data(), kBatchCount);
            }, [&] { doNotOptimize(bench::consume(output.data(), output.size() * sizeof(Mat4)));
            }
        ));
    }

    if (shouldRunBenchmark("math.mat4_inverse_1k_v2", cli)) {
        std::vector<Mat4> mats(kBatchCount), output(kBatchCount);

        results.push_back(runCpuBenchmark(
            "math.mat4_inverse_1k_v2", "math", cli.seed, 25, 120, kBatchCount, "mat4_invs", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x102ULL);
                std::uniform_real_distribution<f32> posDist(-20.0f, 20.0f);
                std::uniform_real_distribution<f32> angDist(-kPi, kPi);
                std::uniform_real_distribution<f32> sclDist(0.4f, 2.5f);
                for (usize i = 0; i < kBatchCount; ++i) {
                    Transform t{};
                    t.position = {posDist(rng), posDist(rng), posDist(rng)};
                    t.rotation = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    t.scale    = {sclDist(rng), sclDist(rng), sclDist(rng)};
                    mats[i]    = t.worldMatrix();
                }
            },
            [&] {
                bench::inverse(mats.data(), output.data(), kBatchCount);
            }, [&] { doNotOptimize(bench::consume(output.data(), output.size() * sizeof(Mat4)));
            }
        ));
    }

    if (shouldRunBenchmark("math.quat_rotate_and_mat3_1k_v2", cli)) {
        std::vector<Quat> quats(kBatchCount);
        std::vector<Vec3> vecs(kBatchCount), rotated(kBatchCount);
        std::vector<Mat3> matrix(kBatchCount);

        results.push_back(runCpuBenchmark(
            "math.quat_rotate_and_mat3_1k_v2", "math", cli.seed, 25, 120, kBatchCount, "quat_ops", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x103ULL);
                std::uniform_real_distribution<f32> angDist(-kPi, kPi);
                std::uniform_real_distribution<f32> vecDist(-10.0f, 10.0f);
                for (usize i = 0; i < kBatchCount; ++i) {
                    quats[i] = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    vecs[i]  = {vecDist(rng), vecDist(rng), vecDist(rng)};
                }
            },
            [&] {
                bench::quaternion(quats.data(), vecs.data(), rotated.data(), matrix.data(), kBatchCount);
            }, [&] {
                doNotOptimize(bench::consume(rotated.data(), rotated.size() * sizeof(Vec3)));
                doNotOptimize(bench::consume(matrix.data(), matrix.size() * sizeof(Mat3)));
            }
        ));
    }

    if (shouldRunBenchmark("math.transform_world_and_normal_1k_v2", cli)) {
        std::vector<Transform> transforms(kBatchCount);
        std::vector<Mat4> world(kBatchCount), normal(kBatchCount);

        results.push_back(runCpuBenchmark(
            "math.transform_world_and_normal_1k_v2", "math", cli.seed, 25, 120, kBatchCount, "transforms", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x104ULL);
                std::uniform_real_distribution<f32> posDist(-50.0f, 50.0f);
                std::uniform_real_distribution<f32> angDist(-kPi, kPi);
                std::uniform_real_distribution<f32> sclDist(0.5f, 3.0f);
                for (usize i = 0; i < kBatchCount; ++i) {
                    transforms[i].position = {posDist(rng), posDist(rng), posDist(rng)};
                    transforms[i].rotation = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    transforms[i].scale    = {sclDist(rng), sclDist(rng), sclDist(rng)};
                }
            },
            [&] {
                bench::transform(transforms.data(), world.data(), normal.data(), kBatchCount);
            }, [&] {
                doNotOptimize(bench::consume(world.data(), world.size() * sizeof(Mat4)));
                doNotOptimize(bench::consume(normal.data(), normal.size() * sizeof(Mat4)));
            }
        ));
    }

    // v0.3: world matrix only, same inputs as the world+normal workload (salt 0x104).
    if (shouldRunBenchmark("math.transform_world_only_1k_v1", cli)) {
        std::vector<Transform> transforms(kBatchCount);
        std::vector<Mat4> world(kBatchCount);

        results.push_back(runCpuBenchmark(
            "math.transform_world_only_1k_v1", "math", cli.seed, 25, 120, kBatchCount, "transforms", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x104ULL);
                std::uniform_real_distribution<f32> posDist(-50.0f, 50.0f);
                std::uniform_real_distribution<f32> angDist(-kPi, kPi);
                std::uniform_real_distribution<f32> sclDist(0.5f, 3.0f);
                for (usize i = 0; i < kBatchCount; ++i) {
                    transforms[i].position = {posDist(rng), posDist(rng), posDist(rng)};
                    transforms[i].rotation = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    transforms[i].scale    = {sclDist(rng), sclDist(rng), sclDist(rng)};
                }
            },
            [&] {
                bench::transformWorld(transforms.data(), world.data(), kBatchCount);
            }, [&] {
                doNotOptimize(bench::consume(world.data(), world.size() * sizeof(Mat4)));
            }
        ));
    }

    // v0.3.0 closure: both matrices through the combined API the renderer uses
    // (one quaternion normalization per transform). Same inputs (salt 0x104)
    // and same outputs as math.transform_world_and_normal_1k_v2, which keeps
    // measuring the two separate calls.
    if (shouldRunBenchmark("math.transform_world_and_normal_combined_1k_v1", cli)) {
        std::vector<Transform> transforms(kBatchCount);
        std::vector<Mat4> world(kBatchCount), normal(kBatchCount);

        results.push_back(runCpuBenchmark(
            "math.transform_world_and_normal_combined_1k_v1", "math", cli.seed, 25, 120, kBatchCount, "transforms", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x104ULL);
                std::uniform_real_distribution<f32> posDist(-50.0f, 50.0f);
                std::uniform_real_distribution<f32> angDist(-kPi, kPi);
                std::uniform_real_distribution<f32> sclDist(0.5f, 3.0f);
                for (usize i = 0; i < kBatchCount; ++i) {
                    transforms[i].position = {posDist(rng), posDist(rng), posDist(rng)};
                    transforms[i].rotation = Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                    transforms[i].scale    = {sclDist(rng), sclDist(rng), sclDist(rng)};
                }
            },
            [&] {
                bench::transformCombined(transforms.data(), world.data(), normal.data(), kBatchCount);
            }, [&] {
                doNotOptimize(bench::consume(world.data(), world.size() * sizeof(Mat4)));
                doNotOptimize(bench::consume(normal.data(), normal.size() * sizeof(Mat4)));
            }
        ));
    }
}

// ============================================================================
// Identity-storage adapters (v0.3 workloads). Only these functions depend on
// the identity API; v0.3.0 changes their bodies, never the workloads, so the
// before/after measurements share seed, counts, order and observation.
// ============================================================================
namespace storage_api {
using EntityKey = EntityHandle;
using BodyKey   = BodyHandle;

inline EntityKey createEntity(Scene& scene) {
    return scene.createEntity(std::string{});
}
[[nodiscard]] inline const Entity* findEntity(const Scene& scene, EntityKey key) {
    return scene.get(key);
}
[[nodiscard]] inline Entity* findEntityMut(Scene& scene, EntityKey key) {
    return scene.get(key);
}
// Identities that are not alive. v0.3: alternating stale generations (an
// entity destroyed and its slot reused by a new one; live count unchanged)
// and out-of-range indices. v0.2.2 used never-issued monotonic ids.
[[nodiscard]] inline std::vector<EntityKey> makeMissingEntityKeys(Scene& scene, usize count) {
    const usize live = scene.entityCount();
    const usize staleCount = std::min(count - count / 2u, live);
    std::vector<EntityKey> stale;
    stale.reserve(staleCount);
    for (usize i = 0; i < staleCount; ++i) {
        stale.push_back(scene.handleAt((i * live) / staleCount));
    }
    for (const EntityKey victim : stale) {
        scene.destroyEntity(victim);
        scene.createEntity(std::string{}); // LIFO reuse: same index, newer generation
    }
    std::vector<EntityKey> keys;
    keys.reserve(count);
    const u32 slots = static_cast<u32>(scene.entityStore().slotCount());
    for (usize i = 0; i < count; ++i) {
        if (i % 2u == 0u && i / 2u < stale.size()) {
            keys.push_back(stale[i / 2u]);
        } else {
            keys.push_back(EntityKey{slots + static_cast<u32>(i), 1u});
        }
    }
    return keys;
}
[[nodiscard]] inline u64 sceneStorageBytes(const Scene& scene) {
    return static_cast<u64>(scene.entityStorageBytes());
}

inline BodyKey createBody(PhysicsWorld& world, const math::Vec3& pos, EntityKey link) {
    return world.createBody(
        BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(),
        pos, math::Quat::identity(), link);
}
[[nodiscard]] inline const RigidBody* findBody(const PhysicsWorld& world, BodyKey key) {
    return world.getBody(key);
}
inline void removeBody(PhysicsWorld& world, BodyKey key) {
    world.removeBody(key);
}
// External pose edit through the teleport API (marks the pose changed).
inline void moveBody(PhysicsWorld& world, BodyKey key, const math::Vec3& delta) {
    if (const RigidBody* body = world.getBody(key)) {
        world.teleportBody(key, body->position + delta, body->rotation);
    }
}
// Copies every linked pose (the semantics of scene.physics_sync_1024).
inline void syncAll(PhysicsWorld& world, Scene& scene) {
    world.syncToSceneFull(scene);
}
// Copies the poses that changed since the last sync (ADR 0004).
inline void syncChanged(PhysicsWorld& world, Scene& scene) {
    world.syncToScene(scene);
}
[[nodiscard]] inline u64 worldStorageBytes(const PhysicsWorld& world) {
    return static_cast<u64>(world.bodyStorageBytes());
}
} // namespace storage_api

// ============================================================================
// 2. Scene Lookup & Physics-to-Scene Synchronization Benchmarks
// ============================================================================
void registerSceneBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    auto addIdLookupBench = [&](const char* benchName, usize entityCount, u32 warmup, u32 samples, u64 salt) {
        if (!shouldRunBenchmark(benchName, cli)) {
            return;
        }
        Scene scene{};
        std::vector<EntityHandle> lookupOrder;

        results.push_back(runCpuBenchmark(
            benchName, "scene", cli.seed, warmup, samples, entityCount, "id_lookups", cli,
            [&] {
                scene = Scene{};
                lookupOrder.clear();
                lookupOrder.reserve(entityCount);
                for (usize i = 0; i < entityCount; ++i) {
                    const EntityHandle h = scene.createEntity(std::format("Entity_{}", i));
                    scene.get(h)->transform.position = {static_cast<f32>(i), 1.0f, -static_cast<f32>(i)};
                    lookupOrder.push_back(h);
                }
                std::mt19937_64 rng(cli.seed ^ salt);
                std::shuffle(lookupOrder.begin(), lookupOrder.end(), rng);
            },
            [&] {
                f32 sumX = 0.0f;
                for (const EntityHandle id : lookupOrder) {
                    if (const Entity* e = scene.get(id)) {
                        sumX += e->transform.position.x;
                    }
                }
                doNotOptimize(sumX);
            }
        ));
    };

    addIdLookupBench("scene.find_entity_by_id_256",  256,  25, 120, 0x201ULL);
    addIdLookupBench("scene.find_entity_by_id_2048", 2048, 20, 100, 0x202ULL);

    if (shouldRunBenchmark("scene.find_entity_by_name_512", cli)) {
        constexpr usize kCount = 512;
        Scene scene{};
        std::vector<std::string> queryNames;

        results.push_back(runCpuBenchmark(
            "scene.find_entity_by_name_512", "scene", cli.seed, 20, 100, kCount, "name_lookups", cli,
            [&] {
                scene = Scene{};
                queryNames.clear();
                queryNames.reserve(kCount);
                for (usize i = 0; i < kCount; ++i) {
                    std::string name = std::format("SceneObject_Node_{:04}", i);
                    Entity& e        = *scene.get(scene.createEntity(name));
                    e.transform.position.y = static_cast<f32>(i) * 0.5f;
                    queryNames.push_back(std::move(name));
                }
                std::mt19937_64 rng(cli.seed ^ 0x203ULL);
                std::shuffle(queryNames.begin(), queryNames.end(), rng);
            },
            [&] {
                f32 sumY = 0.0f;
                for (const std::string& q : queryNames) {
                    if (const Entity* e = scene.findEntityByName(q)) {
                        sumY += e->transform.position.y;
                    }
                }
                doNotOptimize(sumY);
            }
        ));
    }

    if (shouldRunBenchmark("scene.physics_sync_1024", cli)) {
        constexpr usize kBodyCount = 1024;
        Scene scene{};
        PhysicsWorld world{};

        results.push_back(runCpuBenchmark(
            "scene.physics_sync_1024", "scene", cli.seed, 20, 100, kBodyCount, "synced_bodies", cli,
            [&] {
                scene = Scene{};
                world.clear();
                std::vector<EntityHandle> entityIds;
                entityIds.reserve(kBodyCount);
                for (usize i = 0; i < kBodyCount; ++i) {
                    entityIds.push_back(scene.createEntity(std::format("LinkedEnt_{}", i)));
                }
                // Deterministic shuffled linkage representing dynamic spawn/despawn order
                std::mt19937_64 rng(cli.seed ^ 0x204ULL);
                std::shuffle(entityIds.begin(), entityIds.end(), rng);
                for (usize i = 0; i < kBodyCount; ++i) {
                    world.createBody(
                        BodyType::Dynamic,
                        Collider::makeBox({0.5f, 0.5f, 0.5f}),
                        PhysicsMaterial::wood(),
                        {static_cast<f32>(i) * 0.25f, 2.0f, 0.0f},
                        math::Quat::identity(),
                        entityIds[i]
                    );
                }
            },
            [&] {
                storage_api::syncAll(world, scene); // copies all 1024 linked poses, as in v0.2
                doNotOptimize(scene.entities().back().transform.position.x);
            }
        ));
    }

    // Change-ratio sync family (v0.3): N linked dynamic bodies, shuffled linkage;
    // before each sample (untimed) M = round(N * pct / 100) bodies receive an
    // external pose edit selected by a rotating window over a seeded order.
    // Timed: syncing changed poses. Observed (untimed): sum of all entity x.
    auto addDirtySyncBench = [&](usize bodyCount, u32 percent, u32 warmup, u32 samples, u64 salt) {
        const std::string benchName = std::format("scene.physics_sync_{}_dirty{:03}_v1", bodyCount, percent);
        if (!shouldRunBenchmark(benchName, cli)) {
            return;
        }
        Scene scene{};
        PhysicsWorld world{};
        std::vector<storage_api::BodyKey> bodyKeys;
        std::vector<usize> editOrder;
        usize window = 0;
        const usize editsPerSample = (bodyCount * percent + 50u) / 100u;
        f32 sign = 1.0f;

        BenchmarkResult res = runCpuBenchmark(
            benchName, "scene_sync", cli.seed, warmup, samples, bodyCount, "linked_bodies", cli,
            [&] {
                std::vector<storage_api::EntityKey> entityKeys;
                entityKeys.reserve(bodyCount);
                for (usize i = 0; i < bodyCount; ++i) {
                    entityKeys.push_back(storage_api::createEntity(scene));
                }
                std::mt19937_64 rng(cli.seed ^ salt);
                std::shuffle(entityKeys.begin(), entityKeys.end(), rng);
                bodyKeys.reserve(bodyCount);
                for (usize i = 0; i < bodyCount; ++i) {
                    bodyKeys.push_back(storage_api::createBody(
                        world, {static_cast<f32>(i) * 0.25f, 2.0f, 0.0f}, entityKeys[i]));
                }
                editOrder.resize(bodyCount);
                std::iota(editOrder.begin(), editOrder.end(), usize{0});
                std::shuffle(editOrder.begin(), editOrder.end(), rng);
                storage_api::syncAll(world, scene); // initial placement, untimed
            },
            [&] {
                storage_api::syncChanged(world, scene);
            },
            [&] {
                f32 sum = 0.0f;
                for (const Entity& e : scene.entities()) {
                    sum += e.transform.position.x;
                }
                doNotOptimize(sum);
            },
            [&] {
                for (usize k = 0; k < editsPerSample; ++k) {
                    const usize idx = editOrder[(window + k) % bodyCount];
                    storage_api::moveBody(world, bodyKeys[idx], {0.001f * sign, 0.0f, 0.0f});
                }
                window = (window + editsPerSample) % bodyCount;
                sign   = -sign;
            });
        res.storageBytes = storage_api::worldStorageBytes(world) + storage_api::sceneStorageBytes(scene);
        results.push_back(std::move(res));
    };

    for (u32 pct : {0u, 1u, 10u, 50u, 100u}) {
        addDirtySyncBench(1024, pct, 20, 100, 0x205ULL);
    }
    for (u32 pct : {0u, 1u, 10u, 50u, 100u}) {
        addDirtySyncBench(8192, pct, 5, 40, 0x206ULL);
    }
}

// ============================================================================
// 2b. Identity storage scaling (v0.3): lookup, iteration, creation and churn
// across working sets from L1-resident to larger than L3. K = 4096 queries per
// sample regardless of N, so per-query cost is comparable across scales.
// ============================================================================
void registerStorageBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    constexpr usize kQueries = 4096;
    constexpr usize kChurn   = 128;
    struct Scale { usize n; u32 warmup; u32 samples; };
    constexpr Scale kScales[] = {
        {128, 20, 200}, {512, 20, 200}, {2048, 10, 100},
        {8192, 5, 50}, {32768, 3, 20}, {131072, 2, 10},
        // v0.3-only scale: 524288 x 144 B entities (75 MB) and 240 B bodies
        // exceed the 32 MB L3 of the reference CPU. No v0.2.2 counterpart (the
        // linear scan would take ~1 s per sample).
        {524288, 2, 10},
    };

    for (const Scale& sc : kScales) {
        const usize n = sc.n;

        // Random, sequential and missing lookups share one populated scene.
        auto lookupBench = [&](const char* kind, u64 salt) {
            const std::string benchName = std::format("scene.lookup_{}_{}_v1", kind, n);
            if (!shouldRunBenchmark(benchName, cli)) {
                return;
            }
            Scene scene{};
            std::vector<storage_api::EntityKey> queries;
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, kQueries, "lookups", cli,
                [&] {
                    std::vector<storage_api::EntityKey> keys;
                    keys.reserve(n);
                    for (usize i = 0; i < n; ++i) {
                        keys.push_back(storage_api::createEntity(scene));
                    }
                    for (usize i = 0; i < n; ++i) {
                        if (Entity* e = storage_api::findEntityMut(scene, keys[i])) {
                            e->transform.position = {static_cast<f32>(i), 1.0f, 0.5f};
                        }
                    }
                    std::mt19937_64 rng(cli.seed ^ salt ^ n);
                    queries.reserve(kQueries);
                    const std::string_view k = kind;
                    if (k == "random") {
                        std::uniform_int_distribution<usize> pick(0, n - 1);
                        for (usize q = 0; q < kQueries; ++q) queries.push_back(keys[pick(rng)]);
                    } else if (k == "sequential") {
                        for (usize q = 0; q < kQueries; ++q) {
                            queries.push_back(keys[n >= kQueries ? (q * n) / kQueries : q % n]);
                        }
                    } else {
                        queries = storage_api::makeMissingEntityKeys(scene, kQueries);
                    }
                },
                [&] {
                    f32 sum  = 0.0f;
                    u32 hits = 0;
                    for (const storage_api::EntityKey key : queries) {
                        if (const Entity* e = storage_api::findEntity(scene, key)) {
                            sum += e->transform.position.x;
                            ++hits;
                        }
                    }
                    doNotOptimize(sum);
                    doNotOptimize(hits);
                });
            res.storageBytes = storage_api::sceneStorageBytes(scene);
            results.push_back(std::move(res));
        };
        lookupBench("random", 0x210ULL);
        lookupBench("sequential", 0x211ULL);
        lookupBench("missing", 0x212ULL);

        if (const std::string benchName = std::format("scene.iterate_dense_{}_v1", n); shouldRunBenchmark(benchName, cli)) {
            Scene scene{};
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, n, "entities", cli,
                [&] {
                    for (usize i = 0; i < n; ++i) {
                        storage_api::createEntity(scene);
                    }
                    f32 x = 0.0f;
                    for (Entity& e : scene.entities()) {
                        e.transform.position = {x, 0.5f * x, 1.0f};
                        x += 1.0f;
                    }
                },
                [&] {
                    f32 sum = 0.0f;
                    for (const Entity& e : scene.entities()) {
                        sum += e.transform.position.x + e.transform.position.y;
                    }
                    doNotOptimize(sum);
                });
            res.storageBytes = storage_api::sceneStorageBytes(scene);
            results.push_back(std::move(res));
        }

        // v0.3.0 closure: same scene, loop and observation as iterate_dense_*_v1
        // under a stationary protocol. The first ~1 ms of streaming over a
        // working set larger than L2 runs ~1.5x slower on the reference CPU
        // regardless of code version, stride or allocation history, and the
        // _v1 window (3 + 20 passes at 32768) sits inside that transient, so
        // its median depends on where the step falls. _v2 warms up for several
        // milliseconds and takes enough samples for a meaningful tail. _v1 is
        // kept unchanged as history; do not gate on it.
        if (const std::string benchName = std::format("scene.iterate_dense_{}_v2", n); shouldRunBenchmark(benchName, cli)) {
            const u32 warmupV2  = n <= 8192u ? 512u : n <= 32768u ? 128u : n <= 131072u ? 32u : 8u;
            const u32 samplesV2 = n <= 32768u ? 200u : n <= 131072u ? 50u : 20u;
            Scene scene{};
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, warmupV2, samplesV2, n, "entities", cli,
                [&] {
                    for (usize i = 0; i < n; ++i) {
                        storage_api::createEntity(scene);
                    }
                    f32 x = 0.0f;
                    for (Entity& e : scene.entities()) {
                        e.transform.position = {x, 0.5f * x, 1.0f};
                        x += 1.0f;
                    }
                },
                [&] {
                    f32 sum = 0.0f;
                    for (const Entity& e : scene.entities()) {
                        sum += e.transform.position.x + e.transform.position.y;
                    }
                    doNotOptimize(sum);
                });
            res.storageBytes = storage_api::sceneStorageBytes(scene);
            results.push_back(std::move(res));
        }

        if (const std::string benchName = std::format("scene.create_{}_v1", n); shouldRunBenchmark(benchName, cli)) {
            Scene scene{};
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, n, "creates", cli,
                [] {},
                [&] {
                    for (usize i = 0; i < n; ++i) {
                        storage_api::createEntity(scene);
                    }
                },
                [&] { doNotOptimize(scene.entities().size()); },
                [&] { scene = Scene{}; });
            res.storageBytes = storage_api::sceneStorageBytes(scene);
            results.push_back(std::move(res));
        }

        if (const std::string benchName = std::format("physics.body_lookup_random_{}_v1", n); shouldRunBenchmark(benchName, cli)) {
            PhysicsWorld world{};
            std::vector<storage_api::BodyKey> queries;
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, kQueries, "lookups", cli,
                [&] {
                    std::vector<storage_api::BodyKey> keys;
                    keys.reserve(n);
                    for (usize i = 0; i < n; ++i) {
                        keys.push_back(storage_api::createBody(
                            world, {static_cast<f32>(i % 512u), static_cast<f32>(i / 512u), 0.0f}, storage_api::EntityKey{}));
                    }
                    std::mt19937_64 rng(cli.seed ^ 0x213ULL ^ n);
                    std::uniform_int_distribution<usize> pick(0, n - 1);
                    queries.reserve(kQueries);
                    for (usize q = 0; q < kQueries; ++q) queries.push_back(keys[pick(rng)]);
                },
                [&] {
                    f32 sum = 0.0f;
                    for (const storage_api::BodyKey key : queries) {
                        if (const RigidBody* b = storage_api::findBody(world, key)) {
                            sum += b->position.y;
                        }
                    }
                    doNotOptimize(sum);
                });
            res.storageBytes = storage_api::worldStorageBytes(world);
            results.push_back(std::move(res));
        }

        // v0.3-only (v0.2.2 Scene had no destruction): destroy every entity in
        // a seeded random order, and Scene churn mirroring physics.body_churn.
        if (const std::string benchName = std::format("scene.destroy_{}_v1", n); shouldRunBenchmark(benchName, cli)) {
            Scene scene{};
            std::vector<EntityHandle> order;
            std::mt19937_64 rng(cli.seed ^ 0x215ULL ^ n);
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, n, "destroys", cli,
                [] {},
                [&] {
                    for (const EntityHandle h : order) {
                        scene.destroyEntity(h);
                    }
                },
                [&] { doNotOptimize(scene.entityCount()); },
                [&] {
                    scene.clearEntities(); // keeps capacity: populate below is untimed
                    order.clear();
                    for (usize i = 0; i < n; ++i) order.push_back(scene.createEntity());
                    std::shuffle(order.begin(), order.end(), rng);
                });
            res.storageBytes = storage_api::sceneStorageBytes(scene);
            results.push_back(std::move(res));
        }

        if (const std::string benchName = std::format("scene.churn_{}_v1", n); shouldRunBenchmark(benchName, cli)) {
            Scene scene{};
            std::vector<EntityHandle> live;
            std::mt19937_64 rng(cli.seed ^ 0x216ULL ^ n);
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, kChurn * 2u, "destroys_and_creates", cli,
                [&] {
                    live.reserve(n);
                    for (usize i = 0; i < n; ++i) live.push_back(scene.createEntity());
                },
                [&] {
                    for (usize c = 0; c < kChurn; ++c) {
                        std::uniform_int_distribution<usize> pick(0, live.size() - 1);
                        const usize at = pick(rng);
                        scene.destroyEntity(live[at]);
                        live[at] = live.back();
                        live.pop_back();
                    }
                    for (usize c = 0; c < kChurn; ++c) {
                        live.push_back(scene.createEntity());
                    }
                },
                [&] { doNotOptimize(scene.entityCount()); });
            res.storageBytes = storage_api::sceneStorageBytes(scene);
            results.push_back(std::move(res));
        }

        // Churn: remove kChurn random live bodies, then create kChurn new ones.
        if (const std::string benchName = std::format("physics.body_churn_{}_v1", n); shouldRunBenchmark(benchName, cli)) {
            PhysicsWorld world{};
            std::vector<storage_api::BodyKey> live;
            std::mt19937_64 rng(cli.seed ^ 0x214ULL ^ n);
            u64 spawnCounter = 0;
            BenchmarkResult res = runCpuBenchmark(
                benchName, "storage", cli.seed, sc.warmup, sc.samples, kChurn * 2u, "removes_and_creates", cli,
                [&] {
                    live.reserve(n);
                    for (usize i = 0; i < n; ++i) {
                        live.push_back(storage_api::createBody(
                            world, {static_cast<f32>(i % 512u), static_cast<f32>(i / 512u), 0.0f}, storage_api::EntityKey{}));
                    }
                },
                [&] {
                    for (usize c = 0; c < kChurn; ++c) {
                        std::uniform_int_distribution<usize> pick(0, live.size() - 1);
                        const usize at = pick(rng);
                        storage_api::removeBody(world, live[at]);
                        live[at] = live.back();
                        live.pop_back();
                    }
                    for (usize c = 0; c < kChurn; ++c) {
                        const f32 f = static_cast<f32>(spawnCounter++ % 4096u);
                        live.push_back(storage_api::createBody(world, {f, -f, 0.0f}, storage_api::EntityKey{}));
                    }
                },
                [&] { doNotOptimize(world.bodies().size()); });
            res.storageBytes = storage_api::worldStorageBytes(world);
            results.push_back(std::move(res));
        }
    }
}

// ============================================================================
// 3. Physics Broadphase Benchmarks
// ============================================================================
void registerBroadphaseBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    auto addBroadphaseBench = [&](const char* benchName, usize bodyCount, u32 warmup, u32 samples, u64 salt) {
        if (!shouldRunBenchmark(benchName, cli)) {
            return;
        }

        PhysicsWorld world{};
        std::vector<BroadphasePair> pairs;
        const u64 pairChecks = (static_cast<u64>(bodyCount) * (bodyCount - 1u)) / 2u;

        results.push_back(runCpuBenchmark(
            benchName, "broadphase", cli.seed, warmup, samples, pairChecks, "pair_checks", cli,
            [&] {
                world.clear();
                pairs.clear();
                pairs.reserve(bodyCount * 4u);

                std::mt19937_64 rng(cli.seed ^ salt);
                const f32 span = std::cbrt(static_cast<f32>(bodyCount)) * 1.35f;
                std::uniform_real_distribution<f32> posDist(-span, span);
                std::uniform_real_distribution<f32> angDist(-math::kPi, math::kPi);

                for (usize i = 0; i < bodyCount; ++i) {
                    const bool isStatic = (i % 8u == 0u);
                    const Collider col  = (i % 3u == 0u)
                        ? Collider::makeSphere(0.55f)
                        : Collider::makeBox({0.5f, 0.6f, 0.45f});
                    world.createBody(
                        isStatic ? BodyType::Static : BodyType::Dynamic,
                        col,
                        PhysicsMaterial::wood(),
                        {posDist(rng), posDist(rng), posDist(rng)},
                        math::Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng))
                    );
                }
            },
            [&] {
                world.computeBroadphasePairs(pairs);
                doNotOptimize(pairs.size());
            }
        ));
    };

    addBroadphaseBench("physics.broadphase_128",  128,  25, 120, 0x301ULL);
    addBroadphaseBench("physics.broadphase_512",  512,  20, 100, 0x302ULL);
    addBroadphaseBench("physics.broadphase_1024", 1024, 15,  80, 0x303ULL);
}

// ============================================================================
// 4. Physics Narrowphase Benchmarks
// ============================================================================
void registerNarrowphaseBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    constexpr usize kPairCount = 500;

    struct BodyPair {
        RigidBody a{};
        RigidBody b{};
    };

    if (shouldRunBenchmark("physics.narrowphase_sphere_sphere_500", cli)) {
        std::vector<BodyPair> pairs(kPairCount);

        results.push_back(runCpuBenchmark(
            "physics.narrowphase_sphere_sphere_500", "narrowphase", cli.seed, 25, 120, kPairCount, "pair_tests", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x401ULL);
                std::uniform_real_distribution<f32> offsetDist(-0.82f, 0.82f);
                for (usize i = 0; i < kPairCount; ++i) {
                    pairs[i].a.type     = BodyType::Dynamic;
                    pairs[i].a.collider = Collider::makeSphere(0.55f);
                    pairs[i].a.material = PhysicsMaterial::rubber();
                    pairs[i].a.position = {0.0f, 0.0f, 0.0f};

                    pairs[i].b.type     = BodyType::Dynamic;
                    pairs[i].b.collider = Collider::makeSphere(0.55f);
                    pairs[i].b.material = PhysicsMaterial::metal();
                    pairs[i].b.position = {offsetDist(rng), offsetDist(rng) * 0.5f, offsetDist(rng) * 0.5f};
                }
            },
            [&] {
                u32 hits = 0;
                ContactManifold manifold{};
                for (const BodyPair& p : pairs) {
                    if (Narrowphase::collide(p.a, p.b, manifold)) {
                        hits += manifold.pointCount;
                    }
                }
                doNotOptimize(hits);
            }
        ));
    }

    if (shouldRunBenchmark("physics.narrowphase_sphere_obb_500", cli)) {
        std::vector<BodyPair> pairs(kPairCount);

        results.push_back(runCpuBenchmark(
            "physics.narrowphase_sphere_obb_500", "narrowphase", cli.seed, 25, 120, kPairCount, "pair_tests", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x402ULL);
                std::uniform_real_distribution<f32> offsetDist(-0.75f, 0.75f);
                std::uniform_real_distribution<f32> angDist(-math::kPi, math::kPi);
                for (usize i = 0; i < kPairCount; ++i) {
                    pairs[i].a.type     = BodyType::Dynamic;
                    pairs[i].a.collider = Collider::makeSphere(0.45f);
                    pairs[i].a.material = PhysicsMaterial::rubber();
                    pairs[i].a.position = {offsetDist(rng), offsetDist(rng), offsetDist(rng)};

                    pairs[i].b.type     = BodyType::Dynamic;
                    pairs[i].b.collider = Collider::makeBox({0.6f, 0.45f, 0.5f});
                    pairs[i].b.material = PhysicsMaterial::stone();
                    pairs[i].b.position = {0.0f, 0.0f, 0.0f};
                    pairs[i].b.rotation = math::Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
                }
            },
            [&] {
                u32 hits = 0;
                ContactManifold manifold{};
                for (const BodyPair& p : pairs) {
                    if (Narrowphase::collide(p.a, p.b, manifold)) {
                        hits += manifold.pointCount;
                    }
                }
                doNotOptimize(hits);
            }
        ));
    }

    if (shouldRunBenchmark("physics.narrowphase_obb_obb_500", cli)) {
        std::vector<BodyPair> pairs(kPairCount);

        results.push_back(runCpuBenchmark(
            "physics.narrowphase_obb_obb_500", "narrowphase", cli.seed, 25, 120, kPairCount, "pair_tests", cli,
            [&] {
                std::mt19937_64 rng(cli.seed ^ 0x403ULL);
                std::uniform_real_distribution<f32> offsetDist(-0.65f, 0.65f);
                std::uniform_real_distribution<f32> angDist(-0.35f, 0.35f);
                for (usize i = 0; i < kPairCount; ++i) {
                    pairs[i].a.type     = BodyType::Dynamic;
                    pairs[i].a.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
                    pairs[i].a.material = PhysicsMaterial::wood();
                    pairs[i].a.position = {0.0f, 0.0f, 0.0f};
                    pairs[i].a.rotation = math::Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));

                    pairs[i].b.type     = BodyType::Dynamic;
                    pairs[i].b.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
                    pairs[i].b.material = PhysicsMaterial::wood();
                    // Mix of face-face stacked contacts and tilted edge-edge overlaps
                    if (i % 2u == 0u) {
                        pairs[i].b.position = {offsetDist(rng) * 0.25f, 0.94f, offsetDist(rng) * 0.25f};
                        pairs[i].b.rotation = math::Quat::fromEuler(angDist(rng) * 0.1f, angDist(rng), 0.0f);
                    } else {
                        pairs[i].b.position = {offsetDist(rng), offsetDist(rng), offsetDist(rng)};
                        pairs[i].b.rotation = math::Quat::fromEuler(angDist(rng) * 2.0f, angDist(rng) * 2.0f, angDist(rng));
                    }
                }
            },
            [&] {
                u32 totalContactPoints = 0;
                ContactManifold manifold{};
                for (const BodyPair& p : pairs) {
                    if (Narrowphase::collide(p.a, p.b, manifold)) {
                        totalContactPoints += manifold.pointCount;
                    }
                }
                doNotOptimize(totalContactPoints);
            }
        ));
    }
}

// ============================================================================
// 5. Full Physics World Benchmarks (with internal CPU Profiler zone breakdown)
// ============================================================================
void registerFullPhysicsBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    auto runWorldBenchmark = [&](const char* benchName,
                                 u32 defaultWarmup,
                                 u32 defaultSamples,
                                 const std::function<void(PhysicsWorld&)>& buildWorldFn) {
        if (!shouldRunBenchmark(benchName, cli)) {
            return;
        }

        const u32 warmup  = (cli.overrideWarmup > 0u)  ? cli.overrideWarmup  : defaultWarmup;
        const u32 samples = (cli.overrideSamples > 0u) ? cli.overrideSamples : defaultSamples;

        PhysicsConfig cfg{};
        cfg.enableSleeping = false; // Keep all bodies active so steady-state solver cost is stationary
        PhysicsWorld world{cfg};
        buildWorldFn(world);

        constexpr f32 kFixedDt = 1.0f / 120.0f;
        for (u32 w = 0; w < warmup; ++w) {
            world.stepFixed(kFixedDt);
        }

        std::vector<f64> samplesUs;
        samplesUs.reserve(samples);

        u64 totalAllocs  = 0;
        u64 totalBytes   = 0;
        f64 sumBroadUs   = 0.0;
        f64 sumNarrowUs  = 0.0;
        f64 sumSolverUs  = 0.0;

        for (u32 s = 0; s < samples; ++s) {
            CpuProfiler::beginFrame();
            const CpuMemorySnapshot memBefore = MemoryTracker::captureSnapshot();
            const u64 t0                      = CpuProfiler::readTicks();

            world.stepFixed(kFixedDt);

            const u64 t1                  = CpuProfiler::readTicks();
            const CpuMemoryDelta memDelta = MemoryTracker::diff(memBefore, MemoryTracker::captureSnapshot());
            CpuProfiler::endFrame();

            samplesUs.push_back(CpuProfiler::ticksToMicroseconds((t1 >= t0) ? (t1 - t0) : 0u));
            totalAllocs += memDelta.allocations;
            totalBytes  += memDelta.bytesAllocated;

            if constexpr (CpuProfiler::isEnabled()) {
                const CpuFrameProfile prof = CpuProfiler::lastFrameProfile();
                sumBroadUs  += prof.zone(ProfileZoneId::PhysicsBroadphase).totalUs;
                sumNarrowUs += prof.zone(ProfileZoneId::PhysicsNarrowphase).totalUs;
                sumSolverUs += prof.zone(ProfileZoneId::PhysicsSolver).totalUs;
            }
            doNotOptimize(world.activeManifolds().size());
        }

        BenchmarkResult res{};
        res.name                = benchName;
        res.category            = "physics_full";
        res.status              = "ok";
        res.seed                = cli.seed;
        res.warmupIterations    = warmup;
        res.workUnitsPerSample  = 1u;
        res.workUnitLabel       = "steps";
        res.cpuWall             = analyzeSamples(samplesUs);
        res.cpuSamplesUs        = samplesUs;
        res.throughputPerSec    = (res.cpuWall.meanUs > 1.0e-9) ? (1000000.0 / res.cpuWall.meanUs) : 0.0;
        res.avgHeapAllocs       = static_cast<f64>(totalAllocs) / static_cast<f64>(samples);
        res.avgHeapBytes        = static_cast<f64>(totalBytes)  / static_cast<f64>(samples);
        res.hasPhysicsBreakdown = CpuProfiler::isEnabled();
        res.cpuBroadphaseMeanUs = sumBroadUs  / static_cast<f64>(samples);
        res.cpuNarrowphaseMeanUs = sumNarrowUs / static_cast<f64>(samples);
        res.cpuSolverMeanUs     = sumSolverUs / static_cast<f64>(samples);

        results.push_back(std::move(res));
    };

    // 11-tier crate pyramid = 66 dynamic OBBs + 1 static floor
    runWorldBenchmark("physics.world_pyramid_stack_66", 30, 100, [&](PhysicsWorld& world) {
        world.createBody(BodyType::Static, Collider::makeBox({25.0f, 0.5f, 25.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
        constexpr int kRows = 11;
        for (int row = 0; row < kRows; ++row) {
            const int count  = kRows - row;
            const f32 startX = -0.52f * static_cast<f32>(count - 1);
            const f32 y      = 0.5f + static_cast<f32>(row) * 1.0f;
            for (int i = 0; i < count; ++i) {
                world.createBody(
                    BodyType::Dynamic,
                    Collider::makeBox({0.5f, 0.5f, 0.5f}),
                    PhysicsMaterial::wood(),
                    {startX + static_cast<f32>(i) * 1.04f, y, 0.0f}
                );
            }
        }
    });

    // 160 mixed spheres & boxes colliding in a walled arena
    runWorldBenchmark("physics.world_mixed_arena_160", 25, 90, [&](PhysicsWorld& world) {
        world.createBody(BodyType::Static, Collider::makeBox({12.0f, 0.5f, 12.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({12.0f, 4.0f, 0.5f}),  PhysicsMaterial::stone(), {0.0f,  3.5f,  12.0f});
        world.createBody(BodyType::Static, Collider::makeBox({12.0f, 4.0f, 0.5f}),  PhysicsMaterial::stone(), {0.0f,  3.5f, -12.0f});
        world.createBody(BodyType::Static, Collider::makeBox({0.5f, 4.0f, 12.0f}),  PhysicsMaterial::stone(), { 12.0f, 3.5f, 0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({0.5f, 4.0f, 12.0f}),  PhysicsMaterial::stone(), {-12.0f, 3.5f, 0.0f});

        std::mt19937_64 rng(cli.seed ^ 0x502ULL);
        std::uniform_real_distribution<f32> xzDist(-7.0f, 7.0f);
        std::uniform_real_distribution<f32> velDist(-4.5f, 4.5f);
        constexpr PhysicsMaterialPreset kPresets[4] = {
            PhysicsMaterialPreset::Rubber,
            PhysicsMaterialPreset::Wood,
            PhysicsMaterialPreset::Metal,
            PhysicsMaterialPreset::Stone
        };

        for (usize i = 0; i < 160; ++i) {
            const Collider col = (i % 2u == 0u)
                ? Collider::makeBox({0.45f, 0.45f, 0.45f})
                : Collider::makeSphere(0.45f);
            const f32 y = 0.6f + static_cast<f32>(i / 20u) * 1.05f;
            const BodyHandle bh = world.createBody(
                BodyType::Dynamic,
                col,
                PhysicsMaterial::fromPreset(kPresets[i % 4u]),
                {xzDist(rng), y, xzDist(rng)}
            );
            world.getBodyMut(bh)->linearVelocity = {velDist(rng), 0.0f, velDist(rng)};
        }
    });

    // 48 fast bodies inside thin-walled box triggering adaptive CCD substeps
    runWorldBenchmark("physics.world_ccd_barrage_48", 15, 60, [&](PhysicsWorld& world) {
        world.config().gravity = {0.0f, -4.0f, 0.0f};
        world.createBody(BodyType::Static, Collider::makeBox({8.0f, 0.15f, 8.0f}), PhysicsMaterial::stone(), {0.0f, -0.15f, 0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({8.0f, 0.15f, 8.0f}), PhysicsMaterial::stone(), {0.0f,  8.15f, 0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({8.0f, 4.0f, 0.15f}), PhysicsMaterial::stone(), {0.0f,  4.0f,  8.0f});
        world.createBody(BodyType::Static, Collider::makeBox({8.0f, 4.0f, 0.15f}), PhysicsMaterial::stone(), {0.0f,  4.0f, -8.0f});
        world.createBody(BodyType::Static, Collider::makeBox({0.15f, 4.0f, 8.0f}), PhysicsMaterial::stone(), { 8.0f, 4.0f,  0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({0.15f, 4.0f, 8.0f}), PhysicsMaterial::stone(), {-8.0f, 4.0f,  0.0f});

        std::mt19937_64 rng(cli.seed ^ 0x503ULL);
        std::uniform_real_distribution<f32> posDist(-5.5f, 5.5f);
        std::uniform_real_distribution<f32> yDist(1.0f, 7.0f);
        std::uniform_real_distribution<f32> speedDist(28.0f, 48.0f);
        std::uniform_real_distribution<f32> angDist(-math::kPi, math::kPi);

        for (usize i = 0; i < 48; ++i) {
            const BodyHandle bh = world.createBody(
                BodyType::Dynamic,
                Collider::makeSphere(0.22f),
                PhysicsMaterial::rubber(),
                {posDist(rng), yDist(rng), posDist(rng)}
            );
            const f32 theta  = angDist(rng);
            const f32 spd    = speedDist(rng);
            world.getBodyMut(bh)->linearVelocity = {std::cos(theta) * spd, 4.0f, std::sin(theta) * spd};
        }
    });
}

// ============================================================================
// 5b. v0.4 Scalable Physics: open-world broadphase, queries and streaming
// ============================================================================
// Open-world layout: square 32 m terrain cells, one ground slab each, props
// concentrated in "villages" (one cell in five has four times the density),
// 10% of the bodies dynamic and scattered over the whole map just above the
// ground. Deterministic for (bodyCount, seed). Workload names carry _v1.
struct OpenWorld {
    std::vector<BodyHandle> dynamics;
    std::vector<BodyHandle> props;   // statics other than ground slabs
    f32 extent{0.0f};                // map spans [0, extent] in x and z
};

Collider openWorldCollider(std::mt19937_64& rng, f32 scale) {
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    return u(rng) < 0.4f ? Collider::makeSphere(scale * (0.3f + 0.9f * u(rng)))
                         : Collider::makeBox({scale * (0.2f + u(rng)), scale * (0.2f + u(rng)), scale * (0.2f + u(rng))});
}

OpenWorld buildOpenWorld(PhysicsWorld& world, usize bodyCount, u64 seed) {
    OpenWorld ow{};
    world.clear();
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    constexpr f32 kCell = 32.0f;
    const usize dynamicCount = bodyCount / 10u;
    const usize staticCount  = bodyCount - dynamicCount;
    const usize side         = std::max<usize>(1u, static_cast<usize>(std::lround(std::sqrt(static_cast<f64>(staticCount) / 80.0))));
    ow.extent = static_cast<f32>(side) * kCell;
    std::vector<u32> weight(side * side);
    u32 weightSum = 0;
    for (usize c = 0; c < weight.size(); ++c) {
        weight[c] = ((c * 7u + (c / side) * 3u) % 5u == 0u) ? 4u : 1u;
        weightSum += weight[c];
    }
    const usize props = staticCount - side * side;
    usize placed = 0;
    for (usize c = 0; c < weight.size(); ++c) {
        const f32 ox = (static_cast<f32>(c % side) + 0.5f) * kCell;
        const f32 oz = (static_cast<f32>(c / side) + 0.5f) * kCell;
        world.createBody(BodyType::Static, Collider::makeBox({0.5f * kCell, 0.5f, 0.5f * kCell}), PhysicsMaterial::stone(), {ox, -0.5f, oz});
        const usize n = (c + 1u == weight.size()) ? props - placed : (props * weight[c]) / weightSum;
        for (usize p = 0; p < n; ++p) {
            ow.props.push_back(world.createBody(BodyType::Static, openWorldCollider(rng, 1.5f), PhysicsMaterial::stone(),
                {ox + (u(rng) - 0.5f) * (kCell - 2.0f), u(rng) * 2.5f, oz + (u(rng) - 0.5f) * (kCell - 2.0f)},
                math::Quat::fromEuler(ang(rng) * 0.2f, ang(rng), ang(rng) * 0.2f)));
        }
        placed += n;
    }
    for (usize i = 0; i < dynamicCount; ++i) {
        ow.dynamics.push_back(world.createBody(BodyType::Dynamic, openWorldCollider(rng, 0.5f), PhysicsMaterial::wood(),
            {u(rng) * ow.extent, 0.8f + u(rng) * 3.0f, u(rng) * ow.extent},
            math::Quat::fromEuler(ang(rng), ang(rng), ang(rng))));
    }
    world.updateBroadphase();
    return ow;
}

void registerScalablePhysicsBenchmarks(std::vector<BenchmarkResult>& results, const BenchmarkCliOptions& cli) {
    // --- Same uniform workloads as physics.broadphase_N, quadratic reference ---
    auto addUniformReference = [&](const char* benchName, usize bodyCount, u32 warmup, u32 samples, u64 salt) {
        if (!shouldRunBenchmark(benchName, cli)) return;
        PhysicsWorld world{};
        std::vector<BroadphasePair> pairs;
        const u64 pairChecks = (static_cast<u64>(bodyCount) * (bodyCount - 1u)) / 2u;
        results.push_back(runCpuBenchmark(
            benchName, "broadphase", cli.seed, warmup, samples, pairChecks, "pair_checks", cli,
            [&] {
                // Identical construction to registerBroadphaseBenchmarks.
                world.clear();
                pairs.reserve(bodyCount * 4u);
                std::mt19937_64 rng(cli.seed ^ salt);
                const f32 span = std::cbrt(static_cast<f32>(bodyCount)) * 1.35f;
                std::uniform_real_distribution<f32> posDist(-span, span);
                std::uniform_real_distribution<f32> angDist(-math::kPi, math::kPi);
                for (usize i = 0; i < bodyCount; ++i) {
                    const bool isStatic = (i % 8u == 0u);
                    const Collider col  = (i % 3u == 0u) ? Collider::makeSphere(0.55f) : Collider::makeBox({0.5f, 0.6f, 0.45f});
                    world.createBody(isStatic ? BodyType::Static : BodyType::Dynamic, col, PhysicsMaterial::wood(),
                                     {posDist(rng), posDist(rng), posDist(rng)},
                                     math::Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng)));
                }
            },
            [&] {
                world.computeBroadphasePairsReference(pairs);
                doNotOptimize(pairs.size());
            }));
    };
    addUniformReference("physics.broadphase_reference_128",  128,  25, 120, 0x301ULL);
    addUniformReference("physics.broadphase_reference_512",  512,  20, 100, 0x302ULL);
    addUniformReference("physics.broadphase_reference_1024", 1024, 15,  80, 0x303ULL);

    // --- Open world: every dynamic body moves a little each sample (teleport in
    // the untimed prepare step); the timed call refreshes their proxies and
    // builds the pairs. The reference runs the same prepare. ---
    auto addOpenWorld = [&](const std::string& benchName, usize bodyCount, u32 warmup, u32 samples, bool reference) {
        if (!shouldRunBenchmark(benchName, cli)) return;
        PhysicsWorld world{};
        OpenWorld ow{};
        std::vector<BroadphasePair> pairs;
        std::vector<math::Vec3> base;
        u32 tick = 0;
        results.push_back(runCpuBenchmark(
            benchName, "broadphase", cli.seed, warmup, samples, bodyCount, "bodies", cli,
            [&] {
                ow = buildOpenWorld(world, bodyCount, cli.seed ^ 0x401ULL);
                pairs.reserve(bodyCount * 2u);
                base.clear();
                for (const BodyHandle h : ow.dynamics) base.push_back(world.getBody(h)->position);
            },
            [&] {
                if (reference) world.computeBroadphasePairsReference(pairs);
                else world.computeBroadphasePairs(pairs);
                doNotOptimize(pairs.size());
            },
            {},
            [&] {
                // ~3 m/s walking speed at 120 Hz, back and forth: stationary.
                ++tick;
                const f32 offset = 0.025f * static_cast<f32>(tick % 64u < 32u ? tick % 32u : 32u - tick % 32u);
                for (usize i = 0; i < ow.dynamics.size(); ++i) {
                    world.teleportBody(ow.dynamics[i], base[i] + math::Vec3{offset, 0.0f, 0.5f * offset}, math::Quat::identity());
                }
            }));
    };
    addOpenWorld("physics.broadphase_open_world_2048_v1",  2048,  20, 200, false);
    addOpenWorld("physics.broadphase_open_world_8192_v1",  8192,  20, 200, false);
    addOpenWorld("physics.broadphase_open_world_32768_v1", 32768, 10, 100, false);
    addOpenWorld("physics.broadphase_open_world_reference_2048_v1",  2048,  5, 40, true);
    addOpenWorld("physics.broadphase_open_world_reference_8192_v1",  8192,  2, 12, true);
    addOpenWorld("physics.broadphase_open_world_reference_32768_v1", 32768, 1,  4, true);

    // --- Dense cluster: everything overlaps many neighbours (worst case for
    // any spatial structure; output-sensitive cost, not subquadratic magic). ---
    auto addDense = [&](const char* benchName, bool reference) {
        if (!shouldRunBenchmark(benchName, cli)) return;
        PhysicsWorld world{};
        std::vector<BroadphasePair> pairs;
        constexpr usize kCount = 4096;
        results.push_back(runCpuBenchmark(
            benchName, "broadphase", cli.seed, reference ? 3u : 10u, reference ? 20u : 100u, kCount, "bodies", cli,
            [&] {
                world.clear();
                std::mt19937_64 rng(cli.seed ^ 0x402ULL);
                const f32 span = std::cbrt(static_cast<f32>(kCount)) * 0.45f; // ~1 body per 0.7 m^3
                std::uniform_real_distribution<f32> pos(-span, span);
                for (usize i = 0; i < kCount; ++i) {
                    world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(),
                                     {pos(rng), pos(rng), pos(rng)});
                }
                world.updateBroadphase();
                pairs.reserve(kCount * 32u);
            },
            [&] {
                if (reference) world.computeBroadphasePairsReference(pairs);
                else world.computeBroadphasePairs(pairs);
                doNotOptimize(pairs.size());
            }));
    };
    addDense("physics.broadphase_dense_cluster_4096_v1", false);
    addDense("physics.broadphase_dense_cluster_reference_4096_v1", true);

    // --- Full fixed step on the open world (dynamics resting on the ground and
    // props after a settling warmup; sleeping off so the cost is stationary). ---
    auto addWorldStep = [&](const std::string& benchName, usize bodyCount, BroadphaseMode mode, u32 warmup, u32 samples) {
        if (!shouldRunBenchmark(benchName, cli)) return;
        PhysicsConfig cfg{};
        cfg.enableSleeping = false;
        cfg.broadphaseMode = BroadphaseMode::Auto; // settle fast; every mode yields the same state
        PhysicsWorld world{cfg};
        // Per-iteration profiler zones (warmup included); the last `samples`
        // entries belong to the timed samples.
        std::vector<std::array<f64, 3>> zones;
        BenchmarkResult res = runCpuBenchmark(
            benchName, "physics_full", cli.seed, warmup, samples, 1u, "steps", cli,
            [&] {
                buildOpenWorld(world, bodyCount, cli.seed ^ 0x403ULL);
                for (int s = 0; s < 240; ++s) world.stepFixed(1.0f / 120.0f); // settle
                world.config().broadphaseMode = mode;
            },
            [&] { world.stepFixed(1.0f / 120.0f); doNotOptimize(world.activeManifolds().size()); },
            [&] {
                if constexpr (CpuProfiler::isEnabled()) {
                    const CpuFrameProfile prof = CpuProfiler::lastFrameProfile();
                    zones.push_back({prof.zone(ProfileZoneId::PhysicsBroadphase).totalUs,
                                     prof.zone(ProfileZoneId::PhysicsNarrowphase).totalUs,
                                     prof.zone(ProfileZoneId::PhysicsSolver).totalUs});
                }
            });
        const usize n = std::min<usize>(zones.size(), res.cpuWall.sampleCount);
        if (n > 0) {
            f64 sum[3] = {0.0, 0.0, 0.0};
            for (usize i = zones.size() - n; i < zones.size(); ++i) {
                for (int z = 0; z < 3; ++z) sum[z] += zones[i][z];
            }
            res.hasPhysicsBreakdown  = true;
            res.cpuBroadphaseMeanUs  = sum[0] / static_cast<f64>(n);
            res.cpuNarrowphaseMeanUs = sum[1] / static_cast<f64>(n);
            res.cpuSolverMeanUs      = sum[2] / static_cast<f64>(n);
        }
        results.push_back(std::move(res));
    };
    addWorldStep("physics.world_open_world_8192_v1",              8192,  BroadphaseMode::DynamicTree, 20, 100);
    addWorldStep("physics.world_open_world_bruteforce_8192_v1",   8192,  BroadphaseMode::BruteForce,   3,  15);
    addWorldStep("physics.world_open_world_32768_v1",             32768, BroadphaseMode::DynamicTree, 10,  60);
    addWorldStep("physics.world_open_world_bruteforce_32768_v1",  32768, BroadphaseMode::BruteForce,   1,   4);

    // --- Spatial queries on the 8192-body open world ---
    {
        PhysicsWorld world{};
        OpenWorld ow{};
        bool built = false;
        auto ensureWorld = [&] {
            if (!built) { ow = buildOpenWorld(world, 8192, cli.seed ^ 0x404ULL); built = true; }
        };
        constexpr usize kRays = 1000;
        std::vector<math::Vec3> origins, dirs;
        auto makeRays = [&] {
            ensureWorld();
            std::mt19937_64 rng(cli.seed ^ 0x405ULL);
            std::uniform_real_distribution<f32> u(0.0f, 1.0f);
            origins.clear(); dirs.clear();
            for (usize i = 0; i < kRays; ++i) {
                origins.push_back({u(rng) * ow.extent, 1.0f + 20.0f * u(rng), u(rng) * ow.extent});
                dirs.push_back(math::Vec3{u(rng) - 0.5f, -0.3f - u(rng), u(rng) - 0.5f}.normalized());
            }
        };
        if (shouldRunBenchmark("physics.query_raycast_8192_x1000_v1", cli)) {
            results.push_back(runCpuBenchmark("physics.query_raycast_8192_x1000_v1", "query", cli.seed, 10, 100, kRays, "rays", cli,
                makeRays, [&] {
                    u32 hits = 0;
                    for (usize i = 0; i < kRays; ++i) hits += world.raycast(origins[i], dirs[i], 100.0f).hit ? 1u : 0u;
                    doNotOptimize(hits);
                }));
        }
        if (shouldRunBenchmark("physics.query_raycast_reference_8192_x1000_v1", cli)) {
            // The v0.3 linear raycast (every body, exact test) as reference.
            results.push_back(runCpuBenchmark("physics.query_raycast_reference_8192_x1000_v1", "query", cli.seed, 2, 10, kRays, "rays", cli,
                makeRays, [&] {
                    u32 hits = 0;
                    const std::span<const RigidBody> bodies = world.bodies();
                    for (usize i = 0; i < kRays; ++i) {
                        RaycastHit closest{};
                        closest.distance = 100.0f;
                        for (const RigidBody& b : bodies) {
                            RaycastHit c{};
                            if (Narrowphase::raycastBody(b, origins[i], dirs[i], closest.distance, c)) closest = c;
                        }
                        hits += closest.hit ? 1u : 0u;
                    }
                    doNotOptimize(hits);
                }));
        }
        std::vector<BodyHandle> out;
        if (shouldRunBenchmark("physics.query_overlap_sphere_8192_x1000_v1", cli)) {
            results.push_back(runCpuBenchmark("physics.query_overlap_sphere_8192_x1000_v1", "query", cli.seed, 10, 100, kRays, "queries", cli,
                [&] { makeRays(); out.reserve(1024); }, [&] {
                    usize found = 0;
                    for (usize i = 0; i < kRays; ++i) found += world.overlapSphere(origins[i] - math::Vec3{0.0f, origins[i].y, 0.0f}, 5.0f, out);
                    doNotOptimize(found);
                }));
        }
        if (shouldRunBenchmark("physics.query_capsule_cast_8192_x1000_v1", cli)) {
            results.push_back(runCpuBenchmark("physics.query_capsule_cast_8192_x1000_v1", "query", cli.seed, 10, 60, kRays, "casts", cli,
                makeRays, [&] {
                    u32 hits = 0;
                    for (usize i = 0; i < kRays; ++i) {
                        const math::Vec3 feet{origins[i].x, 1.0f, origins[i].z};
                        const math::Vec3 horizontal = math::Vec3{dirs[i].x, 0.0f, dirs[i].z}.normalized();
                        hits += world.capsuleCast(Capsule::upright(feet, 0.6f, 0.35f), horizontal, 10.0f).hit ? 1u : 0u;
                    }
                    doNotOptimize(hits);
                }));
        }
    }

    // --- Streaming: unload one village-sized group of props and load it in
    // another cell, then update the broadphase (proxy creation/destruction). ---
    if (shouldRunBenchmark("physics.broadphase_stream_cells_8192_v1", cli)) {
        PhysicsWorld world{};
        OpenWorld ow{};
        constexpr usize kBatch = 256;
        u32 cursor = 0;
        results.push_back(runCpuBenchmark("physics.broadphase_stream_cells_8192_v1", "broadphase", cli.seed, 10, 100, kBatch * 2u, "proxy_ops", cli,
            [&] { ow = buildOpenWorld(world, 8192, cli.seed ^ 0x406ULL); },
            [&] {
                std::mt19937_64 rng(cli.seed ^ (0x407ULL + cursor));
                std::uniform_real_distribution<f32> u(0.0f, 1.0f);
                const f32 cx = u(rng) * ow.extent, cz = u(rng) * ow.extent;
                for (usize k = 0; k < kBatch; ++k) {
                    const usize i = (static_cast<usize>(cursor) * kBatch + k) % ow.props.size();
                    world.removeBody(ow.props[i]);
                    ow.props[i] = world.createBody(BodyType::Static, openWorldCollider(rng, 1.5f), PhysicsMaterial::stone(),
                        {cx + (u(rng) - 0.5f) * 30.0f, u(rng) * 2.5f, cz + (u(rng) - 0.5f) * 30.0f});
                }
                world.updateBroadphase();
                ++cursor;
                doNotOptimize(world.staticTree().proxyCount());
            }));
    }
}

// ============================================================================
// 6 & 7. Render Submission & Offscreen Direct3D 12 Rendering Benchmarks
// ============================================================================
void populateDeterministicRenderScene(
    Scene& scene,
    u32 width,
    u32 height,
    usize entityCount,
    u64 seed,
    const std::shared_ptr<Mesh>& cubeMesh,
    const std::shared_ptr<Mesh>& sphereMesh,
    const std::shared_ptr<Texture2D>& texA,
    const std::shared_ptr<Texture2D>& texB) {

    scene = Scene{};
    scene.camera().setPerspective(
        math::radians(60.0f),
        static_cast<f32>(width) / static_cast<f32>(std::max(height, 1u)),
        0.1f,
        220.0f
    );
    scene.camera().setPosition({0.0f, 18.0f, -28.0f});
    scene.camera().lookAt({0.0f, 0.0f, 0.0f});

    scene.directionalLight().castsShadows    = true;
    scene.directionalLight().shadowOrthoSize = 44.0f;
    scene.directionalLight().shadowDistance  = 55.0f;

    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<f32> angDist(-math::kPi, math::kPi);
    std::uniform_real_distribution<f32> colorDist(0.35f, 1.0f);

    const auto gridSide = static_cast<usize>(std::ceil(std::sqrt(static_cast<f64>(entityCount))));
    const f32 spacing   = 1.25f;
    const f32 halfSpan  = 0.5f * static_cast<f32>(gridSide) * spacing;

    for (usize i = 0; i < entityCount; ++i) {
        const usize gx = i % gridSide;
        const usize gz = i / gridSide;

        Entity& e            = *scene.get(scene.createEntity(std::format("BenchEnt_{}", i)));
        e.mesh               = (i % 5u == 0u) ? sphereMesh : cubeMesh;
        e.castsShadow        = true;
        e.visible            = true;
        e.transform.position = {
            static_cast<f32>(gx) * spacing - halfSpan,
            static_cast<f32>(i % 4u) * 0.45f,
            static_cast<f32>(gz) * spacing - halfSpan
        };
        e.transform.rotation = math::Quat::fromEuler(angDist(rng), angDist(rng), angDist(rng));
        e.transform.scale    = {0.75f, 0.75f, 0.75f};
        e.material.albedoTexture    = (i % 2u == 0u) ? texA : texB;
        e.material.baseColor        = {colorDist(rng), colorDist(rng), colorDist(rng), 1.0f};
        e.material.specularStrength = 0.40f;
        e.material.shininess        = 48.0f;
    }
}

void registerGraphicsBenchmarks(
    std::vector<BenchmarkResult>& results,
    HardwareEnvironment& hwEnv,
    const BenchmarkCliOptions& cli) {

    const bool anyGraphicsSelected =
        shouldRunBenchmark("render.submission_cpu_256_entities", cli) ||
        shouldRunBenchmark("render.submission_cpu_2000_entities", cli) ||
        shouldRunBenchmark("render.offscreen_frame_256_entities", cli) ||
        shouldRunBenchmark("render.offscreen_frame_1500_entities", cli);

    GraphicsDevice device{};
    GraphicsDeviceDesc devDesc{};
    devDesc.nativeWindowHandle       = nullptr; // Controlled offscreen render targets (no DWM compositor interference)
    devDesc.width                    = cli.width;
    devDesc.height                   = cli.height;
    devDesc.vsync                    = cli.vsync;
    devDesc.preferWarp               = cli.preferWarp;
    devDesc.enableGpuProfiling       = true;
    devDesc.frameUploadArenaBytes    = 512u * 1024u;
    devDesc.maxFrameUploadArenaBytes = 64u * 1024u * 1024u;
    devDesc.allowUploadArenaGrowth   = true;

    const bool devOk = device.initialize(devDesc);
    if (devOk) {
        const GraphicsMemoryStats mem     = device.queryMemoryStats();
        hwEnv.gpuAvailable                = true;
        hwEnv.gpuAdapterName              = device.adapterName();
        hwEnv.gpuIsWarp                   = device.isWarpAdapter();
        hwEnv.gpuProfilingSupported       = device.isGpuProfilingActive();
        hwEnv.gpuDedicatedVramMB          = mem.dedicatedVideoMemoryBytes / (1024ULL * 1024ULL);
        hwEnv.gpuSharedMemoryMB           = mem.sharedSystemMemoryBytes / (1024ULL * 1024ULL);
        hwEnv.gpuVramBudgetMB             = mem.vramBudgetBytes / (1024ULL * 1024ULL);
        hwEnv.gpuTimestampFrequencyHz     = device.gpuTimestampFrequencyHz();
    } else {
        hwEnv.gpuAvailable   = false;
        hwEnv.gpuAdapterName = "Unavailable (D3D12 initialization failed)";
    }

    if (!anyGraphicsSelected) {
        if (devOk) {
            device.shutdown();
        }
        return;
    }

    auto appendSkippedGraphics = [&](const char* name, const char* category, std::string reason) {
        if (!shouldRunBenchmark(name, cli)) {
            return;
        }
        BenchmarkResult skipped{};
        skipped.name       = name;
        skipped.category   = category;
        skipped.status     = "skipped";
        skipped.limitation = std::move(reason);
        skipped.seed       = cli.seed;
        results.push_back(std::move(skipped));
    };

    if (!devOk) {
        const std::string reason = "Direct3D 12 offscreen device could not be initialized on this host.";
        appendSkippedGraphics("render.submission_cpu_256_entities",  "render_submission", reason);
        appendSkippedGraphics("render.submission_cpu_2000_entities", "render_submission", reason);
        appendSkippedGraphics("render.offscreen_frame_256_entities",  "render_offscreen", reason);
        appendSkippedGraphics("render.offscreen_frame_1500_entities", "render_offscreen", reason);
        return;
    }

    Renderer renderer{};
    if (!renderer.initialize(device)) {
        const std::string reason = "Renderer PSO/Shader initialization failed.";
        appendSkippedGraphics("render.submission_cpu_256_entities",  "render_submission", reason);
        appendSkippedGraphics("render.submission_cpu_2000_entities", "render_submission", reason);
        appendSkippedGraphics("render.offscreen_frame_256_entities",  "render_offscreen", reason);
        appendSkippedGraphics("render.offscreen_frame_1500_entities", "render_offscreen", reason);
        device.shutdown();
        return;
    }

    auto cubeMesh   = Primitives::createCube(device, 1.0f);
    auto sphereMesh = Primitives::createSphere(device, 0.5f, 16, 12);
    auto texA       = Texture2D::createCheckerboard(device, 256, 8, {0.85f, 0.88f, 0.92f, 1.0f}, {0.35f, 0.38f, 0.44f, 1.0f});
    auto texB       = Texture2D::createCheckerboard(device, 256, 4, {0.92f, 0.72f, 0.45f, 1.0f}, {0.52f, 0.38f, 0.22f, 1.0f});

    // Helper for Suite 6: Pure CPU Render Submission (measures renderScene command recording isolated from fence wait)
    auto runSubmissionBench = [&](const char* benchName, usize entityCount, u32 defaultWarmup, u32 defaultSamples, u64 salt) {
        if (!shouldRunBenchmark(benchName, cli)) {
            return;
        }
        const u32 warmup  = (cli.overrideWarmup > 0u)  ? cli.overrideWarmup  : defaultWarmup;
        const u32 samples = (cli.overrideSamples > 0u) ? cli.overrideSamples : defaultSamples;

        Scene scene{};
        populateDeterministicRenderScene(scene, cli.width, cli.height, entityCount, cli.seed ^ salt, cubeMesh, sphereMesh, texA, texB);

        for (u32 w = 0; w < warmup; ++w) {
            CpuProfiler::beginFrame();
            device.beginFrame({0.1f, 0.14f, 0.22f, 1.0f});
            renderer.renderScene(device, scene);
            device.endFrame();
            CpuProfiler::endFrame();
            (void)device.takeCompletedGpuProfiles();
        }
        device.waitIdle();

        std::vector<f64> recordSamplesUs;
        recordSamplesUs.reserve(samples);
        u64 totalAllocs = 0;
        u64 totalBytes  = 0;

        for (u32 s = 0; s < samples; ++s) {
            CpuProfiler::beginFrame();
            device.beginFrame({0.1f, 0.14f, 0.22f, 1.0f});

            const CpuMemorySnapshot memBefore = MemoryTracker::captureSnapshot();
            const u64 t0                      = CpuProfiler::readTicks();

            renderer.renderScene(device, scene);

            const u64 t1                  = CpuProfiler::readTicks();
            const CpuMemoryDelta memDelta = MemoryTracker::diff(memBefore, MemoryTracker::captureSnapshot());

            device.endFrame();

            recordSamplesUs.push_back(CpuProfiler::ticksToMicroseconds((t1 >= t0) ? (t1 - t0) : 0u));
            totalAllocs += memDelta.allocations;
            totalBytes  += memDelta.bytesAllocated;
            CpuProfiler::endFrame();
            (void)device.takeCompletedGpuProfiles();
        }

        const RenderStats rStats        = renderer.lastFrameStats();
        const GraphicsMemoryStats gMem  = device.queryMemoryStats();
        const u32 totalDraws            = rStats.drawCalls + rStats.shadowDrawCalls;

        BenchmarkResult res{};
        res.name                     = benchName;
        res.category                 = "render_submission";
        res.status                   = device.state() == GraphicsBackendState::Ready ? "ok" : "failed";
        res.seed                     = cli.seed;
        res.warmupIterations         = warmup;
        res.workUnitsPerSample       = totalDraws;
        res.workUnitLabel            = "draw_calls";
        res.cpuWall                  = analyzeSamples(recordSamplesUs);
        res.cpuSamplesUs             = recordSamplesUs;
        res.throughputPerSec         = (res.cpuWall.meanUs > 1.0e-9)
            ? (static_cast<f64>(totalDraws) * 1000000.0 / res.cpuWall.meanUs) : 0.0;
        res.avgHeapAllocs            = static_cast<f64>(totalAllocs) / static_cast<f64>(samples);
        res.avgHeapBytes             = static_cast<f64>(totalBytes)  / static_cast<f64>(samples);
        res.hasGraphicsMetrics       = true;
        res.uploadArenaUsedBytes     = gMem.activeUploadArena.usedBytes;
        res.uploadArenaCapacityBytes = gMem.activeUploadArena.capacityBytes;
        res.vramUsageBytes           = gMem.vramUsageBytes;
        res.vramBudgetBytes          = gMem.vramBudgetBytes;
        res.srvUsed                  = gMem.srvUsed;
        res.dsvUsed                  = gMem.dsvUsed;
        res.drawCallsPerFrame        = totalDraws;
        res.trianglesPerFrame        = rStats.trianglesSubmitted * 2u;
        res.uploadAllocationsPerFrame = gMem.activeUploadArena.allocationCount;
        res.transformBuildsPerFrame  = rStats.transformBuilds;
        res.geometryBindsPerFrame    = rStats.geometryBinds;
        res.textureBindsPerFrame     = rStats.textureBinds;
        if (device.isWarpAdapter()) {
            res.limitation = "Executed on Microsoft WARP12 software rasterizer.";
        }

        device.waitIdle();
        results.push_back(std::move(res));
    };

    // Helper for Suite 7: End-to-End Offscreen D3D12 Rendering (streaming multi-frame pipeline, NO per-frame waitIdle)
    auto runOffscreenBench = [&](const char* benchName, usize entityCount, u32 defaultWarmup, u32 defaultSamples, u64 salt) {
        if (!shouldRunBenchmark(benchName, cli)) {
            return;
        }
        const u32 warmup  = (cli.overrideWarmup > 0u)  ? cli.overrideWarmup  : defaultWarmup;
        const u32 samples = (cli.overrideSamples > 0u) ? cli.overrideSamples : defaultSamples;

        Scene scene{};
        populateDeterministicRenderScene(scene, cli.width, cli.height, entityCount, cli.seed ^ salt, cubeMesh, sphereMesh, texA, texB);

        for (u32 w = 0; w < warmup; ++w) {
            CpuProfiler::beginFrame();
            device.beginFrame({0.1f, 0.14f, 0.22f, 1.0f});
            renderer.renderScene(device, scene);
            device.endFrame();
            CpuProfiler::endFrame();
            (void)device.takeCompletedGpuProfiles();
        }

        std::vector<f64> cpuFrameSamplesUs;
        std::vector<f64> gpuFrameSamplesUs;
        cpuFrameSamplesUs.reserve(samples);
        gpuFrameSamplesUs.reserve(samples);

        u64 totalAllocs          = 0;
        u64 totalBytes           = 0;
        const u64 firstFrameId = device.submittedFrameNumber() + 1;
        const u64 lastFrameId = firstFrameId + samples - 1;
        const u64 droppedBefore = device.droppedGpuProfileCount();
        std::vector<GpuFrameProfile> gpuSamples;
        gpuSamples.reserve(samples);
        f64 sumGpuShadowUs       = 0.0;
        f64 sumGpuForwardUs      = 0.0;
        f64 sumCpuShadowRecUs    = 0.0;
        f64 sumCpuForwardRecUs   = 0.0;
        u32 gpuHarvestCount      = 0;

        auto harvest = [&] {
            for (const auto& gpuProf : device.takeCompletedGpuProfiles()) {
                if (gpuProf.completedFrameNumber < firstFrameId || gpuProf.completedFrameNumber > lastFrameId) continue;
                gpuSamples.push_back(gpuProf);
                gpuFrameSamplesUs.push_back(gpuProf.pass(GpuPassId::TotalFrame).gpuDurationUs);
                sumGpuShadowUs += gpuProf.pass(GpuPassId::ShadowPass).gpuDurationUs;
                sumGpuForwardUs += gpuProf.pass(GpuPassId::ForwardPass).gpuDurationUs;
                sumCpuShadowRecUs += gpuProf.pass(GpuPassId::ShadowPass).cpuRecordUs;
                sumCpuForwardRecUs += gpuProf.pass(GpuPassId::ForwardPass).cpuRecordUs;
                ++gpuHarvestCount;
            }
        };
        harvest();
        for (u32 s = 0; s < samples; ++s) {
            CpuProfiler::beginFrame();
            // Deterministic subtle camera orbit to avoid static pixel caching shortcuts
            const f32 angle = static_cast<f32>(s) * 0.015f;
            scene.camera().setPosition({std::sin(angle) * 28.0f, 18.0f, -std::cos(angle) * 28.0f});
            scene.camera().lookAt({0.0f, 0.0f, 0.0f});

            const CpuMemorySnapshot memBefore = MemoryTracker::captureSnapshot();
            const u64 t0                      = CpuProfiler::readTicks();

            device.beginFrame({0.1f, 0.14f, 0.22f, 1.0f});
            renderer.renderScene(device, scene);
            device.endFrame();

            const u64 t1                  = CpuProfiler::readTicks();
            const CpuMemoryDelta memDelta = MemoryTracker::diff(memBefore, MemoryTracker::captureSnapshot());

            cpuFrameSamplesUs.push_back(CpuProfiler::ticksToMicroseconds((t1 >= t0) ? (t1 - t0) : 0u));
            totalAllocs += memDelta.allocations;
            totalBytes  += memDelta.bytesAllocated;
            CpuProfiler::endFrame();

            harvest();
        }
        const bool drained = device.waitIdle(); // outside timed samples; collect the tail
        harvest();

        const RenderStats rStats       = renderer.lastFrameStats();
        const GraphicsMemoryStats gMem = device.queryMemoryStats();
        const u32 totalDraws           = rStats.drawCalls + rStats.shadowDrawCalls;

        BenchmarkResult res{};
        res.name                     = benchName;
        res.category                 = "render_offscreen";
        res.status                   = device.state() == GraphicsBackendState::Ready ? "ok" : "failed";
        res.seed                     = cli.seed;
        res.warmupIterations         = warmup;
        res.workUnitsPerSample       = 1u;
        res.workUnitLabel            = "frames";
        res.cpuWall                  = analyzeSamples(cpuFrameSamplesUs);
        res.cpuSamplesUs             = cpuFrameSamplesUs;
        res.firstFrameId             = firstFrameId;
        res.expectedGpuSamples       = device.isGpuProfilingActive() ? samples : 0;
        res.missingGpuSamples        = res.expectedGpuSamples > gpuSamples.size() ? res.expectedGpuSamples - gpuSamples.size() : 0;
        res.gpuSamples               = std::move(gpuSamples);
        if (!drained || res.missingGpuSamples || device.droppedGpuProfileCount() != droppedBefore)
            res.status = "failed";
        res.throughputPerSec         = (res.cpuWall.meanUs > 1.0e-9) ? (1000000.0 / res.cpuWall.meanUs) : 0.0;
        res.avgHeapAllocs            = static_cast<f64>(totalAllocs) / static_cast<f64>(samples);
        res.avgHeapBytes             = static_cast<f64>(totalBytes)  / static_cast<f64>(samples);
        res.hasGraphicsMetrics       = true;
        res.gpuFrame                 = analyzeSamples(gpuFrameSamplesUs);
        if (gpuHarvestCount > 0u) {
            res.gpuShadowMeanUs        = sumGpuShadowUs     / static_cast<f64>(gpuHarvestCount);
            res.gpuForwardMeanUs       = sumGpuForwardUs    / static_cast<f64>(gpuHarvestCount);
            res.cpuShadowRecordMeanUs  = sumCpuShadowRecUs  / static_cast<f64>(gpuHarvestCount);
            res.cpuForwardRecordMeanUs = sumCpuForwardRecUs / static_cast<f64>(gpuHarvestCount);
        }
        res.uploadArenaUsedBytes     = gMem.activeUploadArena.usedBytes;
        res.uploadArenaCapacityBytes = gMem.activeUploadArena.capacityBytes;
        res.vramUsageBytes           = gMem.vramUsageBytes;
        res.vramBudgetBytes          = gMem.vramBudgetBytes;
        res.srvUsed                  = gMem.srvUsed;
        res.dsvUsed                  = gMem.dsvUsed;
        res.drawCallsPerFrame        = totalDraws;
        res.trianglesPerFrame        = rStats.trianglesSubmitted * 2u;
        res.uploadAllocationsPerFrame = gMem.activeUploadArena.allocationCount;
        res.transformBuildsPerFrame  = rStats.transformBuilds;
        res.geometryBindsPerFrame    = rStats.geometryBinds;
        res.textureBindsPerFrame     = rStats.textureBinds;
        if (device.isWarpAdapter()) {
            res.limitation = "Executed on Microsoft WARP12 software rasterizer.";
        } else if (!device.isGpuProfilingActive()) {
            res.limitation = "GPU timestamp queries disabled in current build configuration.";
        }

        device.waitIdle();
        results.push_back(std::move(res));
    };

    runSubmissionBench("render.submission_cpu_256_entities",  256,  15, 80, 0x601ULL);
    runSubmissionBench("render.submission_cpu_2000_entities", 2000, 15, 60, 0x602ULL);
    runOffscreenBench("render.offscreen_frame_256_entities",  256,  20, 100, 0x701ULL);
    runOffscreenBench("render.offscreen_frame_1500_entities", 1500, 20,  80, 0x702ULL);

    cubeMesh.reset();
    sphereMesh.reset();
    texA.reset();
    texB.reset();
    renderer.shutdown();
    device.shutdown();
}

// ============================================================================
// Reporting & Export (Console, JSON, CSV)
// ============================================================================
void printConsoleReport(
    const HardwareEnvironment& env,
    const BenchmarkCliOptions& cli,
    const std::vector<BenchmarkResult>& results) {

    std::cout << "====================================================================================================\n";
    std::cout << std::format(" AGI Engine v{} — Performance Foundation Benchmark Suite\n", kEngineVersion);
    std::cout << "====================================================================================================\n";
    std::cout << std::format(" Timestamp (UTC)   : {}\n", env.timestampIso8601);
    std::cout << std::format(" OS                : {}\n", env.osVersion);
    std::cout << std::format(" CPU               : {} ({}P / {}L cores | L1d {} KB, L2 {} KB, L3 {} KB)\n",
                             env.cpuModel, env.physicalCores, env.logicalCores,
                             env.l1DataCacheKB, env.l2CacheKB, env.l3CacheKB);
    std::cout << std::format(" System RAM        : {} MB | QPC Frequency: {} Hz\n", env.systemRamMB, env.qpcFrequencyHz);
    std::cout << std::format(" GPU Adapter       : {}{}\n", env.gpuAdapterName, env.gpuIsWarp ? " [WARP12]" : "");
    if (env.gpuAvailable) {
        std::cout << std::format(" GPU Memory        : Dedicated {} MB | Budget {} MB | Shared {} MB | TS Freq {} Hz\n",
                                 env.gpuDedicatedVramMB, env.gpuVramBudgetMB, env.gpuSharedMemoryMB, env.gpuTimestampFrequencyHz);
    }
    std::cout << std::format(" Build             : {} ({}) | Profiling={} | LTO={} | PGO={}\n",
                             env.buildConfig, env.compiler,
                             env.profilingCompiledIn ? "ON" : "OFF",
                             env.ltoEnabled ? "ON" : "OFF",
                             env.pgoMode);
    std::cout << std::format(" Test Conditions   : Seed=0x{:08X} | Offscreen={}x{} | VSync={}\n",
                             cli.seed, cli.width, cli.height, cli.vsync ? "ON" : "OFF");
    std::cout << "----------------------------------------------------------------------------------------------------\n";
    std::cout << std::format(" {:<38} | {:>9} | {:>9} | {:>9} | {:>9} | {:>6} | {:>8}\n",
                             "Benchmark", "Mean(us)", "Med(us)", "P95(us)", "P99(us)", "CV(%)", "Allocs");
    std::cout << "----------------------------------------------------------------------------------------------------\n";

    for (const BenchmarkResult& r : results) {
        if (r.status != "ok") {
            std::cout << std::format(" {:<38} | [SKIPPED] {}\n", r.name, r.limitation);
            continue;
        }
        std::cout << std::format(
            " {:<38} | {:>9.2f} | {:>9.2f} | {:>9.2f} | {:>9.2f} | {:>6.2f} | {:>8.1f}\n",
            r.name,
            r.cpuWall.meanUs,
            r.cpuWall.medianUs,
            r.cpuWall.p95Us,
            r.cpuWall.p99Us,
            r.cpuWall.cvPercent,
            r.avgHeapAllocs
        );
        if (r.hasPhysicsBreakdown) {
            std::cout << std::format(
                "   -> CPU Physics Breakdown (us)        : Broadphase={:.2f} | Narrowphase={:.2f} | Solver={:.2f} | Heap={:.0f} B\n",
                r.cpuBroadphaseMeanUs, r.cpuNarrowphaseMeanUs, r.cpuSolverMeanUs, r.avgHeapBytes
            );
        }
        if (r.hasGraphicsMetrics && r.gpuFrame.sampleCount > 0u) {
            std::cout << std::format(
                "   -> GPU Async Timestamps (us)         : GpuFrame={:.2f} (P95 {:.2f}) | Shadow GPU={:.2f} (CPU {:.2f}) | Fwd GPU={:.2f} (CPU {:.2f})\n",
                r.gpuFrame.meanUs, r.gpuFrame.p95Us,
                r.gpuShadowMeanUs, r.cpuShadowRecordMeanUs,
                r.gpuForwardMeanUs, r.cpuForwardRecordMeanUs
            );
            std::cout << std::format(
                "   -> Graphics Memory & Descriptors     : Upload={}/{} B | VRAM={} KB | SRV={} DSV={} | Draws={}\n",
                r.uploadArenaUsedBytes, r.uploadArenaCapacityBytes,
                r.vramUsageBytes / 1024ULL, r.srvUsed, r.dsvUsed, r.drawCallsPerFrame
            );
        } else if (r.hasGraphicsMetrics) {
            std::cout << std::format(
                "   -> Submission Telemetry              : Upload={}/{} B | Draws={} | Tris={}\n",
                r.uploadArenaUsedBytes, r.uploadArenaCapacityBytes,
                r.drawCallsPerFrame, r.trianglesPerFrame
            );
        }
    }
    std::cout << "====================================================================================================\n";
}

bool writeJsonReport(
    const std::filesystem::path& filePath,
    const HardwareEnvironment& env,
    const BenchmarkCliOptions& cli,
    const std::vector<BenchmarkResult>& results) {

    if (filePath.has_parent_path()) {
        std::filesystem::create_directories(filePath.parent_path());
    }
    std::ofstream out(filePath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        AGI_LOG_ERROR("Failed to open JSON output path: {}", filePath.string());
        return false;
    }

    out << std::fixed << std::setprecision(4);
    out << "{\n";
    out << "  \"engineVersion\": \"" << jsonEscape(kEngineVersion) << "\",\n";
    out << "  \"timestampUtc\": \"" << jsonEscape(env.timestampIso8601) << "\",\n";
    out << "  \"schemaVersion\": 4,\n";
    out << "  \"observabilityChecksum\": " << g_benchmarkSink << ",\n";
    out << "  \"clocksAndTemperatures\": \"unavailable: no sensor collector configured\",\n";
    out << "  \"gpuValidation\": false,\n";
    out << "  \"environment\": {\n";
    out << "    \"os\": \"" << jsonEscape(env.osVersion) << "\",\n";
    out << "    \"cpuModel\": \"" << jsonEscape(env.cpuModel) << "\",\n";
    out << "    \"physicalCores\": " << env.physicalCores << ",\n";
    out << "    \"logicalCores\": " << env.logicalCores << ",\n";
    out << "    \"l1DataCacheKB\": " << env.l1DataCacheKB << ",\n";
    out << "    \"l2CacheKB\": " << env.l2CacheKB << ",\n";
    out << "    \"l3CacheKB\": " << env.l3CacheKB << ",\n";
    out << "    \"systemRamMB\": " << env.systemRamMB << ",\n";
    out << "    \"qpcFrequencyHz\": " << env.qpcFrequencyHz << ",\n";
    out << "    \"gpuAdapterName\": \"" << jsonEscape(env.gpuAdapterName) << "\",\n";
    out << "    \"gpuAvailable\": " << (env.gpuAvailable ? "true" : "false") << ",\n";
    out << "    \"gpuIsWarp\": " << (env.gpuIsWarp ? "true" : "false") << ",\n";
    out << "    \"gpuDedicatedVramMB\": " << env.gpuDedicatedVramMB << ",\n";
    out << "    \"gpuSharedMemoryMB\": " << env.gpuSharedMemoryMB << ",\n";
    out << "    \"gpuVramBudgetMB\": " << env.gpuVramBudgetMB << ",\n";
    out << "    \"gpuTimestampFrequencyHz\": " << env.gpuTimestampFrequencyHz << ",\n";
    out << "    \"buildConfig\": \"" << jsonEscape(env.buildConfig) << "\",\n";
    out << "    \"compiler\": \"" << jsonEscape(env.compiler) << "\",\n";
    out << "    \"profilingCompiledIn\": " << (env.profilingCompiledIn ? "true" : "false") << ",\n";
    out << "    \"ltoEnabled\": " << (env.ltoEnabled ? "true" : "false") << ",\n";
    out << "    \"pgoMode\": \"" << jsonEscape(env.pgoMode) << "\",\n";
    out << "    \"seed\": " << cli.seed << ",\n";
    out << "    \"offscreenWidth\": " << cli.width << ",\n";
    out << "    \"offscreenHeight\": " << cli.height << ",\n";
    out << "    \"vsync\": " << (cli.vsync ? "true" : "false") << "\n";
    out << "  },\n";
    out << "  \"benchmarks\": [\n";

    for (usize i = 0; i < results.size(); ++i) {
        const BenchmarkResult& r = results[i];
        out << "    {\n";
        out << "      \"name\": \"" << jsonEscape(r.name) << "\",\n";
        out << "      \"category\": \"" << jsonEscape(r.category) << "\",\n";
        out << "      \"status\": \"" << jsonEscape(r.status) << "\",\n";
        out << "      \"limitation\": \"" << jsonEscape(r.limitation) << "\",\n";
        out << "      \"seed\": " << r.seed << ",\n";
        out << "      \"warmupIterations\": " << r.warmupIterations << ",\n";
        out << "      \"sampleCount\": " << r.cpuWall.sampleCount << ",\n";
        out << "      \"workUnitsPerSample\": " << r.workUnitsPerSample << ",\n";
        out << "      \"workUnitLabel\": \"" << jsonEscape(r.workUnitLabel) << "\",\n";
        out << "      \"meanUs\": " << r.cpuWall.meanUs << ",\n";
        out << "      \"medianUs\": " << r.cpuWall.medianUs << ",\n";
        out << "      \"p95Us\": " << r.cpuWall.p95Us << ",\n";
        out << "      \"p99Us\": " << r.cpuWall.p99Us << ",\n";
        out << "      \"minUs\": " << r.cpuWall.minUs << ",\n";
        out << "      \"maxUs\": " << r.cpuWall.maxUs << ",\n";
        out << "      \"stddevUs\": " << r.cpuWall.stddevUs << ",\n";
        out << "      \"cvPercent\": " << r.cpuWall.cvPercent << ",\n";
        out << "      \"iqrUs\": " << r.cpuWall.iqrUs << ",\n";
        out << "      \"throughputPerSec\": " << r.throughputPerSec << ",\n";
        out << "      \"avgHeapAllocs\": " << r.avgHeapAllocs << ",\n";
        out << "      \"avgHeapBytes\": " << r.avgHeapBytes << ",\n";
        out << "      \"storageBytes\": " << r.storageBytes << ",\n";
        out << "      \"cpuBroadphaseMeanUs\": " << r.cpuBroadphaseMeanUs << ",\n";
        out << "      \"cpuNarrowphaseMeanUs\": " << r.cpuNarrowphaseMeanUs << ",\n";
        out << "      \"cpuSolverMeanUs\": " << r.cpuSolverMeanUs << ",\n";
        out << "      \"gpuFrameMeanUs\": " << r.gpuFrame.meanUs << ",\n";
        out << "      \"gpuFrameMedianUs\": " << r.gpuFrame.medianUs << ",\n";
        out << "      \"gpuFrameP95Us\": " << r.gpuFrame.p95Us << ",\n";
        out << "      \"gpuFrameP99Us\": " << r.gpuFrame.p99Us << ",\n";
        out << "      \"gpuFrameStddevUs\": " << r.gpuFrame.stddevUs << ",\n";
        out << "      \"gpuFrameIqrUs\": " << r.gpuFrame.iqrUs << ",\n";
        out << "      \"gpuFrameCvPercent\": " << r.gpuFrame.cvPercent << ",\n";
        out << "      \"firstFrameId\": " << r.firstFrameId << ",\n";
        out << "      \"expectedGpuSamples\": " << r.expectedGpuSamples << ",\n";
        out << "      \"collectedGpuSamples\": " << r.gpuSamples.size() << ",\n";
        out << "      \"missingGpuSamples\": " << r.missingGpuSamples << ",\n";
        out << "      \"cpuSamples\": [";
        for (usize j = 0; j < r.cpuSamplesUs.size(); ++j) {
            if (j) out << ',';
            out << "{\"frameId\":" << (r.firstFrameId ? r.firstFrameId + j : j + 1)
                << ",\"us\":" << r.cpuSamplesUs[j] << '}';
        }
        out << "],\n      \"gpuSamples\": [";
        for (usize j = 0; j < r.gpuSamples.size(); ++j) {
            if (j) out << ',';
            const auto& g = r.gpuSamples[j];
            out << "{\"frameId\":" << g.completedFrameNumber << ",\"passes\":[";
            for (usize k = 0; k < kGpuPassCount; ++k) {
                if (k) out << ',';
                out << "{\"gpuUs\":" << g.passes[k].gpuDurationUs << ",\"cpuUs\":" << g.passes[k].cpuRecordUs << '}';
            }
            out << "]}";
        }
        out << "],\n";
        out << "      \"gpuShadowMeanUs\": " << r.gpuShadowMeanUs << ",\n";
        out << "      \"gpuForwardMeanUs\": " << r.gpuForwardMeanUs << ",\n";
        out << "      \"cpuShadowRecordMeanUs\": " << r.cpuShadowRecordMeanUs << ",\n";
        out << "      \"cpuForwardRecordMeanUs\": " << r.cpuForwardRecordMeanUs << ",\n";
        out << "      \"uploadArenaUsedBytes\": " << r.uploadArenaUsedBytes << ",\n";
        out << "      \"uploadArenaCapacityBytes\": " << r.uploadArenaCapacityBytes << ",\n";
        out << "      \"vramUsageBytes\": " << r.vramUsageBytes << ",\n";
        out << "      \"vramBudgetBytes\": " << r.vramBudgetBytes << ",\n";
        out << "      \"srvUsed\": " << r.srvUsed << ",\n";
        out << "      \"dsvUsed\": " << r.dsvUsed << ",\n";
        out << "      \"drawCallsPerFrame\": " << r.drawCallsPerFrame << ",\n";
        out << "      \"trianglesPerFrame\": " << r.trianglesPerFrame << ",\n";
        out << "      \"uploadAllocationsPerFrame\": " << r.uploadAllocationsPerFrame << ",\n";
        out << "      \"transformBuildsPerFrame\": " << r.transformBuildsPerFrame << ",\n";
        out << "      \"geometryBindsPerFrame\": " << r.geometryBindsPerFrame << ",\n";
        out << "      \"textureBindsPerFrame\": " << r.textureBindsPerFrame << "\n";
        out << "    }" << ((i + 1u < results.size()) ? "," : "") << "\n";
    }

    out << "  ]\n";
    out << "}\n";
    return true;
}

bool writeCsvReport(
    const std::filesystem::path& filePath,
    const HardwareEnvironment& env,
    const BenchmarkCliOptions& cli,
    const std::vector<BenchmarkResult>& results) {

    if (filePath.has_parent_path()) {
        std::filesystem::create_directories(filePath.parent_path());
    }
    std::ofstream out(filePath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        AGI_LOG_ERROR("Failed to open CSV output path: {}", filePath.string());
        return false;
    }

    out << "name,category,status,build_config,cpu_model,gpu_adapter,seed,warmup,samples,"
           "mean_us,median_us,p95_us,p99_us,min_us,max_us,stddev_us,cv_percent,iqr_us,"
           "throughput_per_sec,avg_heap_allocs,avg_heap_bytes,"
           "cpu_broadphase_us,cpu_narrowphase_us,cpu_solver_us,"
           "gpu_frame_mean_us,gpu_frame_median_us,gpu_frame_p95_us,gpu_shadow_us,gpu_forward_us,"
           "cpu_shadow_rec_us,cpu_forward_rec_us,upload_used_bytes,upload_capacity_bytes,"
           "vram_usage_bytes,srv_used,draw_calls,limitation,gpu_p99_us,gpu_stddev_us,gpu_iqr_us,gpu_expected,gpu_collected,gpu_missing,storage_bytes\n";

    out << std::fixed << std::setprecision(4);
    for (const BenchmarkResult& r : results) {
        out << csvEscape(r.name) << ','
            << csvEscape(r.category) << ','
            << csvEscape(r.status) << ','
            << csvEscape(env.buildConfig) << ','
            << csvEscape(env.cpuModel) << ','
            << csvEscape(env.gpuAdapterName) << ','
            << cli.seed << ','
            << r.warmupIterations << ','
            << r.cpuWall.sampleCount << ','
            << r.cpuWall.meanUs << ','
            << r.cpuWall.medianUs << ','
            << r.cpuWall.p95Us << ','
            << r.cpuWall.p99Us << ','
            << r.cpuWall.minUs << ','
            << r.cpuWall.maxUs << ','
            << r.cpuWall.stddevUs << ','
            << r.cpuWall.cvPercent << ','
            << r.cpuWall.iqrUs << ','
            << r.throughputPerSec << ','
            << r.avgHeapAllocs << ','
            << r.avgHeapBytes << ','
            << r.cpuBroadphaseMeanUs << ','
            << r.cpuNarrowphaseMeanUs << ','
            << r.cpuSolverMeanUs << ','
            << r.gpuFrame.meanUs << ','
            << r.gpuFrame.medianUs << ','
            << r.gpuFrame.p95Us << ','
            << r.gpuShadowMeanUs << ','
            << r.gpuForwardMeanUs << ','
            << r.cpuShadowRecordMeanUs << ','
            << r.cpuForwardRecordMeanUs << ','
            << r.uploadArenaUsedBytes << ','
            << r.uploadArenaCapacityBytes << ','
            << r.vramUsageBytes << ','
            << r.srvUsed << ','
            << r.drawCallsPerFrame << ','
            << csvEscape(r.limitation) << ',' << r.gpuFrame.p99Us << ',' << r.gpuFrame.stddevUs << ','
            << r.gpuFrame.iqrUs << ',' << r.expectedGpuSamples << ',' << r.gpuSamples.size() << ','
            << r.missingGpuSamples << ',' << r.storageBytes << '\n';
    }
    return true;
}

bool parseCli(int argc, char** argv, BenchmarkCliOptions& out) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto nextVal = [&](std::string_view flag) -> const char* {
            if (i + 1 >= argc) {
                std::cerr << "Missing value after " << flag << "\n";
                return nullptr;
            }
            return argv[++i];
        };

        if (arg == "--seed") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.seed = std::strtoull(v, nullptr, 0);
        } else if (arg == "--warmup") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.overrideWarmup = static_cast<u32>(std::strtoul(v, nullptr, 10));
        } else if (arg == "--samples") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.overrideSamples = static_cast<u32>(std::strtoul(v, nullptr, 10));
        } else if (arg == "--filter") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.filter = v;
        } else if (arg == "--json") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.jsonPath = v;
        } else if (arg == "--csv") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.csvPath = v;
        } else if (arg == "--vsync") {
            const char* v = nextVal(arg);
            if (!v) return false;
            out.vsync = (std::strtoul(v, nullptr, 10) != 0u);
        } else if (arg == "--prefer-warp") {
            out.preferWarp = true;
        } else if (arg == "--resolution") {
            const char* v = nextVal(arg);
            if (!v) return false;
            const std::string_view sv(v);
            const usize sep = sv.find_first_of("xX");
            if (sep == std::string_view::npos || sep == 0u || sep + 1u >= sv.size()) {
                std::cerr << "Invalid --resolution format (expected WxH, e.g. 1280x720)\n";
                return false;
            }
            const std::string wStr(sv.substr(0u, sep));
            const std::string hStr(sv.substr(sep + 1u));
            const auto w = static_cast<u32>(std::strtoul(wStr.c_str(), nullptr, 10));
            const auto h = static_cast<u32>(std::strtoul(hStr.c_str(), nullptr, 10));
            if (w == 0u || h == 0u) {
                std::cerr << "Invalid --resolution dimensions\n";
                return false;
            }
            out.width  = w;
            out.height = h;
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: agi_benchmarks [--seed N] [--warmup N] [--samples N] [--filter STR]\n"
                         "                      [--json PATH] [--csv PATH] [--resolution WxH] [--vsync 0|1] [--prefer-warp]\n";
            std::exit(EXIT_SUCCESS);
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    BenchmarkCliOptions cli{};
    if (!parseCli(argc, argv, cli)) {
        return EXIT_FAILURE;
    }

    HardwareEnvironment env = queryHardwareEnvironment();
    std::vector<BenchmarkResult> results;
    results.reserve(64);

    registerProfilerBenchmarks(results, cli);
    registerMathBenchmarks(results, cli);
    registerSceneBenchmarks(results, cli);
    registerStorageBenchmarks(results, cli);
    registerBroadphaseBenchmarks(results, cli);
    registerNarrowphaseBenchmarks(results, cli);
    registerFullPhysicsBenchmarks(results, cli);
    registerScalablePhysicsBenchmarks(results, cli);
    registerGraphicsBenchmarks(results, env, cli);

    printConsoleReport(env, cli, results);

    bool exportOk = true;
    if (!cli.jsonPath.empty()) {
        if (writeJsonReport(cli.jsonPath, env, cli, results)) {
            std::cout << "Exported JSON benchmark report -> " << cli.jsonPath << "\n";
        } else {
            exportOk = false;
        }
    }
    if (!cli.csvPath.empty()) {
        if (writeCsvReport(cli.csvPath, env, cli, results)) {
            std::cout << "Exported CSV benchmark report  -> " << cli.csvPath << "\n";
        } else {
            exportOk = false;
        }
    }

    for (const auto& result : results) exportOk &= result.status == "ok";
    return exportOk ? EXIT_SUCCESS : EXIT_FAILURE;
}
