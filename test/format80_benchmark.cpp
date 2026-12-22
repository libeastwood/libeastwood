#include <eastwood/GraphicsCompression.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <span>
#include <vector>
#include <cstdlib>

namespace eastwood {
std::vector<uint8_t> encodeFormat80ScalarReference(std::span<const uint8_t>);
std::vector<uint8_t> encodeFormat80Unpruned(std::span<const uint8_t>);
}

using Fn = std::vector<uint8_t> (*)(std::span<const uint8_t>);

static void measure(const char* pattern, const char* name,
                    const std::vector<uint8_t>& input, Fn encode)
{
    constexpr int warmups = 2, repetitions = 7;
    uint64_t checksum = 0;
    double millis = 0;
    for (int i = -warmups; i < repetitions; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = encode(input);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (i >= 0) {
            millis += elapsed;
            checksum += result.size();
        }
    }
    std::printf("module=format80 pattern=%s backend=%s input=%zu mean_ms=%.3f checksum=%llu\n",
        pattern, name, input.size(), millis / repetitions,
        static_cast<unsigned long long>(checksum));
}

int main()
{
    std::mt19937 rng(20261221);
    for (int mode = 0; mode < 5; ++mode) {
        const char* pattern = mode == 0 ? "uniform" :
            mode == 1 ? "long-runs" :
            mode == 2 ? "tiles" : mode == 3 ? "random" : "repeated-rows";
        std::vector<uint8_t> input(65536);
        for (std::size_t i = 0; i < input.size(); ++i)
            input[i] = mode == 0 ? 42 :
                mode == 1 ? static_cast<uint8_t>(i / 8192) :
                mode == 2 ? static_cast<uint8_t>(i / 32) :
                mode == 3 ? static_cast<uint8_t>(rng()) :
                            static_cast<uint8_t>(i % 256);
        const auto pruned = eastwood::encodeFormat80(input);
        if (pruned != eastwood::encodeFormat80ScalarReference(input) ||
            pruned != eastwood::encodeFormat80Unpruned(input))
            std::abort();
        measure(pattern, "scalar", input, eastwood::encodeFormat80ScalarReference);
        measure(pattern, "unpruned", input, eastwood::encodeFormat80Unpruned);
        measure(pattern, "pruned", input, eastwood::encodeFormat80);
    }
}
