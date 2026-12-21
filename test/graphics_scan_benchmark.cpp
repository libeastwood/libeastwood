// Standalone, opt-in scanner microbenchmarks. These measure hot-cache
// comparisons, not end-to-end WSA/SHP frame decoding or game frame rates.
#include "../src/GraphicsScanKernels.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <random>
#include <vector>

using namespace eastwood::graphics_scan;

template<class F>
static void measure(const char* operation, const char* backend, std::size_t bytes, F f)
{
    constexpr unsigned warmups = 2, iterations = 50;
    uint64_t checksum = 0;
    for (unsigned i = 0; i < warmups; ++i)
        checksum += f();
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < iterations; ++i) {
        checksum += f();
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }
    const auto millis = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    std::printf("operation=%s backend=%s bytes=%zu GBps=%.3f checksum=%llu\n",
        operation, backend, bytes,
        (static_cast<double>(bytes) * iterations) / (millis * 1e6),
        static_cast<unsigned long long>(checksum));
}

int main()
{
    const auto backend = selectedBackend();
    for (auto bytes : {std::size_t{4096}, std::size_t{65536}, std::size_t{1048576}}) {
        std::vector<uint8_t> previous(bytes), next(bytes);
        std::mt19937 rng(20261221);
        for (auto& byte : previous)
            byte = static_cast<uint8_t>(rng());

        next = previous;
        next[0] ^= 1; // Walk over an unchanged suffix from the end.
        measure("suffix", "scalar", bytes, [&] {
            return differingPrefixScalar(previous.data(), next.data(), bytes);
        });
        measure("suffix", "dispatch", bytes, [&] {
            return differingPrefix(previous.data(), next.data(), bytes, backend);
        });

        for (std::size_t i = 0; i < bytes; ++i)
            next[i] = previous[i] ^ 0x5a;
        next.back() ^= 1;
        measure("xor", "scalar", bytes, [&] {
            return xorPrefixScalar(previous.data(), next.data(), 0x5a, bytes);
        });
        measure("xor", "dispatch", bytes, [&] {
            return xorPrefix(previous.data(), next.data(), 0x5a, bytes, backend);
        });
    }
}
