#ifndef EASTWOOD_PCM_KERNELS_H
#define EASTWOOD_PCM_KERNELS_H

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#ifdef EASTWOOD_PCM_STD_SIMD
#include <simd>
#endif
#if defined(EASTWOOD_PCM_REQUIRE_STD_SIMD) && !defined(EASTWOOD_PCM_STD_SIMD)
#error "C++26 std::simd support is required for this build"
#endif

#ifdef LIBEASTWOOD_HAVE_CPUINFO
#include <cpuinfo.h>
#endif

#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) && \
    (defined(__i386__) || defined(__x86_64__))
#include <immintrin.h>
#define EASTWOOD_PCM_X86_TARGETS 1
#endif

namespace eastwood::pcm {

// Input rates are nonzero and PCM frame counts fit in uint32_t.
constexpr uint64_t ceilResampleFrames(uint32_t frames, uint32_t inRate, uint32_t outRate)
{
    const auto numerator = uint64_t{frames} * outRate;
    return numerator / inRate + (numerator % inRate != 0);
}

enum class Backend { scalar, sse2, avx2, avx512, standard };

static inline void bias8Scalar(const uint8_t* input, uint8_t* output, std::size_t count)
{
    for (std::size_t i = 0; i < count; ++i)
        output[i] = input[i] ^ 0x80;
}

template<bool Swap>
static inline void layout16Scalar(const uint8_t* input, uint8_t* output, std::size_t count,
                                  uint8_t firstMask, uint8_t secondMask)
{
    for (std::size_t i = 0; i < count; ++i) {
        const auto first = input[2 * i] ^ firstMask;
        const auto second = input[2 * i + 1] ^ secondMask;
        output[2 * i + (Swap ? 1 : 0)] = static_cast<uint8_t>(first);
        output[2 * i + (Swap ? 0 : 1)] = static_cast<uint8_t>(second);
    }
}

#ifdef EASTWOOD_PCM_STD_SIMD
// The standard backend uses the baseline ISA selected at build time.
// Keep byte buffers unaligned-safe and avoid creating uint16_t aliases.
static inline void bias8Standard(const uint8_t* input, uint8_t* output, std::size_t count)
{
    using V = std::simd::vec<uint8_t>;
    constexpr auto width = static_cast<std::size_t>(V::size());
    const V mask(uint8_t{0x80});
    while (count >= width) {
        const auto data = std::simd::unchecked_load<V>(std::span(input, width));
        std::simd::unchecked_store(data ^ mask, std::span(output, width));
        input += width; output += width; count -= width;
    }
    bias8Scalar(input, output, count);
}

template<bool Swap>
static inline void layout16Standard(const uint8_t* input, uint8_t* output, std::size_t count,
                                    uint8_t firstMask, uint8_t secondMask)
{
    if constexpr (std::endian::native != std::endian::little &&
                  std::endian::native != std::endian::big) {
        return layout16Scalar<Swap>(input, output, count, firstMask, secondMask);
    } else {
        using V = std::simd::vec<uint16_t>;
        constexpr auto width = static_cast<std::size_t>(V::size());
        const uint16_t wordMask = std::endian::native == std::endian::little
            ? static_cast<uint16_t>(firstMask | (uint16_t{secondMask} << 8))
            : static_cast<uint16_t>(secondMask | (uint16_t{firstMask} << 8));
        const V mask(wordMask);
        while (count >= width) {
            std::array<uint16_t, width> words;
            std::memcpy(words.data(), input, width * sizeof(uint16_t));
            auto data = std::simd::unchecked_load<V>(std::span(words)) ^ mask;
            if constexpr (Swap)
                data = (data << 8) | (data >> 8);
            std::simd::unchecked_store(data, std::span(words));
            std::memcpy(output, words.data(), width * sizeof(uint16_t));
            input += 2 * width; output += 2 * width; count -= width;
        }
        layout16Scalar<Swap>(input, output, count, firstMask, secondMask);
    }
}
#endif

#ifdef EASTWOOD_PCM_X86_TARGETS
__attribute__((target("sse2"))) static inline void bias8Sse2(
    const uint8_t* input, uint8_t* output, std::size_t count)
{
    const auto mask = _mm_set1_epi8(-128);
    while (count >= 16) {
        const auto data = _mm_loadu_si128(reinterpret_cast<const __m128i*>(input));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(output), _mm_xor_si128(data, mask));
        input += 16; output += 16; count -= 16;
    }
    bias8Scalar(input, output, count);
}

