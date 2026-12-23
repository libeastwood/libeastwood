#ifndef EASTWOOD_MMPX_FLAT_KERNELS_H
#define EASTWOOD_MMPX_FLAT_KERNELS_H

// The MMPX edge rules are intentionally scalar and ordered. SIMD only
// recognizes blocks whose complete 3x3 neighbourhood is one palette index.
// For such blocks, all four output pixels are provably the centre index.
#include "../SimdDispatch.h"
#include <cstddef>
#include <cstdint>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define EASTWOOD_MMPX_ARM64_NEON 1
#endif

namespace eastwood::mmpx {

enum class FlatBackend { scalar, sse2, avx2, avx512, neon };

inline FlatBackend selectedFlatBackend()
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    switch (simd::selectedBackend()) {
    case simd::Backend::avx512: return FlatBackend::avx512;
    case simd::Backend::avx2: return FlatBackend::avx2;
    case simd::Backend::sse2:
    case simd::Backend::standard: return FlatBackend::sse2;
    default: break;
    }
#elif defined(EASTWOOD_MMPX_ARM64_NEON)
    // Compiled for AArch64 Advanced SIMD; no x86 runtime probe is needed.
    return FlatBackend::neon;
#endif
    return FlatBackend::scalar;
}

inline bool bordersEqual(const uint8_t* above, const uint8_t* center,
                         const uint8_t* below, int x, int width,
                         int block, uint8_t value) noexcept
{
    // Require the left and right halo for all three rows. This also guards
    // every SIMD load from reading outside the source row.
    return x > 0 && block < width - x &&
           above[x - 1] == value && above[x + block] == value &&
           center[x - 1] == value && center[x + block] == value &&
           below[x - 1] == value && below[x + block] == value;
}

#ifdef EASTWOOD_SIMD_X86_TARGETS
__attribute__((target("sse2"), noinline))
static bool uniform8(const uint8_t* above, const uint8_t* center,
                     const uint8_t* below, int x, uint8_t value) noexcept
{
    const auto v = _mm_set1_epi8(static_cast<char>(value));
    const auto a = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(above + x));
    const auto c = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(center + x));
    const auto b = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(below + x));
    const auto equal = _mm_and_si128(_mm_and_si128(
        _mm_cmpeq_epi8(a, v), _mm_cmpeq_epi8(c, v)), _mm_cmpeq_epi8(b, v));
    return (_mm_movemask_epi8(equal) & 0xff) == 0xff;
}

__attribute__((target("sse2"), noinline))
static bool uniform16(const uint8_t* above, const uint8_t* center,
                      const uint8_t* below, int x, uint8_t value) noexcept
{
    const auto v = _mm_set1_epi8(static_cast<char>(value));
    const auto a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(above + x));
    const auto c = _mm_loadu_si128(reinterpret_cast<const __m128i*>(center + x));
    const auto b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(below + x));
    const auto equal = _mm_and_si128(_mm_and_si128(
        _mm_cmpeq_epi8(a, v), _mm_cmpeq_epi8(c, v)), _mm_cmpeq_epi8(b, v));
    return _mm_movemask_epi8(equal) == 0xffff;
}

__attribute__((target("avx2"), noinline))
static bool uniform32(const uint8_t* above, const uint8_t* center,
                      const uint8_t* below, int x, uint8_t value) noexcept
{
    const auto v = _mm256_set1_epi8(static_cast<char>(value));
    const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(above + x));
    const auto c = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(center + x));
    const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(below + x));
    const auto equal = _mm256_and_si256(_mm256_and_si256(
        _mm256_cmpeq_epi8(a, v), _mm256_cmpeq_epi8(c, v)), _mm256_cmpeq_epi8(b, v));
    return static_cast<uint32_t>(_mm256_movemask_epi8(equal)) == UINT32_MAX;
}

__attribute__((target("avx512f,avx512bw"), noinline))
static bool uniform64(const uint8_t* above, const uint8_t* center,
                      const uint8_t* below, int x, uint8_t value) noexcept
{
    const auto v = _mm512_set1_epi8(static_cast<char>(value));
    const auto a = _mm512_loadu_si512(above + x);
    const auto c = _mm512_loadu_si512(center + x);
    const auto b = _mm512_loadu_si512(below + x);
    return (_mm512_cmpeq_epi8_mask(a, v) &
            _mm512_cmpeq_epi8_mask(c, v) &
            _mm512_cmpeq_epi8_mask(b, v)) == UINT64_MAX;
}
#endif

#ifdef EASTWOOD_MMPX_ARM64_NEON
// Both widths are guarded by bordersEqual(), including the one-pixel
// neighbourhood halo on all three rows. NEON loads never cross a row.
// Keep these out of line to make ARM64 disassembly and benchmarks auditable.
__attribute__((noinline))
static bool uniform8Neon(const uint8_t* above, const uint8_t* center,
                         const uint8_t* below, int x, uint8_t value) noexcept
{
    const auto expected = vdup_n_u8(value);
    const auto a = vceq_u8(vld1_u8(above + x), expected);
    const auto c = vceq_u8(vld1_u8(center + x), expected);
    const auto b = vceq_u8(vld1_u8(below + x), expected);
    return vminv_u8(vand_u8(vand_u8(a, c), b)) == 0xff;
}

__attribute__((noinline))
static bool uniform16Neon(const uint8_t* above, const uint8_t* center,
                          const uint8_t* below, int x, uint8_t value) noexcept
{
    const auto expected = vdupq_n_u8(value);
    const auto a = vceqq_u8(vld1q_u8(above + x), expected);
    const auto c = vceqq_u8(vld1q_u8(center + x), expected);
    const auto b = vceqq_u8(vld1q_u8(below + x), expected);
    return vminvq_u8(vandq_u8(vandq_u8(a, c), b)) == 0xff;
}
#endif

// Called only after the scalar neighbourhood check establishes that the
// *current* pixel is flat. Do not use SIMD near left/right image boundaries.
// Returns 0 unless a *whole* block can safely use 2x nearest-neighbour output.
inline unsigned flatBlock(const uint8_t* above, const uint8_t* center,
                          const uint8_t* below, int x, int width,
                          uint8_t value, FlatBackend backend) noexcept
{
#ifdef EASTWOOD_SIMD_X86_TARGETS
    if (backend == FlatBackend::avx512 &&
        bordersEqual(above, center, below, x, width, 64, value) &&
        uniform64(above, center, below, x, value))
        return 64;
    if ((backend == FlatBackend::avx512 || backend == FlatBackend::avx2) &&
        bordersEqual(above, center, below, x, width, 32, value) &&
        uniform32(above, center, below, x, value))
        return 32;
    if (backend != FlatBackend::scalar &&
        bordersEqual(above, center, below, x, width, 16, value) &&
        uniform16(above, center, below, x, value))
        return 16;
    if (backend != FlatBackend::scalar &&
        bordersEqual(above, center, below, x, width, 8, value) &&
        uniform8(above, center, below, x, value))
        return 8;
#elif defined(EASTWOOD_MMPX_ARM64_NEON)
    if (backend == FlatBackend::neon &&
        bordersEqual(above, center, below, x, width, 16, value) &&
        uniform16Neon(above, center, below, x, value))
        return 16;
    if (backend == FlatBackend::neon &&
        bordersEqual(above, center, below, x, width, 8, value) &&
        uniform8Neon(above, center, below, x, value))
        return 8;
#else
    (void)above; (void)center; (void)below; (void)x;
    (void)width; (void)value; (void)backend;
#endif
    return 0;
}

} // namespace eastwood::mmpx

#endif
