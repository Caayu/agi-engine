// Scratch probe (not part of the engine): isolates what drives the cost of the
// scene.iterate_dense_32768 loop. Same loop shape as the benchmark:
//   for (const Rec& e : dense) sum += e.x + e.y;   (one chained scalar add per record)
// Variables: record stride, how the block was obtained (growth with frees vs
// reserve), an optional delay between setup and sampling, and an optional
// unrelated large free right before sampling.
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

volatile unsigned long long g_sink = 0;

template <size_t Stride>
struct Rec {
    char  cold[32];           // std::string name in Entity
    float x, y, z;            // transform.position at offset 32, as in Entity
    char  rest[Stride - 44];
};

static double qpcUs(long long ticks, long long freq) { return 1e6 * double(ticks) / double(freq); }

static void spinMs(double ms) {
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    do { QueryPerformanceCounter(&b); } while (qpcUs(b.QuadPart - a.QuadPart, f.QuadPart) < ms * 1000.0);
}

template <size_t Stride>
static void run(const char* mode, size_t n, int samples) {
    using R = Rec<Stride>;
    static_assert(sizeof(R) == Stride);
    std::vector<R> v;
    const bool grow = std::strstr(mode, "grow") != nullptr;
    if (!grow) v.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (grow && v.size() == v.capacity()) v.reserve(v.empty() ? 16 : v.capacity() * 2); // SlotMap policy
        R r{}; r.x = float(i); r.y = 0.5f * float(i); r.z = 1.0f;
        v.push_back(r);
    }
    if (std::strstr(mode, "bigfree")) {
        const size_t bytes = 16u << 20;
        char* p = static_cast<char*>(std::malloc(bytes));
        std::memset(p, 1, bytes);
        std::free(p);
    }
    if (std::strstr(mode, "otherwarm")) {
        std::vector<R> other(n);
        for (size_t i = 0; i < n; ++i) { other[i].x = float(i); other[i].y = 1.0f; }
        for (int p = 0; p < 80; ++p) { float s2 = 0.0f; for (const R& e : other) s2 += e.x + e.y; unsigned b2; std::memcpy(&b2, &s2, 4); g_sink ^= b2; _ReadWriteBarrier(); }
    }
    if (std::strstr(mode, "spin")) spinMs(8.0);

    LARGE_INTEGER f; QueryPerformanceFrequency(&f);
    std::vector<double> us(samples), alu(samples);
    std::vector<int> cpu(samples);
    for (int s = 0; s < samples; ++s) {
        {   // latency-bound integer chain: 8192 x (imul 3c + add 1c) = 32768 core cycles
            LARGE_INTEGER a0, b0; QueryPerformanceCounter(&a0);
            unsigned long long x = g_sink | 1ull;
            for (unsigned i = 0; i < 8192u; ++i) x = x * 0x9E3779B97F4A7C15ull + i;
            QueryPerformanceCounter(&b0);
            g_sink ^= x; _ReadWriteBarrier();
            alu[s] = qpcUs(b0.QuadPart - a0.QuadPart, f.QuadPart);
        }
        cpu[s] = int(GetCurrentProcessorNumber());
        LARGE_INTEGER a, b; QueryPerformanceCounter(&a);
        float sum = 0.0f;
        for (const R& e : v) sum += e.x + e.y;
        QueryPerformanceCounter(&b);
        unsigned bits; std::memcpy(&bits, &sum, 4); g_sink = g_sink * 1099511628211ULL ^ bits; _ReadWriteBarrier();
        us[s] = qpcUs(b.QuadPart - a.QuadPart, f.QuadPart);
    }
    if (std::strstr(mode, "trace")) {
        std::printf("trace (cpu:mem_us/alu_us):");
        for (int s = 0; s < 60; ++s) std::printf(" %d:%.0f/%.1f", cpu[s], us[s], alu[s]);
        std::printf("\n  tail:");
        for (int s = samples - 12; s < samples; ++s) std::printf(" %d:%.0f/%.1f", cpu[s], us[s], alu[s]);
        std::printf("\n");
    }
    auto med = [&](int lo, int hi) { std::vector<double> t(us.begin() + lo, us.begin() + hi); std::sort(t.begin(), t.end()); return t[t.size() / 2]; };
    std::printf("%-14s stride=%3zu n=%zu addr%%64=%2zu first20=%.1f mid(20-100)=%.1f steady(100-%d)=%.1f min=%.1f\n",
                mode, Stride, n, size_t(reinterpret_cast<uintptr_t>(v.data()) % 64), med(0, 20), med(20, 100), samples,
                med(100, samples), *std::min_element(us.begin(), us.end()));
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "grow";
    const size_t stride = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 144;
    const size_t n = argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 32768;
    const int samples = 400;
    switch (stride) {
        case 64:  run<64>(mode, n, samples); break;
        case 112: run<112>(mode, n, samples); break;
        case 128: run<128>(mode, n, samples); break;
        case 144: run<144>(mode, n, samples); break;
        case 152: run<152>(mode, n, samples); break;
        case 160: run<160>(mode, n, samples); break;
        default: std::printf("unsupported stride\n"); return 1;
    }
    return 0;
}