__attribute__((target("avx2"))) static inline void bias8Avx2(
    const uint8_t* input, uint8_t* output, std::size_t count)
{
    const auto mask = _mm256_set1_epi8(-128);
    while (count >= 32) {
        const auto data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(input));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(output), _mm256_xor_si256(data, mask));
        input += 32; output += 32; count -= 32;
    }
    bias8Sse2(input, output, count);
}

template<bool Swap>
__attribute__((target("sse2"))) static inline void layout16Sse2(
    const uint8_t* input, uint8_t* output, std::size_t count, uint8_t firstMask, uint8_t secondMask)
{
    const auto mask = _mm_set1_epi16(static_cast<int16_t>(uint16_t{firstMask} | (uint16_t{secondMask} << 8)));
    while (count >= 8) {
        auto data = _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(input)), mask);
        if constexpr (Swap)
            data = _mm_or_si128(_mm_slli_epi16(data, 8), _mm_srli_epi16(data, 8));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(output), data);
        input += 16; output += 16; count -= 8;
    }
    layout16Scalar<Swap>(input, output, count, firstMask, secondMask);
}

template<bool Swap>
__attribute__((target("avx2"))) static inline void layout16Avx2(
    const uint8_t* input, uint8_t* output, std::size_t count, uint8_t firstMask, uint8_t secondMask)
{
    const auto mask = _mm256_set1_epi16(static_cast<int16_t>(uint16_t{firstMask} | (uint16_t{secondMask} << 8)));
    const auto shuffle = _mm256_broadcastsi128_si256(_mm_setr_epi8(
        1,0,3,2,5,4,7,6,9,8,11,10,13,12,15,14));
    while (count >= 16) {
        auto data = _mm256_xor_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(input)), mask);
        if constexpr (Swap)
            data = _mm256_shuffle_epi8(data, shuffle);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(output), data);
        input += 32; output += 32; count -= 16;
    }
    layout16Sse2<Swap>(input, output, count, firstMask, secondMask);
}

// AVX-512BW is required for 8-/16-bit PCM, not just AVX-512F.
// These entry points are isolated from the baseline ISA by target attributes.
__attribute__((target("avx512f,avx512bw"))) static inline void bias8Avx512(
    const uint8_t* input, uint8_t* output, std::size_t count)
{
    const auto mask = _mm512_set1_epi8(-128);
    while (count >= 64) {
        const auto data = _mm512_loadu_si512(input);
        _mm512_storeu_si512(output, _mm512_xor_si512(data, mask));
        input += 64; output += 64; count -= 64;
    }
    bias8Avx2(input, output, count);
}

template<bool Swap>
__attribute__((target("avx512f,avx512bw"))) static inline void layout16Avx512(
    const uint8_t* input, uint8_t* output, std::size_t count, uint8_t firstMask, uint8_t secondMask)
{
    const auto mask = _mm512_set1_epi16(static_cast<int16_t>(uint16_t{firstMask} | (uint16_t{secondMask} << 8)));
    while (count >= 32) {
        auto data = _mm512_xor_si512(_mm512_loadu_si512(input), mask);
        if constexpr (Swap)
            data = _mm512_or_si512(_mm512_slli_epi16(data, 8), _mm512_srli_epi16(data, 8));
        _mm512_storeu_si512(output, data);
        input += 64; output += 64; count -= 32;
    }
    layout16Avx2<Swap>(input, output, count, firstMask, secondMask);
}
#endif

