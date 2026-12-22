#ifndef EASTWOOD_RGB_VBMI_KERNELS_H
#define EASTWOOD_RGB_VBMI_KERNELS_H

#include <array>
#include <cstddef>
#include <cstdint>

#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) && \
    (defined(__i386__) || defined(__x86_64__))
#include <immintrin.h>
#define EASTWOOD_RGB_VBMI_X86 1
#endif

namespace eastwood::rgb_vbmi {

inline void scalar(char* output, const uint8_t* input, std::size_t pixels) noexcept
{
    for (std::size_t i = 0; i < pixels; ++i) {
        output[3 * i] = static_cast<char>(input[3 * i + 2]);
        output[3 * i + 1] = static_cast<char>(input[3 * i + 1]);
        output[3 * i + 2] = static_cast<char>(input[3 * i]);
    }
}

#ifdef EASTWOOD_RGB_VBMI_X86
// 21 RGB pixels = 63 bytes. A 64th byte may belong to the next row,
// so both loads and stores mask it out. Unaligned input/output is safe.
__attribute__((target("avx512f,avx512bw,avx512vbmi"), noinline))
inline void convert(char* output, const uint8_t* input, std::size_t pixels) noexcept
{
    constexpr auto indices = [] {
        std::array<uint8_t, 64> result{};
        for (unsigned i = 0; i < 63; ++i)
            result[i] = static_cast<uint8_t>(3 * (i / 3) + 2 - i % 3);
        result[63] = 63;
        return result;
    }();
    const auto permutation = _mm512_loadu_si512(indices.data());
    constexpr __mmask64 valid = UINT64_C(0x7fffffffffffffff);
    while (pixels >= 21) {
        const auto source = _mm512_maskz_loadu_epi8(valid, input);
        const auto swapped = _mm512_permutexvar_epi8(permutation, source);
        _mm512_mask_storeu_epi8(output, valid, swapped);
        input += 63;
        output += 63;
        pixels -= 21;
    }
    scalar(output, input, pixels);
}

inline bool supported() noexcept
{
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx512f") &&
           __builtin_cpu_supports("avx512bw") &&
           __builtin_cpu_supports("avx512vbmi");
}
#endif

} // namespace eastwood::rgb_vbmi
#endif
