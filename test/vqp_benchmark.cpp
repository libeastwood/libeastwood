// Standalone, dependency-free VQP microbenchmark.
// Build with -O3 and run on each target ISA. All kernels use identical inputs.
#include "../src/VqpKernels.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using namespace eastwood::vqp;

template<bool RedMean, typename F>
static void measure(const char* name, const PaletteChannels& pal,
                    const std::vector<std::array<int, 3>>& targets, F kernel)
{
    constexpr int warmups = 2, runs = 5;
    uint64_t checksum = 0;
    std::chrono::duration<double, std::milli> total{};
    for (int iteration = -warmups; iteration < runs; ++iteration) {
        const auto start = std::chrono::steady_clock::now();
        uint64_t current = 0;
        for (const auto& target : targets) {
            current += kernel(pal, target[0], target[1], target[2]);
            std::atomic_signal_fence(std::memory_order_seq_cst);
        }
        const auto end = std::chrono::steady_clock::now();
        if (iteration >= 0) {
            total += end - start;
            checksum += current;
        }
    }
    std::printf("metric=%s kernel=%s queries=%zu mean_ms=%.3f checksum=%llu\n",
        RedMean ? "redmean" : "rgb", name, targets.size(), total.count() / runs,
        static_cast<unsigned long long>(checksum));
}

int main()
{
    std::mt19937 rng(20261221);
    PaletteChannels pal;
    for (unsigned i = 0; i < paletteSize; ++i) {
        pal.r[i] = static_cast<int>(rng() % 256);
        pal.g[i] = static_cast<int>(rng() % 256);
        pal.b[i] = static_cast<int>(rng() % 256);
    }
    std::vector<std::array<int, 3>> targets;
    targets.reserve(10000);
    for (int i = 0; i < 10000; ++i)
        targets.push_back({static_cast<int>(rng() % 256),
                           static_cast<int>(rng() % 256),
                           static_cast<int>(rng() % 256)});

    const auto benchmark = [&]<bool redMean> {
        measure<redMean>("scalar", pal, targets, bestScalar<redMean>);
#ifdef EASTWOOD_PCM_STD_SIMD
        measure<redMean>("stdsimd", pal, targets, bestStandard<redMean>);
#endif
#ifdef EASTWOOD_SIMD_X86_TARGETS
        if (eastwood::simd::selectedBackend() == eastwood::simd::Backend::avx512)
            measure<redMean>("avx512", pal, targets, bestAvx512<redMean>);
#endif
        measure<redMean>("dispatch", pal, targets, best<redMean>);
    };
    benchmark.operator()<false>();
    benchmark.operator()<true>();
}
