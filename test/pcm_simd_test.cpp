#include "../src/PcmKernels.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

using namespace eastwood::pcm;

static void require(bool result)
{
    if (!result) {
        std::cerr << "PCM kernel mismatch\n";
        std::abort();
    }
}

template<bool Swap>
static void checkLayout(const uint8_t* input, std::size_t count, unsigned offset)
{
    for (uint8_t first : {uint8_t{0}, uint8_t{0x80}})
        for (uint8_t second : {uint8_t{0}, uint8_t{0x80}}) {
            const auto size = count * 2 + offset + 64;
            std::vector<uint8_t> expected(size, 0xA5), actual(size, 0xA5);
            layout16Scalar<Swap>(input, expected.data() + offset, count, first, second);
            const auto check = [&](auto kernel) {
                std::fill(actual.begin(), actual.end(), 0xA5);
                kernel(input, actual.data() + offset, count, first, second);
                require(actual == expected);
            };
            check(layout16<Swap>);
#ifdef EASTWOOD_PCM_STD_SIMD
            check(layout16Standard<Swap>);
#endif
#ifdef EASTWOOD_PCM_X86_TARGETS
            if (selectedBackend() != Backend::scalar) check(layout16Sse2<Swap>);
            if (selectedBackend() == Backend::avx2 || selectedBackend() == Backend::avx512)
                check(layout16Avx2<Swap>);
            if (selectedBackend() == Backend::avx512) check(layout16Avx512<Swap>);
#endif
        }
}

int main()
{
#ifdef EASTWOOD_PCM_REQUIRE_AVX512
    require(selectedBackend() == Backend::avx512);
#endif
#ifdef EASTWOOD_PCM_STD_SIMD
    std::cout << "C++26 std::simd backend enabled\n";
#endif
    std::mt19937 rng(20261221);
    for (unsigned offset = 0; offset < 64; ++offset) {
        for (std::size_t count = 0; count <= 257; ++count) {
            // Input allocation ends at the final sample (ASan detects overreads).
            std::vector<uint8_t> input(2 * count + offset + (count == 0));
            for (auto& byte : input) byte = static_cast<uint8_t>(rng());
            const auto* source = input.data() + offset;
            checkLayout<false>(source, count, offset);
            checkLayout<true>(source, count, offset);
            std::vector<uint8_t> biasInput(count + offset + (count == 0));
            for (auto& byte : biasInput) byte = static_cast<uint8_t>(rng());
            const auto* biasSource = biasInput.data() + offset;
            std::vector<uint8_t> expected(count + offset + 64, 0xA5), actual(expected);
            bias8Scalar(biasSource, expected.data() + offset, count);
            const auto check = [&](auto kernel) {
                std::fill(actual.begin(), actual.end(), 0xA5);
                kernel(biasSource, actual.data() + offset, count);
                require(actual == expected);
            };
            check(bias8);
#ifdef EASTWOOD_PCM_STD_SIMD
            check(bias8Standard);
#endif
#ifdef EASTWOOD_PCM_X86_TARGETS
            if (selectedBackend() != Backend::scalar) check(bias8Sse2);
            if (selectedBackend() == Backend::avx2 || selectedBackend() == Backend::avx512)
                check(bias8Avx2);
            if (selectedBackend() == Backend::avx512) check(bias8Avx512);
#endif
        }
    }
    constexpr auto max = std::numeric_limits<uint32_t>::max();
    static_assert(ceilResampleFrames(0, 44100, 48000) == 0);
    static_assert(ceilResampleFrames(44100, 44100, 48000) == 48000);
    static_assert(ceilResampleFrames(1, 44100, 48000) == 2);
    static_assert(ceilResampleFrames(max, max, max) == max);
    static_assert(ceilResampleFrames(max, 1, max) == uint64_t{max} * max);
    std::cout << "PCM parity passed; selected backend=" << static_cast<int>(selectedBackend()) << '\n';
}