static inline Backend selectedBackend()
{
    // Initialization is thread-safe; no mutable dispatch state after selection.
    static const Backend backend = [] {
#ifdef EASTWOOD_PCM_X86_TARGETS
        __builtin_cpu_init();
        bool sse2 = __builtin_cpu_supports("sse2") != 0;
        bool avx2 = __builtin_cpu_supports("avx2") != 0;
        bool avx512 = __builtin_cpu_supports("avx512f") != 0 &&
                      __builtin_cpu_supports("avx512bw") != 0;
#ifdef LIBEASTWOOD_HAVE_CPUINFO
        // DrakXtools/cpuinfo, not the unrelated Google cpuinfo library.
        // Require the compiler's OS-aware feature check as an independent guard.
        auto* cpu = cpuinfo_new();
        if (!cpu)
            return Backend::scalar;
        sse2 = sse2 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_SSE2) == 1;
        avx2 = avx2 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX2) == 1;
        avx512 = avx512 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX512F) == 1 &&
                           cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX512BW) == 1;
        cpuinfo_destroy(cpu);
#endif
        if (sse2 && avx2 && avx512) return Backend::avx512;
        if (sse2 && avx2) return Backend::avx2;
        if (sse2) {
#ifdef EASTWOOD_PCM_STD_SIMD
            return Backend::standard;
#else
            return Backend::sse2;
#endif
        }
#elif defined(EASTWOOD_PCM_STD_SIMD)
        return Backend::standard;
#endif
        return Backend::scalar;
    }();
    return backend;
}

// Exact sample-width conversion. The 8->16 result always has a zero low
// byte, and the 16->8 conversion must match signed division by 256 with
// ties away from zero followed by saturation to [-128, 127].
static inline void expand8To16Scalar(const uint8_t* input, uint8_t* output,
                                     std::size_t count, bool flipBias, bool bigEndian)
{
    const uint8_t bias = flipBias ? 0x80 : 0;
    for (std::size_t i = 0; i < count; ++i) {
        const uint8_t upper = input[i] ^ bias;
        output[2 * i] = bigEndian ? upper : uint8_t{0};
        output[2 * i + 1] = bigEndian ? uint8_t{0} : upper;
    }
}

static inline void shrink16To8Scalar(const uint8_t* input, uint8_t* output,
                                     std::size_t count, bool bigEndian,
                                     bool inputSigned, bool outputSigned)
{
    for (std::size_t i = 0; i < count; ++i) {
        const uint16_t bits = bigEndian
            ? static_cast<uint16_t>(uint16_t{input[2 * i]} << 8 | input[2 * i + 1])
            : static_cast<uint16_t>(uint16_t{input[2 * i + 1]} << 8 | input[2 * i]);
        int value = bits ^ (inputSigned ? 0 : 0x8000);
        if (value >= 32768) value -= 65536;
        const int rounded = (value + (value < 0 ? -128 : 128)) / 256;
        const int clipped = std::clamp(rounded, -128, 127);
        output[i] = static_cast<uint8_t>(clipped) ^ (outputSigned ? 0 : 0x80);
    }
}

#ifdef EASTWOOD_PCM_X86_TARGETS
__attribute__((target("avx512f,avx512bw,avx2"), noinline))
static void expand8To16Avx512(const uint8_t* input, uint8_t* output,
                              std::size_t count, bool flipBias, bool bigEndian)
{
    while (count >= 32) {
        auto bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(input));
        if (flipBias) bytes = _mm256_xor_si256(bytes, _mm256_set1_epi8(-128));
        auto words = _mm512_cvtepu8_epi16(bytes);
        if (!bigEndian) words = _mm512_slli_epi16(words, 8);
        _mm512_storeu_si512(output, words);
        input += 32; output += 64; count -= 32;
    }
    expand8To16Scalar(input, output, count, flipBias, bigEndian);
}

