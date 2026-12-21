#ifndef EASTWOOD_PCM_MIX_KERNELS_H
#define EASTWOOD_PCM_MIX_KERNELS_H

#include "PcmKernels.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace eastwood::pcm {

inline int centeredValue(const uint8_t* input, bool is16, bool bigEndian, bool isSigned) noexcept
{
    if (!is16) {
        const int raw = input[0];
        return isSigned ? (raw >= 128 ? raw - 256 : raw) : raw - 128;
    }
    const int raw = bigEndian ? (int{input[0]} << 8 | input[1])
                              : (int{input[1]} << 8 | input[0]);
    return isSigned ? (raw >= 32768 ? raw - 65536 : raw) : raw - 32768;
}

inline int roundHalfAway(int64_t numerator, int64_t denominator) noexcept
{
    const auto absNum = numerator < 0 ? -numerator : numerator;
    const auto rounded = (absNum + denominator / 2) / denominator;
    return static_cast<int>(numerator < 0 ? -rounded : rounded);
}

inline void mixStereoScalar(const uint8_t* input, uint8_t* output,
                            std::size_t frames, bool in16, bool inputBigEndian,
                            bool inputSigned, bool out16, bool outputBigEndian,
                            bool outputSigned) noexcept
{
    const auto sourceBytes = in16 ? 2 : 1;
    const auto inputScale = in16 ? 32768 : 128;
    const auto outputScale = out16 ? 32768 : 128;
    for (std::size_t i = 0; i < frames; ++i) {
        const int left = centeredValue(input, in16, inputBigEndian, inputSigned);
        const int right = centeredValue(input + sourceBytes, in16, inputBigEndian, inputSigned);
        const int sample = std::clamp(roundHalfAway(
            int64_t{left + right} * outputScale, 2 * inputScale),
            out16 ? -32768 : -128, out16 ? 32767 : 127);
        const uint16_t encoded = static_cast<uint16_t>(sample +
            (outputSigned ? 0 : outputScale));
        if (out16) {
            output[outputBigEndian ? 0 : 1] = static_cast<uint8_t>(encoded >> 8);
            output[outputBigEndian ? 1 : 0] = static_cast<uint8_t>(encoded);
            output += 2;
        } else {
            output[0] = static_cast<uint8_t>(encoded);
            ++output;
        }
        input += sourceBytes * 2;
    }
}

#ifdef EASTWOOD_PCM_X86_TARGETS
__attribute__((target("avx512f,avx512bw,avx2"), noinline))
static void mixStereoAvx512(const uint8_t* input, uint8_t* output,
                            std::size_t frames, bool in16, bool inputBigEndian,
                            bool inputSigned, bool out16, bool outputBigEndian,
                            bool outputSigned) noexcept
{
    const __m512i ones = _mm512_set1_epi16(1);
    while (frames >= 16) {
        __m512i pcm;
        if (in16) {
            pcm = _mm512_loadu_si512(input);
            if (inputBigEndian)
                pcm = _mm512_or_si512(_mm512_slli_epi16(pcm, 8), _mm512_srli_epi16(pcm, 8));
            if (!inputSigned)
                pcm = _mm512_xor_si512(pcm, _mm512_set1_epi16(static_cast<int16_t>(0x8000)));
        } else {
            auto bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(input));
            if (!inputSigned) bytes = _mm256_xor_si256(bytes, _mm256_set1_epi8(-128));
            pcm = _mm512_cvtepi8_epi16(bytes);
        }
        const __m512i sums = _mm512_madd_epi16(pcm, ones);
        __m512i samples;
        if (!in16 && out16) {
            samples = _mm512_slli_epi32(sums, 7); // exact multiplication by 128
        } else {
            const int shift = in16 && !out16 ? 9 : 1;
            const __m512i sign = _mm512_srai_epi32(sums, 31);
            const __m512i midpoint = _mm512_set1_epi32(1 << (shift - 1));
            const __m512i negativeMid = _mm512_sub_epi32(_mm512_setzero_si512(), midpoint);
            const __m512i adjust = _mm512_or_si512(
                _mm512_and_si512(sign, negativeMid),
                _mm512_andnot_si512(sign, midpoint));
            const __m512i adjusted = _mm512_add_epi32(sums, adjust);
            const __m512i corrective = _mm512_and_si512(
                _mm512_srai_epi32(adjusted, 31), _mm512_set1_epi32((1 << shift) - 1));
            samples = _mm512_srav_epi32(_mm512_add_epi32(adjusted, corrective),
                                         _mm512_set1_epi32(shift));
        }
        if (out16) {
            auto packed = _mm512_cvtsepi32_epi16(samples);
            if (!outputSigned)
                packed = _mm256_xor_si256(packed, _mm256_set1_epi16(static_cast<int16_t>(0x8000)));
            if (outputBigEndian)
                packed = _mm256_or_si256(_mm256_slli_epi16(packed, 8), _mm256_srli_epi16(packed, 8));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(output), packed);
            output += 32;
        } else {
            auto packed = _mm512_cvtsepi32_epi8(samples);
            if (!outputSigned) packed = _mm_xor_si128(packed, _mm_set1_epi8(-128));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(output), packed);
            output += 16;
        }
        input += 16 * (in16 ? 4 : 2);
        frames -= 16;
    }
    mixStereoScalar(input, output, frames, in16, inputBigEndian, inputSigned,
                    out16, outputBigEndian, outputSigned);
}
#endif

inline void mixStereo(const uint8_t* input, uint8_t* output, std::size_t frames,
                      bool in16, bool inputBigEndian, bool inputSigned,
                      bool out16, bool outputBigEndian, bool outputSigned) noexcept
{
#ifdef EASTWOOD_PCM_X86_TARGETS
    if (selectedBackend() == Backend::avx512 && frames >= 16)
        return mixStereoAvx512(input, output, frames, in16, inputBigEndian,
                               inputSigned, out16, outputBigEndian, outputSigned);
#endif
    mixStereoScalar(input, output, frames, in16, inputBigEndian,
                    inputSigned, out16, outputBigEndian, outputSigned);
}

} // namespace eastwood::pcm
#endif
