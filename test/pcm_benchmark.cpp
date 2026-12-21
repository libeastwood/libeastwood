// Dependency-free microbenchmark for equal-width PCM transforms.
#include "../src/PcmKernels.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using namespace eastwood::pcm;

using BiasFn = void (*)(const uint8_t*, uint8_t*, std::size_t);
using LayoutFn = void (*)(const uint8_t*, uint8_t*, std::size_t, uint8_t, uint8_t);

static void run(const char* name, std::size_t bytes, BiasFn kernel, BiasFn reference,
                std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    std::vector<uint8_t> expected(bytes);
    reference(in.data() + 1, expected.data(), bytes);
    kernel(in.data() + 1, out.data() + 3, bytes);
    if (!std::equal(expected.begin(), expected.end(), out.begin() + 3)) std::abort();
    constexpr unsigned iterations = 128;
    volatile uint64_t checksum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < iterations; ++i) {
        kernel(in.data() + 1, out.data() + 3, bytes);
        checksum = checksum + out[3 + (i * 65537 % bytes)];
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    std::printf("kind=bias8 kernel=%s bytes=%zu GBps=%.3f checksum=%llu\n",
        name, bytes, (bytes * iterations) / (elapsed * 1e6),
        static_cast<unsigned long long>(checksum));
}

static void runLayout(const char* name, std::size_t bytes, LayoutFn kernel, LayoutFn reference,
                      std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    std::vector<uint8_t> expected(bytes);
    reference(in.data() + 1, expected.data(), bytes / 2, 0x80, 0);
    kernel(in.data() + 1, out.data() + 3, bytes / 2, 0x80, 0);
    if (!std::equal(expected.begin(), expected.end(), out.begin() + 3)) std::abort();
    constexpr unsigned iterations = 128;
    volatile uint64_t checksum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < iterations; ++i) {
        kernel(in.data() + 1, out.data() + 3, bytes / 2, 0x80, 0);
        checksum = checksum + out[3 + (i * 65537 % bytes)];
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    std::printf("kind=layout16 kernel=%s bytes=%zu GBps=%.3f checksum=%llu\n",
        name, bytes, (bytes * iterations) / (elapsed * 1e6),
        static_cast<unsigned long long>(checksum));
}

int main()
{
    std::mt19937 rng(20261221);
    for (const std::size_t bytes : {std::size_t{64}, std::size_t{4096},
                                     std::size_t{65536}, std::size_t{1048576}}) {
        std::vector<uint8_t> in(bytes + 16), out(bytes + 16);
        for (auto& value : in) value = static_cast<uint8_t>(rng());
        run("scalar", bytes, bias8Scalar, bias8Scalar, in, out);
        run("dispatch", bytes, bias8, bias8Scalar, in, out);
        runLayout("scalar", bytes, layout16Scalar<true>, layout16Scalar<true>, in, out);
        runLayout("dispatch", bytes, layout16<true>, layout16Scalar<true>, in, out);
#ifdef EASTWOOD_PCM_STD_SIMD
        run("stdsimd", bytes, bias8Standard, bias8Scalar, in, out);
        runLayout("stdsimd", bytes, layout16Standard<true>, layout16Scalar<true>, in, out);
#endif
#ifdef EASTWOOD_PCM_X86_TARGETS
        if (selectedBackend() != Backend::scalar) {
            run("sse2", bytes, bias8Sse2, bias8Scalar, in, out);
            runLayout("sse2", bytes, layout16Sse2<true>, layout16Scalar<true>, in, out);
        }
        if (selectedBackend() == Backend::avx2 || selectedBackend() == Backend::avx512) {
            run("avx2", bytes, bias8Avx2, bias8Scalar, in, out);
            runLayout("avx2", bytes, layout16Avx2<true>, layout16Scalar<true>, in, out);
        }
        if (selectedBackend() == Backend::avx512) {
            run("avx512", bytes, bias8Avx512, bias8Scalar, in, out);
            runLayout("avx512", bytes, layout16Avx512<true>, layout16Scalar<true>, in, out);
        }
#endif
    }
}
