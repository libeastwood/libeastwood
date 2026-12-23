#ifndef EASTWOOD_PALETTE_KERNELS_H
#define EASTWOOD_PALETTE_KERNELS_H

#include "SimdDispatch.h"
#include "eastwood/Palette.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eastwood::palette_kernels {

template<unsigned Shift>
inline void expandScalar(const uint8_t* rgb, Color* colors, std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; ++i)
        colors[i] = {static_cast<uint8_t>(rgb[3*i] << Shift),
                     static_cast<uint8_t>(rgb[3*i+1] << Shift),
                     static_cast<uint8_t>(rgb[3*i+2] << Shift), 0};
}

template<unsigned Shift>
inline void packScalar(const Color* colors, uint8_t* rgb, std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; ++i) {
        rgb[3*i] = static_cast<uint8_t>(colors[i].r >> Shift);
        rgb[3*i+1] = static_cast<uint8_t>(colors[i].g >> Shift);
        rgb[3*i+2] = static_cast<uint8_t>(colors[i].b >> Shift);
    }
}

// Preserve the original mutation semantics even on malformed input: only
// entries before the first invalid index have been changed when false returns.
inline bool remapScalar(uint8_t* pixels, std::size_t count,
                        const std::array<uint8_t, 16>& table) noexcept
{
    for (std::size_t i = 0; i < count; ++i) {
        if (pixels[i] >= table.size())
            return false;
        pixels[i] = table[pixels[i]];
    }
    return true;
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
static_assert(sizeof(Color) == 4 && offsetof(Color, r) == 0 &&
              offsetof(Color, g) == 1 && offsetof(Color, b) == 2 &&
              offsetof(Color, unused) == 3);

template<unsigned Shift>
__attribute__((target("avx2"), noinline))
static void expandAvx2(const uint8_t* rgb, Color* colors, std::size_t count) noexcept
{
    const auto indices = _mm256_setr_epi8(
        0,1,2,-1,3,4,5,-1,6,7,8,-1,9,10,11,-1,
        0,1,2,-1,3,4,5,-1,6,7,8,-1,9,10,11,-1);
    for (; count >= 8; rgb += 24, colors += 8, count -= 8) {
        // Two overlapping 16-byte loads from exactly 24 valid bytes.
        const auto lo = _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgb));
        const auto hi = _mm_srli_si128(
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgb + 8)), 4);
        auto v = _mm256_shuffle_epi8(_mm256_set_m128i(hi, lo), indices);
        if constexpr (Shift == 2)
            v = _mm256_and_si256(_mm256_slli_epi16(v, 2), _mm256_set1_epi8(-4));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(colors), v);
    }
    expandScalar<Shift>(rgb, colors, count);
}

template<unsigned Shift>
__attribute__((target("avx2"), noinline))
static void packAvx2(const Color* colors, uint8_t* rgb, std::size_t count) noexcept
{
    const auto indices = _mm256_setr_epi8(
        0,1,2,4,5,6,8,9,10,12,13,14,-1,-1,-1,-1,
        0,1,2,4,5,6,8,9,10,12,13,14,-1,-1,-1,-1);
    for (; count >= 8; rgb += 24, colors += 8, count -= 8) {
        auto v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(colors));
        if constexpr (Shift == 2)
            v = _mm256_and_si256(_mm256_srli_epi16(v, 2), _mm256_set1_epi8(63));
        v = _mm256_shuffle_epi8(v, indices);
        const auto lo = _mm256_castsi256_si128(v);
        const auto hi = _mm256_extracti128_si256(v, 1);
        // The first store overlaps four bytes of the second lane. The
        // second writes exactly twelve bytes, never past the output.
        _mm_storeu_si128(reinterpret_cast<__m128i*>(rgb), lo);
        _mm_storel_epi64(reinterpret_cast<__m128i*>(rgb + 12), hi);
        const auto tail = _mm_cvtsi128_si32(_mm_srli_si128(hi, 8));
        std::memcpy(rgb + 20, &tail, 4);
    }
    packScalar<Shift>(colors, rgb, count);
}

