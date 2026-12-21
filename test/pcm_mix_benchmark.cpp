#include "../src/PcmMixKernels.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using namespace eastwood::pcm;
using Kernel = void (*)(const uint8_t*, uint8_t*, std::size_t,
                        bool, bool, bool, bool, bool, bool) noexcept;

static void bench(Kernel kernel, const char* name, std::size_t frames, bool in16, bool out16)
{
    std::mt19937 rng(42);
    std::vector<uint8_t> input(frames * (in16 ? 4 : 2));
    std::vector<uint8_t> output(frames * (out16 ? 2 : 1));
    for (auto& value : input) value = static_cast<uint8_t>(rng());
    constexpr unsigned iterations = 100;
    uint64_t checksum = 0;
    // A warmup pass avoids measuring initial dispatch or cold instruction cache.
    kernel(input.data(), output.data(), frames, in16, false, true, out16, false, true);
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < iterations; ++i) {
        kernel(input.data(), output.data(), frames, in16, false, true, out16, false, true);
        checksum += output[(i * 65537u) % output.size()];
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }
    const auto ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    std::printf("kind=stereo-mono kernel=%s inputBits=%u outputBits=%u frames=%zu GBps=%.3f checksum=%llu\n",
        name, in16 ? 16 : 8, out16 ? 16 : 8, frames,
        (input.size() * iterations) / (ms * 1e6),
        static_cast<unsigned long long>(checksum));
}

int main()
{
    for (const auto frames : {std::size_t{16}, std::size_t{128},
                              std::size_t{4096}, std::size_t{65536}, std::size_t{1048576}})
        for (bool in16 : {false, true})
            for (bool out16 : {false, true}) {
                bench(mixStereoScalar, "scalar", frames, in16, out16);
#ifdef EASTWOOD_PCM_X86_TARGETS
                if (selectedBackend() == Backend::avx512)
                    bench(mixStereoAvx512, "avx512", frames, in16, out16);
#endif
                bench(mixStereo, "dispatch", frames, in16, out16);
            }
}