__attribute__((target("avx512f,avx512bw,avx2"), noinline))
static void shrink16To8Avx512(const uint8_t* input, uint8_t* output,
                              std::size_t count, bool bigEndian,
                              bool inputSigned, bool outputSigned)
{
    const __m512i plus = _mm512_set1_epi32(128);
    const __m512i minus = _mm512_set1_epi32(-128);
    const __m512i correction = _mm512_set1_epi32(255);
    while (count >= 16) {
        auto words = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(input));
        if (bigEndian)
            words = _mm256_or_si256(_mm256_slli_epi16(words, 8), _mm256_srli_epi16(words, 8));
        if (!inputSigned)
            words = _mm256_xor_si256(words, _mm256_set1_epi16(static_cast<int16_t>(0x8000)));
        const auto values = _mm512_cvtepi16_epi32(words);
        const auto negative = _mm512_srai_epi32(values, 31);
        const auto rounding = _mm512_or_si512(_mm512_and_si512(negative, minus),
                                               _mm512_andnot_si512(negative, plus));
        const auto adjusted = _mm512_add_epi32(values, rounding);
        const auto quot = _mm512_srai_epi32(
            _mm512_add_epi32(adjusted, _mm512_and_si512(_mm512_srai_epi32(adjusted, 31), correction)), 8);
        auto packed = _mm512_cvtsepi32_epi8(quot);
        if (!outputSigned) packed = _mm_xor_si128(packed, _mm_set1_epi8(-128));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(output), packed);
        input += 32; output += 16; count -= 16;
    }
    shrink16To8Scalar(input, output, count, bigEndian, inputSigned, outputSigned);
}
#endif

static inline void expand8To16(const uint8_t* input, uint8_t* output,
                               std::size_t count, bool flipBias, bool bigEndian)
{
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (selectedBackend() == Backend::avx512 && count >= 32)
        return expand8To16Avx512(input, output, count, flipBias, bigEndian);
#endif
    expand8To16Scalar(input, output, count, flipBias, bigEndian);
}

static inline void shrink16To8(const uint8_t* input, uint8_t* output,
                               std::size_t count, bool bigEndian,
                               bool inputSigned, bool outputSigned)
{
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (selectedBackend() == Backend::avx512 && count >= 16)
        return shrink16To8Avx512(input, output, count, bigEndian, inputSigned, outputSigned);
#endif
    shrink16To8Scalar(input, output, count, bigEndian, inputSigned, outputSigned);
}

static inline void bias8(const uint8_t* input, uint8_t* output, std::size_t count)
{
    switch (selectedBackend()) {
#ifdef EASTWOOD_PCM_X86_TARGETS
    case Backend::avx512:
        if (count >= 64) return bias8Avx512(input, output, count);
        return bias8Avx2(input, output, count);
    case Backend::avx2: return bias8Avx2(input, output, count);
    case Backend::sse2: return bias8Sse2(input, output, count);
#endif
#ifdef EASTWOOD_PCM_STD_SIMD
    case Backend::standard: return bias8Standard(input, output, count);
#endif
    default: break;
    }
    bias8Scalar(input, output, count);
}

template<bool Swap>
static inline void layout16(const uint8_t* input, uint8_t* output, std::size_t count,
                            uint8_t firstMask, uint8_t secondMask)
{
    switch (selectedBackend()) {
#ifdef EASTWOOD_PCM_X86_TARGETS
    case Backend::avx512:
        if (count >= 32) return layout16Avx512<Swap>(input, output, count, firstMask, secondMask);
        return layout16Avx2<Swap>(input, output, count, firstMask, secondMask);
    case Backend::avx2: return layout16Avx2<Swap>(input, output, count, firstMask, secondMask);
    case Backend::sse2: return layout16Sse2<Swap>(input, output, count, firstMask, secondMask);
#endif
#ifdef EASTWOOD_PCM_STD_SIMD
    case Backend::standard: return layout16Standard<Swap>(input, output, count, firstMask, secondMask);
#endif
    default: break;
    }
    layout16Scalar<Swap>(input, output, count, firstMask, secondMask);
}

} // namespace eastwood::pcm
#endif