template<unsigned Shift>
__attribute__((target("avx512f,avx512bw,avx512vbmi"), noinline))
static void expandVbmi(const uint8_t* rgb, Color* colors, std::size_t count) noexcept
{
    constexpr auto indices = [] {
        std::array<uint8_t, 64> a{};
        for (unsigned i = 0; i < 64; ++i)
            a[i] = static_cast<uint8_t>(3*(i/4) + i%4);
        return a;
    }();
    const auto perm = _mm512_loadu_si512(indices.data());
    constexpr __mmask64 inMask = UINT64_C(0x0000ffffffffffff);
    constexpr __mmask64 rgbMask = UINT64_C(0x7777777777777777);
    for (; count >= 16; rgb += 48, colors += 16, count -= 16) {
        auto v = _mm512_maskz_permutexvar_epi8(
            rgbMask, perm, _mm512_maskz_loadu_epi8(inMask, rgb));
        if constexpr (Shift == 2)
            v = _mm512_and_si512(_mm512_slli_epi16(v, 2), _mm512_set1_epi8(-4));
        _mm512_storeu_si512(colors, v);
    }
    expandAvx2<Shift>(rgb, colors, count);
}

template<unsigned Shift>
__attribute__((target("avx512f,avx512bw,avx512vbmi"), noinline))
static void packVbmi(const Color* colors, uint8_t* rgb, std::size_t count) noexcept
{
    constexpr auto indices = [] {
        std::array<uint8_t, 64> a{};
        for (unsigned i = 0; i < 48; ++i)
            a[i] = static_cast<uint8_t>(4*(i/3) + i%3);
        return a;
    }();
    const auto perm = _mm512_loadu_si512(indices.data());
    constexpr __mmask64 outMask = UINT64_C(0x0000ffffffffffff);
    for (; count >= 16; rgb += 48, colors += 16, count -= 16) {
        auto v = _mm512_loadu_si512(colors);
        if constexpr (Shift == 2)
            v = _mm512_and_si512(_mm512_srli_epi16(v, 2), _mm512_set1_epi8(63));
        _mm512_mask_storeu_epi8(rgb, outMask, _mm512_permutexvar_epi8(perm, v));
    }
    packAvx2<Shift>(colors, rgb, count);
}

[[maybe_unused]] __attribute__((target("avx2"), noinline))
static bool remapAvx2(uint8_t* pixels, std::size_t count,
                      const std::array<uint8_t, 16>& table) noexcept
{
    const auto lut = _mm256_broadcastsi128_si256(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(table.data())));
    for (; count >= 32; pixels += 32, count -= 32) {
        const auto v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(pixels));
        if (!_mm256_testz_si256(v, _mm256_set1_epi8(-16)))
            return remapScalar(pixels, count, table);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(pixels), _mm256_shuffle_epi8(lut, v));
    }
    return remapScalar(pixels, count, table);
}

[[maybe_unused]] __attribute__((target("avx512f,avx512bw,avx2"), noinline))
static bool remapAvx512(uint8_t* pixels, std::size_t count,
                        const std::array<uint8_t, 16>& table) noexcept
{
    const auto lut = _mm512_broadcast_i32x4(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(table.data())));
    for (; count >= 64; pixels += 64, count -= 64) {
        const auto v = _mm512_loadu_si512(pixels);
        if (_mm512_test_epi8_mask(v, _mm512_set1_epi8(-16)))
            return remapScalar(pixels, count, table);
        _mm512_storeu_si512(pixels, _mm512_shuffle_epi8(lut, v));
    }
    return remapAvx2(pixels, count, table);
}
#endif

template<unsigned Shift>
static inline void expand(const uint8_t* rgb, Color* colors, std::size_t count) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (count >= 16 && simd::supportsAvx512Vbmi())
        return expandVbmi<Shift>(rgb, colors, count);
    if (count >= 8 && (simd::selectedBackend() == simd::Backend::avx2 ||
                       simd::selectedBackend() == simd::Backend::avx512))
        return expandAvx2<Shift>(rgb, colors, count);
#endif
    expandScalar<Shift>(rgb, colors, count);
}

template<unsigned Shift>
static inline void pack(const Color* colors, uint8_t* rgb, std::size_t count) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (count >= 16 && simd::supportsAvx512Vbmi())
        return packVbmi<Shift>(colors, rgb, count);
    if (count >= 8 && (simd::selectedBackend() == simd::Backend::avx2 ||
                       simd::selectedBackend() == simd::Backend::avx512))
        return packAvx2<Shift>(colors, rgb, count);
#endif
    packScalar<Shift>(colors, rgb, count);
}

static inline bool remap(uint8_t* pixels, std::size_t count,
                         const std::array<uint8_t, 16>& table) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (count >= 64 && simd::selectedBackend() == simd::Backend::avx512)
        return remapAvx512(pixels, count, table);
    if (count >= 32 && (simd::selectedBackend() == simd::Backend::avx2 ||
                        simd::selectedBackend() == simd::Backend::avx512))
        return remapAvx2(pixels, count, table);
#endif
    return remapScalar(pixels, count, table);
}

} // namespace eastwood::palette_kernels
#endif
