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
    // Exhaust the entire 16-bit PCM domain. Compare the SIMD implementation
    // against the original signed integer rounding (ties away from zero).
    const std::size_t samples = 65536;
    std::vector<uint8_t> src16(samples * 2 + 64), result8(samples + 64, 0x5A);
    for (bool big : {false, true}) {
        for (bool inSigned : {false, true}) {
            for (bool outSigned : {false, true}) {
                for (unsigned i = 0; i < samples; ++i) {
                    src16[2 * i + (big ? 0 : 1)] = static_cast<uint8_t>(i >> 8);
                    src16[2 * i + (big ? 1 : 0)] = static_cast<uint8_t>(i);
                }
                shrink16To8(src16.data(), result8.data() + 3, samples,
                            big, inSigned, outSigned);
                for (unsigned i = 0; i < samples; ++i) {
                    int value = static_cast<int>(i);
                    if (!inSigned) value -= 32768;
                    else if (value >= 32768) value -= 65536;
                    value = (value + (value < 0 ? -128 : 128)) / 256;
                    value = std::clamp(value, -128, 127);
                    const uint8_t expected = static_cast<uint8_t>(
                        value + (outSigned ? 0 : 128));
                    require(result8[i + 3] == expected);
                }
#ifdef EASTWOOD_PCM_X86_TARGETS
                if (selectedBackend() == Backend::avx512) {
                    std::fill(result8.begin(), result8.end(), 0x5A);
                    shrink16To8Avx512(src16.data(), result8.data() + 3, samples,
                                       big, inSigned, outSigned);
                    for (unsigned i = 0; i < samples; ++i) {
                        int value = static_cast<int>(i);
                        if (!inSigned) value -= 32768;
                        else if (value >= 32768) value -= 65536;
                        value = (value + (value < 0 ? -128 : 128)) / 256;
                        const auto expected = static_cast<uint8_t>(
                            std::clamp(value, -128, 127) + (outSigned ? 0 : 128));
                        require(result8[i + 3] == expected);
                    }
                }
#endif
            }
        }
    }
    for (bool inputSigned : {false, true})
        for (bool outputSigned : {false, true})
            for (bool big : {false, true}) {
                std::vector<uint8_t> src(256 + 64), dst(512 + 64, 0xA5);
                for (unsigned i = 0; i < 256; ++i) src[i] = static_cast<uint8_t>(i);
                expand8To16(src.data(), dst.data() + 3, 256,
                            inputSigned != outputSigned, big);
                for (unsigned i = 0; i < 256; ++i) {
                    int sample = static_cast<int>(i);
                    if (inputSigned && sample >= 128) sample -= 256;
                    if (!inputSigned) sample -= 128;
                    int word = sample * 256 + (outputSigned ? 0 : 32768);
                    const auto high = static_cast<uint8_t>(word >> 8);
                    require(dst[3 + 2 * i + (big ? 0 : 1)] == high);
                    require(dst[3 + 2 * i + (big ? 1 : 0)] == 0);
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
