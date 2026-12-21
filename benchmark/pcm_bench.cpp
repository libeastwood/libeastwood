#include "../src/PcmKernels.h"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace eastwood::pcm;
namespace {
using Kernel = void (*)(const uint8_t*, uint8_t*, std::size_t);
using Layout = void (*)(const uint8_t*, uint8_t*, std::size_t, uint8_t, uint8_t);
using Clock = std::chrono::steady_clock;

template<Layout F>
void swapAndBias(const uint8_t* in, uint8_t* out, std::size_t bytes)
{
    F(in, out, bytes / 2, 0x80, 0);
}

struct Entry {
    const char* name;
    Kernel kernel;
    std::vector<double> rates;
};

std::vector<Entry> backends(bool layout)
{
    std::vector<Entry> entries{
        {"scalar", layout ? swapAndBias<layout16Scalar<true>> : bias8Scalar, {}},
        {"dispatch", layout ? swapAndBias<layout16<true>> : bias8, {}}};
#ifdef EASTWOOD_PCM_STD_SIMD
    entries.push_back({"stdsimd", layout ? swapAndBias<layout16Standard<true>> : bias8Standard, {}});
#endif
#ifdef EASTWOOD_PCM_X86_TARGETS
    const auto selected = selectedBackend();
    if (selected != Backend::scalar)
        entries.push_back({"SSE2", layout ? swapAndBias<layout16Sse2<true>> : bias8Sse2, {}});
    if (selected == Backend::avx2 || selected == Backend::avx512)
        entries.push_back({"AVX2", layout ? swapAndBias<layout16Avx2<true>> : bias8Avx2, {}});
    if (selected == Backend::avx512)
        entries.push_back({"AVX512", layout ? swapAndBias<layout16Avx512<true>> : bias8Avx512, {}});
#endif
    return entries;
}

double elapsed(Kernel kernel, const uint8_t* in, uint8_t* out,
               std::size_t bytes, std::size_t iterations)
{
    // Make each call observable to the optimizer, including under LTO.
    // The same indirect-call overhead applies to all backends.
    Kernel volatile invoke = kernel;
    const auto start = Clock::now();
    for (std::size_t i = 0; i < iterations; ++i)
        invoke(in, out, bytes);
    return std::chrono::duration<double>(Clock::now() - start).count();
}

void verify(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected)
{
    if (actual != expected)
        throw std::runtime_error("PCM parity or output guard mismatch");
}

void measure(bool layout, std::size_t bytes, unsigned repeats,
             double targetSeconds, std::mt19937& rng)
{
    // Unaligned inputs/outputs and guard bytes; counts also cover scalar tails.
    std::vector<uint8_t> input(bytes + 1), output(bytes + 67, 0xA5), expected(output);
    for (auto& v : input) v = static_cast<uint8_t>(rng());
    auto entries = backends(layout);
    entries.front().kernel(input.data() + 1, expected.data() + 3, bytes);
    for (auto& entry : entries) {
        std::fill(output.begin(), output.end(), 0xA5);
        entry.kernel(input.data() + 1, output.data() + 3, bytes);
        verify(output, expected);
    }
    for (unsigned rep = 0; rep < repeats; ++rep) {
        std::shuffle(entries.begin(), entries.end(), rng);
        for (auto& entry : entries) {
            std::size_t iterations = 1;
            double seconds;
            constexpr std::size_t limit = 1u << 24;
            do {
                seconds = elapsed(entry.kernel, input.data() + 1, output.data() + 3,
                                  bytes, iterations);
                if (seconds >= targetSeconds / 8 || iterations >= limit) break;
                iterations *= 2;
            } while (true);
            const double estimate = seconds > 0 ? iterations * targetSeconds / seconds : limit;
            iterations = static_cast<std::size_t>(std::clamp(estimate, 1.0, double(limit)));
            seconds = elapsed(entry.kernel, input.data() + 1, output.data() + 3,
                              bytes, iterations);
            if (seconds <= 0) throw std::runtime_error("Clock resolution too low");
            verify(output, expected);
            entry.rates.push_back(double(bytes) * iterations / seconds / (1ull << 30));
        }
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return std::string_view(a.name) < std::string_view(b.name);
    });
    for (auto& entry : entries) {
        auto& rates = entry.rates;
        std::sort(rates.begin(), rates.end());
        std::cout << (layout ? "layout16" : "bias8") << ',' << bytes << ',' << entry.name
                  << ',' << rates[rates.size() / 2] << ',' << rates.front() << ',' << rates.back() << '\n';
    }
}
} // namespace

int main(int argc, char** argv)
{
    const bool quick = argc == 2 && std::string_view(argv[1]) == "--quick";
    if (argc != 1 && !quick) {
        std::cerr << "Usage: eastwood-pcm-bench [--quick]\n";
        return 2;
    }
    std::cerr << "selected_backend=" << static_cast<int>(selectedBackend()) << '\n';
#ifdef EASTWOOD_PCM_STD_SIMD
    std::cerr << "stdsimd=enabled\n";
#else
    std::cerr << "stdsimd=unavailable\n";
#endif
    std::mt19937 rng(221);
    std::cout << "kernel,bytes,backend,median_GiB_s,min_GiB_s,max_GiB_s\n"
              << std::fixed << std::setprecision(3);
    try {
        for (bool layout : {false, true})
            for (std::size_t bytes : {256u, 258u, 4096u, 65536u, 1048576u, 33554432u}) {
                if (quick && bytes > 65536) continue;
                measure(layout, bytes, quick ? 3 : 7, quick ? 0.002 : 0.025, rng);
            }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
