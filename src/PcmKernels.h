#ifndef EASTWOOD_PCM_KERNELS_H
#define EASTWOOD_PCM_KERNELS_H

#include <cstddef>
#include <cstdint>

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

enum class Backend { scalar, sse2, avx2 };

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
#endif

static inline Backend selectedBackend()
{
    // Initialization is thread-safe; no mutable dispatch state after selection.
    static const Backend backend = [] {
#ifdef EASTWOOD_PCM_X86_TARGETS
        __builtin_cpu_init();
        bool sse2 = __builtin_cpu_supports("sse2") != 0;
        bool avx2 = __builtin_cpu_supports("avx2") != 0;
#ifdef LIBEASTWOOD_HAVE_CPUINFO
        // DrakXtools/cpuinfo, not the unrelated Google cpuinfo library.
        // Require the compiler's OS-aware feature check as an independent guard.
        auto* cpu = cpuinfo_new();
        if (!cpu)
            return Backend::scalar;
        sse2 = sse2 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_SSE2) == 1;
        avx2 = avx2 && cpuinfo_can_use_feature(cpu, CPUINFO_FEATURE_X86_AVX2) == 1;
        cpuinfo_destroy(cpu);
#endif
        if (sse2 && avx2) return Backend::avx2;
        if (sse2) return Backend::sse2;
#endif
        return Backend::scalar;
    }();
    return backend;
}

static inline void bias8(const uint8_t* input, uint8_t* output, std::size_t count)
{
#ifdef EASTWOOD_PCM_X86_TARGETS
    switch (selectedBackend()) {
    case Backend::avx2: return bias8Avx2(input, output, count);
    case Backend::sse2: return bias8Sse2(input, output, count);
    default: break;
    }
#endif
    bias8Scalar(input, output, count);
}

template<bool Swap>
static inline void layout16(const uint8_t* input, uint8_t* output, std::size_t count,
                            uint8_t firstMask, uint8_t secondMask)
{
#ifdef EASTWOOD_PCM_X86_TARGETS
    switch (selectedBackend()) {
    case Backend::avx2: return layout16Avx2<Swap>(input, output, count, firstMask, secondMask);
    case Backend::sse2: return layout16Sse2<Swap>(input, output, count, firstMask, secondMask);
    default: break;
    }
#endif
    layout16Scalar<Swap>(input, output, count, firstMask, secondMask);
}

} // namespace eastwood::pcm
#endif
